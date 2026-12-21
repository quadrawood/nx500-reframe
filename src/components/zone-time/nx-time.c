#define _LARGEFILE64_SOURCE
#include <sys/mman.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include <fcntl.h>
#include <sys/file.h>
extern int device_set_property(int,int,int);
static long mono(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return t.tv_sec;}
static int routed(void){
 FILE *f=fopen("/proc/net/route","r");if(!f)return 0;
 char line[300],dev[32];unsigned dst,gw,flags;int ok=0;
 while(fgets(line,sizeof line,f))
  if(sscanf(line,"%31s %x %x %x",dev,&dst,&gw,&flags)==4&&!dst&&gw&&(flags&1)&&(!strcmp(dev,"mlan0")||!strcmp(dev,"wlan0"))){ok=1;break;}
 fclose(f);return ok;
}
static int sample(const char *host,unsigned *addr){
 struct addrinfo hint={0},*ai;hint.ai_family=AF_INET;hint.ai_socktype=SOCK_DGRAM;
 if(getaddrinfo(host,"123",&hint,&ai))return 0;
 int s=socket(AF_INET,SOCK_DGRAM,0),ok=0;
 if(s<0){freeaddrinfo(ai);return 0;}
 struct timeval to={2,0};setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&to,sizeof to);
 unsigned req[12]={htonl(0x23000000)},ans[12];
 int fd=open("/dev/urandom",O_RDONLY);
 int len=fd<0?-1:read(fd,req+10,8);if(fd>=0)close(fd);
 unsigned ip=((struct sockaddr_in*)ai->ai_addr)->sin_addr.s_addr;
 if(len==8&&ip!=*addr&&!connect(s,ai->ai_addr,ai->ai_addrlen)&&send(s,req,48,0)==48&&recv(s,ans,48,0)==48){
  unsigned h=ntohl(ans[0]),stratum=(h>>16)&255,v=(h>>27)&7;
  unsigned sec=ntohl(ans[10])-2208988800U;
  if((h>>30)!=3&&(v==3||v==4)&&((h>>24)&7)==4&&stratum&&stratum<16&&!memcmp(req+10,ans+6,8)&&sec>=1735689600U&&sec<2147480000U){
   ok=sec+(ntohl(ans[11])>>31);*addr=ip;
  }
 }
 close(s);freeaddrinfo(ai);return ok;
}

// NX500 shared user preferences, read only. OEM keys 14 and 43.
static const short mins[]={0,-60,-120,-180,-210,-240,-300,-360,-420,-480,-540,-600,-660,720,660,600,570,540,480,420,390,360,345,330,300,270,240,210,180,120,60};
static int zone(void){
 int fd=open("/dev/mem",O_RDONLY|O_CLOEXEC|O_SYNC|O_NOFOLLOW);
 if(fd<0)return -1;
 void *p=mmap64(NULL,4096,PROT_READ,MAP_SHARED,fd,0x85440000LL);
 close(fd);if(p==MAP_FAILED)return -1;
 volatile const unsigned *v=p;
 unsigned z=v[11],dst=v[12];
 int ok=z<sizeof mins/sizeof mins[0]&&dst<2&&z==v[11]&&dst==v[12];
 munmap(p,4096);
 return ok?(int)(z*2+dst):-1;
}
static time_t local_target(int b,int z){
 long long desired=(long long)b+60*(mins[z/2]+60*(z%2));
 if(desired<0||desired>2147483647LL)return -1;
 time_t wall_epoch=desired;
 struct tm wall;
 if(!gmtime_r(&wall_epoch,&wall))return -1;
 wall.tm_isdst=-1;
 return mktime(&wall);
}
int main(void){
 int prev=-1;
 int lock=open("/tmp/nx-time-r2.lock",O_CREAT|O_RDWR|O_NOFOLLOW,0600);
 if(lock<0||flock(lock,LOCK_EX|LOCK_NB))return 1;
 fprintf(stderr,"ZoneTime started\n");
 const char *hosts[]={"ntp.aliyun.com","ntp1.aliyun.com","ntp2.aliyun.com","ntp3.aliyun.com"};
 long next=0;long long offset=0;int ready=0,failed=0;
 for(;;sleep(5)){
  if(!routed()){ready=failed=0;next=0;continue;}
  int z=zone();
  if(z<0){if(prev!=-2)fprintf(stderr,"menu zone unavailable, skip clock write\n");prev=-2;ready=0;continue;}
  if(z!=prev){prev=z;ready=0;next=0;failed=0;
   fprintf(stderr,"zone index=%d minutes=%d dst=%d\n",z/2,mins[z/2],z%2);
  }
  long m=mono();long long diff=(long long)time(NULL)-m;
  if(ready&&llabs(diff-offset)>3){ready=0;next=0;}
  if(m<next)continue;
  int a=0,b=0;long at=0;unsigned ip=0;
  for(int i=0;i<4;i++){
   int x=sample(hosts[i],&ip);if(!x)continue;
   if(a&&llabs((long long)x-a-(mono()-at))<=2){b=x;break;}
   a=x;at=mono();
  }
  fprintf(stderr,"ZoneTime network=%d system=%ld\n",b,(long)time(NULL));
  if(b&&routed()){
   // Original camera UI stores a wall clock via mktime, including on KST firmware.
   time_t target=local_target(b,z);
   if(zone()!=z){ready=0;next=0;continue;}
   if(target<0||llabs((long long)target-b)>86400)continue;
   fprintf(stderr,"ZoneTime camera target=%ld\n",(long)target);
   b=target;
   if(llabs((long long)b-time(NULL))>2){
    int rc=device_set_property(14,0,b);
    sleep(1);
    if(llabs((long long)time(NULL)-b)>3 && zone()==z){
     struct timeval tv={b+1,0};settimeofday(&tv,NULL);
    }
    fprintf(stderr,"NXTIME RTC=%d verified=%d\n",rc,llabs((long long)time(NULL)-b)<=3);
   }
   if(llabs((long long)time(NULL)-b)<=3){
    ready=1;offset=(long long)time(NULL)-mono();next=mono()+1800;failed=0;continue;
   }
  }
  next=mono()+(failed++<3?20:180);
 }
}
