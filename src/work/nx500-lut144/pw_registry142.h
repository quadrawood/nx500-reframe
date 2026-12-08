#define PW142_REGISTRY_BASE 0x80382000u
#define PW142_REGISTRY_SIZE 0x2000u

static const volatile uint32_t *pw142_registry_map(int mem)
{
    const volatile uint32_t *p=mmap(NULL,PW142_REGISTRY_SIZE,PROT_READ,MAP_SHARED,
                                   mem,(off_t)PW142_REGISTRY_BASE);
    if (p==MAP_FAILED) puts("P7_REGISTRY_READ_UNAVAILABLE");
    return p==MAP_FAILED?NULL:p;
}

static void pw142_registry_sample(const volatile uint32_t *registry)
{
    if (!registry) return;
    static const uint16_t offsets[]={0x17f4,0x17fc,0x0c5c,0x0c60,0x0c64,
                                     0x0b00,0x0b04,0x0b18,0x0b1c,0x0b28,0x0b2c};
    static uint32_t previous[sizeof offsets/sizeof *offsets];
    uint32_t current[sizeof offsets/sizeof *offsets];
    for (unsigned i=0;i<sizeof offsets/sizeof *offsets;++i) current[i]=registry[offsets[i]/4];
    if (!memcmp(previous,current,sizeof current)) return;
    memcpy(previous,current,sizeof current);
    printf("P7_REGISTRY View4[1,3]=%08" PRIx32 ",%08" PRIx32 " Still6[0,1,2]=",
           current[0],current[1]);
    for (unsigned i=2;i<5;++i) printf("%s%08" PRIx32,i==2?"":",",current[i]);
    printf(" BV12[0,1,6,7,10,11]=");
    for (unsigned i=5;i<sizeof offsets/sizeof *offsets;++i)
        printf("%s%08" PRIx32,i==5?"":",",current[i]);
    putchar('\n');
}
