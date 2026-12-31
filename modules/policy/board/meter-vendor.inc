static int meter_fg_30_update_soc_smooth_parameter(void)
{
	return -1;
}
static int meter_fg_30_modify_dod0(void)
{
	return -1;
}
static int meter_fg_30_get_battery_soh(void)
{
#ifdef CONFIG_OPLUS_CHARGER_MTK6853
/* add for soh */
	if (is_fuelgauge_apply()){
		/*aging_factor*/
		return gm.soh;
	}
	else {
		return -1;
	}
#else

	return -1;
#endif /*CONFIG_OPLUS_CHARGER_MTK6853*/
}
static int meter_fg_30_get_battery_cc(void)
{
	return -1;
}
static int meter_fg_30_get_battery_mvolts(void)
{
	int ret = 0;

	/* for calibrate -10mV */
	ret = battery_get_bat_voltage() - 10;
	return ret;
}
static struct oplus_gauge_operations battery_meter_fg_30_gauge = {
	.get_battery_mvolts			= meter_fg_30_get_battery_mvolts,
	.get_battery_temperature		= meter_fg_30_get_battery_temperature,
	.get_batt_remaining_capacity	= meter_fg_30_get_batt_remaining_capacity,
	.get_battery_soc				= meter_fg_30_get_battery_soc,
	.get_average_current			= meter_fg_30_get_average_current,
	.get_prev_batt_fcc                   = meter_fg_30_get_prev_battery_fcc,
	.get_battery_fcc				= meter_fg_30_get_battery_fcc,
	.get_battery_cc				= meter_fg_30_get_battery_cc,
	.get_battery_soh				= meter_fg_30_get_battery_soh,
	.get_battery_authenticate		= meter_fg_30_get_battery_authenticate,
	.set_battery_full				= meter_fg_30_set_battery_full,
	.get_prev_battery_mvolts		= meter_fg_30_get_battery_mvolts,
	.get_prev_battery_temperature	= meter_fg_30_get_battery_temperature,
	.get_prev_battery_soc			= meter_fg_30_get_battery_soc,
	.get_prev_average_current		= meter_fg_30_get_average_current,
	.get_prev_batt_remaining_capacity	= meter_fg_30_get_prev_batt_remaining_capacity,
	.get_battery_mvolts_2cell_max		= meter_fg_30_get_battery_mvolts,
	.get_battery_mvolts_2cell_min		= meter_fg_30_get_battery_mvolts,
	.get_prev_battery_mvolts_2cell_max	= meter_fg_30_get_battery_mvolts,
	.get_prev_battery_mvolts_2cell_min	= meter_fg_30_get_battery_mvolts,
	.update_battery_dod0				= meter_fg_30_modify_dod0,
	.update_soc_smooth_parameter		= meter_fg_30_update_soc_smooth_parameter,
};
void fg_charger_in_handler(void)
{
	static enum charger_type chr_type;
	enum charger_type current_chr_type;

	current_chr_type = mt_get_charger_type();

	pr_debug("[%s] notify daemon %d %d\n",
		__func__,
		chr_type, current_chr_type);

	if (current_chr_type != CHARGER_UNKNOWN) {
		if (chr_type == CHARGER_UNKNOWN)
			wakeup_fg_algo_atomic(FG_INTR_CHARGER_IN);
	}

	if (current_chr_type == CHARGER_UNKNOWN) {
		if (chr_type != CHARGER_UNKNOWN)
			wakeup_fg_algo_atomic(FG_INTR_CHARGER_OUT);
	}

	chr_type = current_chr_type;
}
