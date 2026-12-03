/* Étage « mise à jour par clé USB » du bootloader (voir usb_update.h).
 *
 * Sûreté : seul le slot secondaire est écrit ; le slot primaire (l'application qui tourne)
 * n'est jamais touché ici. Une coupure pendant la copie laisse un slot secondaire sans
 * marqueur « à tester », ignoré par MCUboot. Une fois le marqueur posé, c'est l'échange
 * MCUboot habituel (vérification de signature, reprise après coupure, retour arrière). */
#include <stdio.h>
#include <string.h>
#include "usb_update.h"
#include "board.h"
#include "usb_disk.h"
#include "flash_layout.h"
#include "sysflash/sysflash.h"
#include "flash_map_backend/flash_map_backend.h"
#include "bootutil/image.h"
#include "bootutil/bootutil_public.h"

#define UPDATE_FILE_NAME   "UPDATE.BIN"
#define KEY_TIMEOUT_MS     10000U
/* Place réservée en fin de slot secondaire pour la zone de suivi de MCUboot (< 1 Ko) */
#define TRAILER_RESERVE    0x1000U
#define MAX_IMAGE_SIZE     (SECONDARY_SLOT_SIZE - TRAILER_RESERVE)
#define CHUNK_SIZE         4096U

/* Tampons de copie et de relecture (multiples du mot flash de 32 octets) */
static uint8_t chunk[CHUNK_SIZE] __attribute__((aligned(32)));
static uint8_t check[CHUNK_SIZE] __attribute__((aligned(32)));

/* Contrôle l'en-tête et la structure de l'image MCUboot avant toute écriture :
 * en-tête présent, taille cohérente avec le fichier, zone TLV (empreinte, signature)
 * à la bonne place. La signature elle-même est vérifiée ensuite par MCUboot. */
static int check_image_file(FIL *file, uint32_t file_size)
{
    struct image_header hdr;
    struct image_tlv_info tlv;
    uint32_t tlv_off;
    UINT n;

    if (file_size < sizeof(hdr) || file_size > MAX_IMAGE_SIZE) {
        printf("[USB] taille refusee : %lu octets (max %lu)\n", (unsigned long)file_size,
               (unsigned long)MAX_IMAGE_SIZE);
        return -1;
    }
    if (f_read(file, &hdr, sizeof(hdr), &n) != FR_OK || n != sizeof(hdr)) {
        return -1;
    }
    if (hdr.ih_magic != IMAGE_MAGIC || hdr.ih_hdr_size != IMAGE_HEADER_SIZE_CFG) {
        printf("[USB] ce n'est pas une image MCUboot (magic 0x%08lX)\n", (unsigned long)hdr.ih_magic);
        return -1;
    }
    tlv_off = (uint32_t)hdr.ih_hdr_size + hdr.ih_img_size + hdr.ih_protect_tlv_size;
    if (tlv_off + sizeof(tlv) > file_size ||
        f_lseek(file, tlv_off) != FR_OK ||
        f_read(file, &tlv, sizeof(tlv), &n) != FR_OK || n != sizeof(tlv) ||
        tlv.it_magic != IMAGE_TLV_INFO_MAGIC ||
        tlv_off + tlv.it_tlv_tot != file_size) {
        printf("[USB] structure d'image incoherente\n");
        return -1;
    }
    printf("[USB] image MCUboot v%u.%u.%u, %lu octets\n", hdr.ih_ver.iv_major, hdr.ih_ver.iv_minor,
           hdr.ih_ver.iv_revision, (unsigned long)file_size);
    return (f_lseek(file, 0) == FR_OK) ? 0 : -1;
}

/* Efface les secteurs du slot secondaire qui recevront l'image, plus le dernier secteur
 * (zone de suivi, où MCUboot écrira le marqueur « à tester »). */
static int erase_secondary(const struct flash_area *fa, uint32_t image_size)
{
    uint32_t data_sectors = (image_size + LAYOUT_SECTOR_SIZE - 1U) / LAYOUT_SECTOR_SIZE;
    uint32_t last = fa->fa_size - LAYOUT_SECTOR_SIZE;

    if (flash_area_erase(fa, 0, data_sectors * LAYOUT_SECTOR_SIZE) != 0) {
        return -1;
    }
    if (data_sectors * LAYOUT_SECTOR_SIZE <= last) {
        return flash_area_erase(fa, last, LAYOUT_SECTOR_SIZE);
    }
    return 0;
}

/* Copie le fichier dans le slot secondaire, bloc par bloc, en relisant chaque bloc écrit. */
static int copy_to_secondary(FIL *file, const struct flash_area *fa, uint32_t file_size)
{
    uint32_t off = 0;

    while (off < file_size) {
        UINT n;
        uint32_t len;

        if (f_read(file, chunk, CHUNK_SIZE, &n) != FR_OK || n == 0) {
            printf("[USB] erreur de lecture du fichier a l'octet %lu\n", (unsigned long)off);
            return -1;
        }
        /* Complète le dernier bloc jusqu'au mot flash suivant (32 octets) */
        len = ((uint32_t)n + LAYOUT_WRITE_SIZE - 1U) & ~(LAYOUT_WRITE_SIZE - 1U);
        memset(chunk + n, 0xFF, len - n);

        if (flash_area_write(fa, off, chunk, len) != 0 ||
            flash_area_read(fa, off, check, len) != 0 ||
            memcmp(chunk, check, len) != 0) {
            printf("[USB] erreur d'ecriture ou de relecture a l'octet %lu\n", (unsigned long)off);
            return -1;
        }
        off += n;
        board_led_toggle(BOARD_LED_GREEN);
    }
    return 0;
}

int usb_update_run(void)
{
    const struct flash_area *fa = NULL;
    FIL file;
    char path[16];
    uint32_t size;
    int written = 0;
    int rc = -1;

    printf("[USB] mise a jour demandee : recherche d'une cle (%lu s max)\n",
           (unsigned long)(KEY_TIMEOUT_MS / 1000U));
    board_led_on(BOARD_LED_RED);
    board_led_on(BOARD_LED_GREEN);

    if (usb_disk_start() != 0 || usb_disk_wait_mounted(KEY_TIMEOUT_MS) != 0) {
        printf("[USB] pas de cle : demarrage sans mise a jour\n");
        goto out;
    }

    snprintf(path, sizeof(path), "%s%s", usb_disk_path(), UPDATE_FILE_NAME);
    if (f_open(&file, path, FA_READ) != FR_OK) {
        printf("[USB] %s absent : demarrage sans mise a jour\n", UPDATE_FILE_NAME);
        goto out;
    }
    size = (uint32_t)f_size(&file);

    if (check_image_file(&file, size) != 0 ||
        flash_area_open(FLASH_AREA_IMAGE_SECONDARY(0), &fa) != 0) {
        printf("[USB] fichier refuse : demarrage sans mise a jour\n");
        goto close;
    }

    printf("[USB] effacement du slot secondaire...\n");
    written = 1;
    if (erase_secondary(fa, size) != 0) {
        printf("[USB] erreur d'effacement\n");
        goto close;
    }
    printf("[USB] copie...\n");
    if (copy_to_secondary(&file, fa, size) != 0) {
        goto close;
    }
    /* Marqueur « à tester » : MCUboot vérifiera la signature et fera l'échange */
    if (boot_set_pending(0) != 0) {
        printf("[USB] impossible de marquer l'image a tester\n");
        goto close;
    }
    printf("[USB] image copiee et verifiee, installation par MCUboot\n");
    rc = 0;

close:
    f_close(&file);
out:
    if (rc != 0 && written && fa != NULL) {
        /* Pas d'image partielle : on efface son en-tête (premier secteur du slot) */
        flash_area_erase(fa, 0, LAYOUT_SECTOR_SIZE);
    }
    if (fa != NULL) {
        flash_area_close(fa);
    }
    usb_disk_stop();
    board_led_off(BOARD_LED_RED);
    board_led_off(BOARD_LED_GREEN);
    return rc;
}
