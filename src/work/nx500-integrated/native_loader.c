/* Resolve stock libdl through the live loader list. No fixed load address.
 * Call on the camera UI thread before building menus, outside loader callbacks.
 */
typedef unsigned int word;
#define EXPORT __attribute__((visibility("default")))
struct link_map {
    word bias;
    const char *name;
    void *dynamic;
    struct link_map *next;
    struct link_map *previous;
};
struct loader_debug {
    int version;
    struct link_map *map;
    word breakpoint;
    int state;
    word loader_bias;
};

static int stock_libdl(const char *name)
{
    if (!name)
        return 0;
    const char *base=name;
    for (word i=0;i<192;++i) {
        if (!name[i]) {
            int (*compare)(const char *, const char *)=(void *)0xae290;
            return !compare(base,"libdl.so.2") || !compare(base,"libdl-2.13.so");
        }
        if (name[i]=='/')
            base=name+i+1;
    }
    return 0;
}

EXPORT int nx500_load_native_rows(const struct loader_debug *debug, const char *library)
{
    enum { open_offset=0xac8, symbol_offset=0xbbc, close_offset=0xb5c };
    if (!debug || debug->version!=1 || debug->state!=0 || !library)
        return -1;
    const struct link_map *item=debug->map;
    for (word i=0; item && i<192; ++i,item=item->next) {
        if (!stock_libdl(item->name))
            continue;
        const word bias=item->bias;
        if (!bias || (bias & 4095))
            return -1;
        if (*(const word *)bias!=0x464c457f ||
            *(const word *)(bias+open_offset)!=0xe59f305c ||
            *(const word *)(bias+symbol_offset)!=0xe59f308c ||
            *(const word *)(bias+close_offset)!=0xe92d4008)
            return -1;

        void *(*open_library)(const char *, int)=(void *)(bias+open_offset);
        void *(*resolve)(void *, const char *)=(void *)(bias+symbol_offset);
        int (*close_library)(void *)=(void *)(bias+close_offset);
        void *handle=open_library(library,2);
        if (!handle)
            return -2;

        int (*install)(void)=resolve(handle,"nx500_install_native_rows");
        int result=install ? install() : -3;
        // Successful install retains pointers to localized strings in the DSO.
        // Retain its first handle only; subsequent opens and failures can close.
        if (result!=0)
            close_library(handle);
        return result;
    }
    return -1;
}
