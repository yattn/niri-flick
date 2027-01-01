/* Linux x86-64 only. This executable has no libc or external loader. */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdarg.h>
#include <asm/unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <linux/memfd.h>
#include <time.h>
#include "stats.h"

typedef uint8_t byte;
typedef uint16_t U;
typedef uint32_t u32;
typedef int32_t i32;
#define LEN(a) (int)(sizeof(a)/sizeof((a)[0]))
static inline int lo(int a,int b){return a<b?a:b;}
static inline int hi(int a,int b){return a>b?a:b;}
static inline int ab(int a){return a<0?-a:a;}
static long call6(long n,long a,long b,long c,long d,long e,long f){
    register long r10 __asm__("r10")=d, r8 __asm__("r8")=e, r9 __asm__("r9")=f;
    __asm__ volatile("syscall" : "+a"(n) : "D"(a),"S"(b),"d"(c),"r"(r10),"r"(r8),"r"(r9)
                     : "rcx","r11","memory","cc");
    return n;
}
#define sys(n,a,b,c) call6(__NR_##n,(long)(a),(long)(b),(long)(c),0,0,0)
static void closefd(int fd){sys(close,fd,0,0);}
static void *map(int fd,size_t len){
    long p=call6(__NR_mmap,0,len,PROT_READ|PROT_WRITE,fd<0?MAP_ANONYMOUS|MAP_PRIVATE:MAP_SHARED,fd,0);
    return p<0?NULL:(void*)p;
}
static void unmap(void *p,size_t n){sys(munmap,p,n,0);}
static void writeall(int fd,const void *buf,size_t len){
    const byte *p=buf;
    while(len){long k=sys(write,fd,p,len); if(k==-4)continue; if(k<=0)break;p+=k;len-=k;}
}
static int slen(const char *s){int n=0;while(s[n])n++;return n;}
static bool eq(const char *a,const char *b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static void msg(int fd,const char *s){writeall(fd,s,slen(s));}
static void out(const char *s){msg(1,s);}
static void note(const char *s){msg(2,s);}
static void session_cleanup(void);
__attribute__((noreturn)) static void quit(int status){session_cleanup();sys(exit_group,status,0,0);__builtin_unreachable();}
__attribute__((noreturn)) static void fail(const char *s){note("niri-flick: ");note(s);note("\n");quit(1);}
#ifndef HOSTED
void *memcpy(void *d,const void *s,size_t n){byte *a=d;const byte *b=s;while(n--)*a++=*b++;return d;}
void *memset(void *d,int x,size_t n){byte *a=d;while(n--)*a++=(byte)x;return d;}
#else
#include <string.h>
#endif
static int number(char *buf,u32 n){
    int len=n>9?number(buf,n/10):0;buf[len++]='0'+n%10;buf[len]=0;return len;
}
static void printnum(u32 n){char b[16];number(b,n);out(b);}
static int parse(const char *s){
    int x=0;if(!*s)return -1;
    for(;*s;s++){if(*s<'0'||*s>'9'||x>1000000)return -1;x=x*10+*s-'0';}return x;
}
static U r16(const byte *p){return p[0]+(p[1]<<8);}
static u32 r32(const byte *p){return r16(p)+((u32)r16(p+2)<<16);}
static int ulen(const U *s){int n=0;while(s[n])n++;return n;}
static bool same(const U *a,const U *b){while(*a&&*a==*b){a++;b++;}return *a==*b;}
static void ucopy(U *d,const U *s){while((*d++=*s++));}
static U kata(U c){return c>=0x3041&&c<=0x3096?c+0x60:c;}
static int encode(char *dst,const U *s){
    int n=0;
    while(*s){
        U c=*s++;
        if(c<128)dst[n++]=c;
        else if(c<2048){dst[n++]=192|(c>>6);dst[n++]=128|(c&63);}
        else {dst[n++]=224|(c>>12);dst[n++]=128|((c>>6)&63);dst[n++]=128|(c&63);}
    }
    dst[n]=0;return n;
}
static bool decode(U *d,const char *src,int max){
    const byte *s=(const byte*)src;
    while(*s){
        if(max--<=0)return false;
        int c=*s++;
        if(c>=128){
            if(c<194||c>239||(*s&192)!=128)return false;
            int b=*s++&63;
            if(c<224)c=(c&31)*64+b;
            else{if((*s&192)!=128)return false;c=(c&15)*4096+b*64+(*s++&63);if(c<2048)return false;}
        }
        if(c<32||c==127||(c>=0xd800&&c<0xe000))return false;
        *d++=(U)c;
    }
    *d=0;return true;
}
