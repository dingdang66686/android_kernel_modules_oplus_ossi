/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef OSSI_AUTH_H
#define OSSI_AUTH_H
extern struct platform_driver ossi_auth_driver;
extern struct i2c_driver ossi_tcpc_driver;
extern struct platform_driver ossi_btb_driver;
int ossi_btb_read(int *bat, int *usb);
int ossi_battery_authentic(int *value);
#endif
