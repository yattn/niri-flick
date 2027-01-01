"""Exercise --start/--stop in an isolated runtime directory."""
import os, stat, subprocess, tempfile, threading, time
from pathlib import Path
from wayland import Compositor

exe=os.getenv("BIN","./niri-flick")
def main():
    with tempfile.TemporaryDirectory() as d:
        env={"XDG_RUNTIME_DIR":d}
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
            reader=threading.Thread(target=server.run,daemon=True)
            reader.start()
            try:
                with subprocess.Popen([exe,'--start'],stdout=subprocess.PIPE,stderr=subprocess.PIPE,
                        env={**env,'WAYLAND_SOCKET':str(server.fd)},pass_fds=[server.fd]) as p:
                    os.close(server.fd)
                    out,err=p.communicate(timeout=10)
                    assert p.returncode==0,(out,err)
                end=time.monotonic()+2
                while not server.frame and time.monotonic()<end:time.sleep(.01)
                assert server.frame and server.frame[1]<150
                assert ctl.is_fifo() and stat.S_IMODE(ctl.stat().st_mode)==0o600
                cli('--start')
                time.sleep(.05)
            finally:
                cli('--stop')
                reader.join(timeout=2)
                assert not reader.is_alive() and not server.error
                assert not ctl.exists()
                server.sock.close()
                for fd in set(server.pool.values()):os.close(fd)
        cli('--stop')
        assert not os.listdir(d)
    print('PASS session / duplicate / stop / restart / cleanup')

if __name__=='__main__':main()
