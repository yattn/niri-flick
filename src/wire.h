/* Minimal Wayland client for a little-endian local Unix socket. */
enum { DISPLAY=1,REGISTRY,COMPOSITOR,SHM,SEAT,POINTER,TOUCH,OUTPUT,
       XDG_OUTPUT_MANAGER,XDG_OUTPUT,LAYER_SHELL,SURFACE,LAYER,
       IM_MANAGER,IM,VK_MANAGER,VK,FIRST_TEMP };
static int sockfd;
/* Names above are local handles only. Servers require dense new wire IDs,
 * irrespective of which optional globals were advertised or their order. */
static u32 remote[1024]={[DISPLAY]=1},local[1024]={[1]=DISPLAY};
static u32 assign(u32 id){
    if(!id||id>=LEN(remote)||remote[id])fail("invalid new object");
    for(u32 n=2;n<LEN(local);n++)if(!local[n]){
        local[n]=id;
        return remote[id]=n;
    }
    fail("Wayland object limit");
}
static u32 sync_id;
static u32 temp_id(void){
    for(int i=FIRST_TEMP;i<LEN(remote);i++)if(!remote[i])return (u32)i;
    fail("too many pending Wayland objects");
}
static int read_env(const char *name,char **env,const char **result){
    int len=slen(name);
    for(;*env;env++){
        int i=0;while(i<len&&name[i]==(*env)[i])i++;
        if(i==len&&(*env)[i]=='='){*result=*env+len+1;return 1;}
    }
    return 0;
}
static void connect_wayland(char **env){
    const char *value=NULL,*display="wayland-0",*path="";
    if(read_env("WAYLAND_SOCKET",env,&value)){
        sockfd=parse(value);
        if(sockfd<3)fail("bad WAYLAND_SOCKET");
        return;
    }
    read_env("WAYLAND_DISPLAY",env,&display);
    if(*display!='/'&&(!read_env("XDG_RUNTIME_DIR",env,&path)||*path!='/'))
        fail("Niri のセッション内で起動してください (XDG_RUNTIME_DIR)");
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    int n=slen(path),m=slen(display);
    if(n+m+2>(int)sizeof(addr.sun_path))fail("Wayland socket path too long");
    memcpy(addr.sun_path,path,n);
    if(n)addr.sun_path[n++]='/';
    memcpy(addr.sun_path+n,display,m+1);
    sockfd=sys(socket,AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0);
    if(sockfd<0||sys(connect,sockfd,&addr,sizeof(addr))<0)fail("Wayland に接続できません");
}
static void request(u32 id,u32 op,const char *fmt,...){
    if(!id||id>=LEN(remote)||!remote[id])fail("unknown object");
    u32 b[1024]={remote[id],0};int n=2,fd=-1;
    va_list args;va_start(args,fmt);
    while(*fmt){
        char f=*fmt++;
        if(f=='s'){
            const char *s=va_arg(args,const char*);
            int l=slen(s)+1;
            if(n+1+(l+3)/4>LEN(b))fail("oversize Wayland message");
            b[n++]=l;memcpy(b+n,s,l);n+=(l+3)/4;
        }else if(f=='f')fd=va_arg(args,int);
        else if(f=='n')b[n++]=assign(va_arg(args,u32));
        else if(f=='o')b[n++]=remote[va_arg(args,u32)];
        else b[n++]=va_arg(args,u32);
    }
    va_end(args);
    b[1]=((u32)n<<18)|op;
    struct iovec v={.iov_base=b,.iov_len=4u*n};
    struct msghdr h={.msg_iov=&v,.msg_iovlen=1};
    union {struct cmsghdr header;byte data[CMSG_SPACE(sizeof(int))];} c={0};
    if(fd>=0){
        h.msg_control=c.data;h.msg_controllen=sizeof(c.data);
        struct cmsghdr *ch=CMSG_FIRSTHDR(&h);
        ch->cmsg_level=SOL_SOCKET;ch->cmsg_type=SCM_RIGHTS;ch->cmsg_len=CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(ch),&fd,sizeof(fd));
    }
    while(v.iov_len){
        long size=sys(sendmsg,sockfd,&h,MSG_NOSIGNAL);
        if(size==-4)continue;
        if(size<=0)fail("Wayland write failed");
        v.iov_base=(byte*)v.iov_base+size;v.iov_len-=(size_t)size;h.msg_controllen=0;
    }
}
static void bind_global(u32 name,const char *iface,u32 version,u32 id){
    request(REGISTRY,0,"usun",name,iface,version,id);
}
static void event(u32 id,u32 op,const u32 *p,int words);
static void wait_for_display(void);
static void read_events(void){
    wait_for_display();
    static u32 storage[32768];
    static int have;
    byte *buf=(byte*)storage;
    long r;
    do{r=sys(read,sockfd,buf+have,sizeof(storage)-have);}while(r==-4);
    if(r<=0)fail("Wayland connection closed");
    have+=(int)r;
    int at=0;
    while(have-at>=8){
        u32 *p=storage+at/4,id=p[0]<LEN(local)?local[p[0]]:0,op=p[1]&65535;
        int size=p[1]>>16;
        if(size<8||size%4)fail("invalid Wayland message");
        if(have-at<size)break;
        if(id==DISPLAY&&op==0){
            if(size>=20&&p[4]&&p[4]<=(u32)(size-20)&&buf[at+19+p[4]]==0)
                note((const char*)(p+5));
            fail("Wayland protocol error");
        }else if(id==DISPLAY&&op==1){
            if(size>=12&&p[2]<LEN(local)&&local[p[2]]>=FIRST_TEMP){
                remote[local[p[2]]]=0;
                local[p[2]]=0;
            }
        }else if(id&&id==sync_id&&op==0)sync_id=0;
        else event(id,op,p+2,size/4-2);
        at+=size;
    }
    have-=at;
    if(at)for(int i=0;i<have;i++)buf[i]=buf[at+i];
}
static void sync_server(void){
    sync_id=temp_id();request(DISPLAY,0,"n",sync_id);
    while(sync_id)read_events();
}
static int memfile(int bytes){
    int fd=(int)sys(memfd_create,"niri-flick",MFD_CLOEXEC,0);
    if(fd<0||sys(ftruncate,fd,bytes,0)<0)fail("memfd failed");
    return fd;
}
