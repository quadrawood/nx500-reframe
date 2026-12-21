/* SPDX-License-Identifier: AGPL-3.0-only */
#include "bird.h"
#include <string.h>
static inline int eye_limit(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
#include "search_kernels.h"
static void remap(const int8_t *s,int8_t *d,int n,const int8_t *t){for(int i=0;i<n;i++)d[i]=t[128+s[i]];}
static void relu8(const int8_t *s,int8_t *d,int n,int z){for(int i=0;i<n;i++)d[i]=s[i]<z?z:s[i];}
#ifdef HEAD
#define NX 64
#define NY 64
#ifdef ANIMAL
#include "animalhead_weights.h"
#define API(x) animalhead_##x
#else
#include "birdhead_weights.h"
#define API(x) birdhead_##x
#endif
#else
#define NX 192
#define NY 128
#ifdef ANIMAL
#include "animal_weights.h"
#define API(x) animal_##x
#else
#include "bird_weights.h"
#define API(x) bird_##x
#endif
#endif
#define bird_run API(run)
#define bird_bytes API(bytes)
#define bird_nv12 API(nv12)
#define bird_oriented API(oriented)
typedef struct { _Alignas(16) int8_t input[NX*NY*3],buf[ARENA],pad[(NX+1)*(NY+1)*3]; Bird top[64]; } State;
int bird_bytes(void){return sizeof(State);}
static float minf(float x,float y){return x<y?x:y;}
static float maxf(float x,float y){return x>y?x:y;}
static int overlap(Bird a,Bird b){
 float i=maxf(0,minf(a.x2,b.x2)-maxf(a.x1,b.x1))*maxf(0,minf(a.y2,b.y2)-maxf(a.y1,b.y1));
 return i>.45f*((a.x2-a.x1)*(a.y2-a.y1)+(b.x2-b.x1)*(b.y2-b.y1)-i);
}
static int run(State *s,Bird *out,float t,int8_t *raw){
 const int8_t *h[9];net(s->input,s->buf,s->pad,h);
 const uint16_t *obj[]={sig0,sig3,sig6},*cls[]={sig2,sig5,sig8};
 const float *extent[]={exp1,exp4,exp7};
 Bird *top=s->top;int n=0,m=0;
 for(int l=0;l<3;l++){
  int step=8<<l,w=NX/step,p=w*(NY/step);
  const int8_t **a=h+3*l;
  if(raw){for(int k=0;k<3;k++){int len=k==1?p*4:p;memcpy(raw,a[k],len);raw+=len;}}
  for(int i=0;i<p;i++){
   uint32_t q=(uint32_t)obj[l][128+a[0][i]]*cls[l][128+a[2][i]];
   float score=(float)q*(1.f/4294836225.f);
   if(score<t || (n==64 && score<=top[63].score))continue;
   const int8_t *r=a[1]+4*i;
   float x=(i%w+(r[0]-zeros[l])*scales[l])*step,y=(i/w+(r[1]-zeros[l])*scales[l])*step;
   float u=extent[l][128+r[2]]*(step*.5f),v=extent[l][128+r[3]]*(step*.5f);
   int j=n<64?n++:63;
   while(j && top[j-1].score<score){top[j]=top[j-1];j--;}
   top[j]=(Bird){score,x-u,y-v,x+u,y+v};
  }
 }
 for(int i=0;i<n && m<32;i++){
  int j=0;while(j<m && !overlap(top[i],out[j]))j++;
  if(j==m)out[m++]=top[i];
 }
 return m;
}
int bird_run(void *ctx,const uint8_t *src,Bird *out,float t,int8_t *raw){
 State *s=ctx;for(int i=0;i<NX*NY*3;i++)s->input[i]=src[i]-128;return run(s,out,t,raw);
}
#ifndef HEAD
int bird_nv12(void *ctx,const uint8_t *nv,Bird *out,float t,int x,int y,int w,int h){
 if(w<192||h<128||w>528||h>352||x<0||y<0||x>528-w||y>352-h)return -1;
 State *s=ctx;int8_t *d=s->input;
 for(int j=0;j<128;j++){
  const uint8_t *a=nv+(y+(4*j+1)*h/512)*528,*b=nv+(y+(4*j+3)*h/512)*528;
  const uint8_t *uv=nv+(352+(y+(2*j+1)*h/256)/2)*528;
  for(int i=0;i<192;i++){
   int l=x+(4*i+1)*w/768,r=x+(4*i+3)*w/768,k=(x+(2*i+1)*w/384)&~1;
   int lum=((a[l]+a[r]+b[l]+b[r]+2)>>2)*16384+8192,cb=uv[k]-128,cr=uv[k+1]-128;
   *d++=eye_limit((lum+29032*cb)>>14,0,255)-128;
   *d++=eye_limit((lum-5638*cb-11700*cr)>>14,0,255)-128;
   *d++=eye_limit((lum+22970*cr)>>14,0,255)-128;
  }
 }
 return run(s,out,t,0);
}

#endif
/* Sample in the corrected frame, preserving NV12 chroma pairing. */
static inline int offset_xy(int u,int v,int w,int h,int dir,int x,int y){
 if(!dir)return (y+v)*528+x+u;
 if(dir==1)return (y+h-1-u)*528+x+v;
 if(dir==2)return (y+h-1-v)*528+x+w-1-u;
 return (y+u)*528+x+w-1-v;
}
int bird_oriented(void *ctx,const uint8_t *nv,Bird *out,float t,int x,int y,int w,int h,int dir){
#ifdef HEAD
 if((unsigned)dir>3||w<20||h<20||w>528||h>352||x<0||y<0||x>528-w||y>352-h)return -1;
#else
 if(!dir)return bird_nv12(ctx,nv,out,t,x,y,w,h);
 if((unsigned)dir>3||w<128||h<128||w>528||h>352||x<0||y<0||x>528-w||y>352-h)return -1;
 #endif
 int tw=dir&1?h:w,th=dir&1?w:h;
 State *s=ctx;int8_t *d=s->input;
 for(int j=0;j<NY;j++){
  int a=(4*j+1)*th/(4*NY),b=(4*j+3)*th/(4*NY);
  for(int i=0;i<NX;i++){
   int l=(4*i+1)*tw/(4*NX),r=(4*i+3)*tw/(4*NX);
   int k=offset_xy((2*i+1)*tw/(2*NX),(2*j+1)*th/(2*NY),w,h,dir,x,y);
   const uint8_t *uv=nv+352*528+(k/1056)*528+((k%528)&~1);
   int sum=nv[offset_xy(l,a,w,h,dir,x,y)]+nv[offset_xy(r,a,w,h,dir,x,y)]
           +nv[offset_xy(l,b,w,h,dir,x,y)]+nv[offset_xy(r,b,w,h,dir,x,y)];
   int lum=((sum+2)>>2)*16384+8192,cb=uv[0]-128,cr=uv[1]-128;
   *d++=eye_limit((lum+29032*cb)>>14,0,255)-128;
   *d++=eye_limit((lum-5638*cb-11700*cr)>>14,0,255)-128;
   *d++=eye_limit((lum+22970*cr)>>14,0,255)-128;
  }
 }
 return run(s,out,t,0);
}
