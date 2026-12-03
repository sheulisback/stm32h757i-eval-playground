/* Bootloader MCUboot pour la STM32H757I-EVAL (Cortex-M7 seul).
 *
 * Reste sur l'horloge HSI 64 MHz du démarrage (sauf mise à jour par clé USB, qui passe à
 * 400 MHz) : l'application configure elle-même son horloge. Messages sur la console
 * (USART1, COM3). Signalisation par LEDs :
 *   - rouge et verte fixes au démarrage : recherche d'une clé USB (mise à jour demandée),
 *     la verte clignote pendant la copie ;
 *   - aucune LED : MCUboot travaille (vérification, échange) puis lance l'application ;
 *   - rouge et verte clignotant ensemble : aucune image valide à lancer ;
 *   - rouge et verte fixes durablement : erreur (faute processeur, assertion). */
#include <stdio.h>
#include "board.h"
#include "console.h"
#include "update_request.h"
#include "usb_update.h"
#include "bootutil/bootutil.h"
#include "bootutil/image.h"
#include "bootutil/fault_injection_hardening.h"
#include "flash_layout.h"
#include "flash_map_backend/flash_map_backend.h"

/* Compte rendu du dernier démarrage, relu par la sonde ST-LINK pendant les tests.
 * Placé au milieu de la DTCM, zone que ni le bootloader ni les applications n'utilisent
 * (données en bas, pile en haut) : il survit au lancement de l'application et aux
 * resets, mais pas à une coupure d'alimentation. Écrit seulement, jamais relu par le code. */
#define BOOT_REPORT_ADDR   0x20010000u
#define BOOT_REPORT_MAGIC  0x4D435254u /* "MCRT" */

struct boot_report {
    uint32_t magic;
    uint32_t duration_ms;     /* temps passé dans MCUboot (vérification, échange) */
    uint32_t ecc_read_errors; /* lectures flash rattrapées après une erreur ECC */
    uint32_t result;          /* 0 : image lancée, 1 : aucune image valide */
    uint32_t reset_flags;     /* cause du reset (RCC_RSR) : bit 23 mise sous tension,
                                 bit 21 baisse de tension, bit 22 broche NRST, bit 24 logiciel */
};

/* Cause du reset, lue au démarrage puis effacée pour que le prochain démarrage
 * ne voie que sa propre cause. */
static uint32_t reset_flags;

static void boot_report_write(uint32_t result)
{
    volatile struct boot_report *report = (volatile struct boot_report *)BOOT_REPORT_ADDR;

    report->reset_flags     = reset_flags;
    report->duration_ms     = HAL_GetTick();
    report->ecc_read_errors = flash_ecc_read_errors;
    report->result          = result;
    report->magic           = BOOT_REPORT_MAGIC;
}

static void no_bootable_image(void)
{
    for (;;) {
        board_led_on(BOARD_LED_RED);
        board_led_on(BOARD_LED_GREEN);
        HAL_Delay(250);
        board_led_off(BOARD_LED_RED);
        board_led_off(BOARD_LED_GREEN);
        HAL_Delay(250);
    }
}

/* Lance l'image validée par MCUboot, dans un état proche du reset. */
static void start_image(const struct boot_rsp *rsp)
{
    const uint32_t vector_table = FLASH_DEVICE_BASE + rsp->br_image_off + rsp->br_hdr->ih_hdr_size;
    const uint32_t initial_sp   = ((const uint32_t *)vector_table)[0];
    const uint32_t reset        = ((const uint32_t *)vector_table)[1];

    console_deinit();
    board_deinit();

    __disable_irq();
    SysTick->CTRL = 0;
    SysTick->VAL  = 0;
    for (unsigned i = 0; i < sizeof(NVIC->ICER) / sizeof(NVIC->ICER[0]); i++) {
        NVIC->ICER[i] = 0xFFFFFFFFu;
        NVIC->ICPR[i] = 0xFFFFFFFFu;
    }
    SCB->SHCSR &= ~SCB_SHCSR_BUSFAULTENA_Msk;
    SCB->VTOR = vector_table;
    __DSB();
    __ISB();
    __enable_irq();

    /* Pile initiale de l'application, puis saut vers son Reset_Handler */
    __asm volatile(
        "msr msp, %0 \n"
        "bx  %1      \n"
        :
        : "r"(initial_sp), "r"(reset));
    for (;;) {
    }
}

int main(void)
{
    struct boot_rsp rsp;
    FIH_DECLARE(fih_rc, FIH_FAILURE);
    int usb_requested;

    reset_flags = RCC->RSR;
    RCC->RSR |= RCC_RSR_RMVF;

    board_init_basic();

    /* Faute bus traitée par son propre gestionnaire (erreurs ECC, flash_map_backend.c)
     * au lieu de remonter en HardFault. */
    SCB->SHCSR |= SCB_SHCSR_BUSFAULTENA_Msk;

    /* Demande de mise à jour par clé USB (posée par l'application avant un reset) :
     * lue et effacée tout de suite, pour ne jamais reboucler sur l'USB. L'USB haute vitesse
     * fonctionne à 400 MHz : l'horloge est changée AVANT la console (débit série). */
    usb_requested = update_request_take();
    if (usb_requested) {
        board_clock_config();
    }
    console_init();
    printf("\n[BOOT] MCUboot\n");
    if (usb_requested) {
        usb_update_run();
    }

    FIH_CALL(boot_go, fih_rc, &rsp);
    if (FIH_NOT_EQ(fih_rc, FIH_SUCCESS)) {
        printf("[BOOT] aucune image valide\n");
        boot_report_write(1);
        no_bootable_image();
    }

    printf("[BOOT] lancement de l'image (%lu ms)\n", (unsigned long)HAL_GetTick());
    boot_report_write(0);
    start_image(&rsp);
}
