extern const byte data_start[], data_end[], notices_start[], notices_end[];
static const byte *cursor=data_start;
static const byte *matrix,*dict;
static u32 offsets[NREAD];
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
    matrix=unpack(&len);validate(len==2672*2672*2);
    dict=unpack(&len);
    const byte *p=dict+4,*end=dict+len;
    validate(r32(dict)==NREAD);
    int total=0;
    for(int i=0;i<NREAD;i++){
        validate(end-p>=3);
        offsets[i]=(u32)(p-dict);
        unsigned n=r16(p);
        validate(end-p>=3+p[2]);p+=3+p[2];
        total+=n;
        while(n--){
            validate(end-p>=7&&r16(p)<2672&&r16(p+2)<2672);
            int bytes=7+2*p[6];
            validate(end-p>=bytes);p+=bytes;
        }
    }
    validate(p==end&&total==NWORDS);
    for(int px=32;px<=64;px*=2){
        p=unpack(&len);u32 count=r32(p);p+=4;
        int step=px*px/2+2;validate(count<=65536&&4+count*step==len);
        for(u32 i=0;i<count;i++,p+=step){U c=r16(p);glyphs[c]=p+2;sizes[c]=px;}
    }
    validate(cursor==data_end);
}
static const byte *lookup(const U *s,int len){
    int l=0,r=NREAD;
    while(l<r){
        int mid=(l+r)/2;const byte *p=dict+offsets[mid];
        int n=lo(len,p[2]),d=0;
        for(int i=0;i<n&&!d;i++)d=(int)s[i]-(0x3040+p[3+i]);
        if(!d)d=len-p[2];
        if(!d)return p;
        if(d<0)r=mid;else l=mid+1;
    }
    return NULL;
}
static int connection(int a,int b){return r16(matrix+2*(2672*a+b));}
