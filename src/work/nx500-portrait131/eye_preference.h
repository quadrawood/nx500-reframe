/* Use the application filesystem imports so preferences work without Portrait6. */
static const char pref_dir[]="/opt/usr";
static const char pref_path[]="/opt/usr/.nx500-eye-af";
static const char pref_temp[]="/opt/usr/.nx500-eye-af.new";

enum {
    write_only=1, create_file=0100, exclusive_file=0200,
    nonblock_io=04000, directory_only=040000, no_follow=0100000, close_exec=02000000
};
static int (*const pref_open)(const char *,int,int)=(void *)0xadb10;
static int (*const pref_close)(int)=(void *)0xabf8c;
static int (*const pref_read)(int,void *,word)=(void *)0xae7a0;
static int (*const pref_write)(int,const void *,word)=(void *)0xab8cc;
static int (*const pref_sync)(int)=(void *)0xae620;
static int (*const pref_unlink)(const char *)=(void *)0xadbb8;

static int pref_publish(const char *path,const char *temporary)
{
    /* ARM EABI rename(2), absent from this application's PLT. */
    register long r0 __asm__("r0")=(long)temporary;
    register long r1 __asm__("r1")=(long)path;
    register long r7 __asm__("r7")=38;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r7) : "memory", "cc");
    return r0==0;
}

static int read_preference(const char *path,unsigned limit)
{
    int fd=pref_open(path,no_follow|close_exec|nonblock_io,0);
    if (fd<0)
        return 0;
    char value[3];
    int bytes=pref_read(fd,value,sizeof value);
    int closed=pref_close(fd);
    return !closed && bytes==2 && value[1]=='\n' &&
           (unsigned)(value[0]-'0')<limit ? value[0]-'0' : 0;
}
static int eye_preference(void) { return read_preference(pref_path,focus_mode_count); }

/* 0 = previous setting retained, 1 = committed, 2 = committed but directory sync failed. */
static int write_preference(int mode,const char *path,const char *temporary)
{
    int directory=pref_open(pref_dir,directory_only|no_follow|close_exec,0);
    if (directory<0)
        return 0;
    int result=0;
    pref_unlink(temporary); /* A previous process can leave its unpublished temporary file. */
    int fd=pref_open(temporary,write_only|create_file|exclusive_file|no_follow|close_exec,0600);
    if (fd>=0) {
        const char value[]={(char)('0'+mode),'\n'};
        int written=pref_write(fd,value,sizeof value)==sizeof value && !pref_sync(fd);
        int closed=pref_close(fd);
        if (written && !closed && pref_publish(path,temporary)) {
            result=pref_sync(directory)?2:1;
        } else {
            pref_unlink(temporary);
        }
    }
    pref_close(directory);
    return result;
}
static int record_preference(int mode) { return write_preference(mode,pref_path,pref_temp); }
