/* Identifiants des zones flash gérées par MCUboot (une seule image). */
#ifndef SYSFLASH_H
#define SYSFLASH_H

#define FLASH_AREA_BOOTLOADER          0
#define FLASH_AREA_IMAGE_0_PRIMARY     1
#define FLASH_AREA_IMAGE_0_SECONDARY   2

/* Une seule image : l'index d'image x est ignoré */
#define FLASH_AREA_IMAGE_PRIMARY(x)    FLASH_AREA_IMAGE_0_PRIMARY
#define FLASH_AREA_IMAGE_SECONDARY(x)  FLASH_AREA_IMAGE_0_SECONDARY

#endif /* SYSFLASH_H */
