/* We own the panel name, never the Wayland input method. All calls that can
 * alter text go to the same unique bus owner we verified at startup. */
#define FCITX "org.fcitx.Fcitx5"
#define PANEL FCITX ".VirtualKeyboard"
#define PANEL_PATH "/org/fcitx/virtualkeyboard/impanel"
static char owner[256];
static const Endpoint controller={owner,"/controller","org.fcitx.Fcitx.Controller1"};
static const Endpoint screen={owner,"/virtualkeyboard","org.fcitx.Fcitx.VirtualKeyboard1"};
static const Endpoint backend={owner,"/virtualkeyboard",PANEL "Backend1"};
static bool previousMozc,starting;
static void bus_lost(void){
    if(imReady){
        imReady=false;clear_input();ui.warning=u"Fcitx5 未接続";
    }
}
static void display_text(U *dst,const char *s){
    /* The atlas is BMP-only. Even for an unavailable glyph we select by
     * index, so Mozc still commits the original Unicode string to the app. */
    if(!decode(dst,s,OUTPUT_MAX))ucopy(dst,u"…");
}
static bool update_candidates(Reader r){
    u32 size,prev,next,page,index;
    if(!get_u32(&r,&size)||size>(size_t)(r.end-r.p))return false;
    Reader list={r.p,r.p+size};r.p+=size;
    if(!get_u32(&r,&prev)||!get_u32(&r,&next)||!get_u32(&r,&page)||
       !get_u32(&r,&index)||r.p!=r.end)return false;
    int count=0;
    while(list.p<list.end){
        const char *s=get_string(&list,false);
        if(!s)return false;
        if(count<CHOICES)display_text(candidates[count++],s);
    }
    ncand=count;
    ui.idx=!count?-1:(index<(u32)count?(int)index:0);
    dirty=true;
    return true;
}
static bool panel_message(const Message *m){
    Reader r=m->body;
    if(m->kind==4){
        if(eq(m->sender,daemon.dest)&&m->iface&&eq(m->iface,daemon.iface)&&
           m->method&&eq(m->method,"NameOwnerChanged")&&eq(m->sig,"sss")){
            const char *name=get_string(&r,false),*old=get_string(&r,false);
            if(name&&old&&eq(name,FCITX)&&eq(old,owner))disconnect_bus();
        }
        return true;
    }
    if(!eq(m->sender,owner)||!eq(m->path,PANEL_PATH)||!eq(m->iface,PANEL "1"))return false;
    if(eq(m->method,"ShowVirtualKeyboard")||eq(m->method,"HideVirtualKeyboard")){
        if(!starting)collapse(m->method[0]=='H');
        return true;
    }
    if(eq(m->method,"UpdateCandidateArea"))
        return !ui.remote||(eq(m->sig,"asbbii")&&update_candidates(r));
    if(eq(m->method,"UpdatePreeditArea")){
        if(!ui.remote)return true;
        const char *s=eq(m->sig,"s")?get_string(&r,false):NULL;
        if(!s)return false;
        display_text(preedit,s);dirty=true;return true;
    }
    if(eq(m->method,"NotifyIMDeactivated")&&ui.remote)clear_input();
    return eq(m->method,"UpdatePreeditCaret")||eq(m->method,"NotifyIMActivated")||
           eq(m->method,"NotifyIMDeactivated")||eq(m->method,"NotifyIMListChanged");
}
static bool is_keyboard(const char *s){
    for(const char *p="keyboard-";*p;p++)if(*s++!=*p)return false;
    return true;
}
static bool group_has_mozc(void){
    const char *group=string_result(rpc(controller,"CurrentInputMethodGroup",""));
    if(!group)return false;
    Message *m=rpc(controller,"InputMethodGroupInfo","s",group);
    if(!m||!eq(m->sig,"sa(ss)"))return false;
    Reader r=m->body;u32 n;
    if(!get_string(&r,false)||!get_u32(&r,&n)||!align_read(&r,8)||n!=(size_t)(r.end-r.p))return false;
    bool first=true;
    while(r.p<r.end){
        if(!align_read(&r,8))return false;
        const char *im=get_string(&r,false);
        if(!im||!get_string(&r,false)||(first&&!is_keyboard(im)))return false;
        if(eq(im,"mozc"))return true;
        first=false;
    }
    return false;
}
static bool has_virtual_keyboard(void){
    Endpoint info={owner,screen.path,"org.freedesktop.DBus.Introspectable"};
    const char *xml=string_result(rpc(info,"Introspect",""));
    if(!xml)return false;
    for(;*xml;xml++){
        int i=0;
        while(screen.iface[i]&&screen.iface[i]==xml[i])i++;
        if(!screen.iface[i])return true;
    }
    return false;
}
static bool is_panel(void){
    const char *s=string_result(rpc(controller,"CurrentUI",""));
    return s&&eq(s,"virtualkeyboard");
}
static void fcitx_show(bool visible){
    rpc(screen,visible?"ShowVirtualKeyboard":"HideVirtualKeyboard","");
}
static bool register_panel(bool check){
    if(!rpc(daemon,"Hello",""))return false;
    const char *name=string_result(rpc(daemon,"GetNameOwner","s",FCITX));
    if(!name||*name!=':'||slen(name)>=LEN(owner))return false;
    memcpy(owner,name,slen(name)+1);
    if(!group_has_mozc()){
        note("niri-flick: 入力グループにキーボード、Mozc の順で登録してください。\n");
        return false;
    }
    if(check){
        out("Fcitx5 OK   Mozc configured\n");
        if(!has_virtual_keyboard())return false;
        out("DBus Virtual Keyboard OK\n");
        return true;
    }
    if(!rpc(daemon,"AddMatch","s","type='signal',sender='org.freedesktop.DBus',"
        "interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" FCITX "'"))return false;
    Message *m=rpc(daemon,"RequestName","su",PANEL,4U); /* DO_NOT_QUEUE */
    u32 result;
    if(!m||!eq(m->sig,"u")||!get_u32(&m->body,&result)||result!=1)return false;
    /* Fcitx watches PANEL asynchronously. Wait for the watcher before show. */
    for(int i=0;i<3;i++){
        rpc(controller,"CurrentUI","");
        fcitx_show(true);
        if(is_panel()){
            if(ui.collapsed)fcitx_show(false);
            return busfd>=0;
        }
        struct timespec t={.tv_nsec=20000000};
        sys(nanosleep,&t,0,0);
    }
    return false;
}
static bool fcitx_start(char **env,bool check){
    starting=true;
    bool ok=open_bus(env)&&register_panel(check);
    starting=false;
    if(check||!ok)disconnect_bus();
    else imReady=true;
    return ok;
}
enum InputMode { OTHER,KEYBOARD,MOZC };
static int current_im(void){
    const char *s=string_result(rpc(controller,"CurrentInputMethod",""));
    if(!s)return OTHER;
    return eq(s,"mozc")?MOZC:(is_keyboard(s)?KEYBOARD:OTHER);
}
static bool ensure_panel(void){
    if(is_panel())return true;
    fcitx_show(true);
    return is_panel();
}

/* Transcribe each flick to standard Mozc romaji. xn ends ん before any
 * following kana, including vowels and な. No word data is stored here. */
static bool romanize(const U *s,char *dst){
    static const U *const syllables[]={
        u"あいうえお",u"かきくけこ",u"さしすせそ",u"たちつてと",u"なにぬねの",
        u"はひふへほ",u"まみむめも",u"らりるれろ",u"がぎぐげご",u"ざじずぜぞ",
        u"だぢづでど",u"ばびぶべぼ",u"ぱぴぷぺぽ",u"ぁぃぅぇぉ"
    };
    static const U other[]=u"やゆよわをんゃゅょゎっゔー、。「」〜・？！";
    static const char *const roma[]={"ya","yu","yo","wa","wo","xn","xya","xyu","xyo","xwa",
        "xtu","vu","-",",",".","[","]","~","z/","?","!"};
    for(int i=0;s[i];i++){
        if(i>=INPUT_MAX)return false;
        U c=s[i];
        bool found=false;
        for(int j=0;j<LEN(syllables);j++){
            for(int v=0;v<5;v++)if(c==syllables[j][v]){
                if(j)*dst++=" kstnhmrgzdbpx"[j];
                *dst++="aiueo"[v];found=true;break;
            }
            if(found)break;
        }
        if(found)continue;
        int j=0;
        while(other[j]&&other[j]!=c)j++;
        if(!other[j])return false;
        for(const char *p=roma[j];*p;p++)*dst++=*p;
    }
    *dst=0;return true;
}
static int ascii_code(int c){
    static const struct {int start; const char *s;} map[]={
        {10,"1234567890-="},{24,"qwertyuiop[]"},{38,"asdfghjkl"},{52,"zxcvbnm,./"},
        {65," "},{61,"?"},{10,"!"},{49,"~"}
    };
    for(int i=0;i<LEN(map);i++)
        for(int j=0;map[i].s[j];j++)if(map[i].s[j]==c)return map[i].start+j;
    return 0;
}
static bool fcitx_key(u32 sym,u32 code){
    if(!code||sym==0xff0d)return false;
    u32 state=sym=='?'||sym=='!'||sym=='~';
    for(u32 release=0;release<=1;release++)
        if(!rpc(backend,"ProcessKeyEvent","uuubu",sym,code,state,release,(u32)now_ms()))return false;
    return true;
}
static bool fcitx_direct(U ch){
    if(!ensure_panel())return false;
    int old=current_im();
    if(old==OTHER)return false;
    if(old==MOZC&&!rpc(controller,"Deactivate",""))return false;
    bool ok=current_im()==KEYBOARD&&fcitx_key(ch,ascii_code(ch));
    if(old==MOZC)rpc(controller,"Activate","");
    return ok;
}
/* Mozc submits its composition on InputContextSwitchInputMethod. This lets
 * OK commit without ever sending Return, even after a candidate click has
 * already committed. Restore the user's original mode after the switch. */
static bool fcitx_finish(bool cancel){
    /* Any RPC can dispatch a focus-out and clear the draft. */
    if(current_im()!=MOZC||!ui.remote)return false;
    if(cancel){
        /* Conversion -> reading -> empty in Mozc's default keymap. */
        if(!fcitx_key(0xff1b,9)||!ui.remote||!fcitx_key(0xff1b,9)||!ui.remote)return false;
    }
    bool restore=previousMozc;
    ui.remote=false;
    if(!rpc(controller,"Deactivate","")||current_im()!=KEYBOARD){
        if(imReady&&ui.n)ui.remote=true;
        return false;
    }
    if(cancel){ui.idx=-1;ncand=0;preedit[0]=0;}
    else clear_input();
    if(restore)rpc(controller,"Activate","");
    return true;
}
static void fcitx_abort(void){
    if(ui.remote&&is_panel())fcitx_finish(true);
}
static bool fcitx_action(int kind,int arg){
    if(kind==OK||kind==DEL)return fcitx_finish(kind==DEL);
    if(!is_panel()||current_im()!=MOZC||!ui.remote)return false;
    switch(kind){
    case CAND:
        return arg>=0&&arg<ncand&&rpc(backend,"SelectCandidate","i",(u32)arg);
    case KATA:return fcitx_key(0xffc4,73); /* F7 */
    case LEFT:return fcitx_key(0xff52,111); /* Up */
    case RIGHT:case SPACE:case CONVERT:return fcitx_key(' ',65);
    default:return false;
    }
}
static bool fcitx_begin(int kind){
    if(!ensure_panel()||!ui.n)return false;
    int old=current_im();
    if(old==OTHER||!ui.n)return false;
    char reading[3*INPUT_MAX+1];
    if(!romanize(ui.draft,reading))return false;
    if(old==KEYBOARD){
        if(!rpc(controller,"Activate",""))return false;
        if(current_im()!=MOZC||!ui.n){
            rpc(controller,"Deactivate","");
            return false;
        }
    }
    previousMozc=old==MOZC;
    ui.remote=true;
    for(char *s=reading;*s;s++)
        if(!ui.remote||!fcitx_key(*s,ascii_code(*s)))return false;
    return ui.remote&&fcitx_action(kind,0);
}
