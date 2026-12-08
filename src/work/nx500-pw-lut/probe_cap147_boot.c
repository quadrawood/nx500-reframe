/* Observe exact resident P7 instructions before the user turns on the LUT. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <unistd.h>
#include "cap147_contract.h"
#include "resident147.h"

int main(void)
{
    int fd=open("/dev/mem",O_RDONLY|O_SYNC);
    if (fd<0) { perror("open /dev/mem"); return 1; }
    const volatile uint32_t *profile=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0x80051000u);
    const volatile uint32_t *submit=mmap(NULL,4096,PROT_READ,MAP_SHARED,fd,0x80179000u);
    int ok=(const void *)profile!=MAP_FAILED && (const void *)submit!=MAP_FAILED;
    if (ok) {
        for (unsigned i=0;i<sizeof resident147/sizeof *resident147;++i) {
            uint32_t addr=resident147[i][0], expected=resident147[i][1];
            const volatile uint32_t *page=(addr&~4095u)==0x80051000u?profile:submit;
            uint32_t actual=page[(addr&4095u)/4];
            printf("P7 %08x %08x %08x\n",addr,actual,expected);
            if (actual!=expected) ok=0;
        }
        printf("P7_CONTROL=%08x\n",profile[(NX500_CAP_CTL&4095)/4]);
    }
#if NX500_CAP_ROM
    const volatile uint32_t *tables=mmap(NULL,0x37000,PROT_READ,MAP_SHARED,fd,NX500_ROM_BASE);
    if ((const void *)tables!=MAP_FAILED) {
        for (unsigned i=0;i<11;++i) {
            uint32_t expected=NX500_CAP_COOKIE^(NX500_ROM_BASE+i*NX500_CAP_STRIDE);
            uint32_t seen=tables[(i*NX500_CAP_STRIDE+NX500_CAP_TABLE)/4];
            printf("P7_ROM_LUT style=%u tag=%08x expected=%08x\n",i+2,seen,expected);
            if (seen!=expected) ok=0;
        }
        munmap((void *)tables,0x37000);
    } else {
        puts("P7_ROM_MAP_FAILED");
        ok=0;
    }
#endif
    if ((const void *)profile!=MAP_FAILED) munmap((void *)profile,4096);
    if ((const void *)submit!=MAP_FAILED) munmap((void *)submit,4096);
    close(fd);
    printf("P7_ROUTE_READY=%d\n",ok);
    return !ok;
}
