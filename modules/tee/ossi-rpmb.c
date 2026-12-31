// SPDX-License-Identifier: GPL-2.0
/* Kinibi DCI transport for the in-tree UFS RPMB core. No user interface.
 * During bring-up only reads and write counter queries are authorized. */
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/module.h>
#include <linux/rpmb.h>
#include <linux/slab.h>
#include "mobicore_driver_api.h"
#include "dci/drrpmb_gp_Api.h"
#include "dci/drrpmb_Api.h"

static int match_region(struct device *dev, const void *name)
{
	return to_rpmb_dev(dev)->descr.type == RPMB_TYPE_UFS && dev->parent &&
		!strcmp(dev_name(dev->parent), name);
}

/* Validate a private copy and let the core route standard frames.
 * Authentication and freshness checks stay in the TEE and device. */
static int route_read(struct dciMessage_t *dci)
{
	struct rpmb_req_t *q = &dci->request;
	u32 cmd = READ_ONCE(dci->command.header.commandId);
	unsigned int count = READ_ONCE(q->blks);
	u8 region = READ_ONCE(q->region);
	struct rpmb_dev *dev;
	struct rpmb_frame *in;
	unsigned int size;
	char name[24];
	u8 *out;
	int rc;

	if (cmd != DCI_RPMB_CMD_READ_DATA && cmd != DCI_RPMB_CMD_GET_WCNT)
		return -EROFS;
	if (cmd == DCI_RPMB_CMD_GET_WCNT)
		count = 1;
	if (!count || count > MAX_RPMB_TRANSFER_BLK || region > 3)
		return -EINVAL;
	size = count * sizeof(*in);
	if (size > sizeof(q->frame))
		return -EINVAL;

	snprintf(name, sizeof(name), "ufs_rpmb%u", region);
	dev = rpmb_dev_find_device(name, NULL, match_region);
	if (!dev)
		return -ENODEV;
	rc = -ENOMEM;
	in = kmemdup(q->frame, sizeof(*in), GFP_KERNEL);
	out = kzalloc(size, GFP_KERNEL);
	if (!in || !out)
		goto done;
	rc = -EINVAL;
	if (cmd == DCI_RPMB_CMD_READ_DATA) {
		if (be16_to_cpu(in->req_resp) != RPMB_READ_DATA)
			goto done;
		in->block_count = cpu_to_be16(count);
	} else if (be16_to_cpu(in->req_resp) != RPMB_GET_WRITE_COUNTER) {
		goto done;
	}
	rc = rpmb_route_frames(dev, (u8 *)in, sizeof(*in), out, size);
	if (!rc)
		memcpy(q->frame, out, size);
done:
	kfree_sensitive(in);
	kfree_sensitive(out);
	rpmb_dev_put(dev);
	return rc;
}

static int bridge(void *unused)
{
	const struct mc_uuid_t uuid = RPMB_GP_UUID;
	struct mc_session_handle session = { .device_id = MC_DEVICE_ID_DEFAULT };
	struct dciMessage_t *dci = NULL;
	enum mc_result rc;
	unsigned int tries;

	for (tries = 0; tries < 30; tries++) {
		msleep(1000);
		rc = mc_open_device(session.device_id);
		if (rc == MC_DRV_OK)
			break;
	}
	if (rc != MC_DRV_OK)
		goto finish;
	rc = mc_malloc_wsm(session.device_id, 0, sizeof(*dci), (u8 **)&dci, 0);
	if (rc != MC_DRV_OK)
		goto release;
	rc = mc_open_session(&session, &uuid, (u8 *)dci, sizeof(*dci));
	if (rc != MC_DRV_OK)
		goto free;
	pr_info("ossi-rpmb: Kinibi session ready, read-only\n");
	for (;;) {
		int status;
		rc = mc_wait_notification(&session, MC_INFINITE_TIMEOUT);
		if (rc != MC_DRV_OK)
			break;
		status = route_read(dci);
		if (status) {
			pr_warn("ossi-rpmb: stopped on unsupported or failed request (%d)\n", status);
			break;
		}
		pr_info_once("ossi-rpmb: first UFS read transaction complete\n");
		rc = mc_notify(&session);
		if (rc != MC_DRV_OK)
			break;
	}
	mc_close_session(&session);
free:
	mc_free_wsm(session.device_id, (u8 *)dci);
release:
	mc_close_device(session.device_id);
finish:
	pr_warn("ossi-rpmb: session ended, transport status %u\n", rc);
	return 0;
}

static int __init bridge_init(void)
{
	struct task_struct *task = kthread_run(bridge, NULL, "ossi-rpmb");
	return PTR_ERR_OR_ZERO(task);
}
module_init(bridge_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("K9 Pro Kinibi to UFS RPMB read-only transport");
