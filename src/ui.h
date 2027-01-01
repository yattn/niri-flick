enum Kind { OPEN,STYLE,PREVIEW,HIDE,CHOOSE,CAND,ABC,NUM,KATA,SPACE,TYPE,MODIFY,
            KANA,DEL,LEFT,RIGHT,CONVERT,OK,ENTER };
enum Tone { PLAIN,SIDE,BLUE,VIOLET,AMBER,RED,GREEN,PINK,ORANGE,DIM };
enum Mode { JP,EN,DIGITS };
enum Special { TEXT,BACK,PREV,NEXT,SEND_RETURN };
typedef struct {int x,y,w,h,kind,tone,item; const U *label;} Key;
static const U *const rows[3][12]={
    {u"あいうえお",u"かきくけこ",u"さしすせそ",u"たちつてと",u"なにぬねの",u"はひふへほ",
     u"まみむめも",u"や「ゆ」よ",u"らりるれろ",u"",u"わをんー〜",u"、。？！・"},
    {u"abc",u"def",u"ghi",u"jkl",u"mno",u"pqrs",u"tuv",u"wxyz",u"-./",u"",u",",u" "},
    {u"1",u"2",u"3",u"4",u"5",u"6",u"7",u"8",u"9",u"-",u"0",u"."}
};
static const U *const groups[]={
    u"あぁ",u"いぃ",u"うぅゔ",u"えぇ",u"おぉ",u"つっづ",u"やゃ",u"ゆゅ",u"よょ",u"わゎ",
    u"かが",u"きぎ",u"くぐ",u"けげ",u"こご",u"さざ",u"しじ",u"すず",u"せぜ",u"そぞ",
    u"ただ",u"ちぢ",u"てで",u"とど",u"はばぱ",u"ひびぴ",u"ふぶぷ",u"へべぺ",u"ほぼぽ"
};
static struct {
    int mode,n,pos,idx,press,sx,sy,pick;
    U draft[INPUT_MAX+1];
    const U *choices,*warning;
    bool collapsed,two,keep,overlay,remote,localKata;
} ui={.press=-1,.idx=-1};
static int width,height,percent=52,monitor;
static bool dirty=true,shape=true,imReady,forceVK;
static U candidates[CHOICES][OUTPUT_MAX+1],preedit[OUTPUT_MAX+1];
static int ncand;
static void fcitx_show(bool visible);
static bool fcitx_begin(int kind);
static bool fcitx_action(int kind,int arg);
static void fcitx_abort(void);
static bool fcitx_direct(U ch);
static bool hasVK;
static Key keys[32];
static int nkeys;
static bool deliver(const U *s,int special);
static bool composing(void){return ui.n||ui.remote||ui.choices;}
static void clear_input(void){
    ui.n=ui.pos=0;ui.idx=-1;ui.press=-1;ui.choices=ui.warning=NULL;
    ui.remote=ui.localKata=false;
    memset(ui.draft,0,sizeof(ui.draft));ncand=0;preedit[0]=0;dirty=true;
}
static void collapse(bool small){
    if(small)clear_input();
    if(ui.collapsed!=small){shape=true;dirty=true;ui.collapsed=small;ui.press=-1;}
}
static void hide_panel(void){
    if(ui.remote)fcitx_abort();
    collapse(true);
    if(imReady)fcitx_show(false);
}
static U modify(U c){
    for(int i=0;i<LEN(groups);i++){
        const U *r=groups[i];
        for(int j=0;r[j];j++)if(c==r[j])return r[j+1]?r[j+1]:r[0];
    }
    return c;
}
static void insert(U c){
    if(!c)return;
    if(ui.mode!=JP){
        if(!(imReady?fcitx_direct(c):deliver((U[]){c,0},TEXT)))ui.warning=u"入力先を確認";
        return;
    }
    if(ui.n>=INPUT_MAX){ui.warning=u"64文字まで";return;}
    for(int j=ui.n;j>=ui.pos;j--)ui.draft[j+1]=ui.draft[j];
    ui.draft[ui.pos++]=c;ui.n++;
}
static void act(int kind,int arg,U ch){
    dirty=true;ui.warning=NULL;
    if(kind==HIDE){hide_panel();return;}
    if(kind==OPEN){if(imReady)fcitx_show(true);collapse(false);return;}
    if(kind==STYLE){ui.two=!ui.two;ui.choices=NULL;return;}
    /* An explicit Enter tap is the only action allowed to send Return.
     * Leave draft, candidates and two-tap selection untouched while pending. */
    if(kind==ENTER){
        if(composing())return;
        if(!hasVK)ui.warning=u"Enter 非対応";
        else if(!deliver(NULL,SEND_RETURN))ui.warning=u"入力先を確認";
        else if(!ui.keep)hide_panel();
        return;
    }
    if(kind==CHOOSE&&ui.choices){
        if(arg>=0&&arg<ulen(ui.choices))insert(ui.choices[arg]);
        ui.choices=NULL;return;
    }
    if(ui.choices&&kind==OK)return;
    if(ui.choices&&kind!=TYPE){ui.choices=NULL;return;}
    if(ui.remote){
        switch(kind){
        case CAND:case CONVERT:case SPACE:case LEFT:case RIGHT:case DEL:case KATA:case OK:
            if(!fcitx_action(kind,arg))ui.warning=u"Mozc を確認";
            break;
        default:ui.warning=u"確定 または 取消";break;
        }
        return;
    }
    if(kind==OK){
        if(!ui.n)return;
        if(imReady){
            if(!fcitx_begin(OK))ui.warning=u"Mozc と入力先を確認";
        }else if(deliver(ui.localKata?candidates[0]:ui.draft,TEXT))clear_input();
        else ui.warning=u"入力先を確認";
        return;
    }
    if(ui.localKata){
        if(kind==DEL){ui.localKata=false;ui.idx=-1;ncand=0;}
        else ui.warning=u"確定 または 取消";
        return;
    }
    switch(kind){
    case TYPE:{
        if(arg<0||arg>=12)break;
        const U *r=rows[ui.mode][arg];
        if(ui.two&&ulen(r)>1){ui.choices=r;break;}
        ui.choices=NULL;insert(ch);break;
    }
    case MODIFY:if(ui.pos)ui.draft[ui.pos-1]=modify(ui.draft[ui.pos-1]);break;
    case ABC:case NUM:case KANA:{
        if(ui.n){ui.warning=u"先に確定";break;}
        int m=kind==ABC?EN:(kind==NUM?DIGITS:JP);
        ui.mode=ui.mode==m?JP:m;break;
    }
    case DEL:case LEFT:case RIGHT:
        if(!ui.n){
            if(!deliver(NULL,kind==DEL?BACK:(kind==LEFT?PREV:NEXT)))ui.warning=u"入力先を確認";
        }else if(kind==DEL&&ui.pos){
            for(int i=ui.pos-1;i<ui.n;i++)ui.draft[i]=ui.draft[i+1];
            ui.n--;ui.pos--;
        }else if(kind==LEFT&&ui.pos)ui.pos--;
        else if(kind==RIGHT&&ui.pos<ui.n)ui.pos++;
        break;
    case SPACE:
        if(!ui.n){if(!deliver(u" ",TEXT))ui.warning=u"入力先を確認";break;}
        /* fall through */
    case CONVERT:case KATA:
        if(ui.n){
            if(imReady){
                if(!fcitx_begin(kind))ui.warning=u"Mozc と入力先を確認";
            }else if(kind==KATA){
                for(int j=0;j<=ui.n;j++)candidates[0][j]=kata(ui.draft[j]);
                ncand=1;ui.idx=0;ui.localKata=true;
            }else ui.warning=u"Fcitx5 未接続";
        }
        break;
    default:break;
    }
}
static void key(int x,int right,int row,int action,int tone,const U *label,int item){
    keys[nkeys++]=(Key){x,row*height/5,right-x,(row+1)*height/5-row*height/5,
                       action,tone,item,label};
}
static void layout(void){
    nkeys=0;
    if(ui.collapsed){keys[nkeys++]=(Key){0,0,width,height,OPEN,BLUE,0,u"あ"};return;}
    int l=width*18/100,r=width-l,m=r-l;
    key(0,l,0,STYLE,VIOLET,ui.two?u"２タップ":u"フリック",0);
    key(r,width,0,HIDE,SIDE,u"閉じる",0);
    if(ui.choices){
        int n=ulen(ui.choices);
        for(int i=0;i<n;i++)key(l+i*m/n,l+(i+1)*m/n,0,CHOOSE,BLUE,ui.choices+i,i);
    }else if(ncand>0&&ui.idx>=0&&ui.idx<ncand&&!ui.warning){
        int k=ui.idx/3*3,n=lo(ncand-k,3);
        for(int i=0;i<n;i++)if(ulen(candidates[i+k])>6){k=ui.idx;n=1;break;}
        for(int i=0;i<n;i++)key(l+m*i/n,l+m*(i+1)/n,0,CAND,k+i==ui.idx?GREEN:SIDE,candidates[k+i],k+i);
    }else key(l,r,0,PREVIEW,SIDE,u"",0);
    key(0,l,1,ABC,BLUE,ui.mode==EN?u"かな":u"ABC",0);
    key(0,l,2,NUM,AMBER,ui.mode==DIGITS?u"かな":u"123",0);
    key(0,l,3,ui.mode==JP?KATA:KANA,VIOLET,ui.mode==JP?u"カナ":u"かな",0);
    key(0,l,4,SPACE,SIDE,u"空白",0);
    for(int j=0;j<12;j++){
        const U *g=rows[ui.mode][j];
        int a=j%3,b=j/3+1,x=l+a*m/3,x2=l+(a+1)*m/3;
        if(*g)key(x,x2,b,TYPE,PLAIN,g,j);
        else if(ui.mode==JP)key(x,x2,b,MODIFY,PINK,u"小゛゜",j);
        else key(x,x2,b,KANA,VIOLET,u"かな",j);
    }
    key(r,width,1,DEL,RED,ui.remote||ui.localKata||ui.choices?u"取消":u"削除",0);
    key(r,r+l/2,2,LEFT,SIDE,u"←",0);
    key(r+l/2,width,2,RIGHT,SIDE,u"→",0);
    key(r,width,3,CONVERT,BLUE,ui.remote?u"次候補":u"変換",0);
    key(r,r+l/2,4,OK,ui.n&&!ui.choices?GREEN:DIM,u"確定",0);
    key(r+l/2,width,4,ENTER,hasVK&&!composing()?ORANGE:DIM,u"Enter",0);
}
static int hit(int x,int y){
    for(int i=0;i<nkeys;i++){
        Key *k=keys+i;
        if(x>=k->x&&x<k->x+k->w&&y>=k->y&&y<k->y+k->h)return i;
    }
    return -1;
}
static void press(int x,int y){
    if(ui.press>=0||shape)return;
    layout();ui.press=hit(x,y);ui.sx=x;ui.sy=y;ui.pick=0;dirty=true;
}
static void drag(int x,int y){
    if(ui.press<0)return;
    Key *k=keys+ui.press;
    if(ui.two||k->kind!=TYPE||ulen(k->label)<2)return;
    long dx=x-ui.sx,dy=y-ui.sy,r=hi(9,lo(k->w,k->h)*29/100);
    int p=dx*dx+dy*dy<r*r?0:(ab(dx)>ab(dy)?(dx<0?1:3):(dy<0?2:4));
    if(ui.pick!=p){ui.pick=p;dirty=true;}
}
static void release(int x,int y){
    if(ui.press<0)return;
    drag(x,y);
    int i=ui.press;ui.press=-1;dirty=true;
    Key k=keys[i];
    if(k.kind==TYPE||i==hit(x,y))
        act(k.kind,k.item,ui.pick<ulen(k.label)?k.label[ui.pick]:0);
}
