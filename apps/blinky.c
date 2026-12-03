/* App A (APP_LED rouge, 100 ms) / App B (verte, 1000 ms).
 * Options : APP_CONFIRM_IMAGE (confirmation MCUboot), APP_UPDATE_REQUEST (WAKEUP -> MAJ USB),
 * APP_WATCHDOG (IWDG1 2 s), APP_SIMULATE_HANG et APP_PAD_KB (variantes de test). */
#include "board.h"

#ifdef APP_CONFIRM_IMAGE
#include "bootutil/bootutil_public.h"
#endif

#ifdef APP_UPDATE_REQUEST
#include "update_request.h"

#define BUTTON_DEBOUNCE_MS 50U

/* Appelée toutes les 10 ms : appui de 50 ms -> demande de MAJ et reset. */
static void check_update_button(void)
{
    static uint32_t pressed_ms;

    if (!board_button_pressed()) {
        pressed_ms = 0;
        return;
    }
    pressed_ms += 10U;
    if (pressed_ms >= BUTTON_DEBOUNCE_MS) {
        board_led_on(BOARD_LED_RED);
        board_led_on(BOARD_LED_GREEN);
        update_request_set();
        HAL_Delay(200);
        NVIC_SystemReset();
    }
}
#endif

#ifdef APP_WATCHDOG
/* IWDG1 sur LSI : reset si non rechargé pendant 2 s. Arrêté par le reset, donc inactif
 * pendant le bootloader. */
#define WATCHDOG_PRESCALER_DIV64 4U   /* 32 kHz / 64 = 500 Hz */
#define WATCHDOG_RELOAD          999U /* 1000 coups à 500 Hz = 2 s */

static void watchdog_start(void)
{
    IWDG1->KR = 0xCCCCU;
    IWDG1->KR = 0x5555U;
    IWDG1->PR = WATCHDOG_PRESCALER_DIV64;
    IWDG1->RLR = WATCHDOG_RELOAD;
    while (IWDG1->SR != 0U) {
    }
    IWDG1->KR = 0xAAAAU;
}

static void watchdog_feed(void)
{
    IWDG1->KR = 0xAAAAU;
}
#endif

#if !defined(APP_LED) || !defined(APP_HALF_PERIOD_MS)
#error "Définir APP_LED et APP_HALF_PERIOD_MS"
#endif

extern const uint32_t g_pfnVectors[];

#ifdef APP_PAD_KB
/* Remplissage : image de grande taille pour les tests de retrait de clé et de coupure. */
static const uint8_t app_padding[APP_PAD_KB * 1024U] = { [0] = 0xA5, [APP_PAD_KB * 1024U - 1U] = 0x5A };
#endif

int main(void)
{
    /* Indispensable derrière un bootloader */
    SCB->VTOR = (uint32_t)g_pfnVectors;

    board_init();

#ifdef APP_WATCHDOG
    watchdog_start();
#endif

#ifdef APP_SIMULATE_HANG
    /* Blocage avant confirmation : reset par le chien de garde, retour arrière MCUboot */
    board_led_on(APP_LED);
    for (;;) {
    }
#endif

#ifdef APP_PAD_KB
    /* Garde le remplissage à l'édition de liens */
    if (*(volatile const uint8_t *)&app_padding[APP_PAD_KB * 1024U - 1U] != 0x5A) {
        board_error();
    }
#endif

#ifdef APP_CONFIRM_IMAGE
    /* Erreur ECC sur la zone de suivi : erreur rendue au lieu d'un plantage */
    SCB->SHCSR |= SCB_SHCSR_BUSFAULTENA_Msk;
    if (boot_set_confirmed() != 0) {
        board_error();
    }
#endif

#ifdef APP_UPDATE_REQUEST
    board_button_init();
#endif

    uint32_t last_toggle = HAL_GetTick();
    board_led_toggle(APP_LED);
    for (;;) {
        if ((HAL_GetTick() - last_toggle) >= APP_HALF_PERIOD_MS) {
            last_toggle += APP_HALF_PERIOD_MS;
            board_led_toggle(APP_LED);
        }
#ifdef APP_UPDATE_REQUEST
        check_update_button();
#endif
#ifdef APP_WATCHDOG
        watchdog_feed();
#endif
        HAL_Delay(10);
    }
}
