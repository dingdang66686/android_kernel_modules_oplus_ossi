/*
 * Copyright (C) 2017 MediaTek Inc.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See http://www.gnu.org/licenses/gpl-2.0.html for more details.
 */

#include "imgsensor_eeprom.h"
/* Counts only. Never log calibration contents or the serial number. */
atomic_t ossi_cal_reads[4], ossi_cal_errors[4];
static_assert(sizeof(gImgEepromInfo.camNormdata[0]) == CAMERA_EEPPROM_COMDATA_LENGTH);
kal_uint16 Eeprom_1ByteDataRead(kal_uint16 addr, kal_uint16 slaveaddr)
{
    kal_uint16 get_byte=0;
    char pusendcmd[2] = {(char)(addr >> 8) , (char)(addr & 0xFF) };
    
    int slot = slaveaddr == 0xa0 ? 0 : slaveaddr == 0xa8 ? 1 :
               slaveaddr == 0xa2 ? 2 : slaveaddr == 0xa4 ? 3 : -1;
    int ret = iReadRegI2C(pusendcmd, 2, (u8*)&get_byte, 1, slaveaddr);
    if (slot >= 0)
        atomic_inc(ret ? &ossi_cal_errors[slot] : &ossi_cal_reads[slot]);
    return get_byte;
}
void Eeprom_DistortionParamsRead(enum IMGSENSOR_SENSOR_IDX sensor_idx, kal_uint16 slaveAddr)
{
    kal_uint16 dataAddr = 0xFFFF, dataLens = CAMERA_DISTORTIONPARAMS_LENGTH;
    kal_uint16 i = 0;
    struct CAMERA_DEVICE_INFO *pCamDeviceObj = &gImgEepromInfo;


    if (sensor_idx == IMGSENSOR_SENSOR_IDX_MAIN2 && pCamDeviceObj->i4DistortionAddr) {
        dataAddr = pCamDeviceObj->i4DistortionAddr;
        for (i = 0; i < dataLens; i++) {
            pCamDeviceObj->distortionParams[i] = (kal_uint8)Eeprom_1ByteDataRead(dataAddr+i, slaveAddr);
        }
    }
}

enum IMGSENSOR_RETURN Eeprom_CallWriteService(ACDK_SENSOR_ENGMODE_STEREO_STRUCT *info)
{
	return IMGSENSOR_RETURN_ERROR;
}

void Oplusimgsensor_Registdeviceinfo(char *name, char *version, kal_uint8 id)
{
	pr_debug("camera module %s %s vendor %#x\n", name, version, id);
}
