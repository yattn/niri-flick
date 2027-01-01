static u32 *pixels;
static const u32 bg[]={0x242424,0x191919,0x0c2538,0x261830,0x302313,0x321918,0x00ef84,0x33172c,0xff9a00,0x161616};
static const u32 fg[]={0xffffff,0xeeeeee,0x42b4ff,0xc185ff,0xffb337,0xff6969,0x07180e,0xff71cf,0x1c1000,0x939393};
static void rect(int x,int y,int w,int h,u32 color){
    color|=0xff000000;
    int x1=lo(width,x+w),y1=lo(height,y+h);
    for(int j=hi(0,y);j<y1;j++)
        for(int i=hi(0,x);i<x1;i++)pixels[j*width+i]=color;
}
static void rounded(int x,int y,int w,int h,int r,u32 c){
    r=lo(r,lo(w,h)/2);
    for(int j=0;j<h;j++){
        int dy=hi(0,r-1-lo(j,h-1-j)),dx=0;
        while(dx<r&&dy*dy+(r-dx)*(r-dx)>r*r)dx++;
        rect(x+dx,y+j,w-2*dx,1,c);
    }
}
static int mask(const byte *src,int j){return (src[j/2]>>((j&1)*4))&15;}
static void pixel(int x,int y,int a,u32 c){
    if(!a||x<0||y<0||x>=width||y>=height)return;
    u32 *dst=pixels+y*width+x,v=*dst;
    *dst=0xff000000|((((v&0xff00ff)*(256-a)+(c&0xff00ff)*a)>>8)&0xff00ff)
        |((((v&0xff00)*(256-a)+(c&0xff00)*a)>>8)&0xff00);
}
static void glyph(int cx,int cy,int z,U c,u32 col,bool bold){
    if(!glyphs[c])c='?';
    int n=sizes[c];const byte *bitmap=glyphs[c];
    if(z<=0||!bitmap)return;
    for(int y=0;y<z;y++)for(int x=0;x<z;x++){
        int xx=hi(0,((x*2+1)*n*128)/z-128);
        int yy=hi(0,((y*2+1)*n*128)/z-128);
        int i=xx>>8,j=yy>>8,fx=xx&255,fy=yy&255;
        int right=i+1<n,below=j+1<n?n:0;
        int t=i+n*j;
        int a=mask(bitmap,t)*(256-fx)+mask(bitmap,t+right)*fx;
        int b=mask(bitmap,t+below)*(256-fx)+mask(bitmap,t+below+right)*fx;
        int v=((a*(256-fy)+b*fy)*17+32768)>>16;
        int dx=cx-z/2+x,dy=cy-z/2+y;
        pixel(dx,dy,v,col);
        if(bold&&z>=17)pixel(dx+1,dy,v*3/4,col);
    }
}
static int advance(U c,int z){return c<128?z*69/100:z;}
static int measure(const U *s,int n,int z){
    int total=0;
    for(int i=0;i<n&&s[i];i++)total+=advance(s[i],z);
    return total;
}
static void label(int x,int y,const U *s,int z,int max,u32 col,bool bold){
    int n=ulen(s),w=measure(s,n,z);
    if(w>max){z=hi(z*2/3,z*max/w);w=measure(s,n,z);}
    bool trim=w>max;
    if(trim){n=hi(0,max/z-1);w=measure(s,n,z)+z;}
    x-=w/2;
    for(int i=0;i<n;i++){
        int a=advance(s[i],z);glyph(x+a/2,y,z,s[i],col,bold);x+=a;
    }
    if(trim)glyph(x+z/2,y,z,0x2026,col,false);
}
/* Keep the whole conversion visible before confirmation. Split longer
 * sentences over the available height rather than hiding their ending. */
static void candidate_label(Key k,int gap,u32 color){
    int n=ulen(k.label),w=k.w-3*gap,h=k.h-2*gap;
    int z=0,rows=1;
    for(int i=1;i<=lo(n,6);i++){
        int cell=lo(k.h*31/100,lo(h/i,w/((n+i-1)/i)));
        if(cell>z){z=cell;rows=i;}
    }
    if(!z){glyph(k.x+k.w/2,k.y+k.h/2,hi(1,k.h/2),0x2026,color,false);return;}
    int y=k.y+(k.h-z*rows)/2+z/2;
    for(int i=0;i<rows;i++){
        int a=i*n/rows,b=(i+1)*n/rows;
        int x=k.x+(k.w-measure(k.label+a,b-a,z))/2;
        for(int j=a;j<b;j++){
            int step=advance(k.label[j],z);
            glyph(x+step/2,y+i*z,z,k.label[j],color,true);x+=step;
        }
    }
}
static void preview(Key k){
    int x=k.x+k.w/2,y=k.y+k.h/2,h=k.h;
    if(ui.warning){label(x,y,ui.warning,h*28/100,k.w-8,0xff947e,true);return;}
    if(ui.press>=0&&keys[ui.press].kind==TYPE&&!ui.two){
        const U *s=keys[ui.press].label;
        if(ui.pick<ulen(s)){glyph(x,y,h*56/100,s[ui.pick],fg[BLUE],true);return;}
    }
    if(ui.remote&&preedit[0]){label(x,y,preedit,h*39/100,k.w-8,0xffffff,true);return;}
    if(ui.n){
        int z=h*39/100,fit=hi(1,(k.w-h/2)/hi(z,1));
        int left=hi(0,ui.pos-fit),xx=k.x+h/4;
        for(int j=left;j<lo(ui.n,left+fit);j++)glyph(xx+z*(j-left)+z/2,y,z,ui.draft[j],0xffffff,true);
        rect(xx+z*(ui.pos-left),y-h/4,hi(2,h/40),h/2,0x00ef84);
    }else{
        const U *mode=ui.mode==JP?u"かな入力":(ui.mode==EN?u"英字":u"数字");
        label(x,y,mode,h*29/100,k.w*6/10,0xe4e4e4,true);
        if(k.w>=h*4)
            label(k.x+k.w-h*55/100,y,imReady?u"自動":u"手動",h/5,h,
                  imReady?0x00ef84:0xffbc45,false);
    }
}
static void draw(void){
    layout();rect(0,0,width,height,0x080808);
    for(int j=0;j<nkeys;j++){
        Key k=keys[j];
        if(k.kind==PREVIEW){preview(k);continue;}
        int h=k.h,w=k.w,x=k.x+w/2,y=k.y+h/2;
        int gap=hi(2,(h+10)/22);
        bool down=ui.press==j&&k.tone!=DIM;
        u32 fill=down?0x184c74:bg[k.tone];
        u32 color=down?0xffffff:fg[k.tone];
        rounded(k.x+gap,k.y+gap,w-2*gap,h-2*gap,h*14/100,fill);
        if(k.kind==TYPE&&ulen(k.label)>1){
            const int mx[]={0,-34,0,34,0},my[]={0,0,-32,0,32};
            for(int i=0;k.label[i];i++){
                bool sel=ui.press==j&&ui.pick==i;
                glyph(x+mx[i]*w/100,y+my[i]*h/100,i?hi(10,h*19/100):h*39/100,
                      k.label[i],sel?0x66e2ff:(i?0xbdbdbd:0xffffff),!i||sel);
            }
        }else if(k.kind==CHOOSE||k.kind==OPEN||k.kind==TYPE){
            if(*k.label==' ')label(x,y,u"空白",h*29/100,w-2*gap,color,true);
            else glyph(x,y,h*43/100,*k.label,color,true);
        }else if(k.kind==CAND){
            candidate_label(k,gap,color);
        }else if(k.kind==SPACE){
            int a=lo(w,h)/4,b=hi(2,h/24);
            rect(x-a,y+h/18,2*a,b,color);rect(x-a,y-h/13,b,h/13+h/18,color);
            rect(x+a-b,y-h/13,b,h/13+h/18,color);
        }else{
            int size=h*29/100;
            if(k.kind==ENTER)size=hi(1,lo(size,(w-gap*3)*100/345));
            if(k.kind==LEFT||k.kind==RIGHT)size=h*45/100;
            if(k.kind==MODIFY)size=h*33/100;
            label(x,y,k.label,size,w-gap*3,color,true);
        }
    }
}
