/* LEDs : sous-tâche clignoteur (vue du modèle). */
#include "app.h"

/* ===== Sous-tâche clignoteur (vue) ======================================= */
/* Dort jusqu'à la prochaine inversion de la LED ou jusqu'à une notification du contrôleur.
 *   - échéance atteinte : inverse la LED et envoie un signe de vie ;
 *   - MODEL_CHANGED : applique couleur et marche/arrêt tout de suite ;
 *   - PERIOD_CHANGED : recalcule seulement l'échéance.
 * L'échéance est comptée depuis la dernière inversion (last_toggle) : des changements de
 * période rapprochés ne repoussent donc pas indéfiniment l'inversion suivante.
 * À l'arrêt, LED éteinte et attente sans délai : aucun réveil jusqu'au prochain ordre. */

#define BLINKER_PRIORITY       (tskIDLE_PRIORITY + 1U)
#define BLINKER_STACK_WORDS    256U

/* Temps restant avant la prochaine inversion, ou attente sans fin à l'arrêt. */
static TickType_t blinker_wait(TickType_t last_toggle)
{
    if (!model.running) {
        return portMAX_DELAY;
    }
    TickType_t period = pdMS_TO_TICKS(model.half_period_ms);
    TickType_t elapsed = xTaskGetTickCount() - last_toggle;
    return (elapsed >= period) ? 0U : (period - elapsed);
}

static void blinker_task(void *arg)
{
    (void)arg;
    led_t shown = model.color;
    TickType_t last_toggle = xTaskGetTickCount();

#ifdef APP_SIMULATE_HANG
    for (;;) {
    }
#endif

    for (;;) {
        uint32_t events = 0;

        if (xTaskNotifyWait(0U, UINT32_MAX, &events, blinker_wait(last_toggle)) == pdTRUE) {
            if ((events & NOTIFY_MODEL_CHANGED) == 0U) {
                continue; /* PERIOD_CHANGED seul : la boucle recalcule l'échéance */
            }
            /* Couleur ou marche/arrêt : on repart de LEDs éteintes */
            leds_all_off();
            shown = model.color;
            if (!model.running) {
                continue;
            }
            leds_on(shown);
        } else {
            leds_toggle(shown);
            xEventGroupSetBits(system_events, EVT_BLINKER_READY); /* état : sans effet s'il est déjà posé */
        }
        last_toggle = xTaskGetTickCount();
        xTaskNotify(controller_handle, NOTIFY_HEARTBEAT, eSetBits);
    }
}

/* Contrôleur : lance le clignoteur. */
void blinker_start(void)
{
    if (xTaskCreate(blinker_task, "clignoteur", BLINKER_STACK_WORDS, NULL,
                    BLINKER_PRIORITY, &blinker_handle) != pdPASS) {
        board_error();
    }
}
