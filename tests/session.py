"""Exercise --start/--stop in an isolated runtime directory."""
import os, stat, subprocess, tempfile, threading, time
from pathlib import Path
from wayland import Compositor
from fcitx import Fcitx

exe=os.getenv("BIN","./niri-flick")
def check(mozc):
    server=Compositor()
    server.globals.append('zwp_virtual_keyboard_manager_v1')
    server.versions.append(1)
    bus=Fcitx(mozc=mozc)
    reader=threading.Thread(target=server.run,daemon=True)
    reader.start()
    env={'WAYLAND_SOCKET':str(server.fd),'NIRI_FLICK_DBUS_FD':str(bus.fd)}
    if "ASAN_OPTIONS" in os.environ:env["ASAN_OPTIONS"]=os.environ["ASAN_OPTIONS"]
    result=subprocess.run([exe,'--check'],env=env,pass_fds=(server.fd,bus.fd),
                          capture_output=True,timeout=5)
    os.close(bus.fd)
    os.close(server.fd)
    bus.close()
    reader.join(timeout=2)
    server.sock.close()
    assert not reader.is_alive() and not server.error
    assert result.returncode==(0 if mozc else 1), result
    assert b"ERROR" not in result.stderr and b"runtime error" not in result.stderr
    assert b'Mozc' in result.stdout+result.stderr
    assert (b'DBus Virtual Keyboard OK' in result.stdout)==mozc
    assert 'RequestName' not in bus.sent and not bus.keys and not server.frame

def main():
    check(False)
    check(True)
    print('PASS --check / missing Mozc / no panel takeover')
    with tempfile.TemporaryDirectory() as d:
        env={"XDG_RUNTIME_DIR":d}
        if "ASAN_OPTIONS" in os.environ:env["ASAN_OPTIONS"]=os.environ["ASAN_OPTIONS"]
        ctl=Path(d)/"niri-flick.ctl"
        def cli(*args,expected=0):
            res=subprocess.run([exe,*args],env=env,timeout=8,capture_output=True)
            assert res.returncode==expected, res
        cli('--stop')
        ctl.write_text('untouched')
        cli('--stop',expected=1)
        cli('--start',expected=1)
        assert ctl.read_text()=='untouched'
        ctl.unlink()
        for run in range(2):
            server=Compositor()
            server.globals.append('zwp_virtual_keyboard_manager_v1')
            server.versions.append(1)
            bus=Fcitx() if run else None
            childenv={**env,'WAYLAND_SOCKET':str(server.fd)}
            fds=[server.fd]
            if bus:
                fds.append(bus.fd)
                childenv['NIRI_FLICK_DBUS_FD']=str(bus.fd)
            reader=threading.Thread(target=server.run,daemon=True)
            reader.start()
            try:
                with subprocess.Popen([exe,'--start'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                        env=childenv,pass_fds=fds) as p:
                    if bus:os.close(bus.fd)
                    os.close(server.fd)
                    out,err=p.communicate(timeout=10)
                    assert p.returncode==0,(out,err)
                end=time.monotonic()+2
                while not server.frame and time.monotonic()<end:time.sleep(.01)
                assert server.frame and server.frame[1]<150
                assert ctl.is_fifo() and stat.S_IMODE(ctl.stat().st_mode)==0o600
                if bus:
                    bus.notify('ShowVirtualKeyboard')
                    end=time.monotonic()+2
                    while server.frame[1]<150 and time.monotonic()<end:time.sleep(.01)
                    assert server.frame[1]>500
                cli('--start')
                time.sleep(.05)
            finally:
                cli('--stop')
                if bus:
                    bus.close()
                    assert bus.sent[-1]=='HideVirtualKeyboard'
                reader.join(timeout=2)
                assert not reader.is_alive() and not server.error
                assert not ctl.exists()
                server.sock.close()
                for fd in set(server.pool.values()):os.close(fd)
        cli('--stop')
        assert not os.listdir(d)
    print('PASS session / duplicate / stop / restart / cleanup')

if __name__=='__main__':main()
