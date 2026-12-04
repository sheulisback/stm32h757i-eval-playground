/* Modèle : état de la LED, du son et de l'écran, écrit par le contrôleur seul.
 * Aussi : poignées des tâches, groupe d'événements "système prêt", mutex du bus I2C1. */
#include "app.h"

/* ===== Modèle ============================================================ */
led_model_t model = {
    .color = LED_GREEN,
    .running = 1U,
    .half_period_ms = 250U,
};

TaskHandle_t controller_handle;
TaskHandle_t blinker_handle;
TaskHandle_t display_handle;
TaskHandle_t storage_handle;

EventGroupHandle_t system_events;

/* Mutex du bus I2C1, partagé par le contrôleur (MFX) et la tâche son (codec). Remplace les
 * versions "weak" de i2c_bus.c, qui l'encadrent autour de chaque échange. Si la tâche son attend
 * le contrôleur, celui-ci prend sa priorité le temps de l'échange (héritage de priorité). */
#define I2C_LOCK_TIMEOUT_MS  100U

SemaphoreHandle_t i2c_mutex;

int i2c_bus_lock(void)
{
    return (xSemaphoreTake(i2c_mutex, pdMS_TO_TICKS(I2C_LOCK_TIMEOUT_MS)) == pdTRUE) ? 0 : -1;
}

void i2c_bus_unlock(void)
{
    xSemaphoreGive(i2c_mutex);
}

/* Instant du dernier signe de vie attendu ou reçu (contrôleur seulement). */
TickType_t heartbeat_tick;

sound_model_t sound_model = {
    .on = 0U,
    .volume = 0U,
};

volatile picture_t display_model = PICTURE_LVGL;
volatile uint32_t pot_model; /* position du potentiomètre, en pour cent */

/* Contrôleur : prévient la tâche écran que le modèle a changé. */
void ui_changed(void)
{
    if (display_handle != NULL) {
        xTaskNotify(display_handle, NOTIFY_UI_CHANGED, eSetBits);
    }
}

/* Contrôleur : prévient le clignoteur que le modèle a changé. */
static void model_changed(void)
{
    xTaskNotify(blinker_handle, NOTIFY_MODEL_CHANGED, eSetBits);
    ui_changed();
}

void model_set_color(led_t color)
{
    model.color = color;
    model_changed();
}

void model_set_running(uint32_t running)
{
    if (running == model.running) {
        return;
    }
    heartbeat_tick = xTaskGetTickCount(); /* surveillance reprise à partir de maintenant */
    model.running = running;
    model_changed();
}

void model_set_half_period(uint32_t half_period_ms)
{
    model.half_period_ms = half_period_ms;
    xTaskNotify(blinker_handle, NOTIFY_PERIOD_CHANGED, eSetBits);
    ui_changed();
}

void model_print(void)
{
    printf("LED %s, %s, demi-periode %lu ms\n", leds_name(model.color),
           model.running ? "clignote" : "arretee", (unsigned long)model.half_period_ms);
}
