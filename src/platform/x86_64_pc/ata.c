#include "kernel.h"
#include "../../arch/x86_64/io.h"

#define BSY 0x80
#define DRQ 8
#define ERR 0x21
#define TIMEOUT 5000000u
#define MAX_LBA (1u<<28)

struct ata_dev { u16 io, ctrl; u8 drive, present, multiple, dirty; u32 sectors; };
static struct ata_dev dev[4];
struct block_dev block_devs[4];
u32 block_sectors;

static void delay(struct ata_dev *d){ inb(d->ctrl);inb(d->ctrl);inb(d->ctrl);inb(d->ctrl); }
static i32 wait(struct ata_dev *d,i32 drq){
    for(u32 t=0;t<TIMEOUT;t++){u8 s=inb(d->io+7);if(!s||s==255)return -1;if(s&BSY){__asm__ volatile("pause");continue;}if(drq&&(s&DRQ))return 0;if(!drq&&!(s&BSY))return s&ERR?-1:0;if(s&ERR)return -1;}return -1;
}
static void setup(struct ata_dev *d,u32 l,u32 n,u8 cmd){outb(d->io+6,(u8)(0xe0|(d->drive<<4)|(l>>24)));delay(d);outb(d->io+2,(u8)n);outb(d->io+3,(u8)l);outb(d->io+4,(u8)(l>>8));outb(d->io+5,(u8)(l>>16));outb(d->io+7,cmd);delay(d);}
static i32 transfer(struct ata_dev *d,u32 l,u32 n,void *buf,i32 wr){
    if(!d->present||!buf||(l>=d->sectors)||(n>d->sectors-l))return -1;u8 *p=buf;
    while(n){u32 c=n>256?256:n,left=c,u32m=d->multiple;u8 cmd=wr?(u32m>1?0xc5:0x30):(u32m>1?0xc4:0x20);setup(d,l,c,cmd);while(left){u32 b=u32m>1?(left<u32m?left:u32m):1;if(wait(d,1))return -1;if(wr)outsw(d->io,p,b<<8);else insw(d->io,p,b<<8);p+=b<<9;left-=b;}if(wait(d,0))return -1;l+=c;n-=c;}return 0;
}
static i32 identify(struct ata_dev *d,u16 id[256]){outb(d->ctrl,2);outb(d->io+6,(u8)(0xe0|(d->drive<<4)));delay(d);if(wait(d,0))return -1;outb(d->io+2,0);outb(d->io+3,0);outb(d->io+4,0);outb(d->io+5,0);outb(d->io+7,0xec);if(wait(d,1))return -1;insw(d->io,id,256);if(wait(d,0)||(id[0]&0x8000)||!(id[49]&0x200))return -1;return 0;}
static void discover_mbr(i32 id){struct block_dev *b=&block_devs[id];memset(b->part,0,sizeof b->part);if(id==0){b->root=1;return;}u8 s[512];if(block_read_dev(id,0,1,s)||s[510]!=0x55||s[511]!=0xaa)return;for(i32 i=0;i<4;i++){u8 *p=s+446+i*16;if(p[0]!=0&&p[0]!=0x80)return;if(!p[4])continue;u32 st=(u32)p[8]|((u32)p[9]<<8)|((u32)p[10]<<16)|((u32)p[11]<<24);u32 ct=(u32)p[12]|((u32)p[13]<<8)|((u32)p[14]<<16)|((u32)p[15]<<24);if(!ct||st>b->sectors||ct>b->sectors-st)return;b->part[i]=(struct block_part){p[4],1,p[0]==0x80,st,ct};for(i32 j=0;j<i;j++)if(b->part[j].present&&st<b->part[j].start+b->part[j].count&&b->part[j].start<st+ct)return;}}
i32 block_mbr_status(i32 id){if(id<0||id>=4||!block_devs[id].present)return -1;if(block_devs[id].root)return 0;u8 s[512];if(block_read_dev(id,0,1,s)||s[510]!=0x55||s[511]!=0xaa)return -1;for(i32 i=0;i<4;i++){u8 t=s[446+i*16+4];if(t==5||t==15||t==21||t==0xee)return -2;}return 1;}
i32 block_present(i32 id){return id>=0&&id<4&&block_devs[id].present;}
i32 block_init(void){memset(dev,0,sizeof dev);memset(block_devs,0,sizeof block_devs);block_sectors=0;u16 io[4]={0x1f0,0x1f0,0x170,0x170},ctrl[4]={0x3f6,0x3f6,0x376,0x376};for(i32 i=0;i<4;i++){dev[i].io=io[i];dev[i].ctrl=ctrl[i];dev[i].drive=i&1;u16 id[256];if(identify(&dev[i],id))continue;u32 n=(u32)id[60]|((u32)id[61]<<16);if(!n)continue;dev[i].sectors=n>MAX_LBA?MAX_LBA:n;dev[i].present=dev[i].multiple=1;struct block_dev *b=&block_devs[i];b->present=1;b->sectors=dev[i].sectors;if((id[47]>>8)==0x80&&(n=id[47]&255)>1){u32 m;for(m=1;m<128&&(m<<1)<=n;m<<=1){outb(dev[i].io+2,(u8)m);outb(dev[i].io+7,0xc6);delay(&dev[i]);if(!wait(&dev[i],0))break;}dev[i].multiple=(u8)m;}for(i32 j=0;j<20;j++){b->model[j*2]=id[27+j]>>8;b->model[j*2+1]=id[27+j];}for(i32 j=39;j>=0&&b->model[j]==' ';j--)b->model[j]=0;b->model[40]=0;discover_mbr(i);}if(block_devs[0].present){block_sectors=block_devs[0].sectors;block_devs[0].root=1;}return block_sectors?0:-1;}
i32 block_read_dev(i32 id,u32 l,u32 n,void *b){return id<0||id>=4?-1:transfer(&dev[id],l,n,b,0);}i32 block_write_dev(i32 id,u32 l,u32 n,const void *b){if(transfer(&dev[id],l,n,(void *)b,1))return -1;dev[id].dirty|=!!n;return 0;}i32 block_sync_dev(i32 id){if(id<0||id>=4||!dev[id].present)return -1;if(!dev[id].dirty)return 0;dev[id].dirty=0;outb(dev[id].io+7,0xe7);delay(&dev[id]);return wait(&dev[id],0);}i32 block_read(u32 l,u32 n,void *b){return block_read_dev(0,l,n,b);}i32 block_write(u32 l,u32 n,const void *b){return block_write_dev(0,l,n,b);}i32 block_sync(void){return block_sync_dev(0);}
