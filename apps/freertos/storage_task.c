/* Carte microSD : sous-tâche stockage (identification, test d'écriture). */
#include "app.h"

/* ===== Sous-tâche stockage (carte microSD) =============================== */
/* Seule tâche qui touche la carte SD (common/board/sd.c) : une écriture peut la tenir occupée
 * jusqu'à 250 ms par bloc, le contrôleur ne doit jamais l'attendre. Priorité basse ; comme la
 * tâche écran, elle n'écrit pas sur la console.
 *   1. le contrôleur vérifie qu'elle est libre et pose SD_INFO ou SD_TEST ;
 *   2. elle détecte la carte (MFX GPIO15), l'initialise, puis :
 *      SD_INFO : lit le bloc 0 (table des partitions) ;
 *      SD_TEST : sauvegarde les 64 derniers blocs, y écrit un motif, relit et compare,
 *                remet le contenu d'origine et le vérifie ;
 *   3. elle remplit storage_report et pose NOTIFY_STORAGE ; le contrôleur affiche. */

#define STORAGE_PRIORITY     (tskIDLE_PRIORITY + 1U)
#define STORAGE_STACK_WORDS  512U
#define STORAGE_READY_MS     2000U /* fin d'écriture attendue au plus */

storage_report_t storage_report;
static volatile uint32_t storage_busy; /* 1 : demande en cours, posé par le contrôleur */

/* Tampons du test en SRAM AXI : 3 x 32 Ko, accédés par le processeur seul (pas de DMA) */
static uint8_t sd_saved[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));
static uint8_t sd_pattern[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));
static uint8_t sd_readback[STORAGE_TEST_BYTES] __attribute__((section(".axi_buffer"), aligned(32)));

/* Compteur de cycles du Cortex-M7 (DWT) : durées à la microseconde */
static void cycle_counter_start(void)
{
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->LAR = 0xC5ACCE55U; /* déverrouille le DWT sur le Cortex-M7 */
    DWT->CYCCNT = 0U;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

static uint32_t cycles_to_us(uint32_t cycles)
{
    return cycles / (SystemCoreClock / 1000000U);
}

/* Attend la fin de l'écriture en laissant la main aux tâches de même priorité. */
static int storage_wait_ready(void)
{
    TickType_t start = xTaskGetTickCount();

    while (!sd_ready()) {
        if ((xTaskGetTickCount() - start) >= pdMS_TO_TICKS(STORAGE_READY_MS)) {
            return -1;
        }
        taskYIELD();
    }
    return 0;
}

/* Écrit puis attend la fin ; rend la durée en µs, ou 0 en cas d'échec. */
static uint32_t storage_write(const uint8_t *data, uint32_t block)
{
    uint32_t start = DWT->CYCCNT;

    if (sd_write(data, block, STORAGE_TEST_BLOCKS) != 0 || storage_wait_ready() != 0) {
        return 0U;
    }
    return cycles_to_us(DWT->CYCCNT - start) + 1U;
}

/* Relit les blocs de test ; rend la durée en µs, ou 0 en cas d'échec. */
static uint32_t storage_read(uint8_t *data, uint32_t block)
{
    uint32_t start = DWT->CYCCNT;

    if (sd_read(data, block, STORAGE_TEST_BLOCKS) != 0) {
        return 0U;
    }
    return cycles_to_us(DWT->CYCCNT - start) + 1U;
}

static uint32_t count_differences(const uint8_t *a, const uint8_t *b, uint32_t length)
{
    uint32_t differences = 0;

    for (uint32_t i = 0; i < length; i++) {
        differences += (a[i] != b[i]);
    }
    return differences;
}

/* Motif propre à chaque bloc et à chaque test : un bloc écrit au mauvais endroit ou resté
 * d'un test précédent se voit à la comparaison. */
static void storage_fill_pattern(uint32_t first_block, uint32_t number)
{
    uint32_t *words = (uint32_t *)sd_pattern;

    for (uint32_t i = 0; i < STORAGE_TEST_BYTES / 4U; i++) {
        uint32_t block = first_block + (i / (SD_BLOCK_SIZE / 4U));
        words[i] = (block << 8) ^ (i * 0x9E3779B1U) ^ number;
    }
}

static void storage_test(storage_report_t *report)
{
    static uint32_t test_count;
    uint32_t first = report->info.block_count - STORAGE_TEST_BLOCKS;

    report->number = ++test_count;
    report->first_block = first;
    if (storage_read(sd_saved, first) == 0U) {
        report->failed = TEST_SAVE; /* rien n'a été écrit */
        return;
    }
    storage_fill_pattern(first, report->number);
    report->write_us = storage_write(sd_pattern, first);
    if (report->write_us == 0U) {
        report->failed = TEST_WRITE;
    } else {
        memset(sd_readback, 0, sizeof(sd_readback));
        report->read_us = storage_read(sd_readback, first);
        if (report->read_us == 0U) {
            report->failed = TEST_READ;
        } else {
            report->diff_bytes = count_differences(sd_pattern, sd_readback, STORAGE_TEST_BYTES);
        }
    }
    /* Remise du contenu d'origine, même si une étape a échoué après l'écriture */
    report->restore_us = storage_write(sd_saved, first);
    if (report->restore_us == 0U) {
        report->failed = TEST_RESTORE;
        return;
    }
    memset(sd_readback, 0, sizeof(sd_readback));
    if (storage_read(sd_readback, first) == 0U) {
        report->failed = TEST_VERIFY;
        return;
    }
    report->restore_diff = count_differences(sd_saved, sd_readback, STORAGE_TEST_BYTES);
}

/* Lit le bloc 0 et la première entrée de la table des partitions (MBR). */
static void storage_read_block0(storage_report_t *report)
{
    uint32_t start = DWT->CYCCNT;
    const uint8_t *entry = &sd_readback[446];

    if (sd_read(sd_readback, 0U, 1U) != 0) {
        return;
    }
    report->block0_us = cycles_to_us(DWT->CYCCNT - start) + 1U;
    report->block0_read = 1U;
    report->signature_ok = (sd_readback[510] == 0x55U && sd_readback[511] == 0xAAU);
    report->partition_type = entry[4];
    report->partition_first = (uint32_t)entry[8] | ((uint32_t)entry[9] << 8) |
                              ((uint32_t)entry[10] << 16) | ((uint32_t)entry[11] << 24);
}

static void storage_task(void *arg)
{
    (void)arg;
    cycle_counter_start();

    for (;;) {
        uint32_t events = 0;
        storage_report_t *report = &storage_report;

        (void)xTaskNotifyWait(0U, UINT32_MAX, &events, portMAX_DELAY);
        memset(report, 0, sizeof(*report));
        report->request = ((events & NOTIFY_SD_TEST) != 0U) ? NOTIFY_SD_TEST : NOTIFY_SD_INFO;
        report->present = sd_present();
        if (report->present == 1) {
            report->opened = (sd_open(&report->info) == 0);
            if (report->opened && report->request == NOTIFY_SD_TEST) {
                storage_test(report);
            } else if (report->opened) {
                storage_read_block0(report);
            }
            report->hal_error = sd_error();
        }
        storage_busy = 0U;
        xTaskNotify(controller_handle, NOTIFY_STORAGE, eSetBits);
    }
}

/* Contrôleur, après joy_start() : broches du MFX, présence de la carte, lancement de la tâche. */
void storage_start(void)
{
    if (sd_setup() != 0) {
        printf("Carte SD : MFX absent, detection impossible\n");
    } else {
        int present = sd_present();
        printf("Carte SD : %s\n", (present == 1) ? "en place" :
                                  (present == 0) ? "absente" : "detection illisible");
    }
    if (xTaskCreate(storage_task, "stockage", STORAGE_STACK_WORDS, NULL, STORAGE_PRIORITY,
                    &storage_handle) != pdPASS) {
        board_error();
    }
}

/* Commande "sd [test]" : transmet la demande à la tâche stockage. */
void cmd_sd(const char *arg)
{
    uint32_t request;

    if (arg == NULL) {
        request = NOTIFY_SD_INFO;
    } else if (strcmp(arg, "test") == 0) {
        request = NOTIFY_SD_TEST;
    } else {
        printf("Usage : sd [test]\n");
        return;
    }
    if (storage_busy) {
        printf("Carte SD occupee : attendre la fin de la demande en cours\n");
        return;
    }
    storage_busy = 1U;
    if (request == NOTIFY_SD_TEST) {
        printf("Test de la carte SD en cours (%u derniers blocs)\n", STORAGE_TEST_BLOCKS);
    }
    xTaskNotify(storage_handle, request, eSetBits); /* réponse par NOTIFY_STORAGE */
}
