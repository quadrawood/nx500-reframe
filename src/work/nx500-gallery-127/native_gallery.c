/* Extend the immutable 1.24 native menu module without replacing its callbacks. */
typedef unsigned int word;
struct row { word title, icon, domain, count, children, extra[4]; };
_Static_assert(sizeof(struct row) == 36, "NX500 menu ABI");

/* The shipped 1.24 allocator requests 0x9cc, including the last worker flag. */
enum { gallery_key=0x9c0, base_size=0x9cc, callback_offset=0x614 };
static const char gallery_title[]="无线相簿";
static const char gallery_off[]="返回";
static const char gallery_on[]="打开无线相簿";
static const char gallery_path[]="/usr/lib/nx500-gallery/bin/nxl-menu";

/* Generated from the linked 1.25 app. Mixed snapshots use the 1.24 module. */
#include "gallery_dispatch_contract.h"

struct extension {
    word base[base_size / 4];
    struct row options[2];
    void (*base_commit)(word, int, void *);
    int busy;
};

static struct extension *published;

static int gallery_code_present(void)
{
    for (word i=0; i<sizeof gallery_guards/sizeof *gallery_guards; ++i)
        if (*(const volatile word *)gallery_guards[i][0]!=gallery_guards[i][1])
            return 0;
    return 1;
}

int nx500_load_native_rows(const void *, const char *);

static void *open_gallery(void *opaque)
{
    struct extension *layout=opaque;
    int (*execute)(const char *)=(void *)0xadd08;
    execute("exec /usr/lib/nx500-gallery/open-gallery");
    __atomic_store_n(&layout->busy,0,__ATOMIC_RELEASE);
    return 0;
}

static void commit(word key, int value, void *opaque)
{
    struct extension *layout=opaque;
    if (key!=gallery_key) {
        layout->base_commit(key,value,opaque);
        return;
    }
    if (value!=1 || __atomic_exchange_n(&layout->busy,1,__ATOMIC_ACQUIRE))
        return;
    int (*create)(word *,const void *,void *(*)(void *),void *)=(void *)0xacb14;
    int (*detach)(word)=(void *)0xae77c;
    word thread;
    if (create(&thread,0,open_gallery,layout)==0)
        detach(thread);
    else
        __atomic_store_n(&layout->busy,0,__ATOMIC_RELEASE);
}

__attribute__((visibility("default"))) int nx500_install_native_rows(void)
{
    struct row *const first=(void *)0x47cf78, *const last=(void *)0x47dc20;
    const struct row *canonical=(void *)0x47cfe4;
    if (canonical->count==24 && canonical->children!=0x53c448) {
        /* Only restore row counts for our own previously published allocation.
         * No pointer supplied by the restored menu is dereferenced here. */
        const word layout=(word)published;
        if (!layout || canonical->children!=layout || !gallery_code_present())
            return 1;
        word matches=0;
        for (struct row *row=first; row<last; ++row) {
            if (row->children!=layout)
                continue;
            if (row->count!=24 && row->count!=27)
                return 1;
            ++matches;
        }
        if (matches!=27)
            return 1;
        for (struct row *row=first; row<last; ++row)
            if (row->children==layout)
                row->count=27;
        return 2;
    }
    void *const debug=*(void *volatile *)0x448a58;
    const int base_result=nx500_load_native_rows(debug,"/usr/lib/libnx500_124_native.so");
    if (base_result)
        return base_result;
    int (*access)(const char *,int)=(void *)0xac0e8;
    if (access(gallery_path,1)!=0)
        return 0;
    if (!gallery_code_present())
        return 0;

    word old=canonical->children;
    if (canonical->count!=26 || *(const word *)(old+0x610)!=0x4e583230)
        return 0;
    word matches=0;
    for (struct row *row=first; row<last; ++row)
        matches += row->count==26 && row->children==old;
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
    layout->busy=0;
    layout->options[0]=(struct row){(word)gallery_off,0,gallery_key,0,0,{0}};
    layout->options[1]=(struct row){(word)gallery_on,0,gallery_key,1,0,{0}};
    /* The old child pointers and movie tables retain their original allocation. */
    ((struct row *)layout->base)[26]=(struct row){(word)gallery_title,0,gallery_key,2,(word)layout->options,{0}};
    for (struct row *row=first; row<last; ++row) {
        if (row->count==26 && row->children==old) {
            row->children=(word)layout;
            row->count=27;
        }
    }
    published=layout;
    return 0;
}
