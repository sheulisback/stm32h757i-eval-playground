/* Écran : sous-tâche écran (SDRAM, écran DSI, images de test, interface LVGL de ui.c). */
#include "app.h"

/* ===== Sous-tâche écran (vue) ============================================ */
/* Même priorité que le clignoteur : un test long ne gêne ni le contrôleur ni le son. Comme la
 * tâche son, elle n'écrit pas sur la console : elle pose NOTIFY_DISPLAY et le contrôleur affiche.
 *   1. démarrage : configure la SDRAM, puis l'écran, puis LVGL ;
 *   2. interface affichée : fait travailler LVGL (ui_process), puis dort jusqu'au prochain
 *      travail de LVGL ou jusqu'à un ordre du contrôleur ;
 *   3. image fixe affichée : attend sans délai un ordre du contrôleur.
 *      UI_CHANGED : relit le modèle et met l'interface à jour ;
 *      LCD_CHANGED : redessine l'image du modèle ; le LTDC la relit tout seul en continu ;
 *      SDRAM_TEST : teste la SDRAM (image brouillée), puis redessine. */

#define DISPLAY_PRIORITY     (tskIDLE_PRIORITY + 1U)
#define DISPLAY_WAIT_MAX_MS  500U
#define DISPLAY_STACK_WORDS  2048U /* LVGL */

/* État affiché par le contrôleur, écrit par la tâche écran avant NOTIFY_DISPLAY. */
volatile uint32_t sdram_ready;
volatile uint32_t sdram_test_ms; /* 0 : aucun test fait */
sdram_report_t sdram_report;
volatile lcd_status_t lcd_status;
volatile uint32_t ui_ready;
ui_stats_t ui_stats;

const char *const picture_names[PICTURE_COUNT] = {
    [PICTURE_BLACK] = "noir",
    [PICTURE_RED]   = "rouge",
    [PICTURE_GREEN] = "vert",
    [PICTURE_BLUE]  = "bleu",
    [PICTURE_WHITE] = "blanc",
    [PICTURE_BARS]  = "bandes",
    [PICTURE_TARGETS] = "mire",
    [PICTURE_LVGL]  = "lvgl",
};

static void display_draw(void)
{
    static const uint16_t colors[PICTURE_COUNT] = {
        [PICTURE_BLACK] = LCD_BLACK,
        [PICTURE_RED]   = LCD_RED,
        [PICTURE_GREEN] = LCD_GREEN,
        [PICTURE_BLUE]  = LCD_BLUE,
        [PICTURE_WHITE] = LCD_WHITE,
    };
    picture_t picture = display_model;

    if (picture == PICTURE_LVGL) {
        ui_refresh();
    } else if (picture == PICTURE_BARS) {
        lcd_bars();
    } else if (picture == PICTURE_TARGETS) {
        lcd_targets();
    } else {
        lcd_fill(colors[picture]);
    }
}

/* Copie du modèle vers l'interface */
static void display_update(void)
{
    static const uint32_t rgb[LED_COUNT] = {
        [LED_GREEN]  = 0x23C55E,
        [LED_ORANGE] = 0xF59E0B,
        [LED_RED]    = 0xEF4444,
        [LED_BLUE]   = 0x3B82F6,
    };
    led_t color = model.color;
    ui_state_t state = {
        .led_name       = leds_name(color),
        .led_rgb        = rgb[color],
        .led_running    = model.running,
        .half_period_ms = model.half_period_ms,
        .sound_playing  = sound_playing,
        .sound_volume   = (sound_model.volume * 100U) / SOUND_VOLUME_MAX,
        .pot_percent    = pot_model,
    };

    ui_update(&state);
}

/* LVGL travaille si elle est prête et affichée ; rend l'attente avant le prochain travail. */
static TickType_t display_work(void)
{
    if (!ui_ready || display_model != PICTURE_LVGL) {
        return portMAX_DELAY;
    }
    uint32_t wait_ms = ui_process();
    return pdMS_TO_TICKS((wait_ms < DISPLAY_WAIT_MAX_MS) ? wait_ms : DISPLAY_WAIT_MAX_MS);
}

static void display_task(void *arg)
{
    (void)arg;

    sdram_ready = (sdram_init() == 0);
    lcd_status = sdram_ready ? lcd_init() : LCD_ERROR_DSI;
    if (lcd_status == LCD_OK) {
        ui_ready = (ui_init(APP_VERSION) == 0);
        if (ui_ready) {
            display_update();
        } else {
            lcd_bars();
        }
    }
    xTaskNotify(controller_handle, NOTIFY_DISPLAY, eSetBits);
    for (;;) {
        uint32_t events = 0;

        if (xTaskNotifyWait(0U, UINT32_MAX, &events, display_work()) != pdTRUE) {
            continue; /* LVGL a du travail */
        }
        if ((events & NOTIFY_UI_CHANGED) != 0U && ui_ready) {
            display_update();
        }
        if ((events & (NOTIFY_LCD_CHANGED | NOTIFY_SDRAM_TEST)) == 0U) {
            continue;
        }
        if ((events & NOTIFY_SDRAM_TEST) != 0U && sdram_ready) {
            TickType_t start = xTaskGetTickCount();
            sdram_test(&sdram_report);
            sdram_test_ms = (uint32_t)(xTaskGetTickCount() - start) * portTICK_PERIOD_MS + 1U;
        }
        if (lcd_status == LCD_OK && (ui_ready || display_model != PICTURE_LVGL)) {
            display_draw();
        }
        if (ui_ready) {
            ui_get_stats(&ui_stats);
        }
        xTaskNotify(controller_handle, NOTIFY_DISPLAY, eSetBits);
    }
}

/* Contrôleur : lance la tâche écran. */
void display_start(void)
{
    if (xTaskCreate(display_task, "ecran", DISPLAY_STACK_WORDS, NULL, DISPLAY_PRIORITY,
                    &display_handle) != pdPASS) {
        board_error();
    }
}
