/* SPDX-License-Identifier: AGPL-3.0-only */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "oem_contract.h"
#include "focus_mode.h"

typedef int (*face_fn)(void *, unsigned char *, int, int, int, int);
typedef int (*find_fn)(uint8_t *, int, int, int, int);
typedef int (*scan_fn)(void *, void *, void *, bool);
typedef void (*enroll_fn)(int, int, int, int, int, int);
typedef int (*meter_fn)(void *, unsigned char *, int, int, unsigned char *);
typedef void (*select_fn)(void *, int, int, unsigned char *);
typedef int (*get_fn)(int);

int portrait_run(void *, unsigned char *, int, int, int, int);
int portrait_find(uint8_t *, int, int, int, int);
int portrait_scan(void *, void *, void *, bool);
void portrait_bind_model(face_fn, get_fn, meter_fn, meter_fn, select_fn);
void portrait_bind_search(find_fn, scan_fn, enroll_fn, bool (*)(uintptr_t));

static const char capture_path[]="/usr/lib/libcapture-fw-prod.so";
static const char face_path[]="/usr/lib/libface.so";
static const char app_path[]="/usr/apps/com.samsung.di-camera-app/bin/di-camera-app";
static const char status_path[]="/tmp/nx500-portrait6-135.status";
enum {
    gui_state=0x4b17e0, rvf_state=0x4a4bcc,
    preview_object=0x4c7838, preview_vtable=0x3fbc78
};

struct attachment {
    uintptr_t *slot;
    uintptr_t original, lazy, adapter;
};
static struct attachment imports[4];
static uintptr_t capture_resume, face_base;
static face_fn stock_face;
static int selected, processing, reported;
static bool video_flag_verified;

/* The serialized producer reads OEM cached D/R/U/L only during still preview.
 * Use it as a hint, never rotate a published box from a sensor event. */
static bool pose_verified;
static int pose_code,pose_candidate;
static unsigned pose_votes;
int nxl_direction(void){return pose_code-1;}
void nxl_sample_direction(int enabled)
{
    int v=enabled && pose_verified ? ((int (*)(bool))0x1d1184)(false) : 0;
    if(v<1 || v>4){pose_code=pose_candidate=0;pose_votes=0;return;}
    if(!pose_code)pose_code=v;
    if(v!=pose_candidate){pose_candidate=v;pose_votes=1;}
    else if(pose_votes<2 && ++pose_votes==2)pose_code=v;
}

int bird_start(void);
void bird_invalidate(void);
_Thread_local int nxl_movie;

static void status(const char *message)
{
    char path[]="/tmp/nx500-portrait6-135.status.XXXXXX";
    int fd=mkstemp(path);
    if (fd<0)
        return;
    size_t size=strlen(message);
    bool written=write(fd,message,size)==(ssize_t)size && write(fd,"\n",1)==1;
    if (close(fd) || !written || rename(path,status_path))
        unlink(path);
}

void portrait_progress(const char *message)
{
    int mode=__atomic_load_n(&selected,__ATOMIC_ACQUIRE);
    if (focus_is_eye(mode) && !strcmp(message,"ACTIVE") &&
        !(__atomic_fetch_or(&reported,2,__ATOMIC_ACQ_REL)&2)) {
        status("EYE_PUBLISHED");
    } else if (mode!=focus_stock && !strcmp(message,"YUNET_FACE_USED") &&
               !__atomic_fetch_or(&reported,1,__ATOMIC_ACQ_REL)) {
        status(focus_is_animal(mode)?"ANIMAL_PUBLISHED":focus_is_wildlife(mode)?"BIRD_PUBLISHED":"YUNET_FACE_USED");
    }
}

static bool phase_is_clear(void)
{
    int fd=open("/sys/power/bootmode",O_RDONLY|O_CLOEXEC);
    char value[8]={0};
    if (fd<0)
        return false;
    ssize_t n=read(fd,value,sizeof value-1);
    close(fd);
    if (n<1 || (value[0]!='2' && value[0]!='3') || (n>1 && value[1]!='\n'))
        return false;
    if (!access("/opt/etc/.hib_capturing",F_OK))
        return false;
    fd=open("/sys/class/extcon/USB/state",O_RDONLY|O_CLOEXEC);
    if (fd<0)
        return false;
    n=read(fd,value,sizeof value-1);
    close(fd);
    if (n<1 || value[0]!='0' || (n>1 && value[1]!='\n'))
        return false;
    FILE *swaps=fopen("/proc/swaps","r");
    if (!swaps)
        return false;
    char line[256];
    bool clear=fgets(line,sizeof line,swaps) && !strncmp(line,"Filename",8);
    while (clear && fgets(line,sizeof line,swaps))
        clear=strncmp(line,"/dev/mmcblk0p9",14)!=0;
    bool success=clear && !ferror(swaps);
    fclose(swaps);
    return success;
}

static bool mapped(uintptr_t at, size_t bytes, const char *need, const char *file, uintptr_t offset)
{
    FILE *maps=fopen("/proc/self/maps","r");
    if (!maps)
        return false;
    char line[512], perms[5], name[320];
    unsigned long start,end,origin;
    bool match=false;
    while (fgets(line,sizeof line,maps)) {
        int count=sscanf(line,"%lx-%lx %4s %lx %*s %*s %319s",&start,&end,perms,&origin,name);
        if (count<4 ||
            at<start || at>=end || bytes>end-at)
            continue;
        /* Linux 3.5 may merge the executable's zero-filled BSS with its brk VMA.
         * Accept the named heap only at the known BSS page, with its full ELF extent. */
        match=!strcmp(perms,need) && (file ? count==5 && !strcmp(name,file) && at-start+origin==offset &&
              !strstr(line," (deleted)") : start==0x49e000 && end>=0x5bc638 && !origin &&
              (count==4 || !strcmp(name,"[heap]")));
        break;
    }
    fclose(maps);
    return match;
}

static uintptr_t verified_symbol(void *handle, const char *name, const char *path,
                                 uintptr_t address, const unsigned char code[16])
{
    void *symbol=dlsym(handle,name);
    Dl_info info;
    if (!symbol || !dladdr(symbol,&info) || strcmp(info.dli_fname,path) ||
        (uintptr_t)symbol!=(uintptr_t)info.dli_fbase+address ||
        !mapped((uintptr_t)symbol,16,"r-xp",path,address) || memcmp(symbol,code,16))
        return 0;
    return (uintptr_t)symbol;
}

static bool ready_imports(void)
{
    for (size_t i=0; i<sizeof imports/sizeof *imports; ++i)
        if (!imports[i].slot || __atomic_load_n(imports[i].slot,__ATOMIC_ACQUIRE)!=imports[i].adapter)
            return false;
    return true;
}

static bool tracking_call(uintptr_t caller)
{
    for (unsigned i=0; i<sizeof oem_tracking_calls/sizeof *oem_tracking_calls; ++i)
        if (caller==face_base+oem_tracking_calls[i].at+4)
            return true;
    return false;
}

bool portrait_enabled(void)
{
    /* The OEM CAPPGUIPreviewState singleton is distinct from the remote viewfinder. */
    return __atomic_load_n(&selected,__ATOMIC_ACQUIRE) && ready_imports() &&
           *(const volatile uint32_t *)gui_state==preview_object &&
           *(const volatile uint32_t *)preview_object==preview_vtable &&
           *(const volatile uint32_t *)rvf_state==0;
}

int portrait_mode(void)
{
    return __atomic_load_n(&selected,__ATOMIC_ACQUIRE);
}

bool portrait_eye_enabled(void)
{
    return focus_is_eye(portrait_mode());
}

/* The stock caller establishes the function ABI and the lifetime of the frame. */
__attribute__((noinline))
static int face_adapter(void *owner, unsigned char *data, int w, int h, int tracking, int orientation)
{
    if ((uintptr_t)__builtin_return_address(0)!=capture_resume || !owner ||
        __atomic_exchange_n(&processing,1,__ATOMIC_ACQUIRE))
        return stock_face(owner,data,w,h,tracking,orientation);
    /* This preview class owns movie events as well. Never start a
     * second producer or override manual focus or incompatible frames. */
    nxl_movie=video_flag_verified ? *(volatile const uint8_t *)0x5bc190 : -1;
    int result=portrait_run(owner,data,w,h,tracking,orientation);
    __atomic_store_n(&processing,0,__ATOMIC_RELEASE);
    return result;
}

/* Bind the ordinary, already-loaded OEM libraries by handle. All target slots must be
 * writable data and must contain either the original resolved target or the verified
 * OEM lazy resolver. While installing, every adapter still forwards to its OEM entry. */
static bool attach(void)
{
    char exe[sizeof app_path+8];
    ssize_t n=readlink("/proc/self/exe",exe,sizeof exe);
    if (n!=(ssize_t)sizeof app_path-1 || memcmp(exe,app_path,sizeof app_path-1) ||
        !mapped(0x1ff988,16,"r-xp",app_path,0x1f7988) ||
        memcmp((const void *)0x1ff988,oem_ui_get,16) ||
        !mapped(gui_state,4,"rw-p",NULL,0) ||
        !mapped(preview_object,4,"rw-p",NULL,0) ||
        !mapped(rvf_state,4,"rw-p",NULL,0) ||
        !mapped(0x2e7fa8,16,"r-xp",app_path,0x2dffa8) ||
        memcmp((const void *)0x2e7fa8,oem_preview_factory,16) ||
        !mapped(0x2e8020,8,"r-xp",app_path,0x2e0020) ||
        *(const uint32_t *)0x2e8020!=preview_object || *(const uint32_t *)0x2e8024!=preview_vtable ||
        !mapped(0x303e54,16,"r-xp",app_path,0x2fbe54) ||
        memcmp((const void *)0x303e54,oem_view_get,16))
        return false;
    void *ch=dlopen(capture_path,RTLD_NOW|RTLD_NOLOAD);
    void *fh=dlopen(face_path,RTLD_NOW|RTLD_NOLOAD);
    bool ok=false;
    if (!ch || !fh)
        goto done;
    uintptr_t face=verified_symbol(ch,"_ZN20CFaceDetection_Linux13FaceDetectionEPhiiii",capture_path,0x9cf5c,oem_capture_face);
    uintptr_t find=verified_symbol(fh,"_Z16sdic_fd_find_runPhiiii",face_path,0x413e0,oem_face_find);
    uintptr_t scan=verified_symbol(fh,"_Z12sdic_fd_scanP7PYRAMIDP13DETECTOR_INFOP7SMyRectb",face_path,0x4017c,oem_face_scan);
    uintptr_t enroll=verified_symbol(fh,"_Z14sdic_fd_enrolliiiiii",face_path,0x3d5cc,oem_face_enroll);
    uintptr_t luma=verified_symbol(ch,"_ZN20CFaceDetection_Linux26CalcAverageYdataOfMainFaceEPhiiR13LIBIF_FD_INFO",
                                  capture_path,0x9db2c,oem_capture_luma);
    uintptr_t chroma=verified_symbol(ch,"_ZN20CFaceDetection_Linux28CalcAverageCbrdataOfMainFaceEPhiiR13LIBIF_FD_INFO",
                                    capture_path,0x9de08,oem_capture_chroma);
    uintptr_t select=verified_symbol(ch,"_ZN20CFaceDetection_Linux14SelectMainFaceEiiP13LIBIF_FD_INFO",
                                     capture_path,0x9eff0,oem_capture_select);
    if (!face || !find || !scan || !enroll || !luma || !chroma || !select)
        goto done;
    uintptr_t cb=face-0x9cf5c, fb=find-0x413e0;
    if (!mapped(fb+0x40604,0xa74,"r-xp",face_path,0x40604))
        goto done;
    for (unsigned i=0; i<sizeof oem_tracking_calls/sizeof *oem_tracking_calls; ++i)
        if (*(const uint32_t *)(fb+oem_tracking_calls[i].at)!=oem_tracking_calls[i].insn)
            goto done;
    if (!mapped(cb+0x9cab0,16,"r-xp",capture_path,0x9cab0) ||
        memcmp((const void *)(cb+0x9cab0),oem_capture_call,16) ||
        !mapped(cb+0x25648,16,"r-xp",capture_path,0x25648) ||
        memcmp((const void *)(cb+0x25648),oem_capture_resolver,16) ||
        !mapped(fb+0x3a3f4,16,"r-xp",face_path,0x3a3f4) ||
        memcmp((const void *)(fb+0x3a3f4),oem_face_resolver,16))
        goto done;

    struct attachment next[]={
        {(uintptr_t *)(fb+0xa7860),scan,fb+0x3a3f4,(uintptr_t)portrait_scan},
        {(uintptr_t *)(fb+0xa8e58),scan,0,(uintptr_t)portrait_scan},
        {(uintptr_t *)(fb+0xa77c8),find,fb+0x3a3f4,(uintptr_t)portrait_find},
        {(uintptr_t *)(cb+0xb10b0),face,cb+0x25648,(uintptr_t)face_adapter},
    };
    uintptr_t offsets[]={0x9f860,0xa0e58,0x9f7c8,0xb10b0};
    uintptr_t observed[sizeof next/sizeof *next];
    for (size_t i=0; i<sizeof next/sizeof *next; ++i) {
        if (!mapped((uintptr_t)next[i].slot,4,"rw-p",i==3?capture_path:face_path,offsets[i]))
            goto done;
        observed[i]=__atomic_load_n(next[i].slot,__ATOMIC_ACQUIRE);
        if (observed[i]!=next[i].original && observed[i]!=next[i].adapter &&
            (!next[i].lazy || observed[i]!=next[i].lazy))
            goto done;
    }
    /* Stays valid for the life of the camera process. Keep the first bindings immutable. */
    if (!stock_face) {
        static const unsigned char recording_getter[16]={
            0x90,0x3b,0x0b,0xe3,0x5b,0x30,0x40,0xe3,0x00,0x06,0xd3,0xe5,0x1e,0xff,0x2f,0xe1};
        video_flag_verified=mapped(0x356a2c,16,"r-xp",app_path,0x34ea2c) &&
            !memcmp((const void *)0x356a2c,recording_getter,16) &&
            mapped(0x5bc190,1,"rw-p",NULL,0);
        static const unsigned char rotate_code[]={0x10,0x40,0x2d,0xe9,0x0,0x40,0xa0,0xe1,0x0,0x0,0xa0,0xe3,0xd8,0x12,0x0,0xe3,0x3a,0x10,0x40,0xe3,0x62,0x72,0xfb,0xeb,0x1,0x30,0x40,0xe2,0x3,0x0,0x53,0xe3,0x3,0xf1,0x9f,0x97,0x3,0x0,0x0,0xea,0xdc,0x11,0x1d,0x0,0xc4,0x11,0x1d,0x0,0xcc,0x11,0x1d,0x0,0xd4,0x11,0x1d,0x0,0x0,0x30,0xa0,0xe3,0x6,0x0,0x0,0xea,0x2,0x30,0xa0,0xe3,0x4,0x0,0x0,0xea,0x3,0x30,0xa0,0xe3,0x2,0x0,0x0,0xea,0x4,0x30,0xa0,0xe3,0x0,0x0,0x0,0xea,0x1,0x30,0xa0,0xe3,0x0,0x0,0x54,0xe3,0x3,0x0,0xa0,0x1,0x10,0x80,0xbd,0xe8};
        pose_verified=mapped(0x1d1184,sizeof rotate_code,"r-xp",app_path,0x1c9184) &&
            !memcmp((const void *)0x1d1184,rotate_code,sizeof rotate_code) &&
            mapped(0x3a02d8,12,"r-xp",app_path,0x3982d8) &&
            !memcmp((const void *)0x3a02d8,"orientation",12);
        stock_face=(face_fn)face;
        capture_resume=cb+0x9cab8;
        face_base=fb;
        portrait_bind_model((face_fn)face,(get_fn)0x1ff988,(meter_fn)luma,(meter_fn)chroma,(select_fn)select);
        portrait_bind_search((find_fn)find,(scan_fn)scan,(enroll_fn)enroll,tracking_call);
        memcpy(imports,next,sizeof next);
        __atomic_thread_fence(__ATOMIC_RELEASE);
    } else {
        for (size_t i=0; i<sizeof next/sizeof *next; ++i)
            if (imports[i].slot!=next[i].slot || imports[i].original!=next[i].original)
                goto done;
    }
    for (size_t i=0; i<sizeof next/sizeof *next; ++i) {
        if (observed[i]!=next[i].adapter &&
            !__atomic_compare_exchange_n(next[i].slot,&observed[i],next[i].adapter,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            goto done;
    }
    ok=ready_imports();
done:
    if (fh) dlclose(fh);
    if (ch) dlclose(ch);
    return ok;
}

__attribute__((visibility("default"))) int nx500_portrait6_set_mode(int mode)
{
    if ((unsigned)mode>=focus_mode_count)
        return 0;
    if (mode==__atomic_load_n(&selected,__ATOMIC_ACQUIRE) && mode!=focus_stock && ready_imports())
        return 1;
    if (mode==focus_stock) {
        __atomic_store_n(&selected,0,__ATOMIC_RELEASE);
        bird_invalidate();
        status("DISABLED");
        return 1;
    }
    if (!phase_is_clear()) {
        status("NOT_READY");
        return 0;
    }
    if (!attach()) {
        status("BINDING_REJECTED");
        return 0;
    }
    if(focus_is_wildlife(mode) && (!video_flag_verified || !bird_start())){
        status("BIRD_UNAVAILABLE");
        return 0;
    }
    bird_invalidate();
    __atomic_store_n(&reported,0,__ATOMIC_RELEASE);
    status(focus_is_animal(mode)?"ANIMAL_READY":focus_is_wildlife(mode)?"BIRD_READY":mode==focus_yunet_face?"YUNET_FACE_READY":"PORTRAIT6_READY");
    __atomic_store_n(&selected,mode,__ATOMIC_RELEASE);
    return 1;
}
