// SPDX-License-Identifier: GPL-2.0
/* MT6893 CPUHVFS. Shared commissioning sequence, then either the
 * original two-point policy or the vendor three-cluster path.
 */
#include <linux/cpu.h>
#include <linux/delay.h>
#include <linux/energy_model.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>

#include "mt6893-preflight.h"
#include "mt6893-channel1.h"

#ifndef HVFS_GOAL
#error Build only via check-controller.sh
#endif

struct mt6893_host {
	struct hvfs_control ctrl;
	struct mcupm_platform chan;
	struct device_node *dvfsp;
	void __iomem *slot1, *ap, *mcu;
	struct cpufreq_frequency_table table[3][DVFS_NR_OPPS + 1];
	struct mt6893_plan plan;
	u32 response[DVFS_NCMD];
	u32 logs, unexpected, pending;
	u32 transitions, max_us, blocked;
	u32 rail_retries, pll_retries, settling, pre_retries;
	bool init_posted;
	int irq;
};

static struct mt6893_host host;
module_param_named(irq_logs, host.logs, uint, 0444);
module_param_named(irq_unexpected, host.unexpected, uint, 0444);
module_param_named(fault, host.ctrl.fault, int, 0444);
module_param_named(transitions, host.transitions, uint, 0444);
module_param_named(max_us, host.max_us, uint, 0444);
module_param_named(blocked, host.blocked, uint, 0444);
module_param_named(rail_retries, host.rail_retries, uint, 0444);
module_param_named(pll_retries, host.pll_retries, uint, 0444);
module_param_named(settling, host.settling, uint, 0444);
module_param_named(pre_retries, host.pre_retries, uint, 0444);
static DEFINE_MUTEX(policy_lock);
static bool start;
module_param(start, bool, 0400);
MODULE_PARM_DESC(start, "Explicit one-time start, disabled by default");

static void __iomem *map_named(struct platform_device *pdev, const char *name,
			      phys_addr_t addr, u32 bytes)
{
	struct resource *r = platform_get_resource_byname(pdev, IORESOURCE_MEM, name);

	if (!r || r->start != addr || resource_size(r) != bytes)
		return ERR_PTR(-EINVAL);
	return devm_ioremap_resource(&pdev->dev, r);
}

/* AP clocks are observed, not owned by this firmware client. */
static void __iomem *clock_regs(struct device *dev, const char *compat,
			       phys_addr_t addr, u32 bytes)
{
	struct device_node *node __free(device_node) =
		of_find_compatible_node(NULL, NULL, compat);
	struct resource r;

	if (!node || !of_device_is_available(node) || of_address_to_resource(node, 0, &r) ||
	    r.start != addr || resource_size(&r) != bytes)
		return NULL;
	return devm_ioremap(dev, r.start, bytes);
}

static u32 pll_khz(unsigned int pll)
{
	static const u32 con1[] = { 0x20c, 0x22c, 0x23c, 0x24c, 0x21c, 0x25c };
	static const u32 mux[] = { 0xa2a0, 0xa2a4, 0xa2a8, 0xa2ac, 0xa2b0, 0xa2e0 };
	u32 pcw = readl(host.ap + con1[pll]);
	u32 div = readl(host.mcu + mux[pll]);

	if (pcw != readl(host.ap + con1[pll]) || div != readl(host.mcu + mux[pll]))
		return 0;
	return mt6893_pll_khz(pcw, div);
}

static bool close_khz(u32 actual, u32 nominal)
{
	return actual + 1000 >= nominal && actual <= nominal + 1000;
}

#ifdef OSSI_ALL_CLUSTERS
#include "mt6893-policy.h"

static u32 observed_uv[4], observed_khz[6];

static int observe_policy(void)
{
	u32 *uv = observed_uv, *khz = observed_khz, i;
	int ret = read_rails(host.dvfsp, uv);

	if (ret)
		return ret;
	for (i = 0; i < ARRAY_SIZE(observed_khz); i++)
		khz[i] = pll_khz(i);
	return policy_point(khz, uv);
}

static int stable_policy(void)
{
	int status, ret;

	/* Regulator targets, feedback, PLLs and CUR do not settle atomically. */
	ret = read_poll_timeout(observe_policy, status,
				status != -EAGAIN && status != -ERANGE,
				250, 30000, false);
	if (ret || status) {
		pr_err("CPUHVFS unsettled rc=%d pll=%u,%u,%u,%u,%u,%u uv=%u,%u,%u,%u\n",
		       status ?: ret, observed_khz[0], observed_khz[1], observed_khz[2],
		       observed_khz[3], observed_khz[4], observed_khz[5],
		       observed_uv[0], observed_uv[1], observed_uv[2], observed_uv[3]);
		return status ?: ret;
	}
	return !READ_ONCE(host.unexpected) && policy_intact() ? 0 : -EIO;
}

static void cap_fault(void)
{
	unsigned int c;

	if (policy_intact() && !READ_ONCE(host.unexpected))
		for (c = 0; c < 3; c++)
			cpuhvfs_set_min_max(c, slowest[c], slowest[c]);
}


static int request_policy(u32 c, u32 i)
{
	struct hvfs_control *ctrl = &host.ctrl;
	u32 old = hvfs_read(ctrl, DVFS_CUR + 4*c);
	int temp, ret;

	if (i < fastest[c] || i > slowest[c])
		return -EINVAL;
	if (old == i && hvfs_read(ctrl, DVFS_WFI + 4*c) == i)
		return 0;
	if (i < old && (cpu_temperature(&temp) || temp < 5000 || temp >= 75000)) {
		host.blocked++;
		return -EBUSY;
	}
	ret = stable_policy();
	if (!ret)
		ret = policy_write(c, i);
	if (!ret)
		ret = stable_policy();
	if (ret) {
		/* Never leave a failed controller stuck at peak with cooling
		 * disabled. Only use the owned, intact firmware interface. */
		cap_fault();
		return hvfs_fail(ctrl, ret);
	}
	return 0;
}
#endif

/* A CPU PLL can reach the requested rate a little before the rail settles.
 * Accept only the measured endpoints, including CCI and the fixed L/B rail.
 */
static int check_policy_point(struct hvfs_control *ctrl, u32 ll, bool pre)
{
	u32 khz[6], uv[4], i;
	int ret;

	if (READ_ONCE(host.unexpected))
		return -EPROTO;
	ret = read_rails(host.dvfsp, uv);
	if (ret == -EAGAIN) {
		host.rail_retries++;
		host.pre_retries += pre;
	}
	if (ret)
		return ret;
	for (i = 0; i < ARRAY_SIZE(khz); i++)
		khz[i] = pll_khz(i);
	ret = hvfs_check_point(ctrl, khz, uv, ll);
	if (ret == -EAGAIN) {
		host.pll_retries++;
		host.pre_retries += pre;
	}
	if (ret == -ERANGE && ll == 3 && uv[VPROC2] > 906250 && uv[VPROC2] <= 931250 &&
	    uv[VPROC1] == 650000 && uv[VSRAM1] == 750000 && uv[VSRAM2] == 1000000) {
		host.settling++;
		host.pre_retries += pre;
		return -EAGAIN;
	}
	return ret;
}

/* The same consistency checks apply on both sides of a transaction. Only
 * re-read observations. Neither the WFI request nor a setup IPI is replayed.
 */
static int wait_policy_point(struct hvfs_control *ctrl, u32 ll, bool pre)
{
	int rc, status;

	rc = read_poll_timeout(check_policy_point, status, status != -EAGAIN,
			       250, 20000, false, ctrl, ll, pre);
	if (rc || status)
		return rc ?: status;
	return hvfs_limits(ctrl, 3, ll) ? 0 : -EIO;
}

static bool commissioning_temp(int temp)
{
	return temp >= 5000 && temp < 45000;
}

static int check_health(struct hvfs_control *ctrl, bool boot)
{
	static const u32 expected[] = { 1791000, 730000, 730000, 730000, 730000, 800000 };
	u32 uv[4], i;
	int temp, ret;

	if (READ_ONCE(host.unexpected))
		return -EPROTO;
	if (ctrl->phase == HVFS_POLICY) {
		u32 ll = hvfs_read(ctrl, DVFS_CUR);

		ret = wait_policy_point(ctrl, ll, true);
		if (ret || ll == first_opp[0])
			return ret; /* Downshift remains available when warm. */
		ret = cpu_temperature(&temp);
		if (ret || !commissioning_temp(temp)) {
			host.blocked++;
			return -EBUSY;
		}
		return 0;
	}
	ret = cpu_temperature(&temp);
	if (ret)
		return ret;
	/* Commission only at low temperature, requiring live LVTS. */
	if (!commissioning_temp(temp)) {
		pr_err("CPUHVFS commission refused: LVTS=%d mC, phase=%u\n",
		       temp, ctrl->phase);
		return -ERANGE;
	}
	ret = read_rails(host.dvfsp, uv);
	if (ret)
		return ret;
	if (boot && host.init_posted) {
		u32 khz[6];

		for (i = 0; i < ARRAY_SIZE(khz); i++)
			khz[i] = pll_khz(i);
		return hvfs_check_initial(ctrl, khz, uv);
	} else if (boot) {
		for (i = 0; i < ARRAY_SIZE(expected); i++)
			if (!close_khz(pll_khz(i), expected[i]))
				return -EAGAIN;
		if (uv[0] != 650000 || uv[1] != 1000000 ||
		    uv[2] != 750000 || uv[3] != 1000000)
			return -EAGAIN;
	} else {
		if (uv[0] != 650000 || uv[1] < 650000 || uv[1] > 1000000 ||
		    uv[2] < uv[0] || uv[3] < uv[1] ||
		    uv[2] > uv[0] + 250000 || uv[3] > uv[1] + 250000 ||
		    uv[2] > 1120000 || uv[3] > 1120000)
			return -ERANGE;
		if (ctrl->phase == HVFS_STEP &&
		    (uv[1] < 906250 || uv[1] > 931250 || uv[2] != 750000 ||
		     uv[3] > 1031250))
			return -ERANGE;
	}
	return 0;
}

static bool opp_delivered(u32 c, u32 i)
{
	static const u32 first_pll[] = { 0, 1, 4, 5 };
	u32 rate, pll;

	if (c > 2 || i >= DVFS_NR_OPPS || hvfs_read(&host.ctrl, DVFS_CUR + 4*c) != i)
		return false;
	rate = bin1_pvt[c][i].mhz * 1000U;
	for (pll = first_pll[c]; pll < first_pll[c+1]; pll++)
		if (!close_khz(pll_khz(pll), rate))
			return false;
	return true;
}

static bool cci_delivered(u32 vproc2)
{
	u32 khz = pll_khz(5);
	unsigned int i;

	for (i = 0; i < DVFS_NR_OPPS; i++)
		if (close_khz(khz, bin1_pvt[3][i].mhz * 1000U))
			return vproc2 >= bin1_pvt[3][i].vproc * 6250U;
	return false;
}

static int wait_opp(struct hvfs_control *ctrl, u32 c, u32 i)
{
	u32 uv[4];
	bool delivered;
	int ret;

	ret = read_poll_timeout(opp_delivered, delivered, delivered, 100, 100000, false, c, i);
	if (ret)
		return ret;
	if (ctrl->phase == HVFS_POLICY)
		return wait_policy_point(ctrl, i, false);
	if (ctrl->phase == HVFS_STEP) {
		/* The PLL can arrive before the last voltage step and the log. */
		msleep(25);
		if (!opp_delivered(0, i) || !opp_delivered(1, first_opp[1]) ||
		    !opp_delivered(2, first_opp[2]))
			return -EIO;
	}
	ret = check_health(ctrl, false);
	if (!ret)
		ret = read_rails(host.dvfsp, uv);
	if (ret)
		return ret;
	if (uv[rail_index(c)] < bin1_pvt[c][i].vproc * 6250U)
		return -ERANGE;
	if (ctrl->phase != HVFS_POLICY)
		pr_info("CPUHVFS cluster=%u cur=%u req=%u ll_khz=%u cci_khz=%u uv=%u,%u,%u,%u logs=%u unexpected=%u\n",
			c, hvfs_read(ctrl, DVFS_CUR + 4*c), hvfs_read(ctrl, DVFS_WFI + 4*c),
			pll_khz(0), pll_khz(5), uv[0], uv[1], uv[2], uv[3],
			READ_ONCE(host.logs), READ_ONCE(host.unexpected));
	return read_poll_timeout(cci_delivered, delivered, delivered,
				 100, 100000, false, uv[VPROC2]);
}

static irqreturn_t log_irq(int irq, void *unused)
{
	u32 reply[4];
	bool cleared;

	if (!(readl(host.chan.recv) & BIT(1)))
		return IRQ_NONE;
	cleared = mt6893_read_ch1(&host.chan, host.slot1, reply);
	if (mt6893_irq_stuck(cleared, &host.pending)) {
		disable_irq_nosync(irq);
		WRITE_ONCE(host.unexpected, host.unexpected + 1);
		pr_err("CPUHVFS channel 1 still pending after 8 clears, IRQ disabled\n");
		return IRQ_HANDLED;
	}
	if (hvfs_log_event(reply))
		WRITE_ONCE(host.logs, host.logs + 1);
	else
		WRITE_ONCE(host.unexpected, host.unexpected + 1);
	return IRQ_HANDLED;
}

/* Poll through the final setup command, then release the IRQ to log_irq.
 * New receive edge + completed TX are necessary. A response alone does
 * not establish that a frequency or voltage has actually changed.
 */
static int send_command(struct hvfs_control *ctrl, const u32 req[4])
{
	u32 reply[4] = {};
	bool init_posted;
	int ret;

	if (ctrl->completed >= DVFS_NCMD || req != host.plan.cmd[ctrl->completed] ||
	    (HVFS_GOAL == HVFS_TABLE && ctrl->completed) ||
	    (HVFS_GOAL == HVFS_RAILS && ctrl->completed >= 5))
		return -EPERM;
	if (!ctrl->completed) {
		if (req[0] != DVFS_CMD_TABLE || req[1] || req[2] || req[3])
			return -EPERM;
	} else if (ctrl->completed < 5) {
		if (req[0] != DVFS_CMD_VOLT || req[1] != ctrl->completed - 1)
			return -EPERM;
	} else if (req[0] != DVFS_CMD_INIT || req[1] != 1 || req[2] || req[3]) {
		return -EPERM;
	}
	ret = mt6893_transfer_ch1(&host.chan, host.slot1, req, reply, &init_posted);
	if (init_posted) {
		host.init_posted = true;
		enable_irq(host.irq);
	}
	pr_info("CPUHVFS cmd=%u args=%u,%u,%u rc=%d reply=%#x,%#x,%#x,%#x tx=%#x rx=%#x fixed=%u\n",
		req[0], req[1], req[2], req[3], ret, reply[0], reply[1], reply[2], reply[3],
		readl(host.chan.send) & 0x1f, readl(host.chan.recv) & 0x1f,
		hvfs_fixed_boot(ctrl));
	host.response[ctrl->completed] = reply[0];
	if (init_posted) {
		int immediate = check_health(ctrl, true);
		bool fixed = hvfs_fixed_boot(ctrl);
		int settled;

		/* Also observe the device if the response could not be decoded.
		 * Never convert a failed ACK into success based on these checks. */
		msleep(50);
		settled = check_health(ctrl, true);
		fixed &= hvfs_fixed_boot(ctrl);
		pr_info("CPUHVFS INIT health=%d,%d fixed=%u logs=%u unexpected=%u\n",
			immediate, settled, fixed, READ_ONCE(host.logs), READ_ONCE(host.unexpected));
		if (!ret)
			ret = immediate ?: settled ?: (fixed ? 0 : -EIO);
	}
	if (ret)
		return ret;
	if (!hvfs_intact(ctrl))
		return -EIO;
	return 0;
}

static unsigned int hvfs_get(unsigned int cpu)
{
	u32 c = cpu_to_domain(cpu);
	u32 i;

	guard(mutex)(&policy_lock);
	i = hvfs_read(&host.ctrl, DVFS_CUR + 4*c);
	return opp_delivered(c, i) ? bin1_pvt[c][i].mhz * 1000U : 0;
}

static unsigned int policy_first(unsigned int c)
{
#ifdef OSSI_ALL_CLUSTERS
	return fastest[c];
#else
	return first_opp[c];
#endif
}

static unsigned int policy_count(unsigned int c)
{
#ifdef OSSI_ALL_CLUSTERS
	return slowest[c] + 1 - fastest[c];
#else
	return last_opp[c] - first_opp[c] + 1;
#endif
}

static int hvfs_policy_init(struct cpufreq_policy *policy)
{
	u32 c = cpu_to_domain(policy->cpu);
	struct cpufreq_frequency_table *table = host.table[c];
	unsigned int i, n = policy_count(c);

	cpumask_clear(policy->cpus);
	for (i = first_cpu[c]; i < first_cpu[c + 1]; i++)
		cpumask_set_cpu(i, policy->cpus);
	for (i = 0; i < n; i++) {
		u32 idx = policy_first(c) + i;

		table[i].driver_data = idx;
		table[i].frequency = bin1_pvt[c][idx].mhz * 1000U;
	}
	table[n].frequency = CPUFREQ_TABLE_END;
	policy->freq_table = table;
	policy->cpuinfo.transition_latency = 5000000;
	policy->transition_delay_us = 50000;
	return hvfs_get(policy->cpu) ? 0 : -EIO;
}

static int hvfs_target(struct cpufreq_policy *policy, unsigned int index)
{
	struct hvfs_control *ctrl = &host.ctrl;
	unsigned int c = cpu_to_domain(policy->cpu);
	u32 target, old, elapsed;
	ktime_t begin;
	int ret;

	guard(mutex)(&policy_lock);
	if (index >= policy_count(c))
		return -EINVAL;
	if (ctrl->fault)
		return ctrl->fault;
	target = policy->freq_table[index].driver_data;
	old = hvfs_read(ctrl, DVFS_CUR + 4*c);
	begin = ktime_get();
#ifdef OSSI_ALL_CLUSTERS
	ret = request_policy(c, target);
#else
	ret = hvfs_request(ctrl, c, target);
	if (!ret && !opp_delivered(c, target))
		ret = hvfs_fail(ctrl, -EIO);
#endif
	if (ctrl->fault) {
		u32 uv[4] = {};
		int rc = read_rails(host.dvfsp, uv);

		pr_err("CPUHVFS policy fault=%d c=%u target=%u cur=%u wfi=%u ll=%u cci=%u rails=%d uv=%u,%u,%u,%u\n",
		       ret, c, target, hvfs_read(ctrl, DVFS_CUR + 4*c),
		       hvfs_read(ctrl, DVFS_WFI + 4*c), pll_khz(0), pll_khz(5),
		       rc, uv[0], uv[1], uv[2], uv[3]);
	} else if (!ret && old != target) {
		elapsed = ktime_us_delta(ktime_get(), begin);
		host.max_us = max(host.max_us, elapsed);
		host.transitions++;
	}
	return ret;
}

#ifdef OSSI_UPOWER
static int hvfs_active_power(struct device *dev, unsigned long *uw,
			     unsigned long *khz)
{
	return policy_power(dev->id, uw, khz);
}

static void hvfs_register_em(struct cpufreq_policy *policy)
{
	static const struct em_data_callback cb = EM_DATA_CB(hvfs_active_power);
	struct device *dev = get_cpu_device(policy->cpu);
	unsigned int n = policy_count(cpu_to_domain(policy->cpu));
	int ret;

	if (!dev)
		return;
	ret = em_dev_register_perf_domain(dev, n, &cb, policy->related_cpus, true);
	if (ret && ret != -EEXIST)
		dev_warn(dev, "CPUHVFS UPower registration failed: %d\n", ret);
}
#endif

static struct cpufreq_driver cpu_driver = {
	.name = "mt6893-hvfs",
	.flags = CPUFREQ_IS_COOLING_DEV,
	.init = hvfs_policy_init,
	.get = hvfs_get,
	.verify = cpufreq_generic_frequency_table_verify,
	.target_index = hvfs_target,
#ifdef OSSI_UPOWER
	.register_em = hvfs_register_em,
#endif
};

/* The stock 4.19 cpuhvfs_pre_module_init saves the previous CSRAM and
 * initializes it. A cold word need not be random. Keep the exclusive
 * mapping, reject ownership markers and verify the snapshot is stationary.
 */
static int check_cold_sram(struct hvfs_control *ctrl)
{
	u32 *saved = host.plan.data, i;
	bool uniform = true;

	for (i = 0; i < DVFS_LEN / 4; i++) {
		u32 v = hvfs_read(ctrl, i * 4);

		if (v == DVFS_GUARD0 || v == DVFS_GUARD1 ||
		    v == DVFS_CLUSTER_ON || v == DVFS_CLUSTER_OFF)
			return -EBUSY;
		saved[i] = v;
		if (v != saved[0])
			uniform = false;
	}
	if (uniform)
		return -ENODATA;
	for (i = 0; i < DVFS_LEN / 4; i++)
		if (saved[i] != hvfs_read(ctrl, i * 4))
			return -EBUSY;
	return 0;
}

static int map_resources(struct platform_device *pdev, struct device_node *np)
{
	struct device *dev = &pdev->dev;
	struct resource r;

	if (of_address_to_resource(np, 1, &r))
		return -ENODEV;
	host.ctrl.sram = devm_ioremap_resource(dev, &r);
	if (IS_ERR(host.ctrl.sram))
		return PTR_ERR(host.ctrl.sram);
	host.ap = clock_regs(dev, "mediatek,mt6893-apmixedsys", 0x1000c000, 0x1000);
	host.mcu = clock_regs(dev, "mediatek,mcucfg", 0x0c530000, 0x10000);
	if (!host.ap || !host.mcu)
		return -ENODEV;

	/* SET, CLR, SEND and RECV are the same shared resources on all channels. */
	host.chan.send = map_named(pdev, "mbox1_send", 0x10300150, 4);
	host.chan.recv = map_named(pdev, "mbox1_recv", 0x10300078, 4);
	host.chan.set = map_named(pdev, "mbox1_set", 0x10300154, 4);
	host.chan.clr = map_named(pdev, "mbox1_clr", 0x10300074, 4);
	host.chan.slot = map_named(pdev, "mbox0_base", 0x1031fce0, 160);
	host.slot1 = map_named(pdev, "mbox1_base", 0x1031fd80, 160);
	if (IS_ERR(host.chan.send) || IS_ERR(host.chan.recv) ||
	    IS_ERR(host.chan.set) || IS_ERR(host.chan.clr) ||
	    IS_ERR(host.chan.slot) || IS_ERR(host.slot1))
		return -ENODEV;
	host.irq = platform_get_irq_byname(pdev, "mbox1");
	if (host.irq <= 0)
		return -ENODEV;
	return devm_request_irq(dev, host.irq, log_irq, IRQF_NO_AUTOEN, "mt6893-cpuhvfs", &host);
}

/* platform_driver_probe() reports -ENODEV for any unbound driver. Keep
 * the failing stage and the actual error available after the log wraps.
 */
static char *boot_step = "temperature";
module_param(boot_step, charp, 0444);

static int hvfs_prepare(struct device_node *np)
{
	u32 uv[4];
	int bin, ret;

	boot_step = "rails";
	ret = read_rails(np, uv);
	if (ret)
		return ret;
	boot_step = "plan";
	bin = read_bin();
	if (bin < 0)
		return bin;
	ret = make_plan(&host.plan, bin, uv);
	if (ret)
		return ret;
#ifdef OSSI_ALL_CLUSTERS
	limit_shared_rail(&host.plan);
#endif
	boot_step = "health";
	return check_health(&host.ctrl, true);
}

static int hvfs_attach(struct platform_device *pdev)
{
	struct device_node *np __free(device_node) =
		of_find_compatible_node(NULL, NULL, "mediatek,mt6885-dvfsp");
	struct hvfs_control *ctrl = &host.ctrl;
	u32 tx, rx, reply;
	int ret, status;

	boot_step = "board";
	if (!np || ctrl->touched)
		return -ENODEV;
	ret = check_board(np);
	if (ret)
		return ret;
	boot_step = "resources";
	ret = map_resources(pdev, np);
	if (ret)
		return ret;
	boot_step = "csram";
	ret = check_cold_sram(ctrl);
	if (ret)
		return ret;

	ctrl->health = check_health;
	ctrl->send = send_command;
	ctrl->wait_opp = wait_opp;
	host.dvfsp = np;
	/* Only retry read-only observations, before any mailbox or SRAM write. */
	ret = read_poll_timeout(hvfs_prepare, status,
				status != -EAGAIN && status != -EPROBE_DEFER,
				10000, 500000, false, np);
	if (ret || status)
		return status ?: ret;
	boot_step = "mailbox";
	ret = readl_poll_timeout(host.chan.recv, rx,
				 !((readl(host.chan.send) | rx) & 0x1f), 100, 20000);
	if (ret)
		return ret;
	boot_step = "heartbeat";
	ret = mt6893_mcupm_alive(&host.chan, true, &tx, &rx, &reply);
	if (ret || reply != 1)
		return ret ?: -EPROTO;
	if ((readl(host.chan.send) | readl(host.chan.recv)) & 0x1f)
		return -EBUSY;

	boot_step = "firmware";
	ret = hvfs_start(ctrl, &host.plan, HVFS_GOAL);
	if (!ctrl->touched)
		return ret;
	/* Once the firmware area changed there is no known rollback IPI. Keep
	 * the owner alive even on failure. Do not allow detach, retry or reload.
	 */
	of_node_get(np);
#ifdef OSSI_ALL_CLUSTERS
	if (!ret) {
		boot_step = "policy";
		ret = policy_enable();
	}
	if (!ret)
		ret = stable_policy();
#endif
	if (HVFS_GOAL == HVFS_POLICY && !ret && ctrl->phase == HVFS_POLICY) {
		boot_step = "cpufreq";
		ret = cpufreq_register_driver(&cpu_driver);
	}
	if (!ret)
		boot_step = "ready";
	hvfs_fail(ctrl, ret);
	dev_info(&pdev->dev, "CPUHVFS phase=%u completed=%u first_response=%#x status=%d\n",
		 ctrl->phase, ctrl->completed, host.response[0], ctrl->fault);
	return 0;
}

static int hvfs_probe(struct platform_device *pdev)
{
	int ret = hvfs_attach(pdev);

	if (ret) {
		hvfs_fail(&host.ctrl, ret);
		dev_err(&pdev->dev, "CPUHVFS %s failed: %d\n", boot_step, ret);
	}
	return ret;
}

static const struct of_device_id hvfs_match[] = {
	{ .compatible = "mediatek,mcupm" },
	{}
};

static struct platform_driver hvfs_driver = {
	.driver = {
		.name = "ossi-cpuhvfs",
		.of_match_table = hvfs_match,
		.suppress_bind_attrs = true,
	},
};

#ifdef OSSI_WAIT_BOOT_TEMP
/* Boot load can leave LVTS above the commissioning window. Only defer
 * before the platform probe. Never repeat a probe, IPI or SRAM write.
 * As with the live policy, this module has no unload path.
 */
static unsigned int boot_waits;
module_param(boot_waits, uint, 0444);
static void hvfs_deferred_start(struct work_struct *work);
static DECLARE_DELAYED_WORK(boot_work, hvfs_deferred_start);

static int hvfs_start_when_ready(void)
{
	int temp = 0, ret = cpu_temperature(&temp);

	if (!ret && commissioning_temp(temp) && temp < 42000) {
		boot_step = "bind";
		return platform_driver_probe(&hvfs_driver, hvfs_probe);
	}
	/* LVTS may still be publishing its first sample at early boot. */
	if (ret && ret != -EAGAIN && ret != -ENODEV && ret != -EPROBE_DEFER)
		return ret;
	if ((!ret && temp < 5000) || boot_waits >= 24)
		return ret ?: -ERANGE;
	if (!boot_waits)
		pr_info("CPUHVFS waiting for LVTS: rc=%d temp=%d mC\n", ret, temp);
	boot_waits++;
	schedule_delayed_work(&boot_work, msecs_to_jiffies(5000));
	return 0;
}

static void hvfs_deferred_start(struct work_struct *work)
{
	int ret = hvfs_start_when_ready();

	if (ret) {
		hvfs_fail(&host.ctrl, ret);
		pr_err("CPUHVFS %s failed: %d\n", boot_step, host.ctrl.fault);
	}
}
#endif

static int __init hvfs_init(void)
{
	if (!start)
		return -ENODEV;
#ifdef OSSI_WAIT_BOOT_TEMP
	/* Keep failures observable even if the first attempt fails immediately. */
	schedule_delayed_work(&boot_work, 0);
	return 0;
#else
	return platform_driver_probe(&hvfs_driver, hvfs_probe);
#endif
}
module_init(hvfs_init);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("MT6893 MCUPM hybrid CPU frequency driver");
