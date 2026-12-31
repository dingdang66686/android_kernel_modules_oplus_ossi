// SPDX-License-Identifier: GPL-2.0-only
/* MT6893R passes three frequency targets. Only index policies that exist.
 * Initialization holds charger_boost. Final release follows worker drain.
 */
static struct cpufreq_policy *saved_policy[MAX_SUPPORT_CLUSTER];

#if 1
static int ossi_vote_min(int i, int target)
{
	unsigned int limit = READ_ONCE(saved_policy[i]->max);

	if (target <= 0 || !limit)
		return -EINVAL;
	return freq_qos_update_request(&charger_boost_req[i],
				       min_t(unsigned int, target, limit));
}
#endif

void ossi_freq_release(void)
{
	while (max_cluster_num) {
		int i = --max_cluster_num;

		freq_qos_remove_request(&charger_boost_req[i]);
		cpufreq_cpu_put(saved_policy[i]);
		saved_policy[i] = NULL;
	}
	initialized = false;
	is_clear_timer_clear = true;
}

bool oplus_voocphy_pm_qos_init(void)
{
	unsigned int cpu;

	for_each_possible_cpu(cpu) {
		struct cpufreq_policy *policy = cpufreq_cpu_get(cpu);

		if (!policy)
			continue;
		if (cpu != cpumask_first(policy->related_cpus)) {
			cpufreq_cpu_put(policy);
			continue;
		}
		if (max_cluster_num >= MAX_SUPPORT_CLUSTER ||
		    freq_qos_add_request(&policy->constraints,
					 &charger_boost_req[max_cluster_num],
					 FREQ_QOS_MIN, policy->cpuinfo.min_freq) < 0) {
			cpufreq_cpu_put(policy);
			goto fail;
		}
		saved_policy[max_cluster_num++] = policy;
	}
	if (max_cluster_num == MAX_SUPPORT_CLUSTER)
		return true;
fail:
	ossi_freq_release();
	return false;
}
