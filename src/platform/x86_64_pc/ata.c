
#include "kernel.h"
#include "../../arch/x86_64/io.h"

#define IO 0x1F0
#define CTRL 0x3F6
#define BSY 0x80
#define DRQ 8
#define ERR 0x21
#define TIMEOUT 5000000u
#define MAX_LBA (1u<<28)

char block_model[41];
u32 block_sectors;
static int present;
static u8 multiple=1,dirty;

static inline void delay(void){inb(CTRL);inb(CTRL);inb(CTRL);inb(CTRL);}

static int wait(int d){
    for(u32 t=0;t<TIMEOUT;t++){
        u8 s=inb(IO+7);
        if(!s||s==255) return -1;
        if(s&BSY){ __asm__ volatile("pause"); continue; }
        if(d&&(s&DRQ)) return 0;
        if(s&ERR) return -1;
        if(!d&&!(s&DRQ)) return 0;
    }
    return -1;
}
static inline void setup(u32 l, u32 n, u8 c){
    outb(IO+6,0xE0|(u8)(l>>24)); delay();
    outb(IO+2,(u8)n); outb(IO+3,(u8)l);
    outb(IO+4,(u8)(l>>8)); outb(IO+5,(u8)(l>>16));
    outb(IO+7,c); delay();
}

int block_init(void){
    u16 id[256];u32 n,m;
    present=0;block_sectors=0;block_model[0]=0;multiple=1;
    outb(CTRL,2);outb(IO+6,0xE0);delay();
    if(wait(0))return -1;
    outb(IO+2,0);outb(IO+3,0);outb(IO+4,0);outb(IO+5,0);
    outb(IO+7,0xEC);
    if(wait(1))return -1;
    insw(IO,id,256);
    if(wait(0)||(id[0]&0x8000)||!(id[49]&0x200))return -1;
    n=(u32)id[60]|((u32)id[61]<<16);
    if(!n)return -1;
    block_sectors=n>MAX_LBA?MAX_LBA:n;
    for(int i=0;i<20;i++){block_model[i*2]=id[27+i]>>8;block_model[i*2+1]=id[27+i];}
    for(int i=39;i>=0&&block_model[i]==' ';i--)block_model[i]=0;
    block_model[40]=0;
    if((id[47]>>8)==0x80&&(n=id[47]&255)>1){
        for(m=1;m<128&&(m<<1)<=n;m<<=1);
        outb(IO+2,(u8)m);outb(IO+7,0xC6);delay();
        if(!wait(0))multiple=(u8)m;
    }
    present=1;return 0;
}

static int transfer(u32 l,u32 n,void *buf,int wr){
    if(!present)return -1;
    if(!n)return 0;
    if(!buf||l>=block_sectors||n>block_sectors-l)return -1;
    u8 *p=buf,m=multiple;
    while(n){
        u32 c=n>256?256:n,left=c;
        u8 cmd=wr?(m>1?0xC5:0x30):(m>1?0xC4:0x20);
        setup(l,c,cmd);
        while(left){
            u32 b=m>1?(left<m?left:m):1;
            if(wait(1))return -1;
            if(wr)outsw(IO,p,b<<8);else insw(IO,p,b<<8);
            p+=b<<9;left-=b;
        }
        if(wait(0))return -1;
        l+=c;n-=c;
    }
    return 0;
}

int block_read(u32 lba, u32 count, void *buf){return transfer(lba,count,buf,0);}

int block_write(u32 lba, u32 count, const void *buf){
    if(transfer(lba,count,(void *)buf,1))return -1;
    dirty|=!!count;return 0;
}

int block_sync(void){                      /* one cache flush for all writes since the last one */
    if(!dirty)return 0;
    dirty=0;outb(IO+7,0xE7);delay();return wait(0);
}
