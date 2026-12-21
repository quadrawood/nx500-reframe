#pragma once
/* Body modes use a single shared arena. Head output uses 64x64 ROI coordinates. */
#include <stdint.h>
typedef struct {float score,x1,y1,x2,y2;} Bird;
int bird_bytes(void);
/* Aligned workspace per caller. BGR 192x128x3 contiguous. Raw = optional 3024 bytes, head order obj,box,cls, each planar HWC. Up to 32 outputs. */
int bird_run(void *workspace,const uint8_t *bgr,Bird *out,float threshold,int8_t *raw);
/* 528x352 NV12, no stride padding. Output in input ROI coordinates (192x128). */
int bird_nv12(void *workspace,const uint8_t *nv,Bird *out,float threshold,int x,int y,int w,int h);

int bird_oriented(void *,const uint8_t *,Bird *,float,int,int,int,int,int);
int animal_bytes(void);
int animal_oriented(void *,const uint8_t *,Bird *,float,int,int,int,int,int);
int animalhead_bytes(void);
int animalhead_oriented(void *,const uint8_t *,Bird *,float,int,int,int,int,int);
int birdhead_bytes(void);
int birdhead_oriented(void *,const uint8_t *,Bird *,float,int,int,int,int,int);
