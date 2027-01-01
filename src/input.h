static bool hasIM,forceVK,vkCreated,activeNext,privateNext;
static u32 imSerial;
static void im_event(u32 op,const u32 *p,int words){
    if(op==0){activeNext=true;privateNext=false;}
    if(op==1){activeNext=privateNext=false;}
    /* No surrounding text is copied or logged. */
    if(op==4&&words>=2)privateNext=(p[0]&0xc0)||p[1]==8||p[1]==9;
    if(op==5){
        imSerial++;
        bool was=imActive,protected=blocked;
        imActive=activeNext;blocked=privateNext&&imActive;
        if(blocked||(!imActive&&was))collapse(true);
        else if(imActive&&(!was||protected))collapse(false);
    }
    if(op==6){
        if(imActive)collapse(true);
        imActive=imReady=blocked=false;
        if(!hasVK)fail("入力メソッドを取得できません。別の IME が使用中です。");
        note("niri-flick: IME 使用中。仮想キーで入力します。右下の「あ」で開いてください。\n");
    }
}
/* XKB codes are evdev codes plus 8. Keep Return out of every text map. */
static const struct {byte code; const char *name,*sym;} special_keys[]={
    [BACK]={22,"<BKSP>","BackSpace"},[PREV]={113,"<LEFT>","Left"},
    [NEXT]={114,"<RGHT>","Right"},[SEND_RETURN]={36,"<RTRN>","Return"}
};
static const byte text_codes[]={
    24,25,26,27,28,29,30,31,32,33,38,39,40,41,42,43,44,45,46,52,53,54,55,56,57,58
};
static char keymap[24000]; static int kn;
static void emit(const char *s){
    int n=slen(s);
    if(kn+n>=LEN(keymap))fail("keymap too long");
    memcpy(keymap+kn,s,n+1);kn+=n;
}
static void emitnum(int x){char b[16];number(b,x);emit(b);}
static void keyname(int i,int special){
    if(special)emit(special_keys[special].name);
    else{emit("<K");emitnum(i);emit(">");}
}
static int xkb_code(int i,int special){return special?special_keys[special].code:text_codes[i];}
static void make_keymap(const U *s,int n,int special){
    const char *hex="0123456789ABCDEF";
    kn=0;
    emit("xkb_keymap {xkb_keycodes \"flick\" {minimum=8;maximum=255;");
    for(int i=0;i<n;i++){keyname(i,special);emit("=");emitnum(xkb_code(i,special));emit(";");}
    emit("}; xkb_types \"flick\" {type \"ONE_LEVEL\" {modifiers=None;level_name[Level1]=\"Any\";};};"
         "xkb_compatibility \"flick\" {}; xkb_symbols \"flick\" {");
    for(int i=0;i<n;i++){
        emit("key ");keyname(i,special);emit(" { type=\"ONE_LEVEL\", [ ");
        if(special)emit(special_keys[special].sym);
        else{
            U c=s[i];char token[6]={'U',0,0,0,0,0};
            for(int j=0;j<4;j++)token[j+1]=hex[(c>>(12-4*j))&15];
            emit(token);
        }
        emit(" ] };");
    }
    emit("};};");
}
static bool virtual_keys(const U *s,int special){
    if(!hasVK||special<0||special>=LEN(special_keys))return false;
    if((special&&s)||(!special&&!s))return false;
    int n=special?1:ulen(s);
    if(!n||n>OUTPUT_MAX)return false;
    if(!vkCreated){request(VK_MANAGER,0,"on",SEAT,VK);vkCreated=true;}
    int offset=0;
    do{
        int batch=lo(n-offset,LEN(text_codes));
        make_keymap(s?s+offset:NULL,batch,special);
        int fd=memfile(kn+1);writeall(fd,keymap,kn+1);
        sys(lseek,fd,0,0);
        request(VK,0,"ufu",1,fd,kn+1);closefd(fd);
        struct timespec ts={0};
        sys(clock_gettime,1,&ts,0);
        u32 tick=(u32)(ts.tv_sec*1000+ts.tv_nsec/1000000);
        for(int j=0;j<batch;j++){
            int code=xkb_code(j,special)-8;
            request(VK,1,"uuu",tick,code,1);request(VK,1,"uuu",tick,code,0);
        }
        offset+=batch;
    }while(offset<n);
    return true;
}
static bool deliver(const U *s,int special){
    if(blocked)return false;
    if(special==TEXT){
        if(!s||!*s)return false;
        for(const U *p=s;*p;p++)if(*p<32||(*p>=127&&*p<160))return false;
        if(imReady&&imActive){
            char buf[OUTPUT_MAX*3+1];encode(buf,s);
            request(IM,0,"s",buf);request(IM,3,"u",imSerial);
            return true;
        }
    }
    return virtual_keys(s,special);
}
