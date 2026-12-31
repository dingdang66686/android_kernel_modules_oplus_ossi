// SPDX-License-Identifier: GPL-2.0
/* PEYM00: VCU uses bank 1, MDP and ISP use bank 2. */
#include <linux/module.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <linux/file.h>
#include <linux/miscdevice.h>
#include <linux/of_platform.h>
#include <linux/iommu.h>
#include <linux/idr.h>
#include "ion32.h"

struct video_client {
	bool camera;
	struct idr handles;
	struct mutex lock;
	struct device *dev;
};
/* One per client/handle. Import counts are distinct from pinning by GCE
 * and from other clients' references to the same camera mapping. */
struct video_handle {
	struct video_buf *buf;
	unsigned int users;
};
struct video_buf {
	struct mutex map_lock;
	bool retained;
	struct list_head active;
	struct pid *owner;
	refcount_t refs;
	struct dma_buf *buf;
	struct dma_buf_attachment *attach;
	struct sg_table *sg;
};
static struct device *vcu;
extern struct dma_buf *mt6893_import_video(int cookie);

/* Legacy DpFramework passes the low 32 bits of an existing MDP mapping.
 * Only live handles belonging to this Codec2 process can supply an address.
 * Keep the mapping until EOC even when another thread closes its handle. */
static LIST_HEAD(mdp_active);
static DEFINE_MUTEX(mdp_lock);
static struct pid *dip_owner;
struct video_buf *mt6893_mdp_pin(u32 low);
void mt6893_mdp_put(struct video_buf *b);
void mt6893_dip_session(bool open);

struct video_buf *mt6893_mdp_pin(u32 low)
{
	struct video_buf *b;
	u64 addr = BIT_ULL(33) | low;

	guard(mutex)(&mdp_lock);
	list_for_each_entry(b, &mdp_active, active) {
		struct sg_table *sg = smp_load_acquire(&b->sg);
		u64 start;

		if (!sg)
			continue;
		start = sg_dma_address(sg->sgl);

		if (b->retained && refcount_read(&b->refs) == 1 &&
		    file_count(b->buf->file) <= 1)
			continue;
		if (b->owner == task_tgid(current) && addr >= start &&
		    addr - start < b->buf->size) {
			refcount_inc(&b->refs);
			return b;
		}
	}
	return NULL;
}
EXPORT_SYMBOL_GPL(mt6893_mdp_pin);

void mt6893_mdp_put(struct video_buf *b)
{
	if (b->owner) {
		if (!refcount_dec_and_mutex_lock(&b->refs, &mdp_lock))
			return;
		list_del(&b->active);
		mutex_unlock(&mdp_lock);
	} else if (!refcount_dec_and_test(&b->refs)) {
		return;
	}
	put_pid(b->owner);
	if (b->sg)
		dma_buf_unmap_attachment_unlocked(b->attach, b->sg, DMA_BIDIRECTIONAL);
	if (b->attach)
		dma_buf_detach(b->buf, b->attach);
	dma_buf_put(b->buf);
	kfree(b);
}

EXPORT_SYMBOL_GPL(mt6893_mdp_put);

/* Legacy ION keeps an imported surface mapped for the lifetime of its
 * shared fd. DpFramework drops the temporary ion handle before submit.
 * The camera provider can reuse the same shared buffer after reopening
 * DIP. Drop only our cache ref when the buffer or its owner goes away. */
static void dip_reap(bool purge)
{
	struct video_buf *b;

	for (;;) {
		struct video_buf *drop = NULL;

		mutex_lock(&mdp_lock);
		list_for_each_entry(b, &mdp_active, active) {
			if (!b->retained)
				continue;
			if (!purge && file_count(b->buf->file) > 1 &&
			    (!dip_owner || dip_owner == b->owner))
				continue;
			b->retained = false;
			drop = b;
			break;
		}
		mutex_unlock(&mdp_lock);
		if (!drop)
			break;
		mt6893_mdp_put(drop);
	}
}

/* Also collect buffers released just after the last close. No polling. */
static void dip_collect(struct work_struct *work)
{
	dip_reap(false);
}
static DECLARE_DEFERRABLE_WORK(dip_collect_work, dip_collect);

void mt6893_dip_session(bool open)
{
	mutex_lock(&mdp_lock);
	put_pid(dip_owner);
	dip_owner = open ? get_pid(task_tgid(current)) : NULL;
	mutex_unlock(&mdp_lock);
	dip_reap(false);
	if (!open)
		mod_delayed_work(system_freezable_wq, &dip_collect_work, 2 * HZ);
}
EXPORT_SYMBOL_GPL(mt6893_dip_session);

static void release_handle(struct video_buf *b, bool camera)
{
	/* The camera provider can prepare the first output before opening
	 * DIP. The importing client identifies camera buffers even then. */
	if (camera && b->owner && b->sg && file_count(b->buf->file) > 1) {
		guard(mutex)(&mdp_lock);
		if (b->owner == task_tgid(current) && !b->retained) {
			b->retained = true;
			if (!dip_owner)
				mod_delayed_work(system_freezable_wq, &dip_collect_work, 2 * HZ);
			return;
		}
	}
	mt6893_mdp_put(b);
}

/* Legacy camera ION shares one IOVA across imports of the same DMA-BUF,
 * including the ISP driver's imports. Consume the caller's DMA-BUF ref. */
static struct video_buf *video_get(struct dma_buf *db, bool camera)
{
	struct video_buf *b, *other;

	if (IS_ERR(db))
		return ERR_CAST(db);
	if (camera)
		dip_reap(false);
	b = kzalloc_obj(*b);
	if (!b) {
		dma_buf_put(db);
		return ERR_PTR(-ENOMEM);
	}
	b->buf = db;
	mutex_init(&b->map_lock);
	refcount_set(&b->refs, 1);
	if (camera) {
		guard(mutex)(&mdp_lock);
		list_for_each_entry(other, &mdp_active, active) {
			if (other->owner == task_tgid(current) && other->buf == db) {
				refcount_inc(&other->refs);
				dma_buf_put(db);
				kfree(b);
				return other;
			}
		}
		b->owner = get_pid(task_tgid(current));
		list_add(&b->active, &mdp_active);
	}
	return b;
}

struct video_buf *mt6893_camera_import(int fd);
struct video_buf *mt6893_camera_import(int fd)
{
	return video_get(dma_buf_get(fd), true);
}
EXPORT_SYMBOL_GPL(mt6893_camera_import);

static struct video_buf *lookup_buf(struct video_client *c, int key)
{
	struct video_handle *h = idr_find(&c->handles, key);

	return h ? h->buf : NULL;
}

static int free_buf(struct video_client *c, int key)
{
	struct video_handle *h = idr_find(&c->handles, key);

	if (!h)
		return -ENOENT;
	if (!--h->users) {
		idr_remove(&c->handles, key);
		release_handle(h->buf, c->camera);
		kfree(h);
	}
	return 0;
}

static int keep_buf(struct video_client *c, struct dma_buf *db, int __user *user)
{
	struct video_handle *h;
	struct video_buf *b;
	int key;

	if (IS_ERR(db))
		return PTR_ERR(db);
	/* MTK ion_import_dma_buf() returns the existing handle on reimport.
	 * The DIP HAL keeps the most recently returned ID for its SMX buffer. */
	if (c->camera) {
		idr_for_each_entry(&c->handles, h, key) {
			if (h->buf->buf != db)
				continue;
			dma_buf_put(db);
			if (h->users == UINT_MAX)
				return -EOVERFLOW;
			if (put_user(key, user))
				return -EFAULT;
			h->users++;
			return 0;
		}
	}
	b = video_get(db, c->camera);
	if (IS_ERR(b))
		return PTR_ERR(b);
	h = kmalloc_obj(*h);
	if (!h) {
		mt6893_mdp_put(b);
		return -ENOMEM;
	}
	h->buf = b;
	h->users = 1;
	key = idr_alloc(&c->handles, h, 1, 4096, GFP_KERNEL);
	if (key >= 0) {
		if (!put_user(key, user))
			return 0;
		idr_remove(&c->handles, key);
		key = -EFAULT;
	}
	kfree(h);
	mt6893_mdp_put(b);
	return key;
}

static int video_iova(struct video_client *c, struct video_buf *b, dma_addr_t *addr)
{
	struct dma_buf_attachment *att;
	struct sg_table *sg;
	struct scatterlist *entry;
	dma_addr_t start, end;
	u64 base = c->dev == vcu ? BIT_ULL(32) : BIT_ULL(33);
	int i;

	guard(mutex)(&b->map_lock);
	if (b->sg) {
		*addr = sg_dma_address(b->sg->sgl);
		return 0;
	}
	att = dma_buf_attach(b->buf, c->dev);
	if (IS_ERR(att))
		return PTR_ERR(att);
	sg = dma_buf_map_attachment_unlocked(att, DMA_BIDIRECTIONAL);
	if (IS_ERR(sg)) {
		dma_buf_detach(b->buf, att);
		return PTR_ERR(sg);
	}
	start = end = sg_dma_address(sg->sgl);
	for_each_sgtable_dma_sg(sg, entry, i) {
		if (sg_dma_address(entry) != end)
			goto bad;
		end += sg_dma_len(entry);
	}
	if (start < base || end > base + BIT_ULL(32) || end - start < b->buf->size)
		goto bad;
	b->attach = att;
	smp_store_release(&b->sg, sg);
	if (c->dev != vcu && !c->camera) {
		guard(mutex)(&mdp_lock);
		b->owner = get_pid(task_tgid(current));
		list_add(&b->active, &mdp_active);
	}
	*addr = start;
	return 0;
bad:
	dma_buf_unmap_attachment_unlocked(att, sg, DMA_BIDIRECTIONAL);
	dma_buf_detach(b->buf, att);
	return -ERANGE;
}

static int video_custom(struct video_client *c, struct compat_ion_custom_data cmd)
{
	struct compat_ion_sys_data __user *sys = compat_ptr(cmd.arg);
	struct compat_ion_mm_data __user *mm = compat_ptr(cmd.arg);
	struct video_buf *b;
	unsigned int op, sync;
	dma_addr_t addr;
	int key, ret;

	if (get_user(op, &sys->sys_cmd))
		return -EFAULT;
	if (c->dev != vcu && !c->camera && op > 1)
		pr_info_ratelimited("video-ion: MDP custom %u/%u\n", cmd.cmd, op);
	if (cmd.cmd == ION_CMD_SYSTEM) {
		if (op == ION_SYS_SET_CLIENT_NAME)
			return 0;
		if (get_user(key, &sys->get_phys_param.handle))
			return -EFAULT;
		b = lookup_buf(c, key);
		if (!b)
			return -ENOENT;
		if (op == ION_SYS_GET_PHYS) {
			/* Old interface carries only the low word of video IOVA. */
			ret = video_iova(c, b, &addr);
			if (ret)
				return ret;
			return put_user(lower_32_bits(addr), &sys->get_phys_param.phy_addr) ?:
				put_user(b->buf->size, &sys->get_phys_param.len);
		}
		if (op != ION_SYS_CACHE_SYNC)
			return -EOPNOTSUPP;
		if (get_user(sync, &sys->cache_sync_param.sync_type))
			return -EFAULT;
		/* For PA sync, operate on the entire referenced DMA-BUF. */
		if (sync >= ION_CACHE_CLEAN_BY_RANGE_USE_PA &&
		    sync <= ION_CACHE_FLUSH_BY_RANGE_USE_PA)
			sync -= ION_CACHE_CLEAN_BY_RANGE_USE_PA;
		if (sync == ION_CACHE_INVALID_BY_RANGE)
			return dma_buf_begin_cpu_access(b->buf, DMA_FROM_DEVICE);
		if (sync == ION_CACHE_CLEAN_BY_RANGE)
			return dma_buf_end_cpu_access(b->buf, DMA_TO_DEVICE);
		if (sync != ION_CACHE_FLUSH_BY_RANGE)
			return -EOPNOTSUPP;
		return dma_buf_begin_cpu_access(b->buf, DMA_BIDIRECTIONAL) ?:
		       dma_buf_end_cpu_access(b->buf, DMA_BIDIRECTIONAL);
	}
	if (cmd.cmd != ION_CMD_MULTIMEDIA)
		return -EOPNOTSUPP;
	if (get_user(key, &mm->config_buffer_param.handle))
		return -EFAULT;
	b = lookup_buf(c, key);
	if (!b)
		return -ENOENT;
	if (op == ION_MM_SET_DEBUG_INFO)
		return 0;
	if (op != ION_MM_CONFIG_BUFFER && op != ION_MM_GET_IOVA)
		return -EOPNOTSUPP;
	if (get_user(sync, &mm->config_buffer_param.security))
		return -EFAULT;
	if (sync)
		return -EOPNOTSUPP;
	ret = video_iova(c, b, &addr);
	if (ret || op == ION_MM_CONFIG_BUFFER)
		return ret;
	return put_user(addr, &mm->get_phys_param.phy_addr) ?:
	       put_user(b->buf->size, &mm->get_phys_param.len);
}

static int video_cmd(struct video_client *c, unsigned int cmd, void __user *arg)
{
	struct compat_ion_allocation_data __user *req = arg, alloc;
	struct compat_ion_custom_data custom;
	struct ion_fd_data __user *share = arg;
	struct video_buf *b;
	struct dma_heap *heap;
	struct dma_buf *db;
	int fd, key;

	switch (cmd) {
	case COMPAT_ION_IOC_ALLOC:
		if (copy_from_user(&alloc, req, sizeof(alloc)))
			return -EFAULT;
		if (!alloc.len || alloc.len > SZ_128M || alloc.align > PAGE_SIZE ||
		    !alloc.heap_id_mask || (alloc.heap_id_mask & ~(BIT(0)|BIT(10)|BIT(12)))) {
			pr_warn_ratelimited("video-ion: unsupported heap %#x align %u len %u\n",
				alloc.heap_id_mask, alloc.align, alloc.len);
			return -EINVAL;
		}
		heap = dma_heap_find(alloc.flags & 1 ? "system" : "system-uncached");
		if (!heap)
			return -ENODEV;
		db = dma_heap_buffer_alloc(heap, PAGE_ALIGN(alloc.len), O_RDWR|O_CLOEXEC, 0);
		dma_heap_put(heap);
		return keep_buf(c, db, &req->handle);
	case COMPAT_ION_IOC_FREE:
		if (get_user(key, (int __user *)arg))
			return -EFAULT;
		return free_buf(c, key);
	case ION_IOC_IMPORT:
		if (get_user(fd, &share->fd))
			return -EFAULT;
		return keep_buf(c, c->dev == vcu ? mt6893_import_video(fd) : dma_buf_get(fd),
				&share->handle);
	case ION_IOC_SHARE:
	case ION_IOC_MAP:
		if (get_user(key, &share->handle))
			return -EFAULT;
		b = lookup_buf(c, key);
		if (!b)
			return -ENOENT;
		fd = get_unused_fd_flags(O_CLOEXEC);
		if (fd < 0)
			return fd;
		if (put_user(fd, &share->fd)) {
			put_unused_fd(fd);
			return -EFAULT;
		}
		get_dma_buf(b->buf);
		dma_buf_fd_install(b->buf, fd);
		return 0;
	case COMPAT_ION_IOC_CUSTOM:
		if (copy_from_user(&custom, arg, sizeof(custom)))
			return -EFAULT;
		return video_custom(c, custom);
	default:
		return -ENOTTY;
	}
}

static int camera_custom(struct video_client *c, struct ion_custom_data cmd)
{
	struct ion_sys_data __user *sys = (void __user *)cmd.arg;
	struct ion_mm_data __user *mm = (void __user *)cmd.arg;
	struct video_buf *b;
	unsigned int op, sync;
	dma_addr_t addr;
	int key, ret;

	if (get_user(op, &sys->sys_cmd))
		return -EFAULT;
	if (c->dev != vcu && !c->camera && op > 1)
		pr_info_ratelimited("video-ion: camera custom %u/%u\n", cmd.cmd, op);
	if (cmd.cmd == ION_CMD_SYSTEM) {
		if (op == ION_SYS_SET_CLIENT_NAME)
			return 0;
		if (get_user(key, &sys->get_phys_param.handle))
			return -EFAULT;
		b = lookup_buf(c, key);
		if (!b)
			return -ENOENT;
		if (op == ION_SYS_GET_PHYS) {
			/* Old interface carries only the low word of video IOVA. */
			ret = video_iova(c, b, &addr);
			if (ret)
				return ret;
			return put_user(addr, &sys->get_phys_param.phy_addr) ?:
				put_user(b->buf->size, &sys->get_phys_param.len);
		}
		if (op != ION_SYS_CACHE_SYNC)
			return -EOPNOTSUPP;
		if (get_user(sync, &sys->cache_sync_param.sync_type))
			return -EFAULT;
		/* For PA sync, operate on the entire referenced DMA-BUF. */
		if (sync >= ION_CACHE_CLEAN_BY_RANGE_USE_PA &&
		    sync <= ION_CACHE_FLUSH_BY_RANGE_USE_PA)
			sync -= ION_CACHE_CLEAN_BY_RANGE_USE_PA;
		if (sync == ION_CACHE_INVALID_BY_RANGE)
			return dma_buf_begin_cpu_access(b->buf, DMA_FROM_DEVICE);
		if (sync == ION_CACHE_CLEAN_BY_RANGE)
			return dma_buf_end_cpu_access(b->buf, DMA_TO_DEVICE);
		if (sync != ION_CACHE_FLUSH_BY_RANGE)
			return -EOPNOTSUPP;
		return dma_buf_begin_cpu_access(b->buf, DMA_BIDIRECTIONAL) ?:
		       dma_buf_end_cpu_access(b->buf, DMA_BIDIRECTIONAL);
	}
	if (cmd.cmd != ION_CMD_MULTIMEDIA)
		return -EOPNOTSUPP;
	if (get_user(key, &mm->config_buffer_param.handle))
		return -EFAULT;
	b = lookup_buf(c, key);
	if (!b)
		return -ENOENT;
	if (op == ION_MM_SET_DEBUG_INFO)
		return 0;
	if (op != ION_MM_CONFIG_BUFFER && op != ION_MM_GET_IOVA)
		return -EOPNOTSUPP;
	if (get_user(sync, &mm->config_buffer_param.security))
		return -EFAULT;
	if (sync)
		return -EOPNOTSUPP;
	ret = video_iova(c, b, &addr);
	if (ret || op == ION_MM_CONFIG_BUFFER)
		return ret;
	return put_user(addr, &mm->get_phys_param.phy_addr) ?:
	       put_user(b->buf->size, &mm->get_phys_param.len);
}

static int camera_cmd(struct video_client *c, unsigned int cmd, void __user *arg)
{
	struct ion_allocation_data __user *req = arg, alloc;
	struct ion_custom_data custom;
	struct ion_fd_data __user *share = arg;
	struct video_buf *b;
	struct dma_heap *heap;
	struct dma_buf *db;
	int fd, key;

	switch (cmd) {
	case ION_IOC_ALLOC:
		if (copy_from_user(&alloc, req, sizeof(alloc)))
			return -EFAULT;
		if (!alloc.len || alloc.len > SZ_128M || alloc.align > PAGE_SIZE ||
		    !alloc.heap_id_mask || (alloc.heap_id_mask & ~(BIT(0)|BIT(10)|BIT(12)))) {
			pr_warn_ratelimited("video-ion: unsupported heap %#x align %zu len %zu\n",
				alloc.heap_id_mask, alloc.align, alloc.len);
			return -EINVAL;
		}
		heap = dma_heap_find(alloc.flags & 1 ? "system" : "system-uncached");
		if (!heap)
			return -ENODEV;
		db = dma_heap_buffer_alloc(heap, PAGE_ALIGN(alloc.len), O_RDWR|O_CLOEXEC, 0);
		dma_heap_put(heap);
		return keep_buf(c, db, &req->handle);
	case COMPAT_ION_IOC_FREE:
		if (get_user(key, (int __user *)arg))
			return -EFAULT;
		return free_buf(c, key);
	case ION_IOC_IMPORT:
		if (get_user(fd, &share->fd))
			return -EFAULT;
		return keep_buf(c, c->dev == vcu ? mt6893_import_video(fd) : dma_buf_get(fd),
				&share->handle);
	case ION_IOC_SHARE:
	case ION_IOC_MAP:
		if (get_user(key, &share->handle))
			return -EFAULT;
		b = lookup_buf(c, key);
		if (!b)
			return -ENOENT;
		fd = get_unused_fd_flags(O_CLOEXEC);
		if (fd < 0)
			return fd;
		if (put_user(fd, &share->fd)) {
			put_unused_fd(fd);
			return -EFAULT;
		}
		get_dma_buf(b->buf);
		dma_buf_fd_install(b->buf, fd);
		return 0;
	case ION_IOC_CUSTOM:
		if (copy_from_user(&custom, arg, sizeof(custom)))
			return -EFAULT;
		return camera_custom(c, custom);
	default:
		return -ENOTTY;
	}
}

static long video_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct video_client *c = file->private_data;
	int ret;

	mutex_lock(&c->lock);
	ret = c->camera ? camera_cmd(c, cmd, (void __user *)arg) :
		video_cmd(c, cmd, compat_ptr(arg));
	mutex_unlock(&c->lock);
	if (ret)
		pr_warn_ratelimited("video-ion: ioctl %#x ret %d\n", cmd, ret);
	return ret;
}

static int video_open(struct inode *inode, struct file *file)
{
	struct video_client *c;
	bool mdp = uid_eq(current_euid(), KUIDT_INIT(1046)) &&
		!strcmp(current->group_leader->comm, "c2@1.2-mediatek");
	bool decoder = uid_eq(current_euid(), KUIDT_INIT(1013)) &&
		!strcmp(current->group_leader->comm, "vpud");
	bool camera = uid_eq(current_euid(), KUIDT_INIT(1047)) &&
		!strcmp(current->group_leader->comm, "camerahalserver");
	if (in_compat_syscall() ? (!decoder && !mdp) : !camera)
		return -ENODEV;
	c = kzalloc(sizeof(*c), GFP_KERNEL);
	if (!c)
		return -ENOMEM;
	c->dev = vcu;
	c->camera = camera;
	if (mdp || camera) {
		struct device_node *np = of_find_node_by_path(camera ?
			"/soc/cam1_legacy@1a030000" : "/soc/mdp@1f000000");
		struct platform_device *pdev = np ? of_find_device_by_node(np) : NULL;
		of_node_put(np);
		if (!pdev || !device_is_bound(&pdev->dev) || !device_iommu_mapped(&pdev->dev)) {
			platform_device_put(pdev);
			kfree(c);
			return -ENODEV;
		}
		c->dev = &pdev->dev;
	}
	idr_init(&c->handles);
	mutex_init(&c->lock);
	file->private_data = c;
	return 0;
}

static int video_close(struct inode *inode, struct file *file)
{
	struct video_client *c = file->private_data;
	struct video_handle *h;
	int key;

	idr_for_each_entry(&c->handles, h, key) {
		release_handle(h->buf, c->camera);
		kfree(h);
	}
	idr_destroy(&c->handles);
	if (c->dev != vcu)
		put_device(c->dev);
	kfree(c);
	return 0;
}

static const struct file_operations video_ops = {
	.owner = THIS_MODULE,
	.open = video_open,
	.release = video_close,
	.compat_ioctl = video_ioctl,
	.unlocked_ioctl = video_ioctl,
};
static struct miscdevice video_ion = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "ion",
	.mode = 0600,
	.fops = &video_ops,
};
static int __init video_ion_init(void)
{
	struct device_node *np = of_find_node_by_path("/soc/vcu@16000000");
	struct platform_device *pdev;
	int ret;
	if (!np)
		return -ENODEV;
	pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!pdev)
		return -ENODEV;
	vcu = &pdev->dev;
	ret = device_is_bound(vcu) && device_iommu_mapped(vcu) ?
		misc_register(&video_ion) : -ENODEV;
	if (ret)
		put_device(vcu);
	return ret;
}
static void __exit video_ion_exit(void)
{
	misc_deregister(&video_ion);
	cancel_delayed_work_sync(&dip_collect_work);
	dip_reap(true);
	put_device(vcu);
}
module_init(video_ion_init);
module_exit(video_ion_exit);
MODULE_DESCRIPTION("MT6893 legacy multimedia ION import over DMA-BUF");
MODULE_LICENSE("GPL");
MODULE_IMPORT_NS("DMA_BUF");
