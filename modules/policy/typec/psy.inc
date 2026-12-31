            # 7.3 checks the property list even for in-kernel reads. Keep
            # CHARGE_TYPE as a private setter (it is an MTK-specific enum).
            a=a.replace('mt_charger_properties[] = {', 'mt_charger_properties[] = {\n\tPOWER_SUPPLY_PROP_USB_TYPE,')
            a=a.replace('mt_chg->chg_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;', '''mt_chg->chg_desc.type = POWER_SUPPLY_TYPE_UNKNOWN;
	mt_chg->chg_desc.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
		BIT(POWER_SUPPLY_USB_TYPE_SDP) | BIT(POWER_SUPPLY_USB_TYPE_CDP) |
		BIT(POWER_SUPPLY_USB_TYPE_DCP);''')
            a=a.replace('static struct power_supply *battery_psy = NULL;', 'struct power_supply *battery_psy = NULL;')
            a=a.replace('if (!battery_psy) {\n\t\tbattery_psy = power_supply_get_by_name("battery");\n\t}', '')
            a=a.replace('if (battery_psy)\n\t\t\t\tpower_supply_changed(battery_psy);', '''battery_psy = power_supply_get_by_name("battery");
			if (battery_psy) {
				power_supply_changed(battery_psy);
				power_supply_put(battery_psy);
			}''')
            a=a.replace('create chg det work fail\\n", __func__);\n\t\treturn ret;', 'create chg det work fail\\n", __func__);\n\t\tgoto err_get_tcpc_dev;')
            a=a.replace('mt_chg->cti = cti;', '''if (!cti->pwr_off_wq || !cti->chg_in_wq) {
		kthread_stop(cti->chgdet_task);
		if (cti->pwr_off_wq)
			destroy_workqueue(cti->pwr_off_wq);
		if (cti->chg_in_wq)
			destroy_workqueue(cti->chg_in_wq);
		ret = -ENOMEM;
		goto err_get_tcpc_dev;
	}
	mt_chg->cti = cti;''')
