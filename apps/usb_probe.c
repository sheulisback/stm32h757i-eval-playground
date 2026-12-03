/* Étape U1 : test du matériel USB, sans bootloader (programmé à 0x08000000).
 * Démarre l'USB hôte sur CN14, attend une clé USB 60 s, la monte (FAT), affiche sur la
 * console (COM3, 115200 bauds) la liste des fichiers de la racine et le début de UPDATE.BIN.
 *   LED verte qui clignote : attente de la clé
 *   LED verte fixe          : clé lue avec succès
 *   LED rouge fixe          : échec (pas de clé, montage impossible) */
#include <stdio.h>
#include "board.h"
#include "console.h"
#include "usb_disk.h"

#define KEY_TIMEOUT_MS 60000U

static void list_root(void)
{
    DIR dir;
    FILINFO info;

    if (f_opendir(&dir, usb_disk_path()) != FR_OK) {
        printf("  impossible d'ouvrir la racine\n");
        return;
    }
    printf("Contenu de la cle :\n");
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        printf("  %-12s %10lu octets%s\n", info.fname, (unsigned long)info.fsize,
               (info.fattrib & AM_DIR) ? "  (dossier)" : "");
    }
    f_closedir(&dir);
}

static void show_update_file(void)
{
    FIL file;
    char path[20];
    uint8_t head[16];
    UINT n = 0;

    snprintf(path, sizeof(path), "%sUPDATE.BIN", usb_disk_path());
    if (f_open(&file, path, FA_READ) != FR_OK) {
        printf("UPDATE.BIN absent\n");
        return;
    }
    f_read(&file, head, sizeof(head), &n);
    printf("UPDATE.BIN : %lu octets, debut :", (unsigned long)f_size(&file));
    for (UINT i = 0; i < n; i++) {
        printf(" %02X", head[i]);
    }
    printf("\n");
    f_close(&file);
}

int main(void)
{
    extern const uint32_t g_pfnVectors[];
    SCB->VTOR = (uint32_t)g_pfnVectors;

    board_init();
    console_init();
    printf("\n=== Test USB (U1) : branchez une cle USB sur CN14 ===\n");

    if (usb_disk_start() != 0) {
        printf("Echec du demarrage de l'USB hote\n");
        board_led_on(BOARD_LED_RED);
        for (;;) {
        }
    }

    /* Attente de la clé, en faisant clignoter la LED verte */
    uint32_t start = HAL_GetTick();
    int ok = -1;
    while (ok != 0 && (HAL_GetTick() - start) < KEY_TIMEOUT_MS) {
        board_led_toggle(BOARD_LED_GREEN);
        ok = usb_disk_wait_mounted(250);
    }

    if (ok != 0) {
        printf("Aucune cle montee apres %lu s\n", (unsigned long)(KEY_TIMEOUT_MS / 1000U));
        board_led_off(BOARD_LED_GREEN);
        board_led_on(BOARD_LED_RED);
    } else {
        printf("Cle montee (%lu ms apres le demarrage)\n", (unsigned long)(HAL_GetTick() - start));
        list_root();
        show_update_file();
        board_led_on(BOARD_LED_GREEN);
    }

    usb_disk_stop();
    printf("=== Fin du test ===\n");
    for (;;) {
    }
}
