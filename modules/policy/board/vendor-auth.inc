static int optiga_authenticate(void){
	int ret = false;
	int devloop = 0;
	/*int i = 0;*/
	static S_OPTIGA_PUID stDetectedPuids[MAX_DEV];
	static int first_read_uid = 0;
	unsigned long flags;

	chg_err("optiga_authenticate devloop:%d\n",devloop);
	timing_init();
	/*set_pin_dir(1);
	for(i=0;i<50;i++){
		set_pin(1);
		ic_udelay(10);
		set_pin(0);
		ic_udelay(10);
	}
	for(i=0;i<50;i++){
		set_pin(1);
		ic_udelay(30);
		set_pin(0);
		ic_udelay(30);
	}
	for(i=0;i<50;i++){
		set_pin(1);
		ic_udelay(50);
		set_pin(0);
		ic_udelay(50);
	}*/
	Swi_PowerDown();
	Swi_PowerUp();
	//Swi_Reset();
	spin_lock_irqsave(&g_oplus_optiga_chip->slock, flags);
	Swi_SelectByAddress(DEFAULT_ADDR);

	if (first_read_uid == 0) {
#ifdef BURST_READ
		if(Swi_ReadUID_burst((uint8_t *) &stDetectedPuids[0], HIGH_BYTE_FIRST, BURST_BYTES_READ) != INF_SWI_SUCCESS)
#else
		if (Swi_ReadUID((uint8_t *) &stDetectedPuids[0]) == FALSE) 
#endif
		{
			chg_err("Select By Address Failed\n");
			Swi_PowerDownCmd();
			spin_unlock_irqrestore(&g_oplus_optiga_chip->slock, flags);
			return ret;
		}
	}

	//Swi_SetAddress(1);
	spin_unlock_irqrestore(&g_oplus_optiga_chip->slock, flags);

#ifdef BURST_READ_INTERVAL
	usleep_range(5000, 5000);
#endif

	if (Ecc_DoAuthenticationEnhanced((uint8_t*) &stDetectedPuids[devloop]) == FALSE) {
		chg_err("ECCE Failed\n");
	} else {
		chg_err("ECCE Passed\n");
		first_read_uid = 1;
		ret = true;
	}
	spin_lock_irqsave(&g_oplus_optiga_chip->slock, flags);
	Swi_PowerDownCmd();
	spin_unlock_irqrestore(&g_oplus_optiga_chip->slock, flags);
	return ret;
}

