/* SPDX-License-Identifier: GPL-2.0 */
/* Bridge the vendor's threaded completions to the ACK mailbox API. */
#include <linux/pm_runtime.h>
#include <linux/workqueue.h>

struct ossi_job {
	struct cmdq_pkt pkt;
	struct cmdq_client *client;
	struct gce_callback_data data;
	struct work_struct work;
	int status;
};

static int ossi_event(struct device *dev, const char *name)
{
	struct device_node *np = dev->of_node;
	int i = of_property_match_string(np, "gce-event-names", name);
	u32 id;

	if (i < 0 || of_property_read_u32_index(np, "gce-events", 2*i+1, &id) ||
	    id > 1023)
		return -EINVAL;
	return id;
}

static void ossi_complete(struct work_struct *work)
{
	struct ossi_job *job = container_of(work, struct ossi_job, work);
	struct device *dev = job->client->chan->mbox->dev;

	if (job->status)
		vcu_gce_timeout_callback(&job->data);
	vcu_gce_flush_callback(&job->data);
	cmdq_pkt_destroy(job->client, &job->pkt);
	pm_runtime_mark_last_busy(dev);
	pm_runtime_put_autosuspend(dev);
	kfree(job);
}

static void ossi_done(struct mbox_client *cl, void *message)
{
	struct cmdq_cb_data *result = message;
	struct ossi_job *job = container_of(result->pkt, struct ossi_job, pkt);

	job->status = result->sta;
	schedule_work(&job->work);
}

static int ossi_send(struct ossi_job *job)
{
	struct mbox_chan *chan = job->client->chan;
	struct cmdq_pkt *pkt = &job->pkt;
	int ret = cmdq_pkt_eoc(pkt);

	if (!ret)
		ret = cmdq_pkt_jump_rel(pkt, 8, pkt->priv.shift_pa);
	if (ret)
		return ret;
	dma_sync_single_for_device(chan->mbox->dev, pkt->pa_base,
				   pkt->cmd_buf_size, DMA_TO_DEVICE);
	ret = mbox_send_message(chan, pkt);
	if (ret < 0)
		return ret;
	mbox_client_txdone(chan, 0);
	return 0;
}

static struct ossi_job *ossi_prepare(struct cmdq_client *cl, u32 n)
{
	struct device *dev = cl->chan->mbox->dev;
	struct ossi_job *job;
	int ret;

	if (!n || n > VCODEC_CMDQ_CMD_MAX)
		return ERR_PTR(-EINVAL);
	job = kzalloc(sizeof(*job), GFP_KERNEL);
	if (!job)
		return ERR_PTR(-ENOMEM);
	job->client = cl;
	INIT_WORK(&job->work, ossi_complete);
	ret = pm_runtime_resume_and_get(dev);
	if (ret < 0)
		goto fail;
	ret = cmdq_pkt_create(cl, &job->pkt, (n * 4 + 2) * 8);
	if (!ret)
		return job;
	pm_runtime_put_sync(dev);
fail:
	kfree(job);
	return ERR_PTR(ret);
}
