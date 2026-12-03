/* Accès à la flash interne de la STM32H757 pour MCUboot :
 * deux zones (slot primaire en banque 1, slot secondaire en banque 2),
 * secteurs de 128 Ko, écriture par mots de 32 octets (FLASHWORD). */
#include <string.h>

#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"
#include "flash_layout.h"
#include "board.h"

int flash_read_guarded(void *dst, const void *src, uint32_t len);
void flash_read_guarded_end(void);
void flash_read_guarded_fault(void);

volatile uint32_t flash_ecc_read_errors;

static const struct flash_area flash_areas[] = {
    {
        .fa_id = FLASH_AREA_IMAGE_0_PRIMARY,
        .fa_off = PRIMARY_SLOT_OFFSET,
        .fa_size = PRIMARY_SLOT_SIZE,
    },
    {
        .fa_id = FLASH_AREA_IMAGE_0_SECONDARY,
        .fa_off = SECONDARY_SLOT_OFFSET,
        .fa_size = SECONDARY_SLOT_SIZE,
    },
};

#define FLASH_AREA_COUNT (sizeof(flash_areas) / sizeof(flash_areas[0]))

static const struct flash_area *find_area(int id)
{
    for (unsigned i = 0; i < FLASH_AREA_COUNT; i++) {
        if (flash_areas[i].fa_id == id) {
            return &flash_areas[i];
        }
    }
    return NULL;
}

static int in_bounds(const struct flash_area *fa, uint32_t off, uint32_t len)
{
    return (off <= fa->fa_size) && (len <= fa->fa_size - off);
}

int flash_area_open(uint8_t id, const struct flash_area **fa)
{
    *fa = find_area(id);
    return (*fa != NULL) ? 0 : -1;
}

void flash_area_close(const struct flash_area *fa)
{
    (void)fa;
}

int flash_area_read(const struct flash_area *fa, uint32_t off, void *dst, uint32_t len)
{
    if (!in_bounds(fa, off, len)) {
        return -1;
    }
    return flash_read_guarded(dst, (const void *)(FLASH_DEVICE_BASE + fa->fa_off + off), len);
}

int flash_area_write(const struct flash_area *fa, uint32_t off, const void *src, uint32_t len)
{
    /* Le contrôleur programme 32 octets à la fois ; la source doit être alignée sur 4. */
    uint32_t word[LAYOUT_WRITE_SIZE / sizeof(uint32_t)];
    const uint8_t *p = src;
    uint32_t addr = FLASH_DEVICE_BASE + fa->fa_off + off;
    int rc = 0;

    if (!in_bounds(fa, off, len) || (off % LAYOUT_WRITE_SIZE) != 0 || (len % LAYOUT_WRITE_SIZE) != 0) {
        return -1;
    }

    HAL_FLASH_Unlock();
    for (uint32_t done = 0; done < len; done += LAYOUT_WRITE_SIZE) {
        memcpy(word, p + done, LAYOUT_WRITE_SIZE);
        if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_FLASHWORD, addr + done, (uint32_t)word) != HAL_OK) {
            rc = -1;
            break;
        }
    }
    HAL_FLASH_Lock();
    return rc;
}

int flash_area_erase(const struct flash_area *fa, uint32_t off, uint32_t len)
{
    FLASH_EraseInitTypeDef erase = {0};
    uint32_t sector_error;
    int rc = 0;

    if (!in_bounds(fa, off, len) || (off % LAYOUT_SECTOR_SIZE) != 0 || (len % LAYOUT_SECTOR_SIZE) != 0) {
        return -1;
    }

    HAL_FLASH_Unlock();
    for (uint32_t done = 0; done < len; done += LAYOUT_SECTOR_SIZE) {
        uint32_t dev_off = fa->fa_off + off + done;

        erase.TypeErase    = FLASH_TYPEERASE_SECTORS;
        erase.Banks        = (dev_off < LAYOUT_BANK_SIZE) ? FLASH_BANK_1 : FLASH_BANK_2;
        erase.Sector       = (dev_off % LAYOUT_BANK_SIZE) / LAYOUT_SECTOR_SIZE;
        erase.NbSectors    = 1;
        erase.VoltageRange = FLASH_VOLTAGE_RANGE_3;
        if (HAL_FLASHEx_Erase(&erase, &sector_error) != HAL_OK) {
            rc = -1;
            break;
        }
    }
    HAL_FLASH_Lock();
    return rc;
}

uint32_t flash_area_align(const struct flash_area *fa)
{
    (void)fa;
    return LAYOUT_WRITE_SIZE;
}

uint8_t flash_area_erased_val(const struct flash_area *fa)
{
    (void)fa;
    return 0xFF;
}

int flash_area_get_sectors(int fa_id, uint32_t *count, struct flash_sector *sectors)
{
    const struct flash_area *fa = find_area(fa_id);
    uint32_t n;

    if (fa == NULL) {
        return -1;
    }
    n = fa->fa_size / LAYOUT_SECTOR_SIZE;
    if (n > *count) {
        return -1;
    }
    for (uint32_t i = 0; i < n; i++) {
        sectors[i].fs_off  = i * LAYOUT_SECTOR_SIZE;
        sectors[i].fs_size = LAYOUT_SECTOR_SIZE;
    }
    *count = n;
    return 0;
}

int flash_area_get_sector(const struct flash_area *fa, off_t off, struct flash_sector *fs)
{
    if (off < 0 || (uint32_t)off >= fa->fa_size) {
        return -1;
    }
    fs->fs_off  = ((uint32_t)off / LAYOUT_SECTOR_SIZE) * LAYOUT_SECTOR_SIZE;
    fs->fs_size = LAYOUT_SECTOR_SIZE;
    return 0;
}

int flash_area_id_from_multi_image_slot(int image_index, int slot)
{
    (void)image_index;
    switch (slot) {
    case 0:
        return FLASH_AREA_IMAGE_0_PRIMARY;
    case 1:
        return FLASH_AREA_IMAGE_0_SECONDARY;
    default:
        return -1;
    }
}

int flash_area_id_from_image_slot(int slot)
{
    return flash_area_id_from_multi_image_slot(0, slot);
}

int flash_area_id_to_multi_image_slot(int image_index, int area_id)
{
    (void)image_index;
    switch (area_id) {
    case FLASH_AREA_IMAGE_0_PRIMARY:
        return 0;
    case FLASH_AREA_IMAGE_0_SECONDARY:
        return 1;
    default:
        return -1;
    }
}

int flash_device_base(uint8_t fd_id, uintptr_t *ret)
{
    if (fd_id != 0) {
        return -1;
    }
    *ret = FLASH_DEVICE_BASE;
    return 0;
}

/* Faute bus : si elle survient pendant flash_read_guarded (erreur ECC double sur un
 * mot à moitié écrit), on efface les indicateurs d'erreur et on reprend l'exécution
 * à flash_read_guarded_fault, qui renvoie -1. Toute autre faute arrête la carte. */
void flash_bus_fault(uint32_t *frame)
{
    uint32_t pc    = frame[6];
    uint32_t start = (uint32_t)flash_read_guarded & ~1u;
    uint32_t end   = (uint32_t)flash_read_guarded_end & ~1u;

    if (pc < start || pc >= end) {
        board_error();
    }

    flash_ecc_read_errors++;
    FLASH->CCR1 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
    FLASH->CCR2 = FLASH_CCR_CLR_DBECCERR | FLASH_CCR_CLR_SNECCERR;
    SCB->CFSR = SCB_CFSR_BUSFAULTSR_Msk; /* bits effacés en écrivant 1 */
    frame[6] = (uint32_t)flash_read_guarded_fault & ~1u;
}

__attribute__((naked)) void BusFault_Handler(void)
{
    __asm volatile(
        "tst   lr, #4        \n"
        "ite   eq            \n"
        "mrseq r0, msp       \n"
        "mrsne r0, psp       \n"
        "b     flash_bus_fault \n");
}
