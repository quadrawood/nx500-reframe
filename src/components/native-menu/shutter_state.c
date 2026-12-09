/* NX500 P7 USERDATA[0x75]. Exit 0 mechanical, 1 electronic, 2 unavailable. */
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <sys/mman.h>
#include <unistd.h>

static int memory;
static struct { uint32_t addr; void *mapping; } pages[12];
static unsigned mapped;

static void failed(int signal)
{
    (void)signal;
    _exit(2);
}

static const volatile unsigned char *at(uint32_t addr)
{
    uint32_t page=addr&~4095u;
    unsigned i=0;
    for (;i<mapped;++i)
        if (pages[i].addr==page)
            break;
    if (i==mapped) {
        if (i==sizeof pages/sizeof pages[0])
            return 0;
        void *p=mmap(0,4096,PROT_READ,MAP_SHARED,memory,(off_t)page);
        if (p==MAP_FAILED)
            return 0;
        pages[i].addr=page;
        pages[i].mapping=p;
        ++mapped;
    }
    return (const volatile unsigned char *)pages[i].mapping+(addr&4095u);
}

static uint32_t word(uint32_t addr)
{
    const volatile unsigned char *data=at(addr);
    return data && !(addr&3u) ? *(const volatile uint32_t *)data : UINT32_MAX;
}

static int in_ram(uint32_t addr,uint32_t size)
{
    return !(addr&3u) && addr>=0x81000000u && addr<=0x86000000u-size;
}

int main(void)
{
    struct sigaction handler={.sa_handler=failed};
    sigemptyset(&handler.sa_mask);
    sigaction(SIGBUS,&handler,0);
    sigaction(SIGSEGV,&handler,0);
    memory=open("/dev/mem",O_RDONLY|O_SYNC|O_CLOEXEC);
    if (memory<0 || word(0x800ea44c)!=0xe3a01075 || word(0x800ea464)!=0xe5840218 ||
        word(0x80071eb4)!=0xe92d4008 || word(0x81420a5c)!=0x8146c628 ||
        word(0x8146c628)!=0x80586208 || word(0x80586228)!=0x8014c2b8)
        return 2;
    uint32_t start=word(0x8146c638), end=word(0x8146c63c);
    if (!in_ram(start,0x1d8) || end<start+0x1d8 || end>start+0x400)
        return 2;
    uint32_t slot=word(start+0x75*4);
    if (!in_ram(slot,0x10))
        return 2;
    uint32_t list=word(slot+0xc);
    if (!in_ram(list,4))
        return 2;
    uint32_t first=word(list);
    if (!in_ram(first,12) || word(first+8)!=1)
        return 2;
    uint32_t address=word(first+4);
    if (address<0x81000000u || address>=0x86000000u)
        return 2;
    const volatile unsigned char *value=at(address);
    if (!value || word(0x8146c638)!=start || word(start+0x75*4)!=slot)
        return 2;
    unsigned mode=*value;
    return mode<=1 ? (int)mode : 2;
}
