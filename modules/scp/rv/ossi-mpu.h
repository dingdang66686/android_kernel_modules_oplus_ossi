/* SPDX-License-Identifier: GPL-2.0 */
/* mt6893.dts emimpu@10226000, emimpu.c:mtk_emimpu_set_protection.
 * Shared SRAM owner D3 and AP D0. All other domains forbidden. */
static int set_scp_mpu(void)
{
	struct arm_smccc_res res;
	u32 first, last, apc;
	int group, i;

	if (scp_mem_size != 0x320000 || !IS_ALIGNED(scp_mem_base_phys, SZ_16M) ||
	    scp_mem_base_phys < 0x50000000 ||
	    scp_mem_base_phys + scp_mem_size > 0x90000000)
		return -EINVAL;
	first = (scp_mem_base_phys >> 16) | (MPU_REGION_ID_SCP_SMEM << 24);
	last = (scp_mem_base_phys + scp_mem_size - 1) >> 16;
	for (group = 1; group >= 0; group--) {
		apc = 0;
		for (i = 0; i < 8; i++)
			if (group || (i != MPU_DOMAIN_D0 && i != MPU_DOMAIN_D3))
				apc |= 5U << (3 * i);
		arm_smccc_smc(MTK_SIP_SMC_CMD(0x50b), 0, first,
			      last | (group << 24), apc, 0, 0, 0, &res);
		if (res.a0) {
			pr_err("[SCP] EMI MPU group %d returned %ld\n", group, res.a0);
			return -EIO;
		}
	}
	return 0;
}
