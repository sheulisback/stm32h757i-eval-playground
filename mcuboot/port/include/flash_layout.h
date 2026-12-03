/* Plan mémoire MCUboot sur STM32H757.
 * Les mêmes valeurs sont reprises dans apps/CMakeLists.txt pour lier les applications. */
#ifndef FLASH_LAYOUT_H
#define FLASH_LAYOUT_H

#define FLASH_DEVICE_BASE      0x08000000u
#define LAYOUT_SECTOR_SIZE      0x20000u    /* 128 Ko */
#define LAYOUT_BANK_SIZE        0x100000u   /* 1 Mo = 8 secteurs */
#define LAYOUT_WRITE_SIZE       32u         /* mot flash, protégé par ECC */

/* Offsets depuis FLASH_DEVICE_BASE */
#define BOOTLOADER_OFFSET      0x000000u   /* banque 1, secteur 0 */
#define BOOTLOADER_SIZE        0x020000u   /* 128 Ko */
#define PRIMARY_SLOT_OFFSET    0x020000u   /* banque 1, secteurs 1 à 7 */
#define PRIMARY_SLOT_SIZE      0x0E0000u   /* 896 Ko */
#define SECONDARY_SLOT_OFFSET  0x100000u   /* banque 2, secteurs 0 à 5 */
#define SECONDARY_SLOT_SIZE    0x0C0000u   /* 768 Ko */

/* En-tête MCUboot devant chaque image : 1 Ko, pour que la table des vecteurs
 * (664 octets) qui le suit soit alignée sur 1 Ko comme l'exige le Cortex-M7. */
#define IMAGE_HEADER_SIZE_CFG  0x400u

#endif /* FLASH_LAYOUT_H */
