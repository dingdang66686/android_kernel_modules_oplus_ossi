        a=a.replace('{"mt6360", 0}', '{"mt6360_typec", 0}')
        a=a.replace('.name = "usb_type_c",', '.name = "usb_type_c",\n\t\t.suppress_bind_attrs = true,')
        i=a.index('static inline int mt6360_check_revision')
        j=a.index('static void mt6360_stop_alert',i)
        a=a[:i]+a[i:j].replace('if (ret < 0) {','if (ret != sizeof(id)) {').replace('return ret;', 'return ret < 0 ? ret : -EIO;')+a[j:]
        # The water switch can be accessed before the late CC init. Bind
        # the primary before publishing the port to the board.
        a=span(a,'chip->chgdev = get_charger_by_name("primary_chg");','#endif /* CONFIG_WATER_DETECTION || CONFIG_CABLE_TYPE_DETECTION */','')
        a=a.replace('chip->chip_id = chip_id;', '''chip->chgdev = get_charger_by_name("primary_chg");
	if (!chip->chgdev) {
		client->dev.platform_data = NULL;
		return -EPROBE_DEFER;
	}
	chip->chip_id = chip_id;''')
        a=a.replace('chip->dev->platform_data = NULL;', 'put_device(&chip->chgdev->dev);\n\tchip->dev->platform_data = NULL;')
        a=a.replace('cancel_delayed_work_sync(&chip->sbu_en_work);\n\tmt6360_enable_usbid_irq(chip, false);\n\tcancel_work_sync(&chip->wd_work);','mt6360_enable_usbid_irq(chip, false);\n\tcancel_work_sync(&chip->wd_work);\n\tcancel_delayed_work_sync(&chip->sbu_en_work);')
