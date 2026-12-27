/* Extend the NX500 1.27 native menu; obtain all AF entry points before enabling. */
typedef unsigned int word;
struct row { word title, icon, domain, count, children, extra[4]; };
_Static_assert(sizeof(struct row) == 36, "NX500 menu ABI");
#define NX500_ROW_DEFINED
#include "lut_switch.h"
int nx500_pw_backend_set(int);
#ifndef NX500_CAP_PROBE
#define NX500_CAP_PROBE 0
#endif
#if NX500_CAP_PROBE
void *nx500_cap_probe_run(void *);
#endif
enum { gallery_key=0x9c0, portrait_key=0x9c1, silent_key=0x9d8, config_key=0x9c3, base_size=0x9cc, callback_offset=0x614 };
static const char config_title[]="配置管理";
static const char gallery_title[]="无线相簿";
static const char return_label[]="返回";
static const char gallery_open[]="打开无线相簿";
static const char eye_title[]="主体识别对焦";
#include "focus_mode.h"
static const int choice_mode[]={focus_stock,focus_yunet_face,focus_yunet_left_eye,focus_yunet_right_eye,focus_yunet_bird,focus_bird_head,focus_animal,focus_animal_head};
static const char *const eye_action[focus_mode_count]={
    [focus_stock]="原厂人脸",
    [focus_yunet_face]="新人脸",
    [focus_yunet_left_eye]="左眼",
    [focus_yunet_right_eye]="右眼",
    [focus_yunet_bird]="鸟类",
    [focus_bird_head]="鸟头",
    [focus_animal]="动物",
    [focus_animal_head]="动物头"
};
static const int selected_index[]={0,2,1,4,5,6,7,3};
#include "menu128_contract.h"
#include "eye_preference.h"

struct extension {
    word base[base_size/4];
    struct row album[2], eye[focus_mode_count][focus_mode_count];
    struct row config[3];
    int config_busy, config_request;
    int silent_busy, silent_queued;
    word silent_last_check, silent_preferred;
    void (*base_commit)(word, int, void *);
    int gallery_busy;
    int mode;
    int (*set_eye)(int);
    int eye_busy;
    int request;
    struct lut_switch lut;
#if NX500_CAP_ASYNC
    int lut_busy;
#if NX500_CAP_RECONCILE
    int lut_restore;
#endif
#endif
#if NX500_CAP_PROBE
    struct row cap[2];
    int cap_busy;
#endif
};
static struct extension *published;
#include "silent_shutter.h"
enum eye_stage {
    eye_idle, eye_confirmed, eye_dispatch_rejected, eye_thread_failed,
    eye_loader_rejected, eye_open_failed, eye_symbol_failed,
    eye_set_entered, eye_set_rejected, eye_enabled, eye_disabled, eye_preference_failed
};
static volatile word eye_trace[2]; /* Confirmation count and the last completed step. */
static volatile char eye_loader_error[128] __attribute__((aligned(4)));
static volatile word eye_preference_result; /* Most recent disk commit result. */

struct link_map { word bias; const char *name; void *dynamic; struct link_map *next, *previous; };
struct loader_debug { int version; struct link_map *map; word breakpoint; int state; word loader_bias; };
int nx500_load_native_rows(const void *, const char *);

static struct loader_debug *debugger(void)
{
    return *(struct loader_debug *volatile *)0x448a58;
}

static void record_loader_error(word bias)
{
    if (*(const word *)(bias+0xe60)!=0xe59f0218)
        return;
    const char *(*error)(void)=(void *)(bias+0xe60);
    const char *message=error();
    if (!message)
        return;
    unsigned i=0;
    for (;i<sizeof eye_loader_error-1 && message[i];++i)
        eye_loader_error[i]=message[i];
    eye_loader_error[i]=0;
}

static int (*open_portrait(void))(int)
{
    struct loader_debug *debug=debugger();
    int (*compare)(const char *,const char *)=(void *)0xae290;
    eye_loader_error[0]=0;
    eye_trace[1]=eye_loader_rejected;
    if (!debug || debug->version!=1 || debug->state!=0)
        return 0;
    const struct link_map *map=debug->map;
    for (unsigned i=0; map && i<192; ++i,map=map->next) {
        const char *name=map->name;
        if (!name || (compare(name,"/lib/libdl-2.13.so") && compare(name,"/lib/libdl.so.2")))
            continue;
        word bias=map->bias;
        if (!bias || (bias & 4095) || *(const word *)bias!=0x464c457f ||
            *(const word *)(bias+0xac8)!=0xe59f305c || *(const word *)(bias+0xbbc)!=0xe59f308c ||
            *(const word *)(bias+0xb5c)!=0xe92d4008)
            return 0;
        void *(*open)(const char *,int)=(void *)(bias+0xac8);
        void *(*resolve)(void *,const char *)=(void *)(bias+0xbbc);
        int (*close)(void *)=(void *)(bias+0xb5c);
        eye_trace[1]=eye_open_failed;
        void *handle=open("/usr/lib/nx500-gallery/portrait/nxl-portrait6.so",2);
        if (!handle) {
            record_loader_error(bias);
            return 0;
        }
        eye_trace[1]=eye_symbol_failed;
        int (*setting)(int)=resolve(handle,"nx500_portrait6_set_mode");
        if (!setting) {
            record_loader_error(bias);
            close(handle);
        }
        /* Once resolved, the owner stays mapped even through a disabled or partial install. */
        return setting;
    }
    return 0;
}

static int menu_code_level(void)
{
    int lut_ready=1, config_ready=1;
    for (word i=0; i<sizeof portrait_menu_guards/sizeof *portrait_menu_guards; ++i) {
        const word *guard=portrait_menu_guards[i];
        const word resident=*(const volatile word *)guard[0];
        if (resident==guard[3])
            continue;
        config_ready=0;
        if (resident==guard[2])
            continue;
        if (resident!=guard[1])
            return 0;
        lut_ready=0;
    }
    if (!lut_ready || !(NX500_LUT_MENU || NX500_CAP_PROBE))
        return 1;
    return config_ready && NX500_LUT_MENU ? 3 : 2;
}

static void *apply_config(void *opaque)
{
    struct extension *layout=opaque;
    struct row *rows=(struct row *)layout->base;
    int (*execute)(const char *)=(void *)0xadd08;
    const int save=layout->config_request==1;
    const int status=execute(save
        ? "exec /bin/sh /usr/lib/nx500-gallery/nx500-menu-config.sh save >/tmp/nx500-menu-config.log 2>&1"
        : "exec /bin/sh /usr/lib/nx500-gallery/nx500-menu-config.sh restore >/tmp/nx500-menu-config.log 2>&1");
    const char *title=status ? "配置管理 · 操作失败" :
        save ? "配置管理 · 已保存" : "配置管理 · 已读取，请重启";
    __atomic_store_n(&rows[29].title,(word)title,__ATOMIC_RELEASE);
    __atomic_store_n(&layout->config_busy,0,__ATOMIC_RELEASE);
    return 0;
}

static void *open_gallery(void *opaque)
{
    struct extension *layout=opaque;
    int (*execute)(const char *)=(void *)0xadd08;
    execute("exec /usr/lib/nx500-gallery/open-gallery");
    __atomic_store_n(&layout->gallery_busy,0,__ATOMIC_RELEASE);
    return 0;
}

static void *apply_eye(void *opaque)
{
    struct extension *layout=opaque;
    int previous=__atomic_load_n(&layout->mode,__ATOMIC_ACQUIRE);
    int mode=layout->request>=0 ? layout->request : previous;
    if (mode!=focus_stock && !layout->set_eye)
        layout->set_eye=open_portrait();
    if (mode!=focus_stock && !layout->set_eye)
        goto done;

    eye_trace[1]=eye_set_entered;
    if (layout->set_eye && !layout->set_eye(mode)) {
        eye_trace[1]=eye_set_rejected;
        goto done;
    }
    if (mode!=previous) {
        eye_preference_result=record_preference(mode);
        if (!eye_preference_result) {
            if (layout->set_eye)
                layout->set_eye(previous);
            eye_trace[1]=eye_preference_failed;
            goto done;
        }
        struct row *row=&((struct row *)layout->base)[27];
        __atomic_store_n(&row->children,(word)layout->eye[selected_index[mode]],__ATOMIC_RELEASE);
        __atomic_store_n(&layout->mode,mode,__ATOMIC_RELEASE);
    }
    eye_trace[1]=mode!=focus_stock ? eye_enabled : eye_disabled;
done:
    __atomic_store_n(&layout->eye_busy,0,__ATOMIC_RELEASE);
    return 0;
}

static int gamma_transaction_active(void)
{
    int (*file_exists)(const char *,int)=(void *)0xac0e8;
    return file_exists("/tmp/nx-lut-lite/video-fullwidth.pending",0)==0 ||
           file_exists("/tmp/nx-lut-lite/clean-log-command.lock",0)==0;
}

static int metol_vlog_active(void)
{
    int (*file_exists)(const char *,int)=(void *)0xac0e8;
    return file_exists("/tmp/nx-lut-lite/clean-log.policy",0)==0;
}

static int queue_eye(struct extension *layout,int request)
{
    if (gamma_transaction_active())
        return 0;
    if (__atomic_exchange_n(&layout->eye_busy,1,__ATOMIC_ACQUIRE))
        return 0;
    layout->request=request;
    eye_trace[1]=eye_confirmed;
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
    if (create(&thread,0,apply_eye,layout)==0) {
        detach(thread);
        return 1;
    }
    eye_trace[1]=eye_thread_failed;
    __atomic_store_n(&layout->eye_busy,0,__ATOMIC_RELEASE);
    return 0;
}

#include "fn_subject_menu.h"

#if NX500_CAP_ASYNC
static const char lut_pref[]="/opt/usr/.nx500-pw-lut";
static const char lut_temp[]="/opt/usr/.nx500-pw-lut.new";
static void *apply_lut(void *opaque)
{
    struct extension *layout=opaque;
    struct row *row=&((struct row *)layout->base)[28];
#if NX500_CAP_RECONCILE
    if (layout->lut_restore && layout->lut.mode) {
        if (!layout->lut.set(1)) {
            (void)layout->lut.set(0);
            if (nx500_pw_update_display(0))
                nx500_lut_switch_reflect(&layout->lut,0);
        }
        __atomic_store_n(&row->children,layout->lut.parent.children,__ATOMIC_RELEASE);
    } else
#endif
    if (nx500_lut_switch_commit(&layout->lut,layout->lut.parent.children,1)>0) {
        __atomic_store_n(&row->children,layout->lut.parent.children,__ATOMIC_RELEASE);
        write_preference(layout->lut.mode,lut_pref,lut_temp);
    }
    __atomic_store_n(&layout->lut_busy,0,__ATOMIC_RELEASE);
    return 0;
}

static void queue_lut(struct extension *layout,int restore)
{
    if (gamma_transaction_active() || (restore && metol_vlog_active()))
        return;
    if (__atomic_exchange_n(&layout->lut_busy,1,__ATOMIC_ACQUIRE)) return;
#if NX500_CAP_RECONCILE
    layout->lut_restore=restore;
#else
    (void)restore;
#endif
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
    if (!create(&thread,0,apply_lut,layout)) detach(thread);
    else __atomic_store_n(&layout->lut_busy,0,__ATOMIC_RELEASE);
}
#endif

static void commit(word key, int value, void *opaque)
{
    struct extension *layout=opaque;
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
#if NX500_CAP_PROBE
    if (key==lut_key) {
        if (value!=1 || layout!=published || menu_code_level()<2 ||
            *(const volatile word *)0x534e80!=(word)layout->cap ||
            __atomic_exchange_n(&layout->cap_busy,1,__ATOMIC_ACQUIRE))
            return;
        if (create(&thread,0,nx500_cap_probe_run,&layout->cap_busy)==0)
            detach(thread);
        else
            __atomic_store_n(&layout->cap_busy,0,__ATOMIC_RELEASE);
        return;
    }
#endif
#if NX500_LUT_MENU
    if (key==lut_key) {
        if (layout!=published || menu_code_level()<2) return;
        const word visible=*(const volatile word *)0x534e80;
#if NX500_CAP_ASYNC
        struct row *row=&((struct row *)layout->base)[28];
        if (value==1 && visible==__atomic_load_n(&row->children,__ATOMIC_ACQUIRE))
            queue_lut(layout,0);
#else
        if (nx500_lut_switch_commit(&layout->lut,visible,(unsigned)value)>0)
            ((struct row *)layout->base)[28].children=layout->lut.parent.children;
#endif
        return;
    }
#endif
    if (key==silent_key) {
        if (layout==published) {
            if ((unsigned)value<=1)
                queue_silent(layout,value);
            else if (value==silent_restore) {
                request_silent_restore(layout);
            }
        }
        return;
    }
    if (key==config_key) {
        if (value<1 || value>2 || layout!=published || menu_code_level()!=3 ||
            *(const volatile word *)0x534e80!=(word)layout->config ||
            __atomic_exchange_n(&layout->config_busy,1,__ATOMIC_ACQUIRE))
            return;
        struct row *rows=(struct row *)layout->base;
        layout->config_request=value;
        __atomic_store_n(&rows[29].title,(word)"配置管理 · 处理中",__ATOMIC_RELEASE);
        if (create(&thread,0,apply_config,layout)==0)
            detach(thread);
        else {
            __atomic_store_n(&rows[29].title,(word)"配置管理 · 操作失败",__ATOMIC_RELEASE);
            __atomic_store_n(&layout->config_busy,0,__ATOMIC_RELEASE);
        }
        return;
    }
    if (key==portrait_key) {
        if ((unsigned)value>=focus_mode_count)
            return;
        ++eye_trace[0];
        if (layout!=published || !menu_code_level()) {
            eye_trace[1]=eye_dispatch_rejected;
            return;
        }
        /* Decode against the child table that produced this OEM confirmation. */
        word visible=*(const volatile word *)0x534e80;
        for (unsigned i=0;i<focus_mode_count;++i) {
            if (visible==(word)layout->eye[i]) {
                queue_eye(layout,choice_mode[(i+value)%focus_mode_count]);
                return;
            }
        }
        eye_trace[1]=eye_dispatch_rejected;
        return;
    }
    if (key!=gallery_key) {
        layout->base_commit(key,value,opaque);
        return;
    }
    if (value!=1 || __atomic_exchange_n(&layout->gallery_busy,1,__ATOMIC_ACQUIRE))
        return;
    if (create(&thread,0,open_gallery,layout)==0)
        detach(thread);
    else
        __atomic_store_n(&layout->gallery_busy,0,__ATOMIC_RELEASE);
}

__attribute__((visibility("default"))) int nx500_install_native_rows(void)
{
    struct row *const first=(void *)0x47cf78,*const last=(void *)0x47dc20;
    const struct row *canonical=(void *)0x47cfe4;
    const int level=menu_code_level();
    const word target_count=level==3 ? 30 : level==2 ? 29 : 28;
#if NX500_CAP_RECONCILE
    if (level>=2 && published && canonical->count==target_count && canonical->children==(word)published) {
        if (read_preference(lut_pref,2)) queue_lut(published,1);
        return 0;
    }
#endif
    if (canonical->count==24 && canonical->children!=0x53c448) {
        word layout=(word)published;
        if (!layout || canonical->children!=layout || !level)
            return 1;
        word matches=0;
        for (struct row *row=first; row<last; ++row) {
            if (row->children!=layout)
                continue;
            if (row->count!=24 && (row->count<28 || row->count>target_count))
                return 1;
            ++matches;
        }
        if (matches!=27)
            return 1;
        for (struct row *row=first; row<last; ++row)
            if (row->children==layout)
                row->count=target_count;
#if NX500_CAP_RECONCILE
        if (level>=2 && read_preference(lut_pref,2))
            queue_lut(published,1);
#endif
        return 2;
    }
    const int base=canonical->count==26 ? 0 :
        nx500_load_native_rows(debugger(),"/usr/lib/libnx500_124_native.so");
    if (base)
        return base;
    int (*access)(const char *,int)=(void *)0xac0e8;
    if (access("/usr/lib/nx500-gallery/bin/nxl-menu",1) || !level)
        return 0;
    word old=canonical->children;
    if (canonical->count!=26 || *(const word *)(old+0x610)!=0x4e583230)
        return 0;
    word matches=0;
    for (struct row *row=first; row<last; ++row)
        matches+=row->count==26 && row->children==old;
    if (matches!=27)
        return 0;
    void *(*allocate)(word)=(void *)0xac394;
    struct extension *layout=allocate(sizeof *layout);
    if (!layout)
        return 0;
    for (word i=0; i<base_size/4; ++i)
        layout->base[i]=((const word *)old)[i];
    layout->base_commit=(void *)layout->base[callback_offset/4];
    layout->base[callback_offset/4]=(word)commit;
    layout->gallery_busy=0;
    layout->mode=eye_preference();
    layout->set_eye=0;
    layout->eye_busy=0;
    layout->album[0]=(struct row){(word)return_label,0,gallery_key,0,0,{0}};
    layout->album[1]=(struct row){(word)gallery_open,0,gallery_key,1,0,{0}};
    /* The OEM getter for 0x9c1 returns zero. Assign it to the selected row. */
    for (unsigned current=0;current<focus_mode_count;++current) {
        for (unsigned i=0;i<focus_mode_count;++i) {
            unsigned token=(i+focus_mode_count-current)%focus_mode_count;
            layout->eye[current][i]=(struct row){(word)eye_action[choice_mode[i]],0,portrait_key,token,0,{0}};
        }
    }
    ((struct row *)layout->base)[26]=(struct row){(word)gallery_title,0,gallery_key,2,(word)layout->album,{0}};
    ((struct row *)layout->base)[27]=(struct row){(word)eye_title,0,portrait_key,focus_mode_count,
                                                (word)layout->eye[selected_index[layout->mode]],{0}};
#if NX500_LUT_MENU
    nx500_lut_switch_init(&layout->lut,nx500_pw_backend_set);
    ((struct row *)layout->base)[28]=layout->lut.parent;
#if NX500_CAP_ASYNC
    layout->lut_busy=0;
#endif
#endif
#if NX500_CAP_PROBE
    layout->cap_busy=0;
    layout->cap[0]=(struct row){(word)return_label,0,lut_key,0,0,{0}};
    layout->cap[1]=(struct row){(word)"运行一次",0,lut_key,1,0,{0}};
    ((struct row *)layout->base)[28]=(struct row){(word)"LUT 内存自检",0,lut_key,2,(word)layout->cap,{0}};
#endif
    layout->config_busy=0;
    layout->config[0]=(struct row){(word)return_label,0,config_key,0,0,{0}};
    layout->config[1]=(struct row){(word)"保存配置",0,config_key,1,0,{0}};
    layout->config[2]=(struct row){(word)"读取配置",0,config_key,2,0,{0}};
    ((struct row *)layout->base)[29]=(struct row){(word)config_title,0,config_key,3,(word)layout->config,{0}};
    layout->silent_busy=0;
    layout->silent_queued=-1;
    layout->silent_last_check=0;
    layout->silent_preferred=(word)saved_silent();
    published=layout;
    fn_install();
    for (struct row *row=first; row<last; ++row) {
        if (row->count==26 && row->children==old) {
            row->children=(word)layout;
            row->count=target_count;
        }
    }
    request_silent_restore(layout);
    if (layout->mode!=focus_stock)
        queue_eye(layout,-1);
#if NX500_CAP_ASYNC
    if (level>=2 && read_preference(lut_pref,2)) queue_lut(layout,1);
#endif
    return 0;
}
