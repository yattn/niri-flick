/* Optional Sunshine hooks. A private FIFO lives only in XDG_RUNTIME_DIR.
 * The reader holds the lock until exit. No signalling PIDs or shell helpers. */
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
static int control=-1,readyfd=-1,run_dir=-1;
static const char fifo[]="niri-flick.ctl";
static void session_cleanup(void){
    if(control<0)return;
    struct stat a,b;
    if(sys(fstat,control,&a,0)==0&&
        call6(__NR_newfstatat,run_dir,(long)fifo,(long)&b,AT_SYMLINK_NOFOLLOW,0,0)==0&&
        a.st_dev==b.st_dev&&a.st_ino==b.st_ino)
        sys(unlinkat,run_dir,fifo,0);
}
static void session(bool stop,char **env){
    for(int i=0;i<3;i++)if(sys(fcntl,i,F_GETFD,0)<0&&
        call6(__NR_openat,AT_FDCWD,(long)"/dev/null",O_RDWR,0,0,0)!=i)quit(1);
    const char *path=NULL;
    if(!read_env("XDG_RUNTIME_DIR",env,&path)||*path!='/')fail("XDG_RUNTIME_DIR が必要です");
    run_dir=call6(__NR_openat,AT_FDCWD,(long)path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW,0,0,0);
    struct stat st;
    u32 uid=sys(getuid,0,0,0);
    if(run_dir<0||sys(fstat,run_dir,&st,0)<0||st.st_uid!=uid||(st.st_mode&077))
        fail("ユーザー専用の XDG_RUNTIME_DIR を確認してください");
    if(!stop){
        long r=call6(__NR_mknodat,run_dir,(long)fifo,S_IFIFO|0600,0,0,0);
        if(r<0&&r!=-17)fail("セッション用 FIFO を作成できません");
    }
    int fd=call6(__NR_openat,run_dir,(long)fifo,O_RDWR|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW,0,0,0);
    if(stop&&fd==-2)quit(0);
    if(fd<0||sys(fstat,fd,&st,0)<0||st.st_uid!=uid||!S_ISFIFO(st.st_mode)||
       st.st_nlink!=1||(st.st_mode&077))fail("セッション用 FIFO を確認してください");
    long lock=sys(flock,fd,LOCK_EX|LOCK_NB,0);
    if(lock<0&&lock!=-11)fail("セッションをロックできません");
    if(stop){
        if(lock<0){
            if(sys(write,fd,"!",1)!=1)fail("終了要求を送信できません");
            struct timespec t={.tv_nsec=10000000};
            for(int i=0;i<300&&lock<0;i++){
                sys(nanosleep,&t,0,0);
                lock=sys(flock,fd,LOCK_EX|LOCK_NB,0);
            }
            if(lock<0)fail("セッションが応答しません");
        }
        control=fd;quit(0);
    }
    if(lock<0){note("niri-flick: --start は既に使用中です\n");quit(0);}
    control=fd;
    int pipefd[2];
    if(sys(pipe2,pipefd,O_CLOEXEC,0)<0)fail("pipe");
    long pid=sys(fork,0,0,0);
    if(pid<0)fail("fork");
    if(pid){
        control=-1;closefd(fd);closefd(pipefd[1]);
        char c=0;
        long count;
        do{count=sys(read,pipefd[0],&c,1);}while(count==-4);
        quit(count==1&&c=='!'?0:1);
    }
    closefd(pipefd[0]);readyfd=pipefd[1];
    if(sys(setsid,0,0,0)<0)fail("setsid");
}
static void ready(void){
    if(readyfd<0)return;
    int fd=call6(__NR_openat,AT_FDCWD,(long)"/dev/null",O_RDWR,0,0,0);
    if(fd<0)fail("/dev/null");
    /* Do not keep the launching program's standard streams open. */
    for(int i=0;i<3;i++)if(sys(dup2,fd,i,0)<0)quit(1);
    if(fd>2)closefd(fd);
    writeall(readyfd,"!",1);
    closefd(readyfd);readyfd=-1;
}
static void paint(void);
static void wait_for_display(void){
    if(control<0&&busfd<0)return;
    for(;;){
        struct pollfd f[3]={{.fd=sockfd,.events=POLLIN},{.fd=control,.events=POLLIN},
                            {.fd=busfd,.events=POLLIN}};
        long n=sys(poll,f,3,readyfd>=0?5000:-1);
        if(n==-4)continue;
        if(n<=0)fail("Wayland 応答待ちでタイムアウト");
        if(f[1].revents&POLLIN){
            char c=0;
            if(sys(read,control,&c,1)==1&&c=='!'){hide_panel();closefd(sockfd);quit(0);}
        }
        if(f[2].revents){pump_bus();paint();}
        if(f[0].revents)return;
    }
}
