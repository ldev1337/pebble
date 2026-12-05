#include "kernel.h"

static int d_lookup(struct mount *m, const char *rel, struct vnode *o){
    if(rel[0]=='/'&&!rel[1]){*o=(struct vnode){m,0,0,-1,KT_DIR};return 0;}
    if(rel[0]!='/')return E_NOENT;
    int id=-1,p=-1;const char *n=rel+1;
    if(n[0]!='h'||n[1]!='d'||n[2]<'0'||n[2]>'3')return E_NOENT;
    id=n[2]-'0';if(!n[3]){if(!block_present(id))return E_NOENT;*o=(struct vnode){m,(u64)block_devs[id].sectors*512,0,id,KT_BLOCK};return 0;}
    if(n[3]!='p'||n[4]<'1'||n[4]>'4'||n[5])return E_NOENT;p=n[4]-'1';if(!block_present(id)||!block_devs[id].part[p].present)return E_NOENT;
    struct block_part *q=&block_devs[id].part[p];*o=(struct vnode){m,(u64)q->count*512,(u64)q->start,id,KT_BLOCK};return 0;
}
static int d_readdir(struct mount *m,const char *rel,int idx,struct kdirent *d){
    (void)m;if(!(rel[0]=='/'&&!rel[1]))return E_NOTDIR;int n=0;for(int i=0;i<BLOCK_MAX;i++)if(block_present(i)){if(idx==n){char z[8];z[0]='h';z[1]='d';z[2]='0'+i;z[3]=0;strlcpy(d->name,z,sizeof d->name);d->size=(u64)block_devs[i].sectors*512;d->type=KT_BLOCK;return 0;}n++;for(int p=0;p<PART_MAX;p++)if(block_devs[i].part[p].present){if(idx==n){char z[8];z[0]='h';z[1]='d';z[2]='0'+i;z[3]='p';z[4]='1'+p;z[5]=0;strlcpy(d->name,z,sizeof d->name);d->size=(u64)block_devs[i].part[p].count*512;d->type=KT_BLOCK;return 0;}n++;}}return idx>=n?E_NOENT:E_BADF;
}
static long d_read(const struct vnode *v,u64 off,void *buf,size_t n){
    if(off>=v->size)return 0;if(n>(size_t)(v->size-off))n=(size_t)(v->size-off);u8 *d=buf;u64 pos=off;size_t done=0;u8 b[512];
    while(done<n){u64 p=pos/512,within=pos&511;u32 l=(u32)(v->lba/512+p);size_t c=n-done;if(c>512-within)c=512-within;if(within||c!=512){if(block_read_dev(v->idx,l,1,b))return done?done:-1;memcpy(d+done,b+within,c);}else{size_t sectors=c/512;if(sectors>v->size/512-p)sectors=(size_t)(v->size/512-p);if(!sectors)break;if(block_read_dev(v->idx,l,(u32)sectors,d+done))return done?done:-1;done+=sectors*512;c=0;if(c==0){pos+=sectors*512;continue;} }done+=c;pos+=c;}return (long)done;
}
static long d_write(struct vnode *v,u64 off,const void *buf,size_t n){
    if(off>=v->size)return 0;if(n>(size_t)(v->size-off))n=(size_t)(v->size-off);const u8 *d=buf;u64 pos=off;size_t done=0;u8 b[512];
    while(done<n){u64 p=pos/512,within=pos&511;u32 l=(u32)(v->lba/512+p);size_t c=n-done;if(c>512-within)c=512-within;if(within||c!=512){memcpy(b,d+done,c);if(within){if(block_read_dev(v->idx,l,1,b))return done?done:-1;memcpy(b+within,d+done,c);}else memset(b+c,0,512-c);if(block_write_dev(v->idx,l,1,b))return done?done:-1;}else{size_t sectors=c/512;if(sectors>v->size/512-p)sectors=(size_t)(v->size/512-p);if(!sectors)break;if(block_write_dev(v->idx,l,(u32)sectors,d+done))return done?done:-1;done+=sectors*512;pos+=sectors*512;continue;}done+=c;pos+=c;}if(block_sync_dev(v->idx))return done?done:-1;return (long)done;
}
const struct fsops dev_ops={.lookup=d_lookup,.readdir=d_readdir,.read=d_read,.write=d_write};
