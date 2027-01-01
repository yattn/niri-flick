"""Session bus and Fcitx doubles. libdbus checks wire frames in both directions."""
import ctypes as C
import os
import socket
import struct
import threading
import traceback

BUS = "org.freedesktop.DBus"
NAME = "org.fcitx.Fcitx5"
PANEL = NAME + ".VirtualKeyboard"
OWNER = ":1.8"
CLIENT = ":1.9"

lib = C.CDLL("libdbus-1.so.3")
def dbus(name, result, *args):
    f = getattr(lib, "dbus_message_" + name)
    f.argtypes = args
    f.restype = result
    return f
decode = dbus("demarshal", C.c_void_p, C.c_char_p, C.c_int, C.c_void_p)
unref = dbus("unref", None, C.c_void_p)
getters = [dbus("get_"+k, C.c_char_p, C.c_void_p)
           for k in ("destination","path","interface","member","signature")]

def inspect(raw):
    m = decode(raw, len(raw), None)
    assert m, raw[:256]
    try:
        return [(f(m) or b"").decode() for f in getters]
    finally:
        unref(m)

def u(n):
    return struct.pack("<I", n & 0xffffffff)
def align(b, size=4):
    return b + bytes(-len(b) % size)
def string(s):
    b = s.encode()
    return u(len(b)) + b + b'\0'
def signature(s):
    return bytes([len(s)]) + s.encode() + b'\0'
def strings(*items, boundary=4):
    b = b''
    for s in items:
        b = align(b, boundary) + string(s)
    return b

class Fcitx:
    def __init__(self, busy=False, im="keyboard-us", mozc=True):
        self.sock, client = socket.socketpair()
        self.fd = client.detach()
        self.serial = 10
        self.lock = threading.Lock()
        self.error = None
        self.mozc = mozc
        self.im = im
        self.busy = busy
        self.panel = False
        self.keys = []
        self.commits = []
        self.selection = []
        self.sent = []
        self.down = None
        self.value = ""
        self.thread = threading.Thread(target=self.run, daemon=True)
        self.thread.start()

    def send(self, kind, sender, sig="", body=b"", reply=None, **fields):
        def field(i, t, data):
            nonlocal h
            h = align(h,8) + bytes([i]) + signature(t) + data
        h = b""
        if reply:
            field(5,"u",u(reply))
        for i, k in enumerate(("path", "iface", "member"),1):
            if k in fields:
                field(i,"o" if i==1 else "s",string(fields[k]))
        field(6,"s",string(CLIENT))
        field(7,"s",string(sender))
        if sig:
            field(8,"g",signature(sig))
        with self.lock:
            self.serial += 1
            raw = b"l"+bytes([kind,0,1])+u(len(body))+u(self.serial)+u(len(h))+align(h,8)+body
            inspect(raw)
            self.sock.sendall(raw[:13])
            self.sock.sendall(raw[13:])

    def notify(self, method, sig="", data=b"", sender=OWNER):
        self.send(1,sender,sig,data,path="/org/fcitx/virtualkeyboard/impanel",
                  iface=PANEL+"1",member=method)

    def candidates(self, *words, index=0):
        b = strings(*words)
        self.notify("UpdateCandidateArea","asbbii",u(len(b))+align(b)+u(0)*2+u(-1)+u(index))

    def handle(self, raw):
        dest,path,iface,method,sig = inspect(raw)
        if raw[1] != 1:
            assert raw[1] in (2,3)
            return
        self.sent.append(method)
        size,serial,h = struct.unpack_from("<III",raw,4)
        body = raw[16+((h+7)&~7):]
        assert size==len(body)
        def reply(typ="", data=b""):
            self.send(2,dest,typ,data,reply=serial)
        def text(s):
            reply("s",string(s))
        if dest==BUS:
            assert path=="/org/freedesktop/DBus" and iface==BUS
            if method=="Hello":return text(CLIENT)
            if method=="GetNameOwner":
                assert body==string(NAME)
                return text(OWNER)
            if method=="AddMatch":return reply()
            assert method=="RequestName" and body==align(string(PANEL))+u(4)
            return reply("u",u(3 if self.busy else 1))
        assert dest==OWNER
        if path=="/controller":
            assert iface=="org.fcitx.Fcitx.Controller1"
            if method=="CurrentInputMethodGroup":return text("Default")
            if method=="InputMethodGroupInfo":
                assert body==string("Default")
                entries = strings("keyboard-us","")
                if self.mozc:entries = align(entries,8)+strings("mozc","jp")
                return reply("sa(ss)",align(align(string("us"))+u(len(entries)),8)+entries)
            if method=="CurrentUI":return text("virtualkeyboard" if self.panel else "classicui")
            if method=="CurrentInputMethod":return text(self.im)
            if method=="Activate":
                self.im = "mozc"
                self.notify("NotifyIMActivated","s",string(self.im))
            elif method=="Deactivate":
                if self.value:self.commits.append(self.value)
                self.value = ""
                self.notify("NotifyIMDeactivated","s",string(self.im))
                self.im = "keyboard-us"
            else:raise AssertionError(method)
            return reply()
        assert path=="/virtualkeyboard"
        if iface=="org.freedesktop.DBus.Introspectable":
            assert method=="Introspect"
            return text('<node><interface name="org.fcitx.Fcitx.VirtualKeyboard1"/></node>')
        if iface=="org.fcitx.Fcitx.VirtualKeyboard1":
            if method=="ShowVirtualKeyboard":self.panel = True
            else:assert method=="HideVirtualKeyboard"
            self.notify(method)
            return reply()
        assert iface==PANEL+"Backend1" and self.panel
        if method=="SelectCandidate":
            assert sig=="i" and body==u(1)
            self.selection.append(1)
            self.value = "ユーザー辞書"
            self.candidates("日本語",self.value,index=1)
            return reply()
        assert method=="ProcessKeyEvent" and sig=="uuubu"
        sym,code,state,release,_ = struct.unpack("<5I",body)
        assert code and sym!=0xff0d and release in (0,1)
        if release:
            assert self.down==(sym,code,state)
            self.down = None
        else:
            assert not self.down
            self.down = (sym,code,state)
            self.keys.append(sym)
            if self.im=="keyboard-us":
                self.commits.append(chr(sym))
            elif sym==0xff1b:
                self.value = ""
                self.candidates()
            elif sym==0xffc4:
                self.value = "カ"
                self.notify("UpdatePreeditArea","s",string(self.value))
            elif sym==32:
                self.value = "日本語"
                self.candidates("日本語","ユーザー辞書","にほんご")
            else:
                self.value += chr(sym)
                if self.value=="ni":self.value="に"
        reply()

    def run(self):
        try:
            with self.sock.makefile('rb') as f:
                uid = str(os.getuid()).encode().hex().encode()
                assert f.readline()==b'\0AUTH EXTERNAL '+uid+b'\r\n'
                self.sock.sendall(b'OK '+b'0'*32+b'\r\n')
                assert f.readline()==b'BEGIN\r\n'
                while True:
                    h = f.read(16)
                    if not h:break
                    size,_,fields = struct.unpack_from("<III",h,4)
                    self.handle(h+f.read(size+((fields+7)&~7)))
        except Exception as e:
            traceback.print_exc()
            self.error = e
        finally:
            self.sock.close()

    def close(self):
        self.thread.join(2)
        assert not self.thread.is_alive() and self.error is None
        assert self.down is None
