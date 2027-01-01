extern const byte data_start[], data_end[], notices_start[], notices_end[];
static const byte *cursor=data_start;
static const byte *glyphs[65536];
static byte sizes[65536];

static void validate(bool ok){if(!ok)fail("embedded data error");}
static unsigned runlen(unsigned n,const byte **p,const byte *end){
    if(n==15){unsigned m;do{validate(*p<end&&n<64000000);m=*(*p)++;n+=m;}while(m==255);}
    return n;
}
/* Independent decoder for the raw LZ4 block format. All blocks are internal. */
static const byte *unpack(u32 *size){
    validate(data_end-cursor>=8);
    u32 len=r32(cursor),clen=r32(cursor+4);cursor+=8;
    validate(len>0&&len<64000000&&clen<=(size_t)(data_end-cursor));
    byte *buf=map(-1,len);
    if(!buf)fail("out of memory");
    const byte *end=cursor+clen;
    unsigned pos=0;
    while(cursor<end){
        byte token=*cursor++;
        unsigned n=runlen(token>>4,&cursor,end);
        validate(n<=len-pos&&n<=(unsigned)(end-cursor));
        memcpy(buf+pos,cursor,n);cursor+=n;pos+=n;
        if(cursor==end)break;
        validate(end-cursor>=2);
        unsigned dist=r16(cursor);cursor+=2;
        n=runlen(token&15,&cursor,end)+4;
        validate(dist&&dist<=pos&&n<=len-pos);
        while(n--){buf[pos]=buf[pos-dist];pos++;}
    }
    validate(pos==len);*size=len;return buf;
}
static void init_data(void){
    u32 len;
    for(int px=32;px<=64;px*=2){
        const byte *p=unpack(&len);u32 count=r32(p);p+=4;
        int step=px*px/2+2;validate(count<=65536&&4+count*step==len);
        for(u32 i=0;i<count;i++,p+=step){U c=r16(p);glyphs[c]=p+2;sizes[c]=px;}
    }
    validate(cursor==data_end);
}
