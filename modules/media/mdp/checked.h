/* SPDX-License-Identifier: GPL-2.0 */
/* Hold the caller's DIP file and the hardware vote until GCE completion. */
static int mdp_get_dip(const void *data, struct file *file, unsigned int fd)
{
	struct mdp_job_mapping *job = (struct mdp_job_mapping *)data;

	if (!file->f_op->owner || strcmp(module_name(file->f_op->owner), "camera_dip"))
		return 0;
	job->dip = get_file(file);
	return 1;
}

static int mdp_checked_meta(struct op_meta *m, struct mdp_job_mapping *job,
			    struct cmdqRecStruct *h, struct cmdq_command_buffer *b)
{
	bool src = m->engine >= ENGBASE_MDP_RDMA0 && m->engine <= ENGBASE_MDP_RDMA3;
	bool dst = m->engine >= ENGBASE_MDP_WROT0 && m->engine <= ENGBASE_MDP_WROT3;
	bool addr = (src || dst) && m->offset >= 0xf00 && m->offset <= 0xf08;
	bool cq = (m->engine == ENGBASE_ISP_DIP_A1 || m->engine == ENGBASE_ISP_DIP_B1) &&
		(m->offset == 0x208 || (m->offset >= 0x220 && m->offset <= 0x328 &&
				       !((m->offset - 0x220) % 12)));

	if (dip_engine(m->engine) ||
	    (m->op == CMDQ_MOP_WRITE_FROM_REG && dip_engine(m->from_engine))) {
		if (!h->file->camera)
			return -EACCES;
		if (!job->dip && !iterate_fd(current->files, 0, mdp_get_dip, job))
			return -ENODEV;
		if (!job->dip_vote) {
			job->dip_vote = symbol_get(mt6893_dip_vote);
			if (!job->dip_vote)
				return -ENODEV;
			job->dip_vote(true);
		}
	}
	if ((m->op == CMDQ_MOP_WAIT || m->op == CMDQ_MOP_WAIT_NO_CLEAR) &&
	    ((m->event >= CMDQ_EVENT_DIP_CQ_THREAD0_EOF &&
	      m->event <= CMDQ_EVENT_DIP_CQ_THREAD18_EOF) ||
	     (m->event >= CMDQ_EVENT_IMG1_EVENT_TX_FRAME_DONE_0 &&
	      m->event <= CMDQ_EVENT_IMG2_EVENT_TX_FRAME_DONE_23)))
		job->dip_done = true;
	if (cq && (m->op == CMDQ_MOP_WRITE_FD || (m->op == CMDQ_MOP_WRITE && m->value)))
		job->cq = true;
	addr |= cq;
	if (m->op == CMDQ_MOP_WRITE_FD) {
		if (!addr)
			return -EINVAL;
		job->rdma |= src;
		job->wrot |= dst;
	} else if (addr && (m->op == CMDQ_MOP_WRITE || m->op == CMDQ_MOP_WRITE_FROM_REG)) {
		struct video_buf *pin;
		unsigned int i;

		if (m->op != CMDQ_MOP_WRITE || m->mask != U32_MAX)
			return -EINVAL;
		if (m->value) {
			pin = mt6893_mdp_pin(m->value);
			if (!pin)
				return -ENOENT;
			for (i = 0; i < job->npins; i++)
				if (job->pins[i] == pin)
					break;
			if (i < job->npins || i >= MAX_BUFS)
				mt6893_mdp_put(pin);
			else
				job->pins[job->npins++] = pin;
			if (i >= MAX_BUFS)
				return -E2BIG;
			job->rdma |= src;
			job->wrot |= dst;
		}
	}
	return translate_meta(m, job, h, b);
}
