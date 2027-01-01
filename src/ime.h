/* N-best paths through a kana lattice with word and POS connection costs.
 * The conversion algorithm is independent of Mozc's engine and server. */
enum { INPUT_MAX=64, OUTPUT_MAX=192, BEAM=48, CHOICES=30 };
typedef struct {int score,rid,n; U s[OUTPUT_MAX+1];} Path;
typedef struct { int used; Path a[BEAM]; } Beam;
static Beam beams[INPUT_MAX+1];
static U candidates[CHOICES][OUTPUT_MAX+1];
static int ncand;

static void extend(Beam *dst,const Path *prev,int score,int rid,const byte *word,int wn,U ch){
    int n=prev->n+wn;
    if(n>OUTPUT_MAX)return;
    Path *a=dst->a;
    if(dst->used==BEAM&&score>=a[BEAM-1].score)return;
    int at=0;while(at<dst->used&&a[at].score<=score)at++;
    U tmp[OUTPUT_MAX+1];
    memcpy(tmp,prev->s,prev->n*2);
    for(int i=0;i<wn;i++)tmp[prev->n+i]=word?r16(word+i*2):ch;
    tmp[n]=0;
    for(int i=0;i<dst->used;i++){
        if(a[i].rid==rid&&a[i].n==n&&same(tmp,a[i].s)){
            if(i<at)return;
            for(int j=i+1;j<dst->used;j++)a[j-1]=a[j];
            dst->used--;break;
        }
    }
    if(dst->used<BEAM)dst->used++;
    for(int i=dst->used-1;i>at;i--)a[i]=a[i-1];
    a[at].score=score;a[at].rid=rid;a[at].n=n;memcpy(a[at].s,tmp,2*(n+1));
}
static void addchoice(const U *s){
    if(!s[0]||ncand>=CHOICES)return;
    for(int i=0;i<ncand;i++)if(same(candidates[i],s))return;
    ucopy(candidates[ncand++],s);
}
static bool readable(U c){return (c>=0x3041&&c<=0x3096)||c==0x30fc||c==0x30fb;}
static void convert(const U *s){
    int len=ulen(s);ncand=0;
    if(!len||len>INPUT_MAX)return;
    for(int i=0;i<=len;i++)beams[i].used=0;
    beams[0].a[0]=(Path){0};
    beams[0].used=1;
    for(int start=0;start<len;start++){
        Beam *b=beams+start;
        bool kana=readable(s[start]);
        for(int i=0;i<b->used;i++){
            Path *a=b->a+i;
            int cost=kana?14300:connection(a->rid,0)+150;
            extend(b+1,a,a->score+cost,0,NULL,1,s[start]);
        }
        for(int end=start+1;end<=len;end++){
            if(!readable(s[end-1]))break;
            const byte *p=lookup(s+start,end-start);if(!p)continue;
            int count=r16(p);p+=3+p[2];
            while(count--){
                int l=r16(p),r=r16(p+2),cost=r16(p+4),n=p[6];
                for(int i=0;i<b->used;i++){
                    const Path *a=b->a+i;
                    int v=a->score+connection(a->rid,l)+cost;
                    if(end==len)v+=connection(r,0);
                    extend(beams+end,a,v,r,p+7,n,0);
                }
                p+=7+2*n;
            }
        }
    }
    U kat[INPUT_MAX+1]={0};
    for(int i=0;i<len;i++)kat[i]=kata(s[i]);
    for(int i=0;i<beams[len].used&&ncand<CHOICES-2;i++)
        addchoice(beams[len].a[i].s);
    addchoice(s);addchoice(kat);
}
