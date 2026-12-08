#ifndef NX500_SMA_LUT_BUFFERS_H
#define NX500_SMA_LUT_BUFFERS_H

#include <stdint.h>

enum { nx500_lut_size=0x4d00, nx500_lut_stride=0x5000, nx500_lut_count=11 };

struct nx500_sma_bank {
    int device;
    uint32_t dma;
    unsigned count;
};

int nx500_sma_bank_stage(struct nx500_sma_bank *bank,const void *const *tables,unsigned count);
int nx500_sma_bank_release(struct nx500_sma_bank *bank);

#endif
