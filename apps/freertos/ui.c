/* Interface graphique (voir ui.h).
 *   1. LVGL calcule un morceau d'image dans draw_buffer (48 lignes au plus) ;
 *   2. elle appelle flush() : le morceau est copié à sa place dans l'image en SDRAM ;
 *   3. le LTDC relit cette image en continu. */
#include <string.h>

#include "ui.h"
#include "lcd.h"
#include "lvgl.h"
#include "touch.h"

#include "FreeRTOS.h"
#include "task.h"

#define DRAW_LINES   48U
#define PIXEL_BYTES  2U

/* En SRAM AXI (non initialisée au démarrage) : la DTCM est réservée aux tâches et au tas LVGL */
static uint8_t draw_buffer[LCD_WIDTH * DRAW_LINES * PIXEL_BYTES]
    __attribute__((section(".axi_buffer"), aligned(32)));

static uint32_t flush_count;
static uint32_t process_max_ms;
static lv_obj_t *seconds_label;
static lv_obj_t *led_dot;
static lv_obj_t *led_text;
static lv_obj_t *sound_text;
static lv_obj_t *pot_arc;
static lv_obj_t *pot_text;

/* Temps donné à LVGL : tick FreeRTOS de 1 ms */
static uint32_t tick_ms(void)
{
    return (uint32_t)xTaskGetTickCount() * portTICK_PERIOD_MS;
}

/* Copie un morceau calculé par LVGL dans l'image, ligne par ligne. */
static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    uint8_t *frame = (uint8_t *)LCD_FRAMEBUFFER;
    uint32_t bytes = (uint32_t)lv_area_get_width(area) * PIXEL_BYTES;

    for (int32_t y = area->y1; y <= area->y2; y++) {
        memcpy(&frame[((uint32_t)y * LCD_WIDTH + (uint32_t)area->x1) * PIXEL_BYTES], pixels, bytes);
        pixels += bytes;
    }
    flush_count++;
    lv_display_flush_ready(display);
}

/* Chaque seconde (minuterie LVGL) : temps écoulé depuis le démarrage */
static void seconds_timer(lv_timer_t *timer)
{
    (void)timer;
    lv_label_set_text_fmt(seconds_label, "Depuis %lu s", (unsigned long)(tick_ms() / 1000U));
}

#define COLOR_BACKGROUND 0x10243E
#define COLOR_CARD       0x1C3A5E
#define COLOR_TEXT       0xFFFFFF
#define COLOR_GAUGE      0x2FB5E0
#define COLOR_GAUGE_BACK 0x31537C

static lv_obj_t *create_text(lv_obj_t *parent, const lv_font_t *font)
{
    lv_obj_t *label = lv_label_create(parent);

    lv_obj_set_style_text_font(label, font, 0);
    lv_label_set_text(label, "");
    return label;
}

#define CARD_HEIGHT      330
#define BUTTON_WIDTH     180
#define BUTTON_HEIGHT    52
#define COLOR_BUTTON     0x2FB5E0
#define COLOR_PRESSED    0xF2A541

/* Élément touché : l'action est rangée dans les données de l'événement. */
static void clicked(lv_event_t *event)
{
    ui_action((ui_action_t)(uintptr_t)lv_event_get_user_data(event));
}

/* Bouton en bas d'une carte */
static void create_button(lv_obj_t *card, const char *text, ui_action_t action)
{
    lv_obj_t *button = lv_button_create(card);

    lv_obj_set_size(button, BUTTON_WIDTH, BUTTON_HEIGHT);
    lv_obj_align(button, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_BUTTON), 0);
    lv_obj_set_style_bg_color(button, lv_color_hex(COLOR_PRESSED), LV_STATE_PRESSED);
    lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)action);

    lv_obj_t *label = create_text(button, &lv_font_montserrat_24);
    lv_label_set_text(label, text);
    lv_obj_center(label);
}

/* Cadre avec un titre */
static lv_obj_t *create_card(lv_obj_t *parent, const char *title, int32_t x, int32_t width)
{
    lv_obj_t *card = lv_obj_create(parent);

    lv_obj_set_size(card, width, CARD_HEIGHT);
    lv_obj_set_pos(card, x, 90);
    lv_obj_set_style_bg_color(card, lv_color_hex(COLOR_CARD), 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_text_color(card, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *label = create_text(card, &lv_font_montserrat_24);
    lv_label_set_text(label, title);
    lv_obj_align(label, LV_ALIGN_TOP_MID, 0, 0);
    return card;
}

static void create_page(const char *version)
{
    lv_obj_t *screen = lv_screen_active();

    lv_obj_set_style_bg_color(screen, lv_color_hex(COLOR_BACKGROUND), 0);
    lv_obj_set_style_text_color(screen, lv_color_hex(COLOR_TEXT), 0);

    lv_obj_t *title = create_text(screen, &lv_font_montserrat_48);
    lv_label_set_text(title, "STM32H757I-EVAL");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 18);

    /* LED */
    lv_obj_t *card = create_card(screen, "LED", 20, 240);
    led_dot = lv_obj_create(card); /* touchée : couleur suivante */
    lv_obj_set_size(led_dot, 84, 84);
    lv_obj_set_style_radius(led_dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_color(led_dot, lv_color_hex(COLOR_TEXT), 0);
    lv_obj_set_style_border_color(led_dot, lv_color_hex(COLOR_PRESSED), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(led_dot, 3, 0);
    lv_obj_set_style_border_width(led_dot, 6, LV_STATE_PRESSED);
    lv_obj_set_ext_click_area(led_dot, 16); /* zone sensible un peu plus grande que le rond */
    lv_obj_remove_flag(led_dot, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(led_dot, clicked, LV_EVENT_CLICKED, (void *)(uintptr_t)UI_ACTION_LED_NEXT);
    lv_obj_align(led_dot, LV_ALIGN_TOP_MID, 0, 44);
    led_text = create_text(card, &lv_font_montserrat_24);
    lv_obj_set_style_text_align(led_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(led_text, LV_ALIGN_TOP_MID, 0, 136);
    create_button(card, "Marche / Arret", UI_ACTION_LED_RUN);

    /* Potentiomètre : jauge, affichage seul */
    card = create_card(screen, "Potentiometre", 280, 240);
    pot_arc = lv_arc_create(card);
    lv_obj_set_size(pot_arc, 190, 190);
    lv_arc_set_rotation(pot_arc, 135);
    lv_arc_set_bg_angles(pot_arc, 0, 270);
    lv_arc_set_range(pot_arc, 0, 100);
    lv_arc_set_value(pot_arc, 0);
    lv_obj_remove_style(pot_arc, NULL, LV_PART_KNOB);
    lv_obj_remove_flag(pot_arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(pot_arc, 22, LV_PART_MAIN);
    lv_obj_set_style_arc_width(pot_arc, 22, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(pot_arc, lv_color_hex(COLOR_GAUGE_BACK), LV_PART_MAIN);
    lv_obj_set_style_arc_color(pot_arc, lv_color_hex(COLOR_GAUGE), LV_PART_INDICATOR);
    lv_obj_align(pot_arc, LV_ALIGN_TOP_MID, 0, 50);
    pot_text = create_text(card, &lv_font_montserrat_48);
    lv_obj_align_to(pot_text, pot_arc, LV_ALIGN_CENTER, 0, 0);

    /* Son */
    card = create_card(screen, "Son", 540, 240);
    sound_text = create_text(card, &lv_font_montserrat_24);
    lv_obj_set_style_text_align(sound_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(sound_text, LV_ALIGN_TOP_MID, 0, 70);
    create_button(card, "Marche / Arret", UI_ACTION_SOUND);

    /* Bas de page */
    lv_obj_t *footer = create_text(screen, &lv_font_montserrat_14);
    lv_label_set_text_fmt(footer, "Version %s, LVGL %d.%d.%d", version, LVGL_VERSION_MAJOR,
                          LVGL_VERSION_MINOR, LVGL_VERSION_PATCH);
    lv_obj_align(footer, LV_ALIGN_BOTTOM_LEFT, 20, -20);

    seconds_label = create_text(screen, &lv_font_montserrat_24);
    lv_obj_align(seconds_label, LV_ALIGN_BOTTOM_RIGHT, -20, -20);
    seconds_timer(NULL);
    lv_timer_create(seconds_timer, 1000U, NULL);
}

void ui_update(const ui_state_t *state)
{
    lv_obj_set_style_bg_color(led_dot, lv_color_hex(state->led_rgb), 0);
    lv_obj_set_style_bg_opa(led_dot, state->led_running ? LV_OPA_COVER : LV_OPA_20, 0);
    lv_label_set_text_fmt(led_text, "%s\n%s\n%lu ms", state->led_name,
                          state->led_running ? "clignote" : "arretee",
                          (unsigned long)state->half_period_ms);

    lv_arc_set_value(pot_arc, (int32_t)state->pot_percent);
    lv_label_set_text_fmt(pot_text, "%lu", (unsigned long)state->pot_percent);
    lv_obj_align_to(pot_text, pot_arc, LV_ALIGN_CENTER, 0, 0);

    lv_label_set_text_fmt(sound_text, "%s\nMelodie\nVolume %lu %%",
                          state->sound_playing ? "en marche" : "arrete",
                          (unsigned long)state->sound_volume);
}

/* Tactile : position convertie par touch_to_screen() (common/board/touch.c). */

static uint32_t touch_presses;
static uint32_t touch_errors;
static lv_point_t touch_last; /* dernière position, gardée pour le relâchement */
static uint8_t touch_was_pressed;

/* Appelée par LVGL toutes les 33 ms (LV_DEF_REFR_PERIOD), dans la tâche écran. */
static void touch_read_cb(lv_indev_t *indev, lv_indev_data_t *data)
{
    touch_point_t point;

    (void)indev;
    if (touch_read(&point) != 0) {
        touch_errors++;
        point.pressed = 0U;
    }
    if (point.pressed) {
        uint16_t x;
        uint16_t y;

        touch_to_screen(&point, &x, &y);
        touch_last.x = x;
        touch_last.y = y;
        if (!touch_was_pressed) {
            touch_presses++;
        }
    }
    touch_was_pressed = point.pressed;
    data->point = touch_last;
    data->state = point.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Branche la dalle comme pointeur : LVGL lit la dalle toutes les 33 ms et déclenche les
 * événements des éléments touchés. Sans dalle, la page reste en lecture seule. */
static void touch_attach(void)
{
    if (touch_address() == 0U) {
        return;
    }
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, touch_read_cb);
}

int ui_init(const char *version)
{
    lv_init();
    lv_tick_set_cb(tick_ms);

    lv_display_t *display = lv_display_create((int32_t)LCD_WIDTH, (int32_t)LCD_HEIGHT);
    if (display == NULL) {
        return -1;
    }
    lv_display_set_buffers(display, draw_buffer, NULL, sizeof(draw_buffer),
                           LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    create_page(version);
    touch_attach();
    return 0;
}

uint32_t ui_process(void)
{
    uint32_t start = tick_ms();
    uint32_t wait = lv_timer_handler();
    uint32_t elapsed = tick_ms() - start;

    if (elapsed > process_max_ms) {
        process_max_ms = elapsed;
    }
    return wait;
}

void ui_refresh(void)
{
    lv_obj_invalidate(lv_screen_active());
}

void ui_get_stats(ui_stats_t *stats)
{
    lv_mem_monitor_t memory;

    lv_mem_monitor(&memory);
    stats->flush_count = flush_count;
    stats->process_max_ms = process_max_ms;
    stats->mem_used_percent = memory.used_pct;
    stats->touch_presses = touch_presses;
    stats->touch_errors = touch_errors;
}
