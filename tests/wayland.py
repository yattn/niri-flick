"""Isolated compositor stand-in, only messages needed by the smoke test."""
import tempfile, socket, os, struct, time, array, sys, threading, traceback
def pack(*args):
    buf=b''
    for item in args:
        if isinstance(item,str):
            b=item.encode()+b'\0'
            buf+=pack(len(b))+b+b'\0'*(-len(b)%4)
        elif isinstance(item,bytes):buf+=pack(len(item))+item
        else:buf+=struct.pack('<I',item & 0xffffffff)
    return buf
def uint(b,o=0):return struct.unpack_from('<I',b,o)[0]
def string(b,o=0):return b[o+4:o+3+uint(b,o)].decode()
class Compositor:
    def __init__(self):
        self.sock,other = socket.socketpair()
        self.fd=other.detach()
        os.environ['WAYLAND_SOCKET']=str(self.fd)
        self.fdqueue=[]
        self.objects={1:'display'}
        self.layers={}
        self.monitors=[]
        self.surface={}
        self.pool={}
        self.buffers={}
        self.callbacks={}
        self.globals=['wl_compositor','wl_shm','wl_output','wl_seat','wl_data_device_manager','xdg_wm_base','zwlr_layer_shell_v1','wl_subcompositor']
        self.versions=[4,1,2,5,3,2,4,1]
        self.serial=200
        self.pointer=None
        self.frame=None
        self.shots=tempfile.TemporaryDirectory() if os.getenv("SHOTS") else None
        self.history=[]
        self.force=False
        self.error=None
    def run(self):
        try:
            data=b''
            while True:
                packet,anc,flags,peer=self.sock.recvmsg(4096,2048)
                if not packet: break
                for level,typ,payload in anc:
                    if typ==socket.SCM_RIGHTS:self.fdqueue+=list(array.array('i',payload))
                data+=packet
                while len(data)>=8:
                    obj,op,length=struct.unpack_from('<IHH',data)
                    if len(data)<length:break
                    payload=data[8:length]
                    data=data[length:]
                    self.handle(obj,op,payload)
        except Exception as e:
            self.error=e
            traceback.print_exc()
            self.sock.close()
    def next(self):
        self.serial+=1
        return self.serial
    def send(self,obj,op,*args):
        payload=pack(*args)
        self.sock.sendall(struct.pack('<IHH',obj,op,len(payload)+8)+payload)
    def free(self,obj):
        self.send(1,1,obj)
        self.objects.pop(obj,None)
    def handle(self,obj,op,b):
        i=uint(b) if b else None
        t=self.objects.get(obj)
        if 'TRACE' in os.environ:print(obj,t,op,list(array.array('I',b)),file=sys.stderr,flush=True)
        if t=='display':
            if op==0:
                # Send done and delete_id in one flush. A --check client
                # may disconnect immediately after its last sync.
                self.sock.sendall(struct.pack('<IHHIIHHI',i,0,12,self.next(),1,1,12,i))
                self.objects.pop(i,None)
            else:
                self.objects[i]='registry'
                for n,g in enumerate(self.globals):
                    self.send(i,0,n+1,g,self.versions[n])
        elif t=='registry':
            g=string(b,4)
            self.objects[uint(b,len(b)-4)]=g
            new=uint(b,len(b)-4)
            if g=='wl_output':
                self.monitors.append(new)
                self.send(new,0,0,0,340,190,0,'Virtual','TEST',0)
                self.send(new,1,3,1280,720,60000)
                self.send(new,3,1)
                self.send(new,2)
            if g=='wl_seat':
                self.send(new,1,'seat0');self.send(new,0,5)
            if g=='wl_shm':self.send(new,0,0);self.send(new,0,1)
        elif t=='wl_compositor':
            self.objects[i]=['surface','region'][op]
            if not op:self.surface[i]=0
        elif t=='wl_seat':
            self.objects[i]=['pointer','keyboard','touch'][op]
            if op==0:self.pointer=i
            if op==2:self.touch=i
        elif t=='wl_data_device_manager':
            self.objects[i]='data_device'
        elif t=='wl_shm':
            self.objects[i]='pool'
            self.pool[i]=self.fdqueue.pop(0)
        elif t=='pool':
            if op==0:
                self.objects[i]='buffer'
                self.buffers[i]=(self.pool[obj],*struct.unpack_from('<IIIII',b,4))
            elif op==1:self.free(obj)
        elif t=='buffer':
            self.free(obj)
        elif t=='region':
            if op==0:self.free(obj)
        elif t=='surface':
            if op==0:
                self.layers.pop(obj,None)
                self.surface.pop(obj,None)
                self.free(obj)
            elif op==1:self.surface[obj]=i
            elif op==3:self.callbacks.setdefault(obj,[]).append(i)
            elif op==6:
                layer=self.layers.get(obj)
                if layer and not layer['configured']:
                    self.send(layer['id'],0,self.next(),*layer['size'])
                    self.send(obj,0,self.monitors[-1])
                    layer['configured']=True
                if self.surface[obj]:
                    buf=self.surface[obj]
                    if layer:
                        fd,off,w,h,stride,fmt=self.buffers[buf]
                        if os.environ.get('SHOTS'):
                            import cairo
                            data=bytearray(os.pread(fd,stride*h,off))
                            if len(data)==stride*h:
                                s=cairo.ImageSurface.create_for_data(data,cairo.FORMAT_ARGB32,w,h,stride)
                                s.write_to_png(self.shots.name+'/layer-%02d.png'%(len(self.history)+1))
                        self.history.append(((obj,w,h),dict(layer)))
                        self.frame=(obj,w,h)
                    self.send(buf,0)
                    self.surface[obj]=0
                for c in self.callbacks.pop(obj,[]):
                    self.send(c,0,int(time.monotonic()*1000));self.free(c)
        elif t=='zwlr_layer_shell_v1':
            if op==0:
                self.objects[i]='layer'
                self.layers[uint(b,4)]={'id':i,'z':uint(b,12),'size':(0,0),'configured':False,'keyboard':0,'zone':0,'ns':string(b,16)}
        elif t=='layer':
            layer=next(x for x in self.layers.values() if x['id']==obj)
            if op==0: layer['size']=(i,uint(b,4))
            if op==1: layer['anchors']=i
            if op==2: layer['zone']=i
            if op==4: layer['keyboard']=i
            if op==7:self.free(obj)
    def click(self,x,y,dx=0,dy=0):
        surface,w,h=self.frame
        ts=int(time.monotonic()*1000)
        if os.getenv("TOUCH"):
            self.send(self.touch,0,self.next(),ts,surface,1,int(x*256),int(y*256))
            self.send(self.touch,3)
            if dx or dy:
                self.send(self.touch,2,ts+20,1,int((x+dx)*256),int((y+dy)*256))
                self.send(self.touch,3)
            self.send(self.touch,1,self.next(),ts+50,1)
            self.send(self.touch,3)
            return
        def button(press):
            self.send(self.pointer,3,self.next(),ts+50*(1-press),272,press)
            self.send(self.pointer,5)
        self.send(self.pointer,0,self.next(),surface,int(x*256),int(y*256))
        self.send(self.pointer,5)
        self.send(self.pointer,2,ts,int(x*256),int(y*256))
        self.send(self.pointer,5)
        button(1)
        if dx or dy:
            self.send(self.pointer,2,ts+20,int((x+dx)*256),int((y+dy)*256))
            self.send(self.pointer,5)
        button(0)
        self.send(self.pointer,1,self.next(),surface)
        self.send(self.pointer,5)
