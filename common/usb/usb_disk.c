/* Clé USB : USB hôte + FatFs (voir usb_disk.h). */
#include "usb_disk.h"
#include "usbh_core.h"
#include "usbh_msc.h"
#include "usbh_diskio.h"

USBH_HandleTypeDef hUsbHost;

static FATFS fs;
static char disk_path[4];
static volatile int class_active;
static int started;
static int mounted;

static void usb_user_process(USBH_HandleTypeDef *phost, uint8_t id)
{
    (void)phost;
    switch (id) {
    case HOST_USER_CLASS_ACTIVE:
        class_active = 1;
        break;
    case HOST_USER_DISCONNECTION:
        class_active = 0;
        break;
    default:
        break;
    }
}

int usb_disk_start(void)
{
    class_active = 0;
    mounted = 0;

    HAL_PWREx_EnableUSBVoltageDetector();
    if (USBH_Init(&hUsbHost, usb_user_process, 0) != USBH_OK ||
        USBH_RegisterClass(&hUsbHost, USBH_MSC_CLASS) != USBH_OK ||
        USBH_Start(&hUsbHost) != USBH_OK) {
        return -1;
    }
    started = 1;
    return 0;
}

int usb_disk_wait_mounted(uint32_t timeout_ms)
{
    const uint32_t start = HAL_GetTick();

    while ((HAL_GetTick() - start) < timeout_ms) {
        USBH_Process(&hUsbHost);
        if (class_active) {
            if (FATFS_LinkDriver(&USBH_Driver, disk_path) != 0) {
                return -1;
            }
            if (f_mount(&fs, disk_path, 1) != FR_OK) {
                FATFS_UnLinkDriver(disk_path);
                return -1;
            }
            mounted = 1;
            return 0;
        }
    }
    return -1;
}

const char *usb_disk_path(void)
{
    return disk_path;
}

void usb_disk_stop(void)
{
    if (mounted) {
        f_mount(NULL, disk_path, 0);
        FATFS_UnLinkDriver(disk_path);
        mounted = 0;
    }
    if (started) {
        USBH_Stop(&hUsbHost);
        USBH_DeInit(&hUsbHost);
        started = 0;
    }
    class_active = 0;
}
