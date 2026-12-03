/* Configuration du pilote FatFs « clé USB » (stm32_mw_fatfs/source/drivers/usb_host). */
#ifndef USBH_DISKIO_CONFIG_H
#define USBH_DISKIO_CONFIG_H

#include "usbh_msc.h"

#define USB_BLOCK_SIZE 512

extern USBH_HandleTypeDef hUsbHost;
#define hUsb_Host hUsbHost

#endif /* USBH_DISKIO_CONFIG_H */
