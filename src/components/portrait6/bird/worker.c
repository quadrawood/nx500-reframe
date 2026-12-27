/* SPDX-License-Identifier: AGPL-3.0-only
 * The callback is the sole tracker owner. One worker receives private NV12 copies.
 * No pointer into a camera-owned object crosses the handoff.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <semaphore.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/resource.h>
#include "bird.h"
#include "../focus_mode.h"
#include "../yn_note.h"
struct yn_job_note yn_note;
#include "../eye-af/src/eye_policy.h"
typedef struct eye_box Box;
enum { W=528,H=352,L=12, FREE=0,BUSY=1,DONE=2 };
static _Alignas(16) unsigned char arena[396000];
static _Alignas(16) uint8_t snapshot[W*H*3/2];
static int state,started;
static unsigned epoch;
static sem_t wake;
static int (*waiter)(sem_t*),(*post)(sem_t*);
struct task { unsigned gen,stamp; int kind; Box roi; int n; Bird out[32]; int dir; unsigned cost; int mode,head_index; float confidence; Box head,anchor;unsigned head_ms,id,wake_ms,run_ms,done_ms; };
static struct task job;
/* Producer-owned until bird_dispatch publishes BUSY. */
static unsigned serial;
static int staged;
int nxl_direction(void);
struct track {unsigned gen,last,next,seen,turn,weak_after,rest_until,slow_until;int weak,pose,fast,recover,dx,dy,quiet; int valid,confirmed,failed; Box b; uint8_t ref[L*L];};
static struct track tr;
static unsigned still_since;
static Box still_box;
static int preferred,detected;
static inline int lim(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
static unsigned ms(void){
 struct timespec t;
 return clock_gettime(CLOCK_MONOTONIC,&t)?0:(unsigned)t.tv_sec*1000u+(unsigned)t.tv_nsec/1000000;
}
static void record_job(unsigned spent){
 static unsigned count;
 if(count>=1200)return;
 int fd=open("/tmp/yn166.on",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
 if(fd<0)return;
 close(fd);
 fd=open("/tmp/ynbird.csv",O_WRONLY|O_CREAT|O_APPEND|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC,0644);
 if(fd<0)return;
 char line[128];
 int n=snprintf(line,sizeof line,"%u,%d,%d,%d,%d,%d,%u,%d,%d\n",job.stamp,job.kind,job.roi.x,job.roi.y,job.roi.w,job.roi.h,spent,job.n,job.n>0?(int)(job.out[0].score*1000):0);
 if(n>0 && (unsigned)n<sizeof line && write(fd,line,n)==n)count++;
 close(fd);
}
static Box convert(Bird,Box);
static Box unproject(Bird p,Box r,int nx,int ny);
static int wants_head(int mode){return mode==focus_bird_head||mode==focus_animal_head;}
/* One crop per snapshot. The worker never reads the callback's tracker state. */
static void refine_job(void){
 job.head_index=-1;
 if(!wants_head(job.mode)||job.n<=0)return;
 const float body_floor=job.kind==0?.56f:.50f;
 for(int i=0;i<job.n;i++){
  if(job.out[i].score<body_floor)break;
  Box b=convert(job.out[i],job.roi);
  if(b.w<20||b.h<20||!eye_box_in_frame(b,W,H))continue;
  Bird p[32];
  int animal=job.mode==focus_animal_head;
  int n=(animal?animalhead_oriented:birdhead_oriented)(arena,snapshot,p,animal?.10f:.11f,b.x,b.y,b.w,b.h,job.dir);
  for(int k=0;k<n;k++){
   Box h=unproject(p[k],b,64,64);
   if(h.w<9||h.h<9||h.w*h.h*10>=b.w*b.h*9||!eye_box_in_frame(h,W,H))continue;
   job.head_index=i;job.confidence=p[k].score;job.head=h;break;
  }
  break;
 }
}
static void infer_job(void){
 Box r=job.roi;
 unsigned t=ms();job.run_ms=t;
 job.n=(focus_is_animal(job.mode)?animal_oriented:bird_oriented)(arena,snapshot,job.out,job.kind==0?.30f:job.kind==2?.50f:job.kind==4?.56f:.60f,r.x,r.y,r.w,r.h,job.dir);
 unsigned split=ms();refine_job();
 unsigned end=ms();job.done_ms=end;job.head_ms=end-split;job.cost=end-t;record_job(job.cost);
 __atomic_store_n(&state,DONE,__ATOMIC_RELEASE);
}
static void *worker(void *unused){
 (void)unused;
 /* Yield CPU priority to camera preview/AF callback threads on dual-core A9. */
 (void)setpriority(PRIO_PROCESS,0,5);
 for(;;){
  if(waiter(&wake)){if(errno==EINTR)continue;return NULL;}
  if(__atomic_load_n(&state,__ATOMIC_ACQUIRE)==BUSY)infer_job();
 }
}
void bird_invalidate(void){__atomic_add_fetch(&epoch,1,__ATOMIC_ACQ_REL);}
int bird_start(void){
 int expected=0;
 if(!__atomic_compare_exchange_n(&started,&expected,-1,0,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return expected==1;
 if(bird_bytes()>(int)sizeof arena||animal_bytes()>(int)sizeof arena||
    birdhead_bytes()>(int)sizeof arena||animalhead_bytes()>(int)sizeof arena)return 0;
 void *p=dlopen("libpthread.so.0",RTLD_NOW);
 if(!p)return 0;
 int (*create)(pthread_t*,const pthread_attr_t*,void*(*)(void*),void*)=dlsym(p,"pthread_create");
 int (*detach)(pthread_t)=dlsym(p,"pthread_detach");
 int (*init)(sem_t*,int,unsigned)=dlsym(p,"sem_init");
 waiter=dlsym(p,"sem_wait");post=dlsym(p,"sem_post");
 pthread_t id;
 if(!create||!detach||!init||!waiter||!post||init(&wake,0,0)||create(&id,NULL,worker,NULL))return 0;
 detach(id);
 __atomic_store_n(&started,1,__ATOMIC_RELEASE);
 return 1;
}
/* Zero-mean luma distance on a 12x12 inner grid. Reject low contrast and stale patches. */
static int patch(const uint8_t *img,Box b,uint8_t *ref,int set){
 int err=0,sum=0,peak=0,low=255,delta[L*L],k=0;
 for(int j=0;j<L;j++){
  int y=b.y+b.h*(2*j+5)/32;
  for(int i=0;i<L;i++){
   int v=img[y*W+b.x+b.w*(2*i+5)/32];
   if(v>peak)peak=v;
   if(v<low)low=v;
   if(set)ref[k]=v;
   delta[k]=v-ref[k];sum+=delta[k];k++;
  }
 }
 if(peak-low<19)return 1000;
 int mean=sum/(L*L);
 for(int i=0;i<L*L;i++){int v=delta[i]-mean;err+=v<0?-v:v;}
 return err/(L*L)+(mean<0?-mean:mean)/3;
}
/* Bounded translation recovery for a whip pan or direction reversal.
 * Require stronger photometric agreement than the normal local search. */
static int relocation_budget;
static int relocate(const uint8_t *img,Box *b,uint8_t *ref,int wide){
 Box best=*b;
 int least=1000;
 int radius=wide?40:24;
 for(int y=-radius;y<=radius;y+=4)for(int x=-radius;x<=radius;x+=4){
  Box v=*b;v.x+=x;v.y+=y;
  if(!eye_box_in_frame(v,W,H))continue;
  int e=patch(img,v,ref,0);
  if(e<least){least=e;best=v;}
  if(e<=1)goto found;
 }
found:
 for(int step=2;step;step/=2){
  Box a=best;
  for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
   Box v=a;v.x+=x*step;v.y+=y*step;
   if(!eye_box_in_frame(v,W,H))continue;
   int e=patch(img,v,ref,0);
   if(e<least){least=e;best=v;}
  }
 }
 if(least>11)return 0;
 *b=best;return 1;
}
static int follow(const uint8_t *img,Box *box,uint8_t *ref,int wide){
 Box start=*box,best=start;
 int min=patch(img,start,ref,0);
 if(min<=3)return 1;
 for(int step=wide?12:6;step;step/=2){
  Box anchor=best;
  for(int y=-1;y<=1;y++)for(int x=-1;x<=1;x++){
   if(!x&&!y)continue;
   Box b=anchor;b.x+=x*step;b.y+=y*step;
   if(!eye_box_in_frame(b,W,H))continue;
   int d=patch(img,b,ref,0);
   if(d<min){min=d;best=b;}
  }
 }
 if(min>22)return 0;
 *box=best;return 1;
}
/* SPDX-License-Identifier: AGPL-3.0-only */


/* Keep the last detector-confirmed templates immutable. All angles are
 * relative to that observation, in image degrees, positive CCW. */
static int roll_sin(int degrees)
{
    static const int16_t quarter[91]={
        0,286,572,857,1143,1428,1713,1997,2280,2563,2845,3126,3406,
        3686,3964,4240,4516,4790,5063,5334,5604,5872,6138,6402,6664,6924,
        7182,7438,7692,7943,8192,8438,8682,8923,9162,9397,9630,9860,10087,
        10311,10531,10749,10963,11174,11381,11585,11786,11982,12176,12365,12551,12733,
        12911,13085,13255,13421,13583,13741,13894,14044,14189,14330,14466,14598,14726,
        14849,14968,15082,15191,15296,15396,15491,15582,15668,15749,15826,15897,15964,
        16026,16083,16135,16182,16225,16262,16294,16322,16344,16362,16374,16382,16384,
    };
    if (degrees<0) degrees+=360;
    if (degrees>=360) degrees-=360;
    int a=degrees>=180 ? degrees-180 : degrees;
    int v=quarter[a>90?180-a:a];
    return degrees>=180 ? -v : v;
}

/* Bounded angular search adapted from portrait/native/face-roll.h.
 * The reference stays fixed until a detector observation. */
static int roll_test(const uint8_t *img, Box origin,const uint8_t *ref,int a,int dx,int dy){
 int co=roll_sin(a+90),si=roll_sin(a);
 int sum=0,ss=0,dot=0,t=0,tt=0;
 for(int j=0;j<L;j++){
  int y=2*(origin.y+origin.h*(2*j+5)/32)+1-H;
  for(int i=0;i<L;i++){
   int x=2*(origin.x+origin.w*(2*i+5)/32)+1-W;
   int u=((x*co+y*si+(W<<14))>>15)+dx;
   int v=((y*co-x*si+(H<<14))>>15)+dy;
   if((unsigned)u>=W||(unsigned)v>=H)return 0;
   int p=img[v*W+u],q=ref[j*L+i];
   sum+=p;ss+=p*p;t+=q;tt+=q*q;dot+=p*q;
  }
 }
 int e=ss*L*L-sum*sum,f=tt*L*L-t*t,c=dot*L*L-t*sum;
 if(c<=0||e<L*L*L*L*10||f<L*L*L*L*10)return 0;
 uint64_t k=(unsigned)c>>5;
 return (int)(k*k*1024/((uint64_t)(e>>5)*(f>>5)));
}
struct spin {Box src;int a,rate,dx,dy;};
static int spin_follow(const uint8_t *img,Box *b,uint8_t *ref,struct spin *s,int wide){
 if(!s->a){
  Box tmp=*b;
  int normal=follow(img,&tmp,ref,wide);
  if(relocation_budget&&(!normal||patch(img,tmp,ref,0)>12)&&b->w>=24&&b->h>=24){
   --relocation_budget;
   Box moved=*b;
   yn_note.wide=1;
   if(relocate(img,&moved,ref,wide)){tmp=moved;normal=1;yn_note.wide=2;}
  }
  if(normal){
   *b=tmp;s->dx=tmp.x-s->src.x;s->dy=tmp.y-s->src.y;
   return 1;
  }
 }
 Box r=s->src;
 if(r.w<26||r.h<26)return 0;
 int dx=s->dx,dy=s->dy,best=0,angle=s->a;
 int guess[]={s->a+s->rate,s->a,s->a+s->rate-2,s->a+s->rate+2};
 for(int i=0;i<4&&best<940;i++){
  int a=lim(guess[i],-180,180);
  int v=roll_test(img,r,ref,a,dx,dy);
  if(v>best){best=v;angle=a;}
 }
 if(best<740){
  int radius=wide?36:18;
  for(int d=-radius;d<=radius;d+=2){
   int a=lim(s->a+d,-180,180);
   int v=roll_test(img,r,ref,a,dx,dy);
   if(v>best){best=v;angle=a;}
  }
 }
 if(best<920){
  int base=angle;
  for(int d=-1;d<=1;d+=2){
   int a=lim(base+d,-180,180),v=roll_test(img,r,ref,a,dx,dy);
   if(v>best){best=v;angle=a;}
  }
 }
 if(best>260&&best<910){
  for(int step=2;step;step--){
   int x=dx,y=dy;
   for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++){
    int v=roll_test(img,r,ref,angle,x+i*step,y+j*step);
    if(v>best){best=v;dx=x+i*step;dy=y+j*step;}
   }
  }
 }
 if(best<660)return 0;
 int c=roll_sin(angle+90),sn=roll_sin(angle);
 int x=2*r.x+r.w-W,y=2*r.y+r.h-H;
 int cx=W/2+((x*c+y*sn)>>15)+dx,cy=H/2+((y*c-x*sn)>>15)+dy;
 int ww=(c*c/16384*r.w+sn*sn/16384*r.h+8192)>>14;
 int hh=r.w+r.h-ww;
 Box q={cx-ww/2,cy-hh/2,ww,hh};
 if(!eye_box_in_frame(q,W,H))return 0;
 *b=q;s->rate=lim(angle-s->a,-16,16);s->a=angle;s->dx=dx;s->dy=dy;
 return 1;
}

static struct spin motion;
static int similar(Box a,Box b){
 int x=lim(a.x+a.w,0,b.x+b.w)-lim(a.x,b.x,W);
 int y=lim(a.y+a.h,0,b.y+b.h)-lim(a.y,b.y,H);
 return x>0 && y>0 && 7*x*y>=2*(a.w*a.h+b.w*b.h);
}
static Box convert(Bird p,Box r){return unproject(p,r,192,128);}
static Box unproject(Bird p,Box r,int nx,int ny){
 int dir=job.dir;
 int ow=r.w,oh=r.h;
 if(dir&1){r.w=oh;r.h=ow;}
 int x=lim((int)(p.x1*r.w/nx+.5f),0,r.w),y=lim((int)(p.y1*r.h/ny+.5f),0,r.h);
 int u=lim((int)(p.x2*r.w/nx+.5f),0,r.w),v=lim((int)(p.y2*r.h/ny+.5f),0,r.h);
 if(dir==1)return (Box){r.x+y,r.y+oh-u,v-y,u-x};
 if(dir==2)return (Box){r.x+ow-u,r.y+oh-v,u-x,v-y};
 if(dir==3)return (Box){r.x+ow-v,r.y+x,v-y,u-x};
 return (Box){r.x+x,r.y+y,u-x,v-y};
}
/* All fine state belongs to the serialized callback. A weak observation needs
 * a second spatially consistent detection. Never keep a head across body loss. */
struct fine_track {Box b; uint8_t ref[L*L];unsigned seen;int valid,locked;};
static struct fine_track fine;
static int inside(Box h,Box b){
 int x=h.x+h.w/2-b.x,y=h.y+h.h/2-b.y;
 return eye_box_in_frame(h,W,H)&&x>=0&&y>=0&&x<b.w&&y<b.h;
}
static void follow_head(const uint8_t *img,Box prior,unsigned now){
 if(!fine.valid)return;
 Box h=fine.b;
 h.x+=tr.b.x-prior.x;h.y+=tr.b.y-prior.y;
 if(!tr.valid || now-fine.seen>290 || !inside(h,tr.b) ||
    !follow(img,&h,fine.ref,0)||!inside(h,tr.b)){
  fine.valid=fine.locked=0;return;
 }
 fine.b=h;
}
static void accept_head(const uint8_t *img,int index,float body_score,Box src,Box body,unsigned now){
 if(!tr.valid || !fine.valid || !inside(fine.b,body))fine.locked=fine.valid=0;
 if(index!=job.head_index || !wants_head(job.mode))return;
 Box h=job.head;
 uint8_t ref[L*L];
 if(patch(snapshot,h,ref,1)!=0)return;
 h.x+=body.x-src.x;h.y+=body.y-src.y;
 if(!inside(h,body)||!follow(img,&h,ref,1)||!inside(h,body))return;
 int same=fine.valid && similar(h,fine.b);
 if(fine.locked&&!same&&now-fine.seen<=290)return;
 if(same){
  /* Smooth only small changes, with fresh pixels for the smoothed box. */
  Box q={(h.x+fine.b.x+1)/2,(h.y+fine.b.y+1)/2,
         (h.w+fine.b.w+1)/2,(h.h+fine.b.h+1)/2};
  if(inside(q,body))h=q;
 }
 if(patch(img,h,ref,1))return;
 /* Gate immediate single-frame head lock by both head and body confidence to
  * suppress false-positive head boxes on uncertain/background detections. */
 fine.locked=(same && job.confidence>=.22f) || (job.confidence>=.42f && body_score>=.62f);
 fine.valid=1;fine.seen=now;fine.b=h;
 memcpy(fine.ref,ref,sizeof ref);
}
/* Only the producer reads tr. Motion is measured in preview coordinates.
 * Never move a box unless the actual pixels agree with the proposal. */
static int projected(const uint8_t *img, Box *b, uint8_t *ref, struct spin *r,int dx,int dy){
 if((!dx&&!dy)||r->a||dx<-64||dx>64||dy<-64||dy>64)return 0;
 Box q=*b;q.x+=dx;q.y+=dy;
 if(!eye_box_in_frame(q,W,H))return 0;
 int d=patch(img,q,ref,0);
 if(d>12 || d>=patch(img,*b,ref,0))return 0;
 if(d>3 && !follow(img,&q,ref,0))return 0;
 *b=q;r->dx=q.x-r->src.x;r->dy=q.y-r->src.y;return 1;
}
/* Check a just-returned observation before clearing a lost lock. Never
 * renew from prediction alone. Use the job's own pixels as the reference.
 * A maximum of one extra local alignment per callback, no second wide scan. */
static int rescue_box(const uint8_t *img,Box *b,uint8_t *ref,struct spin *r){
 if(!similar(job.anchor,*b))return 0;
 Box q=*b;
 q.x+=tr.b.x-job.anchor.x+lim(tr.dx,-24,24);
 q.y+=tr.b.y-job.anchor.y+lim(tr.dy,-24,24);
 if(!eye_box_in_frame(q,W,H))q=*b;
 if(!follow(img,&q,ref,1))return 0;
 int e=patch(img,q,ref,0);
 yn_note.texture=e;
 if(e>14)return 0;
 Box expect=tr.b;
 expect.x=lim(expect.x+lim(tr.dx,-24,24),0,W-expect.w);
 expect.y=lim(expect.y+lim(tr.dy,-24,24),0,H-expect.h);
 if(!similar(q,expect)&&!similar(q,tr.b))return 0;
 r->dx=q.x-b->x;r->dy=q.y-b->y;
 *b=q;
 return 1;
}
static void accept(const uint8_t *img,unsigned now,int rescue){
 if(job.gen!=tr.gen){yn_note.reject=1;return;}
 if(job.cost>125){tr.next=now+100;tr.slow_until=now+1200;}
 if(now-job.stamp>220){yn_note.reject=2;return;}
 if((job.kind==2||job.kind==3)&&!tr.valid){yn_note.reject=3;return;}
 if(rescue && (!tr.confirmed||job.kind!=2||job.dir!=preferred||
    now-tr.seen>440||!job.n||job.out[0].score<.65f)){
  yn_note.reject=4;return;
 }
 if(!tr.valid && tr.pose && tr.pose!=job.dir+1 && job.kind!=4 && tr.turn==0){yn_note.reject=5;return;}
 yn_note.reject=job.n?7:6;
 for(int i=0;i<(rescue?1:job.n);i++){
  Box b=convert(job.out[i],job.roi);
  int weak=job.kind==0 && job.out[i].score<.56f;
  if(b.w<20||b.h<20||!eye_box_in_frame(b,W,H))continue;
  /* A low score can propose a crop but can never reach AF unverified. */
  if(weak && ((int32_t)(now-tr.weak_after)<0 || (b.w>60 && b.h>60) ||
      b.w>((job.dir&1)?116:174) || b.h>((job.dir&1)?174:116)))continue;
  if(job.kind==1 && (b.w>job.roi.w*3/4||b.h>job.roi.h*7/8||
     (job.roi.x>0 && b.x<=job.roi.x+2)||(job.roi.y>0 && b.y<=job.roi.y+2)||
     (job.roi.x+job.roi.w<W && b.x+b.w>=job.roi.x+job.roi.w-2)||
     (job.roi.y+job.roi.h<H && b.y+b.h>=job.roi.y+job.roi.h-2)))continue;
  uint8_t ref[L*L];
  struct spin spin={.src=b};
  if(patch(snapshot,b,ref,1)>0)continue;
  if(rescue){
   if(!rescue_box(img,&b,ref,&spin)){yn_note.reject=8;return;}
   yn_note.rescue=2;
   tr.quiet=0;
   tr.dx=lim(b.x-tr.b.x,-24,24);tr.dy=lim(b.y-tr.b.y,-24,24);
   if(fine.valid){
    Box last=tr.b;tr.b=b;follow_head(img,last,now);tr.b=last;
   }
  }else{
  int aligned=tr.valid && (job.kind==2||job.kind==3) &&
     projected(img,&b,ref,&spin,tr.b.x-job.anchor.x,tr.b.y-job.anchor.y);
  if(!aligned && !spin_follow(img,&b,ref,&spin,1))continue;
  if(tr.valid&&!similar(tr.b,b)){yn_note.reject=9;continue;}
  }
  yn_note.reject=0;
  accept_head(img,i,job.out[i].score,spin.src,b,now);
  yn_note.accepted=i+1;
  motion=spin;preferred=detected=job.dir;
  if(weak)tr.weak_after=now+650;
  tr.weak=weak;
  if(tr.valid||job.out[i].score>=(job.kind==1?.65f:.72f))tr.turn=0;
  tr.confirmed=tr.valid||job.out[i].score>=(job.kind==1?.65f:.72f);tr.valid=1;tr.failed=0;tr.seen=now;tr.b=b;
  memcpy(tr.ref,ref,sizeof ref);
  if(!tr.confirmed||job.out[i].score<.60f||!similar(job.anchor,b))tr.quiet=0;
  else if(tr.quiet && still_since)still_box=b;
  if(job.cost<=125 && (int32_t)(now-tr.slow_until)>=0)
   tr.next=tr.confirmed?job.stamp+(tr.fast?110:tr.quiet>=5&&(!wants_head(job.mode)||(fine.locked&&job.head_index==i))?280:150):now;
  return;
 }
 if(rescue)return;
 if(tr.valid && tr.confirmed && tr.quiet>=5 && (int32_t)(now-tr.slow_until)>=0){
  tr.quiet=0;tr.next=now;
 }
 if(tr.valid && (!tr.confirmed||++tr.failed>=2)){
  tr.quiet=tr.dx=tr.dy=0;
  tr.recover=tr.confirmed;tr.valid=tr.confirmed=tr.weak=0;
 }
}
/* A single serialized callback owns staged. Cancellation never touches a
 * running worker. The private frame becomes visible only at dispatch. */
void bird_dispatch(int mode){
 if(!staged)return;
 staged=0;
 if(!mode||mode!=job.mode||job.gen!=__atomic_load_n(&epoch,__ATOMIC_ACQUIRE))return;
 job.wake_ms=ms();
 __atomic_store_n(&state,BUSY,__ATOMIC_RELEASE);
 if(post(&wake))__atomic_store_n(&state,FREE,__ATOMIC_RELEASE);
}
static void lose_body(unsigned now){
 tr.quiet=0;still_since=0;
 tr.recover=tr.confirmed && now-tr.seen<=440;
 if(tr.confirmed)tr.turn=0;
 tr.valid=tr.confirmed=tr.weak=0;
 fine.valid=fine.locked=0;
 if(tr.recover && (int32_t)(now-tr.slow_until)>=0)tr.next=now;
 tr.dx=tr.dy=0;
}
int bird_frame(const uint8_t *img,Box *box,int reset,int mode,Box *parent){
 staged=0;
 unsigned now=ms();
 if(reset)bird_invalidate();
 unsigned gen=__atomic_load_n(&epoch,__ATOMIC_ACQUIRE);
 if(!img||!now||__atomic_load_n(&started,__ATOMIC_ACQUIRE)!=1)return 0;
 if(tr.gen!=gen||!tr.last||now-tr.last>350){
  if(tr.gen==gen){bird_invalidate();gen=__atomic_load_n(&epoch,__ATOMIC_ACQUIRE);}
  preferred=detected=0;still_since=0;fine.valid=fine.locked=0;
  tr=(struct track){.gen=gen,.next=now,.slow_until=now,.weak_after=now,.rest_until=now};
 }
 tr.last=now;relocation_budget=1;
 int hint=nxl_direction();
 if(tr.pose!=hint+1){
  tr.pose=hint+1;
  if(hint>=0&&!tr.valid){
   tr.turn=0;tr.recover=0;
   if((int32_t)(now-tr.slow_until)>=0)tr.next=now;
  }
 }
 Box prior=tr.b;
 int failed_now=0;
 if(tr.valid){
  yn_note.ref_x=prior.x;yn_note.ref_y=prior.y;yn_note.ref_w=prior.w;yn_note.ref_h=prior.h;
 }
 if(tr.valid){
  int predicted=now-tr.seen<=440 && tr.confirmed &&
     projected(img,&tr.b,tr.ref,&motion,tr.dx,tr.dy);
  yn_note.predicted=predicted;
  if(now-tr.seen>440||(!predicted&&!spin_follow(img,&tr.b,tr.ref,&motion,0))){
   /* Keep reference and velocity available until DONE is consumed. */
   failed_now=1;
  }else{
   tr.dx=tr.b.x-prior.x;tr.dy=tr.b.y-prior.y;
   int speed=tr.dx*tr.dx+tr.dy*tr.dy;
   int side=tr.b.w<tr.b.h?tr.b.w:tr.b.h;
   int eps=lim(side/24,2,6);
   int stable=tr.confirmed&&!tr.failed&&!motion.a&&speed<=eps*eps;
   if(stable){
    yn_note.texture=patch(img,tr.b,tr.ref,0);
    stable=yn_note.texture<=12;
   }
   if(stable && still_since){
    int x=2*(tr.b.x-still_box.x)+tr.b.w-still_box.w;
    int y=2*(tr.b.y-still_box.y)+tr.b.h-still_box.h;
    int dw=tr.b.w-still_box.w,dh=tr.b.h-still_box.h;
    stable=x*x+y*y<=9*eps*eps&&dw*dw+dh*dh<=6*eps*eps;
   }
   if(stable){
    if(!still_since){still_since=now;still_box=tr.b;}
    yn_note.still_ms=now-still_since;
    if(yn_note.still_ms>=380)tr.quiet=5;
    else if(speed<=1&&yn_note.texture<=6){if(tr.quiet<5)++tr.quiet;}
    else tr.quiet=1;
    if(tr.quiet==5)tr.fast=0;
   }else{
    if(tr.quiet>=5 && now-tr.seen>80 && (int32_t)(now-tr.slow_until)>=0)tr.next=now;
    tr.quiet=0;still_since=0;
   }
   if(speed>=36 && tr.confirmed && !tr.fast && (int32_t)(now-tr.rest_until)>=0){
    tr.fast=4;tr.rest_until=now+1400;
   }
   int delta=motion.a>=0?(motion.a+45)/90:-((45-motion.a)/90);
   preferred=(detected+delta+4)&3;
  }
 }
 if(!failed_now)follow_head(img,prior,now);
 if(__atomic_load_n(&state,__ATOMIC_ACQUIRE)==DONE){
  if(job.gen==gen){
   yn_note.kind=job.kind;yn_note.dir=job.dir;yn_note.elapsed=job.cost;
   yn_note.head_ms=job.head_ms;yn_note.age=now-job.stamp;yn_note.n=job.n;
   yn_note.result_id=job.id;yn_note.wake_ms=job.wake_ms;
   yn_note.run_ms=job.run_ms;yn_note.done_ms=job.done_ms;
   if(job.n>0){
    yn_note.score=(int)(job.out[0].score*1000);
    Box v=convert(job.out[0],job.roi);
    yn_note.det_x=v.x;yn_note.det_y=v.y;yn_note.det_w=v.w;yn_note.det_h=v.h;
   }
   if(job.head_index>=0)yn_note.head_score=(int)(job.confidence*1000);
  }
  if(failed_now){
   yn_note.rescue=1;
  }
  accept(img,now,failed_now);
  __atomic_store_n(&state,FREE,__ATOMIC_RELEASE);
 }
 if(failed_now && yn_note.rescue!=2)lose_body(now);
 if(!tr.quiet||!tr.valid)still_since=0;
 if((int32_t)(now-tr.next)>=0 && __atomic_load_n(&state,__ATOMIC_ACQUIRE)==FREE){
  int kind=0,dir=preferred;
  if(!tr.valid && !tr.recover && hint>=0){
   unsigned idx=tr.turn++;
   dir=hint;
   if(idx%6==3){
    static const unsigned char alt[]={2,1,3};
    dir=(dir+alt[(idx/6)%3])&3;
   }else if(idx%6==1||idx%6==5)kind=1;
  }else if(!tr.valid && !tr.recover){
   static const unsigned char turns[]={0,0,1,0,3,0,0,2};
   unsigned slot=tr.turn++%8;
   dir=(preferred+turns[slot])&3;
   if(slot==1||slot==5)kind=1;
  }
  Box r=dir&1?(Box){120,0,288,352}:(Box){0,0,W,H};
  if(tr.valid||tr.recover){
   int small=tr.b.w<140&&tr.b.h<100;
   int w=(dir&1)?(small?200:288):(small?300:432);
   int h=(dir&1)?(small?300:352):(small?200:288);
   if(tr.weak){w=(dir&1)?128:192;h=(dir&1)?192:128;}
   else if(tr.b.w>w*4/5||tr.b.h>h*4/5){w=W;h=H;}
   int dx=tr.confirmed||tr.recover?lim(2*tr.dx,-24,24):0;
   int dy=tr.confirmed||tr.recover?lim(2*tr.dy,-24,24):0;
   r=(Box){lim(tr.b.x+dx+(tr.b.w-w)/2,0,W-w)&~1,lim(tr.b.y+dy+(tr.b.h-h)/2,0,H-h)&~1,w,h};
   kind=tr.recover?4:tr.weak?3:2;tr.recover=0;
  }else if(kind==1){
   /* Cycle center + 4 overlapping quadrants so small off-center birds/animals
    * (<32 px at full-frame 192x128) get local zoom coverage. */
   static const Box h_crops[5]={
    {132,88,264,176},{0,0,288,192},{240,0,288,192},{0,160,288,192},{240,160,288,192}
   };
   static const Box v_crops[5]={
    {176,44,176,264},{0,0,192,288},{336,0,192,288},{0,64,192,288},{336,64,192,288}
   };
   unsigned crop_idx=(tr.turn/2)%5;
   r=(dir&1)?v_crops[crop_idx]:h_crops[crop_idx];
  }
  job.id=++serial;
  yn_note.next_id=job.id;yn_note.queued=kind+1;
  job.anchor=tr.b;job.mode=mode;job.dir=dir;
  job.gen=gen;job.stamp=now;job.roi=r;job.kind=kind;
  memcpy(snapshot,img,sizeof snapshot);
  unsigned gap=tr.valid?(tr.fast?110:tr.quiet>=5&&(!wants_head(mode)||fine.locked)?280:150):(tr.turn>=12?275:160);
  if(tr.fast)--tr.fast;
  if((int32_t)(now-tr.slow_until)<0)gap=300;
  tr.next=now+gap;
  staged=1;
 }
 yn_note.quiet=tr.quiet;
 if(!tr.confirmed||!tr.valid||tr.gen!=__atomic_load_n(&epoch,__ATOMIC_ACQUIRE))return 0;
 *box=tr.b;
 if(wants_head(mode)&&fine.valid&&fine.locked&&inside(fine.b,tr.b)){
  *parent=tr.b;*box=fine.b;
 }
 return 1;
}
