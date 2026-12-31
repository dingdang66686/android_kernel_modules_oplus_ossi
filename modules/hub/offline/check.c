#include <assert.h>
#include <stdint.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <sys/types.h>
#include <string.h>
#include <stdlib.h>
struct class { char *name; } cls = {"block"};
struct type { char *name; } type = {"partition"};
struct device {struct class *class; struct type *type; struct device *child[4]; int devt,refs; };
struct meta { char *volname; } label[]={{"oplus_custom_old"},{"oplus_custom"}};
struct block_device { struct meta *bd_meta_info; struct device bd_device; };
struct file { struct block_device *b; };
struct device_node { int dummy; } node;
struct platform_device {struct device dev;} ufs;
struct block_device b[2];
static int state, opens, reads, closes;
static struct file f;
static struct device *get_device(struct device *d){d->refs++;return d;}
static void put_device(struct device *d){assert(--d->refs>=0);}
static struct device_node *of_find_node_by_path(const char *s){ assert(strcmp(s,"/soc/ufshci@11270000")==0); return (state==1)?NULL:&node;}
static struct platform_device *of_find_device_by_node(struct device_node *n){ assert(n==&node);if(state==2)return NULL;get_device(&ufs.dev);return &ufs;}
static void of_node_put(struct device_node *n){assert(n==&node);}
#define dev_to_bdev(d) ((struct block_device *)((char *)(d)-offsetof(struct block_device,bd_device)))
#define BLK_OPEN_READ 1
#define IS_ERR(f) ((intptr_t)(f)<0)
#define PTR_ERR(f) ((intptr_t)(f))
static int device_for_each_child(struct device *d,void *arg,int(*cb)(struct device*,void*)){
  for(int i=0;i<4;i++)if(d->child[i] && cb(d->child[i],arg))return 1;
  return 0;
}
static struct file *bdev_file_open_by_dev(int devt,int mode,void *h,void *o) {
 assert(devt==55 && mode==BLK_OPEN_READ && !h && !o); opens++;
 if(state==4)return (void*)(intptr_t)-EPERM;
 f.b = (state==5)?&b[0]:&b[1];return &f;
}
static struct block_device *file_bdev(struct file *file){return file->b;}
static void bdev_fput(struct file *file){assert(file==&f);closes++;}
static ssize_t kernel_read(struct file *file,void *data,size_t n,loff_t *pos){
 assert(file==&f && *pos==0 && n==336);reads++; memset(data,0xcc,n); memset((char*)data+80,0x44,n-80);
 if(state==6)return 0;
 if(state==7)return n-1;
 if(state==8)return -EFAULT;
 return n;
}
typedef struct { unsigned char x[80],Sensor[256]; } sensor_config_info_t;
typedef struct { unsigned char x[256]; } sensor_cali_file_v1_t;
typedef struct { unsigned char x[296]; } sensor_cali_file_v2_t;
#include "factory.h"
int main(void){
 struct device host={0},target={0},lun={0},disk={0}; ufs.dev.child[0]=&host;host.child[0]=&target;target.child[0]=&lun;lun.child[0]=&disk;
 for(int i=0;i<2;i++){ b[i].bd_meta_info=&label[i];b[i].bd_device.class=&cls;b[i].bd_device.type=&type;b[i].bd_device.devt=54+i;disk.child[i]=&b[i].bd_device;}
 static int expected[]={0,-ENODEV,-ENODEV,-ENOENT,-EPERM,-ENODEV,-EIO,-EIO,-EFAULT};
 for(state=0;state<=8;state++){
  if(state==3) b[1].bd_meta_info=NULL;else b[1].bd_meta_info=&label[1];
  unsigned char buf[296]={0};
  assert(read_oplus_custom(buf)==expected[state]);
  for(int j=0;j<296;j++)assert(buf[j]==(state==0 && j<256?0x44:0));
  assert(!ufs.dev.refs && !b[0].bd_device.refs && !b[1].bd_device.refs);
 }
 assert(opens==6 && reads==4 && closes==5);
 puts("9 factory read tests passed");
}
