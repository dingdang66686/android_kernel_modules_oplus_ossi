/*
 * Copyright (C) 2015 MediaTek Inc.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

/*
 * AK7371AF voice coil motor driver
 *
 *
 */

#include <linux/delay.h>
#include <linux/fs.h>
#include <linux/i2c.h>
#include <linux/uaccess.h>

#include "lens_info.h"

#define AF_DRVNAME "AK7375CAF_DRV"
#define AF_I2C_SLAVE_ADDR 0xE8

#undef AF_DEBUG
#ifdef AF_DEBUG
#define LOG_INF(format, args...)                                               \
	pr_info(AF_DRVNAME " [%s] " format, __func__, ##args)
#else
#define LOG_INF(format, args...)
#endif

static struct i2c_client *g_pstAF_I2Cclient;
static int *g_pAF_Opened;
static spinlock_t *g_pAF_SpinLock;

static unsigned long g_u4AF_INF;
static unsigned long g_u4AF_MACRO = 1023;
static unsigned long g_u4CurrPosition;

static int s4AF_ReadReg(u8 a_uAddr, u16 *a_pu2Result)
{
	int i4RetValue = 0;
	u8 pBuff;
	char puSendCmd[1];

	puSendCmd[0] = a_uAddr;



	i4RetValue = i2c_master_send(g_pstAF_I2Cclient, puSendCmd, 1);

	if (i4RetValue != 1) {
		LOG_INF("I2C read - send failed!!\n");
		return -1;
	}

	i4RetValue = i2c_master_recv(g_pstAF_I2Cclient, &pBuff, 1);

	if (i4RetValue != 1) {
		LOG_INF("I2C read - recv failed!!\n");
		return -1;
	}
	*a_pu2Result = pBuff;

	return 0;
}

static int s4AF_WriteReg(u16 a_u2Addr, u16 a_u2Data)
{
	int i4RetValue = 0;

	char puSendCmd[2] = {(char)a_u2Addr, (char)a_u2Data};



	i4RetValue = i2c_master_send(g_pstAF_I2Cclient, puSendCmd, 2);

	if (i4RetValue != 2) {
		LOG_INF("I2C write failed!!\n");
		return -1;
	}

	return 0;
}

static inline int getAFInfo(__user struct stAF_MotorInfo *pstMotorInfo)
{
	struct stAF_MotorInfo stMotorInfo = {};

	stMotorInfo.u4MacroPosition = g_u4AF_MACRO;
	stMotorInfo.u4InfPosition = g_u4AF_INF;
	stMotorInfo.u4CurrentPosition = g_u4CurrPosition;
	stMotorInfo.bIsSupportSR = 1;

	stMotorInfo.bIsMotorMoving = 1;

	if (*g_pAF_Opened >= 1)
		stMotorInfo.bIsMotorOpen = 1;
	else
		stMotorInfo.bIsMotorOpen = 0;

	if (copy_to_user(pstMotorInfo, &stMotorInfo,
			 sizeof(struct stAF_MotorInfo)))
		return -EFAULT;

	return 0;
}

/* initAF include driver initialization and standby mode */
static int initAF(void)
{
	LOG_INF("+\n");

	if (*g_pAF_Opened == 1) {

		int ret = 0;

		/* 00:active mode , 10:Standby mode , x1:Sleep mode */
		ret = s4AF_WriteReg(0x02, 0x00);
        if (ret) return -EIO;

		spin_lock(g_pAF_SpinLock);
		*g_pAF_Opened = 2;
		spin_unlock(g_pAF_SpinLock);
	}

	LOG_INF("-\n");

	return 0;
}

static inline int setVCMPos(unsigned long a_u4Position)
{
	int i4RetValue = 0;
	LOG_INF("setVCMPos: %ld", a_u4Position);
	i4RetValue = s4AF_WriteReg(0x0, (u16)((a_u4Position >> 2) & 0xff));
	LOG_INF("setVCMPos: i4RetValue1 %d", i4RetValue);
	if (i4RetValue < 0)
		return -1;

	i4RetValue = s4AF_WriteReg(0x1, (u16)((a_u4Position & 0x3) << 6));
	LOG_INF("setVCMPos: i4RetValue2 %d", i4RetValue);
	return i4RetValue;
}

/* moveAF only use to control moving the motor */
static inline int moveAF(unsigned long a_u4Position)
{
	int ret = 0;
	LOG_INF("moveAF: %ld", a_u4Position);
	if (setVCMPos(a_u4Position) == 0) {
		g_u4CurrPosition = a_u4Position;
		ret = 0;
	} else {
		LOG_INF("set I2C failed when moving the motor\n");
		ret = -1;
	}

	return ret;
}

static inline int setAFInf(unsigned long a_u4Position)
{
	spin_lock(g_pAF_SpinLock);
	g_u4AF_INF = a_u4Position;
	spin_unlock(g_pAF_SpinLock);
	return 0;
}

static inline int setAFMacro(unsigned long a_u4Position)
{
	spin_lock(g_pAF_SpinLock);
	g_u4AF_MACRO = a_u4Position;
	spin_unlock(g_pAF_SpinLock);
	return 0;
}

/* ////////////////////////////////////////////////////////////// */
long AK7375CAF_Ioctl(struct file *a_pstFile, unsigned int a_u4Command,
		    unsigned long a_u4Param)
{
	long i4RetValue = 0;

	switch (a_u4Command) {
	case AFIOC_G_MOTORINFO:
		i4RetValue =
			getAFInfo((__user struct stAF_MotorInfo *)(a_u4Param));
		break;

	case AFIOC_T_MOVETO:
		i4RetValue = moveAF(a_u4Param);
		break;

	case AFIOC_T_SETINFPOS:
		i4RetValue = setAFInf(a_u4Param);
		break;

	case AFIOC_T_SETMACROPOS:
		i4RetValue = setAFMacro(a_u4Param);
		break;

	default:
		LOG_INF("No CMD\n");
		i4RetValue = -EPERM;
		break;
	}

	return i4RetValue;
}

/* Main jobs: */
/* 1.Deallocate anything that "open" allocated in private_data. */
/* 2.Shut down the device on last close. */
/* 3.Only called once on last time. */
/* Q1 : Try release multiple times. */
int AK7375CAF_Release(struct inode *a_pstInode, struct file *a_pstFile)
{
	LOG_INF("Start\n");

	if (*g_pAF_Opened == 2) {
		LOG_INF("Wait\n");
		s4AF_WriteReg(0x02, 0x20);
		msleep(20);
	}

	if (*g_pAF_Opened) {
		LOG_INF("Free\n");

		spin_lock(g_pAF_SpinLock);
		*g_pAF_Opened = 0;
		spin_unlock(g_pAF_SpinLock);
	}

	LOG_INF("End\n");

	return 0;
}

int AK7375CAF_SetI2Cclient(struct i2c_client *pstAF_I2Cclient,
			  spinlock_t *pAF_SpinLock, int *pAF_Opened)
{
	g_pstAF_I2Cclient = pstAF_I2Cclient;
	g_pAF_SpinLock = pAF_SpinLock;
	g_pAF_Opened = pAF_Opened;

	if (initAF()) return -EIO;

	return 1;
}

// SPDX-License-Identifier: GPL-2.0
/* PEYM00 main_lens.c binding for the only motor on this board. */
#include <linux/miscdevice.h>
#include <linux/of.h>

extern int ossi_af_supply(bool on);
static DEFINE_MUTEX(lens_lock);
static DEFINE_SPINLOCK(lens_state_lock);
static struct i2c_client *motor;
static int opened;
static unsigned int moves, errors, low, high;

static int lens_open(struct inode *inode, struct file *file)
{
	int ret;

	guard(mutex)(&lens_lock);
	if (opened)
		return -EBUSY;
	ret = ossi_af_supply(true);
	if (ret)
		return ret;
	usleep_range(20000, 20500);
	opened = 1;
	moves = errors = high = 0;
	low = 1023;
	return 0;
}

static long lens_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	struct stAF_MotorName name;
	void __user *p = (void __user *)arg;
	long ret;

	guard(mutex)(&lens_lock);
	switch (cmd) {
	case AFIOC_G_GETDRVNAME:
	case AFIOC_S_SETDRVNAME:
		if (copy_from_user(&name, p, sizeof(name)))
			return -EFAULT;
		if (strncmp(name.uMotorName, AFDRV_AK7375CAF, sizeof(name.uMotorName)))
			return -ENODEV;
		if (cmd == AFIOC_G_GETDRVNAME) {
			memset(&name, 0, sizeof(name));
			strscpy(name.uMotorName, "ak7375caf", sizeof(name.uMotorName));
			return copy_to_user(p, &name, sizeof(name)) ? -EFAULT : 1;
		}
		ret = AK7375CAF_SetI2Cclient(motor, &lens_state_lock, &opened);
		pr_info("PEYM00 AK7375CAF init=%ld\n", ret);
		return ret;
	case AFIOC_S_SETPOWERCTRL:
		return 0; /* MAINAF open already holds FAN53870 LDO6 */
	case AFIOC_S_SETDRVINIT:
		opened = 1;
		return 0;
	case AFIOC_S_SETPOWERDOWN:
		if (opened == 2) {
			AK7375CAF_Release(NULL, file);
			opened = 1;
		}
		return 1;
	}
	if (opened != 2)
		return -ENODEV;
	if (cmd == AFIOC_T_MOVETO && arg > 1023)
		return -ERANGE;
	ret = AK7375CAF_Ioctl(file, cmd, arg);
	if (cmd == AFIOC_T_MOVETO) {
		if (ret) {
			errors++;
		} else {
			low = min(low, (unsigned int)arg);
			high = max(high, (unsigned int)arg);
			moves++;
		}
	}
	return ret;
}

static int lens_close(struct inode *inode, struct file *file)
{
	int ret;
	u16 msb, lsb;
	int code = -1;

	guard(mutex)(&lens_lock);
	if (opened == 2) {
		if (moves && !s4AF_ReadReg(0, &msb) && !s4AF_ReadReg(1, &lsb))
			code = ((msb & 255) << 2) | ((lsb & 255) >> 6);
		AK7375CAF_Release(inode, file);
	}
	opened = 0;
	ret = ossi_af_supply(false);
	pr_info("PEYM00 AK7375CAF moves=%u errors=%u range=%u..%u last=%lu readback=%d off=%d\n",
		moves, errors, moves ? low : 0, high, g_u4CurrPosition, code, ret);
	return ret;
}

static const struct file_operations lens_ops = {
	.owner = THIS_MODULE,
	.open = lens_open,
	.release = lens_close,
	.unlocked_ioctl = lens_ioctl,
};
static struct miscdevice main_af = {
	.minor = MISC_DYNAMIC_MINOR, .name = "MAINAF", .fops = &lens_ops, .mode = 0600,
};

static void lens_remove(void *data)
{
	misc_deregister(data);
}

int ossi_lens_init(struct device *dev);
int ossi_lens_init(struct device *dev)
{
	struct device_node *np;
	struct i2c_client *af;
	int ret;

	/* The generic DT address is a placeholder. Reserve the 7-bit address
	 * from AK7375CAF.c rather than changing an existing client's address. */
	np = of_find_node_by_path("/soc/i2c@11d01000/i2c-bus/camera_main_af@72");
	af = of_find_i2c_device_by_node(np);
	of_node_put(np);
	if (!af)
		return -ENODEV;
	motor = devm_i2c_new_dummy_device(dev, af->adapter, AF_I2C_SLAVE_ADDR >> 1);
	put_device(&af->dev);
	if (IS_ERR(motor))
		return PTR_ERR(motor);
	main_af.parent = dev;
	ret = misc_register(&main_af);
	return ret ?: devm_add_action_or_reset(dev, lens_remove, &main_af);
}
