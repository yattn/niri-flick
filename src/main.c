#define _GNU_SOURCE
#include "base.h"
#include "data.h"
#include "ui.h"
#include "draw.h"
#include "wire.h"
#include "bus.h"
#include "fcitx.h"
#include "session.h"
#include "input.h"
#include "window.h"

static void help(void){
    out("niri-flick   Linux x86_64 / Wayland\n"
        "  --start            バックグラウンドで起動し、右下で待機（Sunshine Do）\n"
        "  --stop             --start で起動したセッションを終了（Undo）\n"
        "  --collapsed        右下の「あ」で待機\n"
        "  --keep-open        Enter を押した後も表示（確定後は常に表示）\n"
        "  --two-tap          ２タップ入力で起動\n"
        "  --overlay          表示領域を予約しない\n"
        "  --height 35..70    高さの割合（既定52）\n"
        "  --monitor N        出力番号（先頭0）\n"
        "  --vk               手動入力のみ（IMEを直接入力に切替）\n"
        "  --check            Wayland と Fcitx5 の接続を確認\n"
        "  --self-test        オフラインテスト\n"
        "  --licenses         素材の出典とライセンス\n");
}
static void verify(bool ok){if(!ok)fail("self-test failed");}
static void selftest(void){
    char roman[3*INPUT_MAX+1];
    verify(romanize(u"にほんご",roman)&&eq(roman,"nihoxngo"));
    verify(romanize(u"んあっちゃゔぢづゎ",roman)&&eq(roman,"xnaxtutixyavudiduxwa"));
    for(int i=0;i<LEN(rows[JP]);i++)verify(romanize(rows[JP][i],roman));
    for(int i=0;i<LEN(groups);i++)verify(romanize(groups[i],roman));
    verify(!romanize(u"改行",roman));
    for(int i=0;i<LEN(groups);i++){
        U c=groups[i][0];
        for(int j=0;groups[i][j];j++){verify(c==groups[i][j]&&glyphs[c]);c=modify(c);}
        verify(c==groups[i][0]);
    }
    width=1000;height=400;shape=false;ui.collapsed=ui.two=false;
    for(int i=0;i<12;i++){
        const U *r=rows[JP][i];
        for(int j=0;r[j];j++){
            int x=180+640*(2*(i%3)+1)/6,y=120+80*(i/3);
            int dx[]={0,-46,0,46,0},dy[]={0,0,-46,0,46};
            clear_input();press(x,y);release(x+dx[j],y+dy[j]);verify(ui.n==1&&ui.draft[0]==r[j]);
        }
    }
    clear_input();ui.two=true;press(500,200);release(500,200);
    hasVK=true;
    act(ENTER,0,0);verify(ui.choices==rows[JP][4]);
    press(365,40);release(365,40);act(ENTER,0,0);
    verify(ui.n==1&&ui.draft[0]==0x306b);
    clear_input();for(int i=0;i<INPUT_MAX+1;i++)insert(0x3042);verify(ui.n==64);
    pixels=map(-1,width*height*4);verify(pixels!=NULL);draw();
    for(int x=0;x<width;x++)verify(pixels[x]==0xff080808);
    ui.warning=NULL;act(KATA,0,0);
    act(ENTER,0,0);
    verify(ui.idx>=0&&ulen(candidates[ui.idx])==64);
    draw();act(DEL,0,0);verify(ui.idx<0&&ui.n==64);
    clear_input();act(OK,0,0);verify(!ui.warning);
    layout();
    verify(keys[hit(865,360)].kind==OK&&keys[hit(955,360)].kind==ENTER);
    verify(xkb_code(0,SEND_RETURN)-8==28&&eq(special_keys[SEND_RETURN].sym,"Return"));
    for(int i=0;i<LEN(text_codes);i++)verify(text_codes[i]!=36&&text_codes[i]!=104);
    verify(!deliver(u"\r",TEXT)&&!deliver(u"\n",TEXT));
    hasVK=false;act(ENTER,0,0);
    verify(!ui.collapsed&&same(ui.warning,u"Enter 非対応"));
    unmap(pixels,width*height*4);
    out("OK   romaji / renderer / flick / two-tap / kana / Enter\n");
}
int app(int argc,char **argv,char **env){
    bool check=false,test=false,start=false,stop=false;
    for(int i=1;i<argc;i++){
        const char *arg=argv[i];
        if(eq(arg,"--help")||eq(arg,"-h")){help();return 0;}
        if(eq(arg,"--licenses")){writeall(1,notices_start,notices_end-notices_start);return 0;}
        if(eq(arg,"--start")){start=true;ui.collapsed=true;}
        else if(eq(arg,"--stop"))stop=true;
        else if(eq(arg,"--vk"))forceVK=true;
        else if(eq(arg,"--collapsed"))ui.collapsed=true;
        else if(eq(arg,"--keep-open"))ui.keep=true;
        else if(eq(arg,"--two-tap"))ui.two=true;
        else if(eq(arg,"--overlay"))ui.overlay=true;
        else if(eq(arg,"--check"))check=true;
        else if(eq(arg,"--self-test"))test=true;
        else if(eq(arg,"--height")&&i+1<argc){percent=parse(argv[++i]);if(percent<35||percent>70)fail("--height 35..70");}
        else if(eq(arg,"--monitor")&&i+1<argc){monitor=parse(argv[++i]);if(monitor<0)fail("--monitor N");}
        else fail("オプションを確認してください (--help)");
    }
    if((stop&&argc!=2)||(start&&(check||test)))fail("--start / --stop の指定を確認してください");
    if(start||stop)session(stop,env);
    init_data();
    if(test){selftest();return 0;}
    run_display(env,check);
    return 0;
}
#ifdef HOSTED
int main(int argc,char **argv,char **env){return app(argc,argv,env);}
#endif
