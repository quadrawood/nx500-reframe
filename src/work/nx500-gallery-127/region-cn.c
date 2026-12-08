/* Persist only the two-letter NX500 WLAN region on the live /opt volume. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/xattr.h>
#include <unistd.h>

#define REGION "wl-regdom.conf"
#define BACKUP REGION ".nx500-126.dk"
#define CONFIG "/opt/etc/"

static int fail(const char *reason)
{
    puts(reason);
    return 1;
}

static int expected_mount(void)
{
    FILE *mounts=fopen("/proc/mounts","r");
    if (!mounts)
        return 0;
    char line[1024], device[128], mount[128], type[32], options[128];
    const char prefix[]="/dev/mmcblk0p";
    int count=0, valid=0;
    while (fgets(line,sizeof line,mounts)) {
        if (sscanf(line,"%127s %127s %31s %127s",device,mount,type,options)!=4 ||
                strcmp(mount,"/opt"))
            continue;
        ++count;
        const char *part=device+sizeof prefix-1;
        valid=!strncmp(device,prefix,sizeof prefix-1) && *part &&
              strspn(part,"0123456789")==strlen(part) &&
              !strcmp(type,"ext4") && (!strcmp(options,"rw") || !strncmp(options,"rw,",3));
    }
    return fclose(mounts)==0 && count==1 && valid;
}

static int idle_wifi(void)
{
    FILE *modules=fopen("/proc/modules","r");
    if (!modules)
        return 0;
    char line[1024], name[32];
    int idle=1;
    while (fgets(line,sizeof line,modules)) {
        if (sscanf(line,"%31s",name)==1 &&
                (!strcmp(name,"sd8xxx") || !strcmp(name,"mlan") || !strcmp(name,"cfg80211")))
            idle=0;
    }
    if (ferror(modules))
        idle=0;
    return fclose(modules)==0 && idle;
}

static int read_region(int file, struct stat *st, char bytes[5])
{
    if (file<0 || fstat(file,st) || !S_ISREG(st->st_mode) || st->st_size<2 || st->st_size>4)
        return 0;
    if (pread(file,bytes,5,0)!=st->st_size ||
            (memcmp(bytes,"DK",2) && memcmp(bytes,"CN",2)))
        return 0;
    return st->st_size==2 || (st->st_size==3 && bytes[2]=='\n') ||
           (st->st_size==4 && bytes[2]=='\r' && bytes[3]=='\n');
}

static int copy_attributes(int from,int to)
{
    char names[2048], value[4096], current[4096];
    ssize_t size=flistxattr(from,names,sizeof names);
    if (size<0)
        return 0;
    for (ssize_t offset=0; offset<size;) {
        const char *name=names+offset;
        offset+=(ssize_t)strlen(name)+1;
        ssize_t len=fgetxattr(from,name,value,sizeof value);
        if (len<0)
            return 0;
        if (fgetxattr(to,name,current,sizeof current)==len && !memcmp(current,value,(size_t)len))
            continue;
        if (fsetxattr(to,name,value,(size_t)len,0))
            return 0;
    }
    return 1;
}

int main(int argc,char **argv)
{
    if (argc!=2 || (strcmp(argv[1],"--apply") && strcmp(argv[1],"--restore")))
        return fail("REGION_BAD_COMMAND");
    const int restore=!strcmp(argv[1],"--restore");
    const char *want=restore?"DK":"CN";
    if (!expected_mount())
        return fail("REGION_OPT_NOT_MOUNTED_RW");
    int dir=open(CONFIG,O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    struct stat opt, parent, current, saved;
    if (dir<0 || lstat("/opt",&opt) || !S_ISDIR(opt.st_mode) ||
            fstat(dir,&parent) || parent.st_dev!=opt.st_dev || lstat("/opt/etc",&parent) ||
            !S_ISDIR(parent.st_mode) || parent.st_dev!=opt.st_dev)
        return fail("REGION_OPT_PATH_UNAVAILABLE");
    int live=openat(dir,REGION,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    char bytes[5], backup[5];
    if (!read_region(live,&current,bytes) || !current.st_nlink ||
            current.st_uid!=0 || (current.st_mode&0022))
        return fail("REGION_ORIGINAL_UNRECOGNIZED");
    if (!memcmp(bytes,want,2)) {
        puts(restore?"REGION_ALREADY_DK":"REGION_ALREADY_CN");
        return 0;
    }
    if (flock(live,LOCK_EX|LOCK_NB) || !idle_wifi())
        return fail("REGION_WIFI_BUSY");
    struct stat named;
    if (fstatat(dir,REGION,&named,AT_SYMLINK_NOFOLLOW) ||
            named.st_dev!=current.st_dev || named.st_ino!=current.st_ino)
        return fail("REGION_CONFIG_CHANGED");

    if (!restore && linkat(dir,REGION,dir,BACKUP,0) && errno!=EEXIST)
        return fail("REGION_BACKUP_FAILED");
    int original=openat(dir,BACKUP,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (!read_region(original,&saved,backup) || memcmp(backup,"DK",2) ||
            saved.st_uid!=0 || (saved.st_mode&0022) ||
            (!restore && (current.st_size!=saved.st_size ||
                         memcmp(bytes,backup,(size_t)saved.st_size))))
        return fail("REGION_BACKUP_UNRECOGNIZED");
    if (fsync(dir))
        return fail("REGION_BACKUP_SYNC_FAILED");

    char path[]=CONFIG ".nx500-region.XXXXXX";
    int staged=mkstemp(path);
    if (staged<0)
        return fail("REGION_STAGE_FAILED");
    const char *temp=path+sizeof CONFIG-1;
    memcpy(backup,want,2);
    int ok=write(staged,backup,(size_t)saved.st_size)==saved.st_size &&
           !fchown(staged,saved.st_uid,saved.st_gid) &&
           !fchmod(staged,saved.st_mode&07777) &&
           copy_attributes(original,staged) && !fsync(staged);
    if (close(staged))
        ok=0;
    if (!ok || !idle_wifi() || fstatat(dir,REGION,&named,AT_SYMLINK_NOFOLLOW) ||
            named.st_dev!=current.st_dev || named.st_ino!=current.st_ino ||
            renameat(dir,temp,dir,REGION)) {
        unlinkat(dir,temp,0);
        return fail("REGION_REPLACE_FAILED");
    }
    if (fsync(dir))
        return fail("REGION_REPLACED_SYNC_UNCONFIRMED");
    int checked=openat(dir,REGION,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if (!read_region(checked,&named,bytes) || named.st_size!=saved.st_size ||
            memcmp(bytes,backup,(size_t)saved.st_size))
        return fail("REGION_READBACK_FAILED");
    puts(restore?"REGION_RESTORED_DK":"REGION_APPLIED_CN");
    return 0;
}
