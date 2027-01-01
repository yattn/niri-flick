"""A headless smoke test using libwayland-server's real decoder and wl_shm."""
import ctypes as C
import os, socket, subprocess, time

lib=C.CDLL('libwayland-server.so.0')
P=C.c_void_p
S=C.c_char_p
U=C.c_uint
I=C.c_int
class Interface(C.Structure):
    pass
IP=C.POINTER(Interface)
class Message(C.Structure):
    _fields_=[('name',S),('sig',S),('types',C.POINTER(IP))]
Interface._fields_=[('name',S),('ver',I),('n',I),('methods',C.POINTER(Message)),
                    ('ne',I),('events',C.POINTER(Message))]
class Arg(C.Union):
    _fields_=[('n',U),('i',I),('o',P),('s',S)]
def fn(name,res,*args):
    f=getattr(lib,'wl_'+name)
    f.argtypes=args
    f.restype=res
    return f
Dispatch=C.CFUNCTYPE(I,P,P,U,C.POINTER(Message),C.POINTER(Arg))
Bind=C.CFUNCTYPE(None,P,P,U,U)
new_display=fn('display_create',P)
init_shm=fn('display_init_shm',I,P)
get_loop=fn('display_get_event_loop',P,P)
run=fn('event_loop_dispatch',I,P,I)
flush=fn('display_flush_clients',None,P)
make_global=fn('global_create',P,P,IP,I,P,Bind)
new_client=fn('client_create',P,P,I)
get_client=fn('resource_get_client',P,P)
resource=fn('resource_create',P,P,IP,I,U)
set_dispatch=fn('resource_set_dispatcher',None,P,Dispatch,P,P,P)
post=fn('resource_post_event_array',None,P,U,C.POINTER(Arg))
shm_buffer=fn('shm_buffer_get',P,P)
width=fn('shm_buffer_get_width',I,P)
height=fn('shm_buffer_get_height',I,P)
destroy_clients=fn('display_destroy_clients',None,P)
destroy=fn('display_destroy',None,P)
def system(name):
    return Interface.in_dll(lib,'wl_'+name+'_interface')
surface=system('surface')
output=system('output')
seat=system('seat')
compositor=system('compositor')
pointer=system('pointer')
touch=system('touch')

def compose(name,methods,events):
    def messages(specs):
        return (Message*len(specs))(*[
            Message(k.encode(),s.encode(),(IP*len(s))(*[C.pointer(t) if t else None for t in types]))
            for k,s,*types in specs])
    return Interface(name.encode(),1,len(methods),messages(methods),len(events),messages(events))
layer=compose('zwlr_layer_surface_v1',
              [('size','uu'),('anchor','u'),('zone','i'),('margin','iiii'),('keyboard','u'),
               ('popup','o'),('ack','u'),('destroy','')],
              [('configure','uuu'),('closed','')])
shell=compose('zwlr_layer_shell_v1',
              [('get_layer_surface','no?ous',layer,surface,output,None,None)],[])
im=compose('zwp_input_method_v2',
           [('commit_string','s'),('preedit','sii'),('delete','uu'),('commit','u')],
           [('activate',''),('deactivate',''),('surrounding','suu'),('cause','u'),
            ('content_type','uu'),('done',''),('unavailable','')])
manager=compose('zwp_input_method_manager_v2',[('get_input_method','on',seat,im)],[])
def emit(target,op,*values):
    args=(Arg*len(values))()
    for a,v in zip(args,values):
        if isinstance(v,bytes):a.s=v
        else:a.i=v
    post(target,op,args)
globals_=[output,manager,seat,shell,compositor]
created={}
seen=[]
errors=[]
def create(client,iface,ver,obj):
    r=resource(client,C.byref(iface),min(ver,iface.ver),obj)
    assert r
    created[iface.name]=r
    set_dispatch(r,receive,None,None,None)
    return r
@Bind
def bind(client,index,ver,obj):
    try:
        g=globals_[index-1]
        r=create(client,g,ver,obj)
        if g==seat:
            emit(r,1,b'seat0')
            emit(r,0,5)
        if g==output:
            emit(r,0,0,0,300,200,0,b'Virtual',b'Headless',0)
            emit(r,1,3,1920,1080,60000)
            emit(r,3,1)
            emit(r,2)
    except Exception as e:errors.append(e)
@Dispatch
def receive(_,target,op,desc,a):
    try:
        client=get_client(target)
        name=desc.contents.name
        if name==b'create_surface':create(client,surface,1,a[0].n)
        if name==b'get_pointer':create(client,pointer,5,a[0].n)
        if name==b'get_touch':create(client,touch,5,a[0].n)
        if name==b'get_input_method':
            assert a[0].o==created[seat.name]
            create(client,im,1,a[1].n)
        if name==b'get_layer_surface':
            assert a[1].o==created[surface.name] and a[2].o==created[output.name]
            assert a[3].n==3 and a[4].s==b'niri-flick'
            create(client,layer,1,a[0].n)
        if name==b'keyboard':assert a[0].n==0
        if name==b'size':seen.append(('size',a[0].n,a[1].n))
        if name==b'ack':seen.append(('ack',a[0].n))
        if name==b'attach':
            buf=shm_buffer(a[0].o)
            assert buf
            seen.append(('buffer',width(buf),height(buf)))
            emit(a[0].o,0)
        if name==b'commit' and target==created.get(surface.name):
            if not any(item[0]=='buffer' for item in seen):
                emit(created[layer.name],0,19,134,112)
            elif seen[-1][1]<256:
                emit(created[im.name],0)
                emit(created[im.name],5)
            else:emit(created[layer.name],1)
        return 0
    except Exception as e:
        errors.append(e)
        return -1

def main():
    d=new_display()
    assert init_shm(d)==0
    loop=get_loop(d)
    for i,g in enumerate(globals_):
        assert make_global(d,C.byref(g),min(g.ver,5 if g==seat else (2 if g==output else 1)),i+1,bind)
    server,child=socket.socketpair()
    assert new_client(d,server.detach())
    proc=subprocess.Popen([os.getenv('BIN','./niri-flick'),'--collapsed'],
        env={'WAYLAND_SOCKET':str(child.fileno())},pass_fds=[child.fileno()])
    child.close()
    try:
        until=time.monotonic()+5
        while proc.poll() is None and not errors and time.monotonic()<until:
            assert run(loop,20)>=0
            flush(d)
        assert not errors,errors
        assert proc.wait(timeout=2)==0
        assert seen==[('size',134,112),('ack',19),('buffer',134,112),
                      ('size',1363,561),('buffer',1363,561)],seen
        print('PASS libwayland-server / wl_shm',seen)
    finally:
        if proc.poll() is None:proc.kill();proc.wait()
        destroy_clients(d)
        destroy(d)

if __name__=='__main__':main()
