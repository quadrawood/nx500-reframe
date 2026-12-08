#include "p7_lut137.h"
#include "resident137.h"

/* Read only. Observe the live RTOS code, allocator boundaries and immutable
 * tables through the same address contract that controls activation. */
static const volatile uint32_t *pw137_probe_map(int mem)
{
    for (size_t i=0;i<sizeof resident137/sizeof *resident137;++i) {
        uint32_t address=resident137[i].address;
        const volatile uint32_t *p=mmap(NULL,4096,PROT_READ,MAP_SHARED,mem,(off_t)(address&~4095u));
        if (p==MAP_FAILED) {
            printf("P7_LUT_CHECK address=%08" PRIx32 " match=0 mmap=failed\n",address);
            return NULL;
        }
        int match=1;
        for (unsigned j=0;j<resident137[i].size;++j)
            if (p[(address&4095u)/4+j]!=resident137[i].words[j]) {
                match=0;
                break;
            }
        munmap((void *)p,4096);
        printf("P7_LUT_CHECK address=%08" PRIx32 " match=%d\n",address,match);
        if (!match) return NULL;
    }
    const volatile uint32_t *p=mmap(NULL,PW137_RESERVED_END-PW137_MAILBOX,PROT_READ,MAP_SHARED,
                                   mem,(off_t)PW137_MAILBOX);
    return p==MAP_FAILED?NULL:p;
}

static uint32_t pw137_table_fingerprint(const volatile uint32_t *box,unsigned offset)
{
    const volatile unsigned char *bytes=(const volatile unsigned char *)box+offset;
    uint32_t digest=2166136261u;
    for (unsigned i=0;i<PW137_TABLE_SIZE;++i)
        digest=(digest^bytes[i])*16777619u;
    return digest;
}

static void pw137_probe_sample(const volatile uint32_t *box)
{
    if (!box) return;
    static uint32_t previous[3]={UINT32_MAX,UINT32_MAX,UINT32_MAX};
    const uint32_t selection[3]={box[0],box[1],box[16]};
    if (memcmp(selection,previous,sizeof selection)==0) return;
    printf("LUT enabled=%u staged=%u neutral_profile=%" PRIu32 "\n",
           selection[0]==PW137_ENABLED,selection[1]==PW137_STAGED,selection[2]);
    if ((selection[1]==PW137_STAGED && previous[1]!=PW137_STAGED)
#ifdef NX500_PW_RETAIN_BANK
        || previous[1]==UINT32_MAX
#endif
    ) {
#ifdef NX500_PW_BANK_143
        static const uint32_t expected[PW137_MAP_COUNT]={PW143_FNV_BANK};
        for (unsigned i=0;i<PW137_MAP_COUNT;++i) {
            uint32_t actual=pw137_table_fingerprint(box,PW137_POSITIVE-PW137_MAILBOX+i*PW137_STRIDE);
            printf("LUT_TABLE style=%u address=%08x hash=%08" PRIx32 " match=%d staged=%u\n",i+2,
                   PW137_POSITIVE+i*PW137_STRIDE,actual,actual==expected[i],selection[1]==PW137_STAGED);
        }
#else
        uint32_t pos=pw137_table_fingerprint(box,PW137_POSITIVE-PW137_MAILBOX);
        uint32_t neg=pw137_table_fingerprint(box,PW137_NEGATIVE-PW137_MAILBOX);
        printf("LUT_TABLES positive=%08" PRIx32 " negative=%08" PRIx32
               " match=%d\n",pos,neg,pos==PW137_FNV_POSITIVE && neg==PW137_FNV_NEGATIVE);
#endif
    }
    memcpy(previous,selection,sizeof selection);
}
