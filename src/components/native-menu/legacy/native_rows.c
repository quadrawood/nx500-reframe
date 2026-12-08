/* Settings and native menu tables for the NX500 1.12 application. */
#include "camera_settings.h"

typedef unsigned int word;
#define EXPORT __attribute__((visibility("default")))
struct row { word title, icon, domain, count, children, extra[4]; };
_Static_assert(sizeof(struct row)==36, "NX500 menu ABI");

enum { camera_no_lens=0x9d0, silent_shutter=0x9d8, movie_size=0x109, new_size=13 };
struct settings_layout {
    struct row settings[26], options[4], movie[13];
    int silent;
    word signature;
    void (*commit)(word, int, struct settings_layout *);
    int silent_busy;
    int silent_requested;
    struct row movie_pal[13], movie_ntsc[13];
    int silent_from_focus;
    int silent_applied;
    int silent_focus_attempted;
};
_Static_assert(__builtin_offsetof(struct settings_layout, silent)==0x60c, "menu getter ABI");
_Static_assert(__builtin_offsetof(struct settings_layout, signature)==0x610, "menu signature ABI");
_Static_assert(__builtin_offsetof(struct settings_layout, commit)==0x614, "menu commit ABI");
_Static_assert(__builtin_offsetof(struct settings_layout, movie_pal)==0x620, "PAL submenu ABI");
_Static_assert(__builtin_offsetof(struct settings_layout, movie_ntsc)==0x7f4, "NTSC submenu ABI");

static const char no_lens_title[]="无镜头释放";
static const char silent_title[]="静音快门";
static const char size_title[]="2560 × 1440 (2.5K)";
static const char size_pal_title[]="2560 × 1440 (2.5K 25p)";
static const char size_ntsc_title[]="2560 × 1440 (2.5K 30p)";
static const char off_title[]="PICT_SETTINGS_FILE_NAME_OFF";
static const char on_title[]="PICT_SETTINGS_FILE_NAME_ON";

struct nx500_ui_api {
    int (*get)(word);
    void (*set)(word, int);
    int (*save)(word);
};
__attribute__((visibility("hidden")))
int nx500_apply_no_lens(const struct nx500_ui_api *, int);

static int saved_shutter(void)
{
    int (*file_exists)(const char *,int)=(void *)0xac0e8;
    return file_exists(NX500_SHUTTER_FILE,0)==0;
}

static int save_shutter(int enabled)
{
    if (saved_shutter()==enabled)
        return 0;
    int (*open_file)(const char *,int,...)=(void *)0xadb10;
    int (*close_file)(int)=(void *)0xabf8c;
    if (!enabled) {
        int (*remove_file)(const char *)=(void *)0xadbb8;
        if (remove_file(NX500_SHUTTER_FILE)<0)
            return -1;
    } else {
        int fd=open_file(NX500_SHUTTER_FILE,1|0x40|0x80,0600); /* write, create, exclusive */
        if (fd<0)
            return -1;
        close_file(fd);
    }
    int dir=open_file("/opt/usr",0);
    if (dir>=0) {
        int (*sync_file)(int)=(void *)0xae620;
        sync_file(dir);
        close_file(dir);
    }
    return 0;
}

static int set_shutter(int enabled)
{
    int (*execute)(const char *)=(void *)0xadd08;
    const char *command=enabled
        ? "exec /usr/bin/st cap capdtm setusr ADJUSTSHUTTERTYPE 0x750001"
        : "exec /usr/bin/st cap capdtm setusr ADJUSTSHUTTERTYPE 0x750000";
    /* st owns its message-bus connection in a short-lived process. */
    return execute(command);
}

static void *switch_shutter(void *request)
{
    struct settings_layout *layout=request;
    const int enabled=layout->silent_requested;
    const int previous=__atomic_load_n(&layout->silent_applied,__ATOMIC_ACQUIRE);
    const int from_focus=layout->silent_from_focus;
    int result=previous==enabled ? 0 : set_shutter(enabled);
    if (result!=0 && from_focus) {
        int (*pause)(word)=(void *)0xae83c;
        pause(200000);
        result=set_shutter(enabled);
    }
    if (result==0) {
        if (from_focus || save_shutter(enabled)==0) {
            __atomic_store_n(&layout->silent_applied,enabled,__ATOMIC_RELEASE);
            __atomic_store_n(&layout->silent,enabled,__ATOMIC_RELEASE);
        } else if (previous!=enabled && set_shutter(previous)!=0) {
            __atomic_store_n(&layout->silent_applied,enabled,__ATOMIC_RELEASE);
        }
    }
    __atomic_store_n(&layout->silent_busy,0,__ATOMIC_RELEASE);
    return 0;
}

static void request_shutter(struct settings_layout *layout, int value, int from_focus)
{
    if (from_focus &&
        (layout->silent_focus_attempted ||
         !__atomic_load_n(&layout->silent,__ATOMIC_ACQUIRE) ||
         __atomic_load_n(&layout->silent_applied,__ATOMIC_ACQUIRE)))
        return;
    if (__atomic_exchange_n(&layout->silent_busy,1,__ATOMIC_ACQUIRE)!=0)
        return;
    if (!from_focus && __atomic_load_n(&layout->silent_applied,__ATOMIC_ACQUIRE)==value &&
        saved_shutter()==value) {
        __atomic_store_n(&layout->silent_busy,0,__ATOMIC_RELEASE);
        return;
    }
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
    layout->silent_requested=value;
    layout->silent_from_focus=from_focus;
    if (create(&thread,0,switch_shutter,layout)==0) {
        if (from_focus)
            layout->silent_focus_attempted=1;
        detach(thread);
    } else {
        __atomic_store_n(&layout->silent_busy,0,__ATOMIC_RELEASE);
    }
}

static void commit_setting(word key, int value, struct settings_layout *layout)
{
    if (key==silent_shutter && value==2) {
        request_shutter(layout,1,1);
        return;
    }
    if ((word)value>1)
        return;
    if (key==camera_no_lens) {
        const struct nx500_ui_api stock={(void *)0x1ff988,(void *)0x1ffaec,(void *)0xac25c};
        nx500_apply_no_lens(&stock,value);
        return;
    }
    if (key==silent_shutter)
        request_shutter(layout,value,0);
}

static void copy_rows(struct row *dst, const struct row *src, word count)
{
    for (word i=0; i<count; ++i) {
        const word *source=(const word *)&src[i];
        word *target=(word *)&dst[i];
        for (word j=0; j<sizeof(*src)/sizeof(word); ++j)
            target[j]=source[j];
    }
}

static void extend_movie(struct row *dst, const struct row *src, const char *label)
{
    copy_rows(dst,src,12);
    copy_rows(dst+12,src+1,1);
    dst[12].title=(word)label;
    dst[12].count=new_size;
}

static int paired_code_is_present(void)
{
    static const struct { word address, instruction; } sites[] = {
        {0x1b9024, 0xe28fc001}, {0x1b9028, 0xe12fff1c},
        {0x1d9954, 0xe350000d}, {0x1d9958, 0x0a00000e},
        {0x1ff988, 0xe30039d8}, {0x1ff98c, 0xe1500003},
        {0x1ffb70, 0xe3c03008}, {0x1ffc50, 0xe3c03008},
        {0x1b9d7c, 0xe28fc001}, {0x1b9d80, 0xe12fff1c},
        {0x27ae8c, 0xe28fc001}, {0x27ae90, 0xe12fff1c},
    };
    for (word i=0; i<sizeof(sites)/sizeof(*sites); ++i)
        if (*(const volatile word *)sites[i].address != sites[i].instruction)
            return 0;
    return 1;
}

EXPORT int nx500_install_native_rows(void)
{
    /* Fast start can supply stock pages alongside the upgraded file. */
    if (!paired_code_is_present())
        return -3;

    struct row *const first=(void *)0x47cf78;
    struct row *const last=(void *)0x47dc20;
    struct row *const settings=(void *)0x53c448;
    struct row *const movie=(void *)0x47ebd4;
    struct row *const movie_pal=(void *)0x48c81c;
    struct row *const movie_ntsc=(void *)0x48c9cc;
    struct row *const pal_parent=(void *)0x4896e0;
    struct row *const ntsc_parent=(void *)0x4878d8;
    struct row *const parents[]={(void *)0x53b0e0,(void *)0x53b248,(void *)0x53b3b0};
    word settings_matches=0;
    for (struct row *p=first; p<last; ++p)
        settings_matches += p->children==(word)settings && p->count==24;
    if (settings_matches==0)
        return 1;
    if (settings_matches!=27)
        return -1;
    for (word i=0;i<3;++i)
        if (parents[i]->domain!=movie_size || parents[i]->count!=12 || parents[i]->children!=(word)movie)
            return -1;
    if (pal_parent->domain!=movie_size || pal_parent->count!=12 ||
        pal_parent->children!=(word)movie_pal || ntsc_parent->domain!=movie_size ||
        ntsc_parent->count!=12 || ntsc_parent->children!=(word)movie_ntsc)
        return -1;

    struct row *(*allocate)(word)=(void *)0xac394;
    struct settings_layout *layout=(void *)allocate(sizeof(*layout));
    if (!layout)
        return -2;
    struct row *storage=layout->settings, *options=layout->options, *video=layout->movie;
    copy_rows(storage,settings,24);
    extend_movie(video,movie,size_title);
    extend_movie(layout->movie_pal,movie_pal,size_pal_title);
    extend_movie(layout->movie_ntsc,movie_ntsc,size_ntsc_title);
    storage[24]=(struct row){(word)no_lens_title,0,camera_no_lens,2,(word)options,{0}};
    options[0]=(struct row){(word)off_title,0,camera_no_lens,0,0,{0}};
    options[1]=(struct row){(word)on_title,0,camera_no_lens,1,0,{0}};
    storage[25]=(struct row){(word)silent_title,0,silent_shutter,2,(word)(options+2),{0}};
    options[2]=(struct row){(word)off_title,0,silent_shutter,0,0,{0}};
    options[3]=(struct row){(word)on_title,0,silent_shutter,1,0,{0}};
    layout->silent=saved_shutter();
    layout->signature=0x4e583230;
    layout->commit=commit_setting;
    layout->silent_busy=0;
    layout->silent_requested=0;
    layout->silent_from_focus=0;
    layout->silent_applied=0;
    layout->silent_focus_attempted=0;

    for (struct row *p=first; p<last; ++p) {
        if (p->children==(word)settings && p->count==24) {
            p->children=(word)storage;
            p->count=26;
        }
    }
    for (word i=0;i<3;++i) {
        parents[i]->children=(word)video;
        parents[i]->count=13;
    }
    pal_parent->children=(word)layout->movie_pal;
    pal_parent->count=13;
    ntsc_parent->children=(word)layout->movie_ntsc;
    ntsc_parent->count=13;
    return 0;
}
