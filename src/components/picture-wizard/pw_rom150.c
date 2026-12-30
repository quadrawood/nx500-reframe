#include <stdint.h>
#include "cap147_contract.h"
#include "resident147.h"
#include "sma_lut_buffers.h"

extern const uint32_t nx500_pw_bank[nx500_lut_count][nx500_lut_size/4];

static long call(unsigned number,long a,long b,long c,long d,long e,long f)
{
    register long r0 __asm__("r0")=a,r1 __asm__("r1")=b,r2 __asm__("r2")=c;
    register long r3 __asm__("r3")=d,r4 __asm__("r4")=e,r5 __asm__("r5")=f;
    register unsigned r7 __asm__("r7")=number;
    __asm__ volatile("svc 0":"+r"(r0):"r"(r1),"r"(r2),"r"(r3),"r"(r4),"r"(r5),"r"(r7):"memory","cc");
    return r0;
}

static volatile uint32_t *region(int fd,uint32_t address,unsigned length,int perm)
{
    unsigned long mapped=(unsigned long)call(192,0,length,perm,1,fd,address>>12);
    return mapped && mapped<0xfffff001ul?(void *)mapped:0;
}

static void unmap(const volatile uint32_t *address,unsigned size)
{
    if (address) call(91,(long)address,size,0,0,0,0);
}

static int resident(int fd)
{
    const volatile uint32_t *a=region(fd,0x80051000u,4096,1);
    const volatile uint32_t *b=region(fd,0x80179000u,4096,1);
    int ok=a && b;
    for (unsigned i=0;ok && i<sizeof resident147/sizeof *resident147;++i) {
        uint32_t addr=resident147[i][0];
        const volatile uint32_t *page=(addr&~4095u)==0x80051000u?a:b;
        ok=page[(addr&4095u)/4]==resident147[i][1];
    }
    unmap(a,4096);
    unmap(b,4096);
    return ok;
}

static int check_rom(int fd)
{
    const unsigned size=nx500_lut_count*nx500_lut_stride;
    const volatile uint32_t *base=region(fd,NX500_ROM_BASE,size,1);
    if (!base) return 0;
    int ok=1;
    for (unsigned i=0;ok && i<nx500_lut_count;++i) {
        const volatile uint32_t *table=base+i*nx500_lut_stride/4;
        ok=table[nx500_lut_size/4]==(NX500_CAP_COOKIE^(NX500_ROM_BASE+i*nx500_lut_stride));
        for (unsigned j=0;ok && j<nx500_lut_size/4;++j)
            ok=table[j]==nx500_pw_bank[i][j];
    }
    unmap(base,size);
    return ok;
}

static void write_log_file(const char *path,const char *msg,unsigned n)
{
    const int fd=(int)call(5,(long)path,0x8441,0644,0,0,0);
    if (fd<0) return;
    call(4,fd,(long)msg,n,0,0,0);
    call(6,fd,0,0,0,0,0);
}

/* Default to tmpfs to avoid frequent small writes on NX500's exFAT SD card.
 * Mirror to SD only when an explicit debug flag file is present. */
static void log_state(const char *msg)
{
    unsigned n=0;
    while (msg[n]) ++n;
    write_log_file("/tmp/nx500_150_lut.txt",msg,n);
    if (call(33,(long)"/tmp/nx500_lut_sd_log",0,0,0,0,0)==0 ||
        call(33,(long)"/mnt/mmc/NX500_LUT_DEBUG",0,0,0,0,0)==0)
        write_log_file("/mnt/mmc/NX500_150_LUT.txt",msg,n);
}

static int marker(const char *path){
    long status=call(33,(long)path,0,0,0,0,0);
    return status!=-2 && status!=-20;
}
int transition(void){
    return marker("/tmp/nx-lut-lite/video-fullwidth.pending") ||
           marker("/tmp/nx-lut-lite/clean-log-command.lock");
}
int gamma_reserved(void){
    return transition() || marker("/tmp/nx-lut-lite/clean-log.policy") ||
           marker("/tmp/nx-lut-lite/session/ready");
}
/* Only workers wait, for at most 150ms. An abandoned marker cannot disable AF. */
void gamma_yield(void){
    const long delay[]={0,25000000};
    for(int i=0;i<6 && transition();++i)call(162,(long)delay,0,0,0,0,0);
}
static void night_reload_param(int fd,uint32_t ptr_addr){
    volatile uint32_t *pp=region(fd,ptr_addr&~4095u,4096,1);
    if(!pp)return;
    uint32_t p=pp[(ptr_addr&4095u)/4];
    unmap(pp,4096);
    if(p<0x80000000u || p>=0xbffff000u || (p&3u))return;
    volatile uint32_t *hdr=region(fd,p&~4095u,0x2000,1);
    if(!hdr)return;
    uint32_t off=(p&4095u)/4;
    uint32_t cur=hdr[off]==0x8062f5f8u?hdr[off+1]:0;
    unmap(hdr,0x2000);
    for(unsigned i=0;i<16 && cur>=0x80000000u && cur<0xbffff000u && !(cur&3u);i++){
        volatile uint32_t *node=region(fd,cur&~4095u,0x2000,3);
        if(!node)break;
        uint32_t no=(cur&4095u)/4;
        uint32_t v=node[no];
        if(v==0x8062fe98u || v==0x80635740u || v==0x80632600u ||
           v==0x80635788u || v==0x80636718u)
            node[no+1]=0xffffffffu;
        cur=node[no+5];
        unmap(node,0x2000);
    }
    __asm__ volatile("dsb sy":::"memory");
}
int night_set(unsigned mode){
    static const struct {uint32_t i,stock,night;} diff[]={
#include "night.inc"
    };
    const unsigned n=sizeof diff/sizeof *diff;
    int fd=call(5,(long)"/dev/mem",0x101002,0,0,0,0);
    if(fd<0)return 0;
    volatile uint32_t *p=resident(fd)?region(fd,0x8062f000,0x8000,3):0;
    if(!p){call(6,fd,0,0,0,0,0);return 0;}
    unsigned stock=1,night=1;
    for(unsigned k=0;k<n;k++){
        uint32_t v=p[diff[k].i];
        stock&=v==diff[k].stock;
        night&=v==diff[k].night;
    }
    int ok=stock||night;
    if(ok && mode!=night){
        for(unsigned k=0;k<n;k++)p[diff[k].i]=mode?diff[k].night:diff[k].stock;
        __asm__ volatile("dsb sy":::"memory");
        for(unsigned k=0;k<n;k++)if(p[diff[k].i]!=(mode?diff[k].night:diff[k].stock))ok=0;
        if(!ok){
            for(unsigned k=0;k<n;k++)p[diff[k].i]=night?diff[k].night:diff[k].stock;
            __asm__ volatile("dsb sy":::"memory");
        } else {
            night_reload_param(fd,0x817dccbcu);
            night_reload_param(fd,0x817dccc0u);
        }
    }
    unmap(p,0x8000);
    call(6,fd,0,0,0,0,0);
    return ok;
}
int nx500_pw_backend_set(int enabled)
{
    if ((unsigned)enabled>1 || gamma_reserved()) return 0;
    const int fd=(int)call(5,(long)"/dev/mem",0x101002,0,0,0,0);
    if (fd<0) { log_state("DEVICE_MAP_UNAVAILABLE\n"); return 0; }
    int ok=0;
    const char *state="P7_CODE_MISMATCH\n";
    if (resident(fd)) {
        if (enabled && !check_rom(fd)) {
            state="P7_ROM_TABLE_MISSING_OR_CHANGED\n";
        } else {
            state="CONTROL_MAP_UNAVAILABLE\n";
            volatile uint32_t *page=region(fd,NX500_CAP_CTL&~4095u,4096,3);
            if (page) {
                volatile uint32_t *ctl=page+(NX500_CAP_CTL&4095u)/4;
                if (gamma_reserved()) state="METOL_DEFERRED\n";
                else if (ctl[1]==NX500_CAP_SIGNATURE && (ctl[0]==0 || ctl[0]==NX500_ROM_BASE)) {
                    const uint32_t value=enabled?NX500_ROM_BASE:0;
                    ctl[0]=value;
                    __asm__ volatile("dsb sy":::"memory");
                    ok=ctl[0]==value;
                    state=ok?(enabled?"ROM_LUT_ENABLED\n":"LUT_DISABLED\n"):"CONTROL_WRITE_NOT_CONFIRMED\n";
                } else state="CONTROL_SIGNATURE_CHANGED\n";
                unmap(page,4096);
            }
        }
    }
    call(6,fd,0,0,0,0,0);
    log_state(state);
    return ok;
}
