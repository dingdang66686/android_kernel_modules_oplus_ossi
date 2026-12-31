// SPDX-License-Identifier: GPL-2.0
/* MT6893 video color conversion: BSP meta operations on the ACK GCE-M mailbox. */
#include <linux/module.h>
#include <linux/fdtable.h>
#include <linux/file.h>
#include <linux/clk.h>
#include <linux/mailbox_controller.h>
#include <linux/dma-buf.h>
#include <linux/iommu.h>
#include <linux/miscdevice.h>
#include <linux/of_platform.h>
#include <linux/of_address.h>
#include <linux/pm_runtime.h>
#include <linux/soc/mediatek/mtk-cmdq.h>
#define CMDQ_MAX_ENGINE_COUNT 64
#include "mdp_engine_mt6893.h"
#include "mdp_driver.h"
#include "mdp_base_mt6893.h"
#include "mdp_fence.c"

static const char *const events[CMDQ_MAX_HW_EVENT_COUNT] = {
#include "events.h"
};
MODULE_IMPORT_NS("DMA_BUF");
#define CMDQ_ERR(fmt, ...) pr_err_ratelimited("mdp: " fmt, ##__VA_ARGS__)
/* BSP MAX_RB_SLOT_NUM. Allocate coherent pages only for occupied slots. */
#define MAX_SLOTS (64 * 64)
#define MAX_BUFS 12
#define VIDEO_CLOCKS 32
#define CAMIN_CLOCKS 8
#define MAX_METAS 4096

struct mdp_device {
	struct device *dev;
	struct device *larb, *gce;
	struct cmdq_client *client;
	struct clk_bulk_data *clks;
	int nclks;
	struct miscdevice misc;
	struct mutex lock;
	struct cmdqDTSDataStruct dts;
	bool failed;
};

struct mdp_file {
	bool camera;
	struct mdp_device *mdp;
	struct xarray done;
	u32 serial;
	struct {
		u32 *cpu;
		dma_addr_t addr;
		u32 count;
	} slot[MAX_SLOTS];
};

extern struct video_buf *mt6893_mdp_pin(u32 low);
extern void mt6893_mdp_put(struct video_buf *b);

/* The camera module loads after MDP, and video jobs do not need it. */
extern void mt6893_dip_vote(bool active);
struct mdp_job_mapping {
	void (*dip_vote)(bool);
	struct file *dip;
	bool cq, dip_done;
	struct video_buf *pins[MAX_BUFS];
	unsigned int npins;
	unsigned int nbuf;
	struct {
		int fd;
		struct dma_buf_attachment *att;
		struct sg_table *sg;
	} maps[MAX_BUFS];
	bool rdma, wrot;
};

struct cmdqRecStruct {
	struct cmdq_pkt pkt;
	struct completion done;
	int status;
	struct mdp_file *file;
};
struct cmdq_command_buffer;
static struct mdp_device *video;
static struct cmdqDTSDataStruct *cmdq_core_get_dts_data(void)
{
	return &video->dts;
}
#include "dispatch.h"

static unsigned long translate_fd(struct op_meta *meta,
		struct mdp_job_mapping *job, struct cmdqRecStruct *handle)
{
	struct device *dev = handle->file->mdp->dev;
	struct dma_buf_attachment *att;
	struct dma_buf *buf;
	struct sg_table *sg;
	unsigned int i;
	dma_addr_t addr;

	for (i = 0; i < job->nbuf; i++)
		if (job->maps[i].fd == meta->fd)
			goto mapped;
	if (i >= MAX_BUFS)
		return 0;
	buf = dma_buf_get(meta->fd);
	if (IS_ERR(buf))
		return 0;
	att = dma_buf_attach(buf, dev);
	if (IS_ERR(att))
		goto put;
	sg = dma_buf_map_attachment_unlocked(att, DMA_BIDIRECTIONAL);
	if (IS_ERR(sg))
		goto detach;
	job->maps[i].fd = meta->fd;
	job->maps[i].att = att;
	job->maps[i].sg = sg;
	job->nbuf++;
mapped:
	sg = job->maps[i].sg;
	buf = job->maps[i].att->dmabuf;
	addr = sg_dma_address(sg->sgl);
	if (meta->fd_offset >= buf->size || sg_dma_len(sg->sgl) < buf->size ||
	    upper_32_bits(addr) != 2 || upper_32_bits(addr + buf->size - 1) != 2)
		return 0;
	return addr + meta->fd_offset;
detach:
	dma_buf_detach(buf, att);
put:
	dma_buf_put(buf);
	return 0;
}

static void unmap_job(struct mdp_job_mapping *job)
{
	if (job->dip_vote) {
		job->dip_vote(false);
		symbol_put(mt6893_dip_vote);
	}
	if (job->dip)
		fput(job->dip);
	while (job->npins)
		mt6893_mdp_put(job->pins[--job->npins]);
	while (job->nbuf) {
		unsigned int i = --job->nbuf;
		struct dma_buf_attachment *att = job->maps[i].att;
		struct dma_buf *buf = att->dmabuf;

		dma_buf_unmap_attachment_unlocked(att, job->maps[i].sg, DMA_BIDIRECTIONAL);
		dma_buf_detach(buf, att);
		dma_buf_put(buf);
	}
}

static dma_addr_t slot_addr(struct mdp_file *f, u32 id, u32 *offset)
{
	u32 idx = id >> 16;

	*offset = id & 0xffff;
	if (idx >= MAX_SLOTS || *offset >= f->slot[idx].count)
		return 0;
	return f->slot[idx].addr;
}

static bool dip_engine(u32 engine)
{
	/* Both DIP banks and the MSF/MSS paths share camera-dip's clock vote. */
	return engine >= ENGBASE_ISP_MSFDL && engine <= ENGBASE_ISP_DIP_B7;
}

static u32 cmdq_mdp_get_hw_reg(u32 engine, u16 offset)
{
	if ((engine > ENGBASE_MMSYS_MUTEX && !dip_engine(engine)) ||
	    !IS_ALIGNED(offset, 4) || offset >= SZ_4K)
		return 0;
	return mdp_base[engine] + offset;
}

static int mdp_event(struct cmdqRecStruct *h, u16 idx, int op)
{
	int id;
	if (idx >= ARRAY_SIZE(events) || !events[idx]) {
		CMDQ_ERR("unknown event %u op %d\n", idx, op);
		return -EINVAL;
	}
	id = h->file->mdp->dts.eventTable[idx];
	if (id <= 0 || id > 511)
		return -EINVAL;
	switch (op) {
	case CMDQ_MOP_CLEAR: return cmdq_pkt_clear_event(&h->pkt, id);
	case CMDQ_MOP_WAIT: return cmdq_pkt_wfe(&h->pkt, id, true);
	case CMDQ_MOP_WAIT_NO_CLEAR: return cmdq_pkt_wfe(&h->pkt, id, false);
	default: return -EOPNOTSUPP;
	}
}

#define translate_read_id_ex(id, off) slot_addr(handle->file, id, off)
#define gce_mminfra 0
#define cmdq_op_read_reg_to_mem_ex(h,c,base,off,reg) cmdq_pkt_mem_move(&(h)->pkt,reg,(base)+4*(off))
#define cmdq_op_write_reg_ex(h,c,reg,v,m) cmdq_pkt_write_mask_pa(&(h)->pkt,0,reg,(u16)(reg),v,m)
#define cmdq_op_write_from_reg_ex(h,c,reg,src) cmdq_pkt_mem_move(&(h)->pkt,src,reg)
#define cmdq_mdp_get_poll_gpr(e,r) 1 /* ACK selects the polling register */
#define cmdq_op_poll_ex(h,c,r,v,m,g) cmdq_pkt_poll_addr(&(h)->pkt,r,v,m)
#define cmdq_op_wait_ex(h,c,e) mdp_event(h,e,CMDQ_MOP_WAIT)
#define cmdq_op_wait_no_clear_ex(h,c,e) mdp_event(h,e,CMDQ_MOP_WAIT_NO_CLEAR)
#define cmdq_op_clear_event_ex(h,c,e) mdp_event(h,e,CMDQ_MOP_CLEAR)
#define cmdq_op_set_event_ex(h,c,e) (-EOPNOTSUPP)
#define cmdq_op_acquire_ex(h,c,e) (-EOPNOTSUPP)
#include "translate.h"

static void mdp_done(struct mbox_client *cl, void *msg)
{
	struct cmdq_cb_data *cb = msg;
	struct cmdqRecStruct *h = container_of(cb->pkt, struct cmdqRecStruct, pkt);

	h->status = cb->sta;
	complete(&h->done);
}

/* One GCE-M channel owns the shared routing registers until EOC. */
static int run_job(struct mdp_file *f, struct mdp_submit *submit)
{
	struct mdp_device *d = f->mdp;
	struct cmdq_client *client = d->client;
	struct device *gce = client->chan->mbox->dev;
	struct cmdqRecStruct h = { .file = f };
	struct mdp_job_mapping map = {};
	struct cmdq_pkt *pkt = &h.pkt;
	int nclks = f->camera ? d->nclks : VIDEO_CLOCKS;
	int ret;

	if (d->failed)
		return -EIO;
	if (!submit->meta_count || submit->meta_count > MAX_METAS ||
	    submit->secData.is_secure || submit->read_count_v1)
		return -EOPNOTSUPP;
	ret = pm_runtime_resume_and_get(d->dev);
	if (ret < 0)
		return ret;
	ret = pm_runtime_resume_and_get(d->larb);
	if (ret < 0)
		goto put_dev;
	ret = pm_runtime_resume_and_get(gce);
	if (ret < 0)
		goto put_larb;
	ret = clk_bulk_prepare_enable(nclks, d->clks);
	if (ret)
		goto put_gce;
	ret = cmdq_pkt_create(client, pkt, (submit->meta_count * 5 + 2) * 8);
	if (ret)
		goto clocks_off;
	ret = translate_user_job(submit, &map, &h, NULL);
	if (!ret && (map.dip ? (!map.cq || !map.dip_done) : (!map.rdma || !map.wrot))) {
		CMDQ_ERR("incomplete job dip=%d cq=%d done=%d rdma=%d wrot=%d\n",
			 !!map.dip, map.cq, map.dip_done, map.rdma, map.wrot);
		ret = -ENODATA;
	}
	if (!ret)
		ret = cmdq_pkt_eoc(pkt);
	if (!ret)
		ret = cmdq_pkt_jump_rel(pkt, 8, pkt->priv.shift_pa);
	if (ret)
		goto finish;

	init_completion(&h.done);
	dma_sync_single_for_device(gce, pkt->pa_base, pkt->cmd_buf_size, DMA_TO_DEVICE);
	ret = mbox_send_message(client->chan, pkt);
	if (ret < 0)
		goto finish;
	mbox_client_txdone(client->chan, 0);
	if (!wait_for_completion_timeout(&h.done, msecs_to_jiffies(500))) {
		/* GCE-M thread 12 from media/board.py, before the mailbox reset. */
		void __iomem *base = of_iomap(gce->of_node, 0);

		if (base) {
			void __iomem *thread = base + 0x100 + 12 * 0x80;

			dev_err(d->dev, "GCE-M wait=%x pc=%x end=%x\n",
				readl(thread + 0x30), readl(thread + 0x20),
				readl(thread + 0x24));
			iounmap(base);
		}
		cmdq_mbox_destroy(client); /* synchronously abort the active thread */
		d->client = NULL;
		h.status = -ETIMEDOUT;
	}
	ret = h.status;
	if (ret) {
		/* Unknown RDMA/WROT state after a bus error. Do not recycle
		 * mappings or gate clocks under an unfinished transfer. */
		d->failed = true;
		dev_err(d->dev, "GCE-M halted %d, retaining active mappings until restart\n", ret);
		return ret;
	}
	dev_info_once(d->dev, "GCE-M complete: %u operations, %u buffers\n",
		      submit->meta_count, map.nbuf + map.npins);
finish:
	unmap_job(&map);
	cmdq_pkt_destroy(client, pkt);
clocks_off:
	clk_bulk_disable_unprepare(nclks, d->clks);
put_gce:
	pm_runtime_mark_last_busy(gce);
	pm_runtime_put_autosuspend(gce);
put_larb:
	pm_runtime_put_sync(d->larb);
put_dev:
	pm_runtime_put_sync(d->dev);
	return ret;
}

static int read_results(struct mdp_file *f, struct mdp_read_readback *req)
{
	u32 __user *ids = u64_to_user_ptr(req->ids);
	u32 __user *values = u64_to_user_ptr(req->ret_values);
	u32 i, id, off;

	if (req->count > PAGE_SIZE / 4)
		return -EINVAL;
	for (i = 0; i < req->count; i++) {
		if (get_user(id, ids + i))
			return -EFAULT;
		if (!slot_addr(f, id, &off))
			return -EINVAL;
		if (put_user(f->slot[id >> 16].cpu[off], values + i))
			return -EFAULT;
	}
	return 0;
}

static void free_slot(struct mdp_file *f, u32 i)
{
	if (f->slot[i].cpu) {
		dma_free_coherent(f->mdp->gce, PAGE_SIZE, f->slot[i].cpu, f->slot[i].addr);
		f->slot[i].count = 0;
		f->slot[i].cpu = NULL;
	}
}

static long mdp_dispatch(struct mdp_file *f, unsigned int cmd, unsigned long arg)
{
	struct mdp_submit job;
	struct mdp_wait wait;
	struct mdp_readback slot;
	struct mdp_read_readback req;
	void __user *p = (void __user *)arg;
	int ret;
	u32 i;

	if (f->mdp->failed)
		return -EIO;
	switch (cmd) {
	case CMDQ_IOCTL_QUERY_CAP_BITS:
		return cmdq_driver_ioctl_query_cap_bits(arg);
	case CMDQ_IOCTL_QUERY_DTS:
		return cmdq_driver_ioctl_query_dts(arg);
	case CMDQ_IOCTL_QUERY_USAGE:
		return clear_user(p, sizeof(struct cmdqUsageInfoStruct)) ? -EFAULT : 0;
	case CMDQ_IOCTL_NOTIFY_ENGINE:
		return 0; /* no shared ISP/SRAM clients */
	case CMDQ_IOCTL_ASYNC_EXEC:
		if (copy_from_user(&job, p, sizeof(job)))
			return -EFAULT;
		ret = xa_alloc_cyclic(&f->done, &i, xa_mk_value(1), XA_LIMIT(1, 256),
				      &f->serial, GFP_KERNEL);
		if (ret < 0)
			return ret;
		job.job_id = i;
		ret = run_job(f, &job);
		if (!ret && copy_to_user(p, &job, sizeof(job)))
			ret = -EFAULT;
		if (ret)
			xa_erase(&f->done, i);
		return ret;
	case CMDQ_IOCTL_ASYNC_WAIT:
		if (copy_from_user(&wait, p, sizeof(wait)))
			return -EFAULT;
		if (!xa_erase(&f->done, wait.job_id) || wait.read_v1_result.count)
			return -EINVAL;
		return read_results(f, &wait.read_result);
	case CMDQ_IOCTL_ALLOC_READBACK_SLOTS:
		if (copy_from_user(&slot, p, sizeof(slot)))
			return -EFAULT;
		if (!slot.count || slot.count > PAGE_SIZE / sizeof(u32))
			return -EINVAL;
		for (i = 0; i < MAX_SLOTS; i++)
			if (!f->slot[i].cpu)
				break;
		if (i == MAX_SLOTS)
			return -ENOSPC;
		f->slot[i].cpu = dma_alloc_coherent(f->mdp->gce, PAGE_SIZE,
						  &f->slot[i].addr, GFP_KERNEL);
		if (!f->slot[i].cpu)
			return -ENOMEM;
		f->slot[i].count = slot.count;
		slot.start_id = i << 16;
		if (copy_to_user(p, &slot, sizeof(slot))) {
			free_slot(f, i);
			return -EFAULT;
		}
		return 0;
	case CMDQ_IOCTL_FREE_READBACK_SLOTS:
		if (copy_from_user(&slot, p, sizeof(slot)))
			return -EFAULT;
		i = slot.start_id >> 16;
		if (i >= MAX_SLOTS || !f->slot[i].cpu)
			return -EINVAL;
		free_slot(f, i);
		return 0;
	case CMDQ_IOCTL_READ_READBACK_SLOTS:
		if (copy_from_user(&req, p, sizeof(req)))
			return -EFAULT;
		return read_results(f, &req);
	default:
		return -ENOTTY;
	}
}

static long mdp_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct mdp_file *f = file->private_data;
	long ret;

	mutex_lock(&f->mdp->lock);
	ret = mdp_dispatch(f, cmd, arg);
	mutex_unlock(&f->mdp->lock);
	if (ret)
		CMDQ_ERR("ioctl %#x failed %ld\n", cmd, ret);
	return ret;
}

static int mdp_open(struct inode *inode, struct file *file)
{
	struct mdp_file *f;

	bool codec = uid_eq(current_euid(), KUIDT_INIT(1046)) &&
		!strcmp(current->group_leader->comm, "c2@1.2-mediatek");
	bool camera = uid_eq(current_euid(), KUIDT_INIT(1047)) &&
		!strcmp(current->group_leader->comm, "camerahalserver");

	if (!codec && !camera)
		return -EACCES;
	f = kvzalloc(sizeof(*f), GFP_KERNEL);
	if (!f)
		return -ENOMEM;
	f->camera = camera;
	f->mdp = container_of(file->private_data, struct mdp_device, misc);
	xa_init_flags(&f->done, XA_FLAGS_ALLOC);
	file->private_data = f;
	return 0;
}

static int mdp_release(struct inode *inode, struct file *file)
{
	struct mdp_file *f = file->private_data;
	int i;

	for (i = 0; i < MAX_SLOTS; i++)
		free_slot(f, i);
	xa_destroy(&f->done);
	kvfree(f);
	return 0;
}

static const struct file_operations mdp_fops = {
	.owner = THIS_MODULE,
	.open = mdp_open,
	.release = mdp_release,
	.unlocked_ioctl = mdp_ioctl,
	.compat_ioctl = mdp_ioctl,
};

static int mdp_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mdp_device *d;
	struct device_node *np;
	struct platform_device *larb;
	int ret, i;

	if (!device_iommu_mapped(dev))
		return -EPROBE_DEFER;
	np = of_parse_phandle(dev->of_node, "mediatek,larb", 1);
	larb = of_find_device_by_node(np);
	of_node_put(np);
	if (!larb)
		return -EPROBE_DEFER;
	if (!device_is_bound(&larb->dev)) {
		put_device(&larb->dev);
		return -EPROBE_DEFER;
	}
	d = devm_kzalloc(dev, sizeof(*d), GFP_KERNEL);
	if (!d) {
		put_device(&larb->dev);
		return -ENOMEM;
	}
	d->dev = dev;
	d->larb = &larb->dev;
	mutex_init(&d->lock);
	d->dts.MDPBaseAddress[CMDQ_MDP_PA_BASE_MM_MUTEX] = mdp_base[ENGBASE_MMSYS_MUTEX];
	for (i = 0; i < ARRAY_SIZE(events); i++) {
		u32 id;
		if (events[i] && !of_property_read_u32(dev->of_node, events[i], &id))
			d->dts.eventTable[i] = id;
	}
	dma_set_max_seg_size(dev, UINT_MAX);
	ret = devm_pm_runtime_enable(dev);
	if (ret)
		goto put_larb;
	ret = devm_clk_bulk_get_all(dev, &d->clks);
	if (ret < 0)
		goto put_larb;
	if (ret != VIDEO_CLOCKS && ret != VIDEO_CLOCKS + CAMIN_CLOCKS) {
		ret = -EINVAL;
		goto put_larb;
	}
	d->nclks = ret;
	d->client = cmdq_mbox_create(dev, 0);
	if (IS_ERR(d->client)) {
		ret = PTR_ERR(d->client);
		goto put_larb;
	}
	d->client->client.rx_callback = mdp_done;
	d->gce = d->client->chan->mbox->dev;
	d->misc = (struct miscdevice) {
		.minor = MISC_DYNAMIC_MINOR,
		.name = MDP_DRIVER_DEVICE_NAME,
		.fops = &mdp_fops,
		.parent = dev,
		.mode = 0600,
	};
	mdp_sync_dev.mode = 0600;
	ret = mdp_sync_device_init();
	if (ret)
		goto free_client;
	video = d;
	ret = misc_register(&d->misc);
	if (ret) {
		misc_deregister(&mdp_sync_dev);
		goto free_client;
	}
	dev_info(dev, "MDP ready: execute %#x wait %#x query %#x\n",
		 (unsigned int)CMDQ_IOCTL_ASYNC_EXEC, (unsigned int)CMDQ_IOCTL_ASYNC_WAIT,
		 (unsigned int)CMDQ_IOCTL_QUERY_DTS);
	return 0;
free_client:
	cmdq_mbox_destroy(d->client);
put_larb:
	put_device(&larb->dev);
	return ret;
}

static const struct of_device_id mdp_match[] = {
	{ .compatible = "oplus,mt6893-mdp-video" }, {}
};
static struct platform_driver video_driver = {
	.probe = mdp_probe,
	.driver = {
		.name = "mt6893-mdp",
		.of_match_table = mdp_match,
		.suppress_bind_attrs = true,
	},
};
static int __init video_init(void)
{
	return platform_driver_register(&video_driver);
}
module_init(video_init);
MODULE_DESCRIPTION("MediaTek MT6893 video MDP with ACK command queue");
