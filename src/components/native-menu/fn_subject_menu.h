/* NX500 Fn menu contracts for the camera application shipped in 1.70.
 * Included by native_menu.c so both entrances share the same committed mode.
 */
enum {
    fn_face_key = 0x1fb,
    fn_face_hotkey = 0x24,
    fn_list_type = 0,
    fn_subject_token = 0x6f410000,
    fn_stock_entries = 4,
    fn_max_entries = fn_stock_entries + focus_mode_count - 1
};

static const char *const fn_icons[focus_mode_count] = {
    [focus_stock] = "list icon/face detection/icon_fd_normal.png",
    [focus_yunet_face] = "list icon/face detection/nxl_fd_face.png",
    [focus_yunet_left_eye] = "list icon/face detection/nxl_fd_left_eye.png",
    [focus_yunet_right_eye] = "list icon/face detection/nxl_fd_right_eye.png",
    [focus_yunet_bird] = "list icon/face detection/nxl_fd_bird.png",
    [focus_bird_head] = "list icon/face detection/nxl_fd_bird_head.png",
    [focus_animal] = "list icon/face detection/nxl_fd_animal.png",
    [focus_animal_head] = "list icon/face detection/nxl_fd_animal_head.png"
};
static const char fn_help[] = "主体识别对焦";

struct fn_row {
    const char *icon;
    word value;
    const char *title;
    word enabled;
    word submenu;
    word widget;
    const char *help;
};

struct fn_list {
    word widget;
    struct fn_row *rows;
    word count;
    word source_count;
    word enabled_count;
    word key;
    word current;
    word initial;
    const char *title;
};

struct fn_button_row {
    const char *icon;
    word value;
    const char *title;
    word rest[66];
};

struct fn_button_list {
    word id;
    struct fn_button_row *rows;
    word count;
    word current;
    word object;
    word extra;
};

_Static_assert(sizeof(struct fn_row) == 0x1c, "hotkey row");
_Static_assert(sizeof(struct fn_list) == 0x24, "hotkey list");
_Static_assert(sizeof(struct fn_button_row) == 0x114, "smart panel row");
_Static_assert(sizeof(struct fn_button_list) == 0x18, "smart panel list");

static struct fn_list *const fn_stock_list = (void *)0x494cf4;
static struct fn_row *const fn_stock_rows = (void *)0x5bb098;
static struct fn_button_list *const fn_primary = (void *)0x492eec;
static struct fn_button_row *const fn_primary_rows = (void *)0x5a1828;
static int (*const fn_read_value)(word) = (void *)0x1ff988;
static struct fn_row fn_rows[fn_max_entries];
static int fn_hooks_ready;

/* The replacements execute on the GUI thread. Replay the displaced ARM
 * prologues in the library's own executable section before continuing OEM code.
 */
__attribute__((naked, noinline)) static struct fn_list *fn_oem_rows(int key)
{
    __asm__ volatile("push {r4-r11,lr}\n"
                     "sub sp,sp,#0x124\n"
                     "movw ip,#0x5aa4\n"
                     "movt ip,#0x34\n"
                     "bx ip");
}

__attribute__((naked, noinline)) static void fn_oem_button(void *button)
{
    __asm__ volatile("push {r4-r8,lr}\n"
                     "sub sp,sp,#8\n"
                     "movw ip,#0x05bc\n"
                     "movt ip,#0x35\n"
                     "bx ip");
}

__attribute__((naked, noinline)) static void fn_oem_set(word action, word source, word key, word value)
{
    __asm__ volatile("push {r4-r8,r10,lr}\n"
                     "sub sp,sp,#0x114\n"
                     "movw ip,#0x3510\n"
                     "movt ip,#0x30\n"
                     "bx ip");
}

static int fn_current_mode(void)
{
    struct extension *layout = published;
    return layout ? __atomic_load_n(&layout->mode,__ATOMIC_ACQUIRE) : focus_stock;
}

static struct fn_list *fn_build_rows(int key)
{
    if (!fn_hooks_ready || key != fn_face_hotkey)
        return fn_oem_rows(key);

    /* The native builder always filters the four OEM rows from its source
     * table into its own four-row scratch array. Do that with OEM storage.
     */
    if (fn_stock_list->rows == fn_rows)
        fn_stock_list->rows = fn_stock_rows;
    struct fn_list *list = fn_oem_rows(key);
    if (list != fn_stock_list || list->key != fn_face_key ||
        list->rows != fn_stock_rows || list->count > fn_stock_entries)
        return list;

    word normal = list->count;
    for (word i = 0; i < list->count; ++i)
        if (fn_stock_rows[i].value == 1 && fn_stock_rows[i].enabled)
            normal = i;
    if (normal == list->count)
        return list;

    const int mode = fn_current_mode();
    word selected = list->current;
    word count = 0;
    for (word i = 0; i < list->count; ++i) {
        if (i != normal) {
            if (i == list->current)
                selected = count;
            fn_rows[count++] = fn_stock_rows[i];
            continue;
        }
        for (word k = 0; k < focus_mode_count; ++k) {
            const int choice = choice_mode[k];
            if (i == list->current && choice == mode)
                selected = count;
            const char *icon = choice == focus_stock ? fn_stock_rows[i].icon : fn_icons[choice];
            fn_rows[count++] = (struct fn_row){
                icon, fn_subject_token + (word)choice, eye_action[choice], 1, 0, 0, fn_help
            };
        }
    }
    list->rows = fn_rows;
    list->current = selected;
    /* initial holds the display index, not the OEM property value. */
    list->initial = selected;
    list->enabled_count += focus_mode_count - 1;
    list->count = count;
    return list;
}

static void fn_paint_button(void *button)
{
    word *fields = button;
    if (fn_hooks_ready && fields && fields[1] == 1 && fields[2] == fn_face_key) {
        struct fn_button_list *list = (void *)fields[5];
        if (list == fn_primary && list->rows == fn_primary_rows &&
            list->count <= fn_stock_entries) {
            const int mode = fn_current_mode();
            for (word i = 0; i < list->count; ++i) {
                struct fn_button_row *row = &list->rows[i];
                if (row->value == 1) {
                    row->icon = fn_icons[mode];
                    row->title = eye_action[mode];
                    break;
                }
            }
        }
    }
    fn_oem_button(button);
}

/* Timer runs on Ecore's GUI thread. Resolve the current view on every update,
 * and never retain a widget pointer across a transition back to live view.
 */
static void *fn_refresh_timer;
static unsigned fn_refresh_ticks;
static int fn_refresh_after_apply(void *unused)
{
    (void)unused;
    struct extension *layout = published;
    if (layout && __atomic_load_n(&layout->eye_busy,__ATOMIC_ACQUIRE) &&
        fn_refresh_ticks++ < 75)
        return 1;
    fn_refresh_timer = 0;
    void *(*const application)(void) = (void *)0x2a675c;
    void *(*const state)(void *) = (void *)0x303e54;
    if (state(application()) == (void *)0x4c6968) {
        word *view = (void *)0x570e54;
        void (*const repaint)(void *,int) = (void *)0x3439a8;
        void (*const title)(void *) = (void *)0x340080;
        if (view[0x24614/4] == 12 && view[3+11] &&
            ((const word *)view[3+11])[2] == fn_face_key) {
            repaint(view,11);
            if (view[0x24618/4] == 11)
                title(view);
        }
    }
    return 0;
}

static void fn_schedule_refresh(void)
{
    void *(*const timer_add)(double,int (*)(void *),void *) = (void *)0xace8c;
    fn_refresh_ticks = 0;
    if (!fn_refresh_timer)
        fn_refresh_timer = timer_add(0.04,fn_refresh_after_apply,0);
}

static void fn_set_value(word action, word source, word key, word value)
{
    if (!fn_hooks_ready || key != fn_face_key ||
        value - fn_subject_token >= focus_mode_count) {
        fn_oem_set(action,source,key,value);
        return;
    }

    /* The hotkey view sends action 4 on cursor movement and action 5 on
     * confirmation. Synthetic values must never reach the OEM face property.
     */
    if (action != 5 || source != 3)
        return;
    struct extension *layout = published;
    if (layout && queue_eye(layout,(int)(value-fn_subject_token))) {
        fn_oem_set(action,source,key,1);
        fn_schedule_refresh();
    } else {
        fn_oem_set(action,source,key,(word)fn_read_value(key));
    }
}

static long fn_syscall3(long number, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = number;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1),"r"(r2),"r"(r7) : "memory","cc");
    return r0;
}

struct fn_hook {
    word address;
    word original[2];
    void (*target)(void);
};

static const struct fn_hook fn_hooks[] = {
    {0x345a9c,{0xe92d4ff0,0xe24ddf49},(void (*)(void))fn_build_rows},
    {0x3505b4,{0xe92d41f0,0xe24dd008},(void (*)(void))fn_paint_button},
    {0x303508,{0xe92d45f0,0xe24ddf45},(void (*)(void))fn_set_value},
};

enum { fn_prot_rx = 5, fn_prot_rwx = 7, fn_page_size = 4096 };

static long fn_page_access(word address, int protection)
{
    return fn_syscall3(125,address & ~(word)(fn_page_size-1),fn_page_size,protection);
}

static long fn_write_entry(const struct fn_hook *hook, int install)
{
    volatile word *entry = (void *)hook->address;
    entry[1] = install ? (word)hook->target : hook->original[1];
    entry[0] = install ? 0xe51ff004 : hook->original[0];
    /* ARM EABI cacheflush on the two modified instructions. */
    return fn_syscall3(0xf0002,hook->address,hook->address+8,0);
}

static void fn_install(void)
{
    if (fn_hooks_ready || fn_stock_list->key != fn_face_key ||
        fn_stock_list->source_count != fn_stock_entries ||
        fn_stock_list->rows != fn_stock_rows || fn_primary->rows != fn_primary_rows)
        return;

    const word count = sizeof fn_hooks/sizeof fn_hooks[0];
    for (word i = 0; i < count; ++i) {
        const struct fn_hook *hook = &fn_hooks[i];
        const volatile word *entry = (void *)hook->address;
        if (entry[0] != hook->original[0] || entry[1] != hook->original[1])
            return;
    }

    word writable = 0;
    while (writable < count && !fn_page_access(fn_hooks[writable].address,fn_prot_rwx))
        ++writable;
    if (writable == count) {
        word done = 0;
        int flushed = 1;
        for (; done < count && flushed; ++done)
            flushed = fn_write_entry(&fn_hooks[done],1) == 0;
        if (flushed)
            fn_hooks_ready = 1;
        else
            while (done)
                (void)fn_write_entry(&fn_hooks[--done],0);
    }
    while (writable)
        (void)fn_page_access(fn_hooks[--writable].address,fn_prot_rx);
}
