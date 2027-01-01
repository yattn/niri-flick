"""Exercise a real process, wire frames, file descriptors and XKB decoding.
Socketpairs replace the compositor and the session bus. No live desktop needed.
"""
import os,sys,subprocess,ctypes as C,threading,time
from wayland import Compositor,uint,string
from fcitx import Fcitx, BUS, NAME, OWNER, strings

P=C.c_void_p
I=C.c_uint
lib=C.CDLL("libxkbcommon.so.0")
def fn(name,res,*arg):
    f=getattr(lib,'xkb_'+name)
    f.argtypes=arg
    f.restype=res
    return f
context=fn("context_new",P,I)(3)
compile_map=fn("keymap_new_from_string",P,P,C.c_char_p,I,I)
state_new=fn("state_new",P,P)
get_text=fn("state_key_get_utf8",C.c_int,P,I,P,C.c_size_t)
get_sym=fn("state_key_get_one_sym",I,P,I)
free_state=fn("state_unref",None,P)
free_map=fn("keymap_unref",None,P)

class Display(Compositor):
    def __init__(self,mode="ime",touch=False,extra=(),im="keyboard-us"):
        super().__init__()
        if touch:os.environ["TOUCH"]="1"
        else:os.environ.pop("TOUCH",None)
        self.globals+=['zwp_virtual_keyboard_manager_v1','zwp_input_method_manager_v2',
                       'zxdg_output_manager_v1']
        self.versions+=[1,1,3]
        self.mode=mode
        self.events=[]
        self.return_map=False
        self.xkb=None
        self.symbols=[]
        self.state=None
        self.output=''
        self.bus=Fcitx(mode=="busy",im) if mode in ("busy","ime") else None
        self.commits=self.bus.commits if self.bus else []
        env={k:v for k,v in os.environ.items() if k in ("WAYLAND_SOCKET","ASAN_OPTIONS")}
        fds=[self.fd]
        if self.bus:
            fds.append(self.bus.fd)
            env["NIRI_FLICK_DBUS_FD"]=str(self.bus.fd)
        self.proc=subprocess.Popen([os.getenv("BIN","./niri-flick"),'--collapsed',*extra],
                    env=env,pass_fds=fds,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
        if self.bus:os.close(self.bus.fd)
        os.close(self.fd)
        self.reader=threading.Thread(target=self.run,daemon=True)
        self.reader.start()
    def wait(self,when,reason):
        end=time.monotonic()+4
        while time.monotonic()<end and self.proc.poll() is None and not self.error:
            if when():return
            time.sleep(.005)
        if self.proc.poll() is not None: print(self.proc.communicate())
        raise AssertionError((reason,self.frame,self.commits,self.output,self.error))
    def focus(self,on=True):
        self.bus.notify("ShowVirtualKeyboard" if on else "HideVirtualKeyboard")
    def handle(self,obj,op,b):
        t=self.objects.get(obj)
        if t=='zxdg_output_manager_v1':
            assert op==1
            self.objects[uint(b)]='xdg_output';self.send(uint(b),1,1280,720)
            self.send(uint(b),2)
        elif t=='zwp_virtual_keyboard_manager_v1':
            assert op==0
            self.objects[uint(b,4)]='vk'
        elif t=='vk':
            if op==0:
                assert uint(b)==1
                fd=self.fdqueue.pop(0)
                s=os.pread(fd,uint(b,4),0);os.close(fd)
                assert s[-1:]==b'\0'
                self.return_map=b'Return' in s
                if self.xkb:free_state(self.state);free_map(self.xkb)
                self.xkb=compile_map(context,s,1,0)
                assert self.xkb, s
                self.state=state_new(self.xkb)
            if op==1:
                evcode,down=uint(b,4),uint(b,8)
                assert down in (0,1)
                code=evcode+8
                sym=get_sym(self.state,code)
                assert code!=104 and (evcode==28)==(sym==0xff0d)==self.return_map
                self.events.append((evcode,down))
                if down:
                    buf=C.create_string_buffer(64)
                    get_text(self.state,code,buf,64)
                    self.output+=buf.value.decode()
                    self.symbols.append(sym)
        elif t=='layer' and op==0:
            layer=next(v for v in self.layers.values() if v['id']==obj)
            if layer['configured']:self.send(obj,0,self.next(),uint(b),uint(b,4))
            super().handle(obj,op,b)
        else:
            super().handle(obj,op,b)
    def close(self):
        time.sleep(.07)
        if self.proc.poll() is None:
            self.send(next(iter(self.layers.values()))['id'],1)
        stdout,stderr=self.proc.communicate(timeout=5)
        self.reader.join(timeout=1)
        assert not self.proc.returncode,(self.proc.returncode,stdout,stderr)
        assert not self.error and b'ERROR' not in stderr and b'runtime error' not in stderr,stderr
        assert all(layer['keyboard']==0 and layer['z']==3 for frame,layer in self.history)
        for fd in set(self.pool.values()):
            try:os.close(fd)
            except OSError:pass
        if self.xkb:free_state(self.state);free_map(self.xkb)
        self.sock.close()
        assert "zwp_input_method_manager_v2" not in self.objects.values()
        if self.bus:self.bus.close()
        if self.shots:self.shots.cleanup()
    def press(self,x,y,dx=0,dy=0):
        _,w,h=self.frame
        n=len(self.history)
        self.click(w*x,h*y,dx,dy)
        self.wait(lambda:len(self.history)>n,'frame')
        time.sleep(.065)
    def shot(self,name):
        if not os.getenv('SHOTS'):return
        import shutil
        shutil.copy(self.shots.name+'/layer-%02d.png'%len(self.history),name+'.png')

def exercise(mode,touch=False):
    d=Display(mode,touch,('--vk',) if mode=='vk' else ())
    d.wait(lambda:d.frame and d.frame[1]<150,'min')
    assert d.history[-1][1]['zone']==0
    if mode=='ime':d.focus()
    else:d.press(.5,.5)
    d.wait(lambda:d.frame[1]>500,'open')
    assert d.history[-1][1]['zone']==374
    d.shot("idle")
    for x,y,dx,dy in [(.5,.5,-39,0),(.71,.5,0,39),(.50,.9,0,-38),(.5,.3,0,40),(.28,.9,0,0)]:
        d.press(x,y,dx,dy)
    d.shot("kana")
    d.press(.955,.9)  # Enter while composing must preserve all text.
    d.press(.91,.7)
    d.shot("convert")
    if mode=="ime":
        assert d.bus.keys==list(map(ord,"nihoxngo ")), d.bus.keys
        assert d.bus.im=="mozc"
    d.press(.955,.9)  # Enter on a candidate must never accept or send.
    assert not d.commits and not d.events
    d.press(.865,.9)
    assert d.frame[1]>500
    d.shot("enter")
    d.press(.865,.9)  # A second tap on the same OK position must not send.
    d.press(.955,.9,-110,0)  # Drag away before release.
    if mode=='ime':
        assert d.commits==['日本語'] and not d.symbols,(d.commits,d.output)
    else:
        assert not d.commits and d.output=='にほんご',(d.output,d.symbols)
    before=len(d.events)
    d.press(.955,.9)
    d.wait(lambda:d.frame[1]<150,'closed after Enter')
    assert d.events[before:]==[(28,1),(28,0)],d.events
    assert d.symbols[-1]==0xff0d and d.output.endswith('\r')
    assert d.symbols.count(0xff0d)==1
    if mode=='ime':
        assert d.commits==['日本語']
        assert d.bus.im=="keyboard-us"
        d.bus.notify("ShowVirtualKeyboard",sender=":1.99")
        time.sleep(.05)
        assert d.frame[1]<150
        d.focus()
        d.wait(lambda:d.frame[1]>500,'reopened')
        d.press(.5,.3);d.focus(False)
        d.wait(lambda:d.frame[1]<150,'focus out')
        assert d.commits==['日本語']
    else:
        assert not d.commits and d.output=='にほんご\r',(d.output,d.symbols)
        d.press(.5,.5)
        d.press(.91,.3)
        assert d.symbols[-1]==0xff08
        d.press(.865,.5)
        d.press(.955,.5)
        assert d.symbols[-2:]==[0xff51,0xff53]
        d.press(.09,.3)
        d.press(.28,.3,-40,0)
        assert d.output.endswith('b'), (repr(d.output),d.symbols)
        d.press(.955,.9)
        assert d.events[-2:]==[(28,1),(28,0)]
        assert d.symbols.count(0xff0d)==2
        if mode=="busy":assert not d.bus.keys and "ShowVirtualKeyboard" not in d.bus.sent
    d.close()
    print("PASS",mode,"touch" if touch else "mouse")

def check_options():
    d=Display("ime",True,('--keep-open','--two-tap'),"mozc")
    d.wait(lambda:d.frame and d.frame[1]<150,'min')
    d.focus()
    d.wait(lambda:d.frame[1]>500,'open')
    d.press(.50,.50)
    d.press(.955,.90)
    assert not d.events and not d.commits
    d.press(.37,.10)
    d.press(.865,.90)
    assert d.commits==['に'] and d.frame[1]>500 and d.bus.im=="mozc"
    d.press(.955,.90)
    assert d.events==[(28,1),(28,0)] and d.frame[1]>500
    d.press(.09,.50)
    d.press(.28,.30)
    assert d.commits==['に','1'] and d.bus.im=="mozc"
    d.press(.955,.90)
    assert d.events==[(28,1),(28,0)]*2 and d.frame[1]>500
    d.close()
    print("PASS two-tap / keep-open / mode restoration")

def check_candidates():
    d=Display()
    d.wait(lambda:d.frame and d.frame[1]<150,'min')
    d.focus()
    d.wait(lambda:d.frame[1]>500,'open')
    d.press(.50,.30)
    d.press(.91,.70)
    d.press(.91,.30)
    assert not d.commits and d.bus.keys[-2:]==[0xff1b]*2
    d.press(.09,.70)
    d.press(.865,.90)
    assert d.commits==["カ"]
    d.press(.50,.30)
    d.press(.91,.70)
    d.press(.50,.10)
    assert d.bus.selection==[1] and not d.events
    d.press(.865,.90)
    assert d.commits==["カ","ユーザー辞書"] and not d.events
    d.press(.50,.30)
    d.press(.91,.70)
    d.bus.send(4,BUS,"sss",strings(NAME,OWNER,""),path="/org/freedesktop/DBus",
                 iface=BUS,member="NameOwnerChanged")
    time.sleep(.08)
    d.press(.865,.90)
    assert d.commits==["カ","ユーザー辞書"] and not d.events
    d.close()
    print("PASS candidate selection / cancel / F7 / owner loss")

if __name__=='__main__':
    for mode in ['ime','busy','vk']:
        for touch in [False,True]:exercise(mode,touch)
    check_options()
    check_candidates()
