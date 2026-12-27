/* Own the active settings layout and serialize all shutter transitions. */
static const char silent_path[]="/opt/usr/.nx500-silent-shutter";
static const char silent_temp[]="/opt/usr/.nx500-silent-shutter.new";
static const char silent_title[]="静音快门";
enum { silent_restore=2, silent_value_offset=0x60c };

static int saved_silent(void)
{
    int (*file_exists)(const char *,int)=(void *)0xac0e8;
    return file_exists(silent_path,0)==0;
}

static int persist_silent(int enabled)
{
    if (saved_silent()==enabled)
        return 1;
    if (enabled)
        return write_preference(1,silent_path,silent_temp)==1;
    if (pref_unlink(silent_path))
        return 0;
    int dir=pref_open(pref_dir,directory_only|no_follow|close_exec,0);
    if (dir<0)
        return 0;
    int result=pref_sync(dir);
    pref_close(dir);
    return result==0;
}

static int shutter_state(int (*execute)(const char *))
{
    const int result=execute("exec /usr/lib/nx500-gallery/bin/nxl-shutter-state");
    return result==0 ? 0 : result==256 ? 1 : -1;
}

static void apply_silent(struct extension *layout,int request)
{
    int (*execute)(const char *)=(void *)0xadd08;
    int (*pause)(word)=(void *)0xae83c;
    const int restore=request==silent_restore;
    const int enabled=restore ? 1 : request;
    struct row *rows=(struct row *)layout->base;
    int actual=shutter_state(execute);
    if (restore) {
        for (int i=0; actual<0 && i<3 && saved_silent(); ++i) {
            pause(120000);
            actual=shutter_state(execute);
        }
        if (actual<0 || !saved_silent()) {
            __atomic_store_n(&rows[25].title,(word)"静音快门 · 恢复未确认",__ATOMIC_RELEASE);
            return;
        }
    }

    if (!restore || actual!=enabled) {
        const char *cmd=enabled
            ? "exec /usr/bin/st cap capdtm setusr ADJUSTSHUTTERTYPE 0x750001"
            : "exec /usr/bin/st cap capdtm setusr ADJUSTSHUTTERTYPE 0x750000";
        int result=execute(cmd);
        actual=shutter_state(execute);
        for (int i=0; !result && actual>=0 && actual!=enabled && i<2; ++i) {
            pause(60000);
            actual=shutter_state(execute);
        }
        if (actual<0 && !result && !restore)
            actual=enabled;
    }

    if (actual>=0)
        __atomic_store_n(&layout->base[silent_value_offset/4],(word)actual,__ATOMIC_RELEASE);
    const char *title=silent_title;
    if (actual!=enabled)
        title="静音快门 · 未生效";
    else if (!restore) {
        if (persist_silent(enabled))
            __atomic_store_n(&layout->silent_preferred,(word)enabled,__ATOMIC_RELEASE);
        else
            title="静音快门 · 保存失败";
    }
    __atomic_store_n(&rows[25].title,(word)title,__ATOMIC_RELEASE);
}

static void *silent_worker(void *opaque)
{
    struct extension *layout=opaque;
    for (;;) {
        int request=__atomic_exchange_n(&layout->silent_queued,-1,__ATOMIC_ACQ_REL);
        if (request>=0) {
            apply_silent(layout,request);
            continue;
        }
        __atomic_store_n(&layout->silent_busy,0,__ATOMIC_RELEASE);
        if (__atomic_load_n(&layout->silent_queued,__ATOMIC_ACQUIRE)<0 ||
            __atomic_exchange_n(&layout->silent_busy,1,__ATOMIC_ACQUIRE))
            return 0;
    }
}

static void queue_silent(struct extension *layout,int request)
{
    int (*file_exists)(const char *,int)=(void *)0xac0e8;
    if (file_exists("/tmp/nx-lut-lite/video-fullwidth.pending",0)==0 ||
        file_exists("/tmp/nx-lut-lite/clean-log-command.lock",0)==0)
        return;
    if (request==silent_restore) {
        int empty=-1;
        if (!__atomic_compare_exchange_n(&layout->silent_queued,&empty,request,0,
                                         __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))
            return;
    } else {
        __atomic_store_n(&layout->silent_queued,request,__ATOMIC_RELEASE);
    }
    if (__atomic_exchange_n(&layout->silent_busy,1,__ATOMIC_ACQUIRE))
        return;
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
    if (create(&thread,0,silent_worker,layout)==0)
        detach(thread);
    else {
        struct row *rows=(struct row *)layout->base;
        __atomic_store_n(&rows[25].title,(word)"静音快门 · 操作失败",__ATOMIC_RELEASE);
        __atomic_store_n(&layout->silent_busy,0,__ATOMIC_RELEASE);
    }
}

static void request_silent_restore(struct extension *layout)
{
    if (__atomic_load_n(&layout->silent_busy,__ATOMIC_ACQUIRE) ||
        !__atomic_load_n(&layout->silent_preferred,__ATOMIC_ACQUIRE))
        return;
    struct { long seconds, nanoseconds; } time;
    int (*clock_time)(int,void *)=(void *)0xad9a8; /* stock clock_gettime */
    if (!clock_time(1,&time)) { /* CLOCK_MONOTONIC */
        word now=(word)time.seconds+1;
        word last=layout->silent_last_check;
        if (last && now>=last && now-last<2)
            return;
        layout->silent_last_check=now;
    }
    queue_silent(layout,silent_restore);
}
