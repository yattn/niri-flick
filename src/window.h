typedef struct {u32 id; bool busy; int w,h; u32 *mem;} Buffer;
static Buffer buffers[3];
static bool bound[FIRST_TEMP],configured,hasPointer,hasTouch;
static int outputs,scale=1,modeW,modeH,logicalW,logicalH,rotation;
static u32 outputName;
static int px,py,touchID;
static bool inside,held,touching;
static void global(const u32 *p,int words){
    if(words<4||!p[1]||p[1]>255)return;
    int usedWords=(p[1]+3)/4;
    if(usedWords+3>words)return;
    const char *iface=(const char*)(p+2);
    if(iface[p[1]-1])return;
    u32 version=p[usedWords+2];
    struct Target {const char *s;int id,v;};
    static const struct Target table[]={
        {"wl_compositor",COMPOSITOR,1},{"wl_shm",SHM,1},{"wl_seat",SEAT,5},
        {"wl_output",OUTPUT,2},{"zxdg_output_manager_v1",XDG_OUTPUT_MANAGER,2},
        {"zwlr_layer_shell_v1",LAYER_SHELL,1},{"zwp_input_method_manager_v2",IM_MANAGER,1},
        {"zwp_virtual_keyboard_manager_v1",VK_MANAGER,1}
    };
    for(int j=0;j<LEN(table);j++){
        const struct Target *t=table+j;
        if(!eq(t->s,iface))continue;
        if(t->id==OUTPUT){
            if(outputs++!=monitor)return;
            outputName=p[0];
        }
        if(!bound[t->id]&&version){
            bind_global(p[0],t->s,lo(version,t->v),t->id);bound[t->id]=true;
        }
    }
}
static void dimensions(void){
    int sw=logicalW,sh=logicalH;
    if(!sw||!sh){
        sw=(rotation&1?modeH:modeW)/scale;
        sh=(rotation&1?modeW:modeH)/scale;
    }
    if(sw<100||sh<100||sw>32768||sh>32768)fail("invalid output size");
    int h=lo(sh*percent/100,sw*82/100),w=lo(sw*97/100,h*243/100);
    if(h>2050){h=2050;w=lo(w,4980);}
    if(ui.collapsed){h=hi(40,h/5);w=h*6/5;}
    width=w;height=h;
}
static void resize(void){
    dimensions();
    request(LAYER,0,"uu",width,height);
    request(LAYER,1,"u",ui.collapsed?10:2);
    request(LAYER,2,"u",ui.collapsed||ui.overlay?0:height);
    int margin=ui.collapsed?12:0;
    request(LAYER,3,"uuuu",0,margin,margin,0);
    request(LAYER,4,"u",0);
    shape=false;dirty=true;held=touching=false;ui.press=-1;
}
static void paint(void){
    if(!dirty||!configured)return;
    Buffer *b=NULL;
    for(int i=0;i<LEN(buffers);i++)
        if(!buffers[i].busy){b=&buffers[i];if(b->mem&&b->w==width&&b->h==height)break;}
    if(!b)return;
    if(shape)resize();
    if(!b->mem||b->w!=width||b->h!=height){
        if(b->mem){request(b->id,0,"");unmap(b->mem,4*b->w*b->h);}
        int size=width*height*4;
        int fd=memfile(size);b->mem=map(fd,size);
        if(!b->mem)fail("cannot map wl_shm buffer");
        u32 pool=temp_id();b->w=width;b->h=height;
        request(SHM,0,"nfu",pool,fd,size);
        b->id=temp_id();
        request(pool,0,"nuuuuu",b->id,0,width,height,width*4,1);
        request(pool,1,"");closefd(fd);
    }
    pixels=b->mem;
    draw();
    request(SURFACE,1,"ouu",b->id,0,0);
    request(SURFACE,2,"uuuu",0,0,width,height);
    request(SURFACE,6,"");
    b->busy=true;dirty=false;ready();
}
static void pointer(u32 op,const u32 *p,int n){
    if(op==0&&n>=4){inside=p[1]==remote[SURFACE];px=(i32)p[2]>>8;py=(i32)p[3]>>8;}
    if(op==1){inside=false;if(held){held=false;ui.press=-1;dirty=true;}}
    if(op==2&&n>=3){px=(i32)p[1]>>8;py=(i32)p[2]>>8;if(held)drag(px,py);}
    if(op==3&&n>=4&&p[2]==272&&!touching){
        if(p[3]&&inside){press(px,py);held=true;}
        else if(!p[3]&&held){held=false;release(px,py);}
    }
}
static void touch(u32 op,const u32 *p,int n){
    if(op==0&&n>=6&&p[2]==remote[SURFACE]&&!held&&!touching){
        touching=true;touchID=(i32)p[3];px=(i32)p[4]>>8;py=(i32)p[5]>>8;press(px,py);
    }else if(op==2&&n>=4&&touching&&(i32)p[1]==touchID){
        px=(i32)p[2]>>8;py=(i32)p[3]>>8;drag(px,py);
    }else if(op==1&&n>=3&&touching&&(i32)p[2]==touchID){
        touching=false;release(px,py);
    }else if(op==4&&touching){touching=false;ui.press=-1;dirty=true;}
}
static void event(u32 id,u32 op,const u32 *p,int n){
    if(id==REGISTRY){
        if(op==0)global(p,n);
        if(op==1&&n>=1&&p[0]==outputName)quit(0);
    }else if(id==OUTPUT){
        int oldW=modeW,oldH=modeH,oldS=scale,oldR=rotation;
        if(op==0&&n>=8)rotation=p[n-1];
        if(op==1&&n>=4&&(p[0]&1)){modeW=p[1];modeH=p[2];}
        if(op==3&&n&&p[0]&&p[0]<64)scale=p[0];
        if(oldW!=modeW||oldH!=modeH||oldS!=scale||oldR!=rotation)shape=dirty=true;
    }else if(id==XDG_OUTPUT&&op==1&&n>=2){
        if(p[0]!=(u32)logicalW||p[1]!=(u32)logicalH){
            logicalW=p[0];logicalH=p[1];shape=dirty=true;
        }
    }else if(id==SEAT&&op==0&&n>=1){
        if((p[0]&1)&&!hasPointer){request(SEAT,0,"n",POINTER);hasPointer=true;}
        if((p[0]&4)&&!hasTouch){request(SEAT,2,"n",TOUCH);hasTouch=true;}
    }else if(id==LAYER){
        if(op==0&&n>=3){
            request(LAYER,6,"u",p[0]);
            if(!configured)dirty=true;
            configured=true;
        }
        if(op==1)quit(0);
    }else if(id==IM)im_event(op,p,n);
    else if(id==POINTER)pointer(op,p,n);
    else if(id==TOUCH)touch(op,p,n);
    else if(id>=FIRST_TEMP&&op==0){
        for(int i=0;i<LEN(buffers);i++)if(buffers[i].id==id)buffers[i].busy=false;
    }
}
static void run_display(char **env,bool check){
    connect_wayland(env);
    request(DISPLAY,1,"n",REGISTRY);sync_server();
    if(!bound[LAYER_SHELL]||!bound[COMPOSITOR]||!bound[SHM]||!bound[SEAT])
        fail("Wayland layer shell / wl_shm / seat が必要です");
    if(!bound[OUTPUT])fail("--monitor の番号を確認してください（先頭は0）");
    if(bound[XDG_OUTPUT_MANAGER])request(XDG_OUTPUT_MANAGER,1,"no",XDG_OUTPUT,OUTPUT);
    sync_server();dimensions();
    hasVK=bound[VK_MANAGER];hasIM=bound[IM_MANAGER]&&!forceVK;
    if(check){
        out("Wayland layer-shell OK   output ");printnum(monitor);out(" / ");printnum(outputs);
        out("   IM v2 ");out(hasIM?"yes":"no");out("   virtual keyboard ");
        out(hasVK?"yes":"no");out("\n");
        if(!hasVK)out("Enter 非対応 (virtual-keyboard-v1 が必要です)\n");
        out("Dictionary ");printnum(NWORDS);out(" entries   ");printnum(NREAD);out(" readings\n");
    }
    if(!hasVK&&!hasIM)fail("入力に必要な Wayland プロトコルがありません");
    if(check)return;
    if(hasIM){
        imReady=true;
        request(IM_MANAGER,0,"on",SEAT,IM);
        sync_server();
    }
    request(COMPOSITOR,0,"n",SURFACE);
    request(LAYER_SHELL,0,"noous",LAYER,SURFACE,OUTPUT,3,"niri-flick");
    resize();request(SURFACE,6,"");
    for(;;){read_events();paint();}
}
