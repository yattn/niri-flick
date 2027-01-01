/* Session-bus subset for Fcitx. Local Unix transport, EXTERNAL authentication,
 * little endian, no Unix FDs. One outstanding RPC, with incoming panel calls
 * dispatched while waiting. The dispatch callback must not initiate an RPC. */
typedef struct {const char *dest,*path,*iface;} Endpoint;
typedef struct {const byte *p,*end;} Reader;
typedef struct {
    const char *sender,*path,*iface,*method,*sig;
    u32 serial,reply;
    byte kind,flags;
    Reader body;
} Message;
static const Endpoint daemon={"org.freedesktop.DBus","/org/freedesktop/DBus","org.freedesktop.DBus"};
static int busfd=-1;
static u32 busSerial;
static bool panel_message(const Message *m);
static void bus_lost(void);
static void disconnect_bus(void){
    if(busfd>=0)closefd(busfd);
    busfd=-1;bus_lost();
}
static long now_ms(void){
    struct timespec t={0};
    sys(clock_gettime,1,&t,0);
    return t.tv_sec*1000+t.tv_nsec/1000000;
}
static bool transfer(byte *p,int len,bool writing,long deadline){
    while(len>0){
        struct pollfd f={.fd=busfd,.events=writing?POLLOUT:POLLIN};
        long ms=deadline-now_ms();
        if(busfd<0||ms<=0)return false;
        long n=sys(poll,&f,1,ms);
        if(n==-4)continue;
        if(n<1||!(f.revents&f.events))return false;
        n=writing?call6(__NR_sendto,busfd,(long)p,len,MSG_NOSIGNAL|MSG_DONTWAIT,0,0):
                  sys(read,busfd,p,len);
        if(n==-4||n==-11)continue;
        if(n<=0)return false;
        p+=n;len-=n;
    }
    return true;
}
static bool open_bus(char **env){
    const char *s;
    if(read_env("NIRI_FLICK_DBUS_FD",env,&s)){
        /* Preconnected transport for isolated sessions and protocol tests. */
        int fd=parse(s);
        if(fd<3||fd==sockfd)return false;
        busfd=fd;
    }else{
        struct sockaddr_un a={.sun_family=AF_UNIX};
        if(read_env("DBUS_SESSION_BUS_ADDRESS",env,&s)){
            const char *prefix="unix:path=";
            while(*prefix)if(*s++!=*prefix++)return false;
            if(*s!='/')return false;
            int n=0;
            while(*s&&*s!=','&&*s!=';'){
                if(n>=LEN(a.sun_path)-1||*s=='%')return false;
                a.sun_path[n++]=*s++;
            }
        }else{
            if(!read_env("XDG_RUNTIME_DIR",env,&s)||*s!='/'||slen(s)+5>LEN(a.sun_path))return false;
            memcpy(a.sun_path,s,slen(s));memcpy(a.sun_path+slen(s),"/bus",5);
        }
        busfd=sys(socket,AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
        if(busfd<0||sys(connect,busfd,&a,sizeof(a))<0)return false;
    }
    char uid[16];
    int digits=number(uid,sys(getuid,0,0,0));
    byte auth[48]="\0AUTH EXTERNAL ";
    int n=sizeof("\0AUTH EXTERNAL ")-1;
    for(int j=0;j<digits;j++){auth[n++]='3';auth[n++]=uid[j];}
    auth[n++]='\r';auth[n++]='\n';
    long deadline=now_ms()+1200;
    if(!transfer(auth,n,true,deadline))return false;
    byte line[256];
    for(n=0;n<LEN(line);n++){
        if(!transfer(line+n,1,false,deadline))return false;
        if(line[n]=='\n')break;
    }
    byte begin[]="BEGIN\r\n";
    return n>=4&&n<LEN(line)&&line[n-1]=='\r'&&line[0]=='O'&&line[1]=='K'&&line[2]==' '&&
           transfer(begin,sizeof(begin)-1,true,deadline);
}

/* D-Bus strings and uint32 are aligned to 4, structs to 8. */
static bool align_read(Reader *r,int n){
    int skip=(-(uintptr_t)r->p)&(n-1);
    if(r->end-r->p<skip)return false;
    r->p+=skip;return true;
}
static bool get_u32(Reader *r,u32 *val){
    if(!align_read(r,4)||r->end-r->p<4)return false;
    *val=r32(r->p);r->p+=4;return true;
}
static const char *get_string(Reader *r,bool signature){
    u32 n;
    if(signature){if(r->p==r->end)return NULL;n=*r->p++;}
    else if(!get_u32(r,&n))return NULL;
    if(n>=(size_t)(r->end-r->p)||r->p[n])return NULL;
    const char *s=(const char*)r->p;
    r->p+=n+1;
    return (u32)slen(s)==n?s:NULL;
}
static bool read_message(Message *m,long deadline){
    static _Alignas(8) byte buf[131072];
    if(!transfer(buf,16,false,deadline)||buf[0]!='l'||buf[3]!=1)return false;
    u32 fields=r32(buf+12),len=r32(buf+4);
    if(fields>sizeof(buf)-16)return false;
    u32 start=16+((fields+7)&~7U);
    if(len>sizeof(buf)-start||!transfer(buf+16,start-16+len,false,deadline))return false;
    *m=(Message){.kind=buf[1],.flags=buf[2],.serial=r32(buf+8),.sig="",
                 .body={buf+start,buf+start+len}};
    Reader h={buf+16,buf+16+fields};
    while(h.p<h.end){
        if(!align_read(&h,8)||h.end-h.p<4||h.p[1]!=1||h.p[3])return false;
        int id=h.p[0],type=h.p[2];h.p+=4;
        if(type=='u'){
            u32 value;
            if(!get_u32(&h,&value))return false;
            if(id==5)m->reply=value;
        }else{
            if(type!='s'&&type!='g'&&type!='o')return false;
            const char *s=get_string(&h,type=='g');
            if(!s)return false;
            switch(id){
            case 1:m->path=s;break;
            case 2:m->iface=s;break;
            case 3:m->method=s;break;
            case 7:m->sender=s;break;
            case 8:m->sig=s;break;
            }
        }
    }
    return m->sender&&m->serial;
}
typedef struct {_Alignas(8) byte b[2048];int n;bool full;} Writer;
static void append(Writer *w,const void *p,int size){
    if(size>LEN(w->b)-w->n){w->full=true;return;}
    memcpy(w->b+w->n,p,size);w->n+=size;
}
static void pad(Writer *w,int a){
    const byte zero[8]={0};append(w,zero,(-w->n)&(a-1));
}
static void put_u32(Writer *w,u32 x){pad(w,4);append(w,&x,4);}
static void put_string(Writer *w,const char *s,bool sig){
    int n=slen(s);
    if(sig){byte b=n;append(w,&b,1);}
    else put_u32(w,n);
    append(w,s,n+1);
}
static void field(Writer *w,byte id,byte type,const char *s){
    pad(w,8);byte tag[]={id,1,type,0};append(w,tag,4);
    if(s)put_string(w,s,type=='g');
}
static u32 header(Writer *w,int kind,const char *dest){
    if(!++busSerial)busSerial++;
    byte h[4]={'l',kind,kind==1?2:1,1};
    append(w,h,4);put_u32(w,0);put_u32(w,busSerial);put_u32(w,0);
    field(w,6,'s',dest);
    return busSerial;
}
static int body_start(Writer *w){
    u32 size=w->n-16;memcpy(w->b+12,&size,4);pad(w,8);return w->n;
}
static bool reply_to(const Message *m,bool ok){
    Writer w={0};header(&w,ok?2:3,m->sender);
    field(&w,5,'u',NULL);put_u32(&w,m->serial);
    if(!ok)field(&w,4,'s',"org.freedesktop.DBus.Error.UnknownMethod");
    body_start(&w);
    return !w.full&&transfer(w.b,w.n,true,now_ms()+1000);
}
static bool dispatch(const Message *m){
    if(m->kind==4){panel_message(m);return true;}
    if(m->kind!=1)return true;
    bool ok=m->path&&m->iface&&m->method&&panel_message(m);
    return (m->flags&1)||reply_to(m,ok);
}
static void pump_bus(void){
    Message m;
    if(!read_message(&m,now_ms()+1000)||!dispatch(&m))disconnect_bus();
}
static Message *rpc(Endpoint e,const char *method,const char *sig,...){
    if(busfd<0)return NULL;
    Writer w={0};
    u32 serial=header(&w,1,e.dest);
    field(&w,1,'o',e.path);field(&w,2,'s',e.iface);field(&w,3,'s',method);
    if(*sig)field(&w,8,'g',sig);
    int start=body_start(&w);
    va_list ap;va_start(ap,sig);
    for(const char *t=sig;*t;t++){
        if(*t=='s')put_string(&w,va_arg(ap,const char*),false);
        else put_u32(&w,va_arg(ap,u32));
    }
    va_end(ap);
    u32 size=w.n-start;memcpy(w.b+4,&size,4);
    long deadline=now_ms()+1200;
    static Message m;
    if(!w.full&&transfer(w.b,w.n,true,deadline)){
        while(read_message(&m,deadline)){
            if(m.reply==serial&&(m.kind==2||m.kind==3)&&
               (eq(m.sender,e.dest)||eq(m.sender,daemon.dest)))
                return m.kind==2&&eq(m.sender,e.dest)?&m:NULL;
            if(!dispatch(&m)||busfd<0)break;
        }
    }
    disconnect_bus();return NULL;
}
static const char *string_result(Message *m){
    if(!m||!eq(m->sig,"s"))return NULL;
    return get_string(&m->body,false);
}
