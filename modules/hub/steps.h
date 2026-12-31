extern int ossi_hf_manager_init(void);
extern int ossi_oplus_sensor_event_entry(void);
extern int ossi_oplus_sensor_attr_init(void);
extern int ossi_mtk_nanohub_init(void);
extern int ossi_mtk_nanohub_info_init(void);
extern int ossi_sensor_devinfo_init(void);
extern int ossi_pickup_detecthub_init(void);
extern int ossi_fp_displayhub_init(void);
extern int ossi_lux_aodhub_init(void);
extern int ossi_pedo_minutehub_init(void);
extern int ossi_oplus_activity_recognitionhub_init(void);
extern int ossi_elevator_detecthub_init(void);
extern int ossi_virtual_sensor_init(void);
static const struct hub_step steps[] __initconst = {
	STEP(hf_manager_init),
	STEP(oplus_sensor_event_entry),
	STEP(oplus_sensor_attr_init),
	STEP(mtk_nanohub_init),
	STEP(mtk_nanohub_info_init),
	STEP(sensor_devinfo_init),
	STEP(pickup_detecthub_init),
	STEP(fp_displayhub_init),
	STEP(lux_aodhub_init),
	STEP(pedo_minutehub_init),
	STEP(oplus_activity_recognitionhub_init),
	STEP(elevator_detecthub_init),
	STEP(virtual_sensor_init),
};
