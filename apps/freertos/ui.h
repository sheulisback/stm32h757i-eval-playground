/* Interface graphique (LVGL). Toutes ces fonctions sont pour la tâche écran seule. */
#ifndef UI_H
#define UI_H

#include <stdint.h>

/* Ce que la page montre : copie du modèle du contrôleur */
typedef struct {
    const char *led_name;
    uint32_t led_rgb;        /* couleur de la LED, 0xRRGGBB */
    uint32_t led_running;    /* 1 : clignote */
    uint32_t half_period_ms;
    uint32_t sound_playing;
    uint32_t sound_volume;   /* en pour cent */
    uint32_t pot_percent;    /* position du potentiomètre */
} ui_state_t;

/* Ce que l'on peut toucher sur la page */
typedef enum {
    UI_ACTION_LED_NEXT,  /* pastille de la carte LED : couleur suivante */
    UI_ACTION_LED_RUN,   /* bouton de la carte LED : marche / arrêt du clignotement */
    UI_ACTION_SOUND,     /* bouton de la carte Son : marche / arrêt de la mélodie */
    UI_ACTION_COUNT
} ui_action_t;

/* Appelée par ui.c dans la tâche écran quand un élément est touché. Fournie par
 * l'application : la page ne modifie jamais le modèle elle-même. */
void ui_action(ui_action_t action);

/* Démarre LVGL, branche l'affichage et le temps, crée la page. lcd_init() doit avoir réussi.
 * Rend 0 ou -1. */
int ui_init(const char *version);

/* Met la page à jour ; LVGL ne redessine que ce qui a changé. */
void ui_update(const ui_state_t *state);

/* Fait travailler LVGL : calcule et affiche ce qui a changé. Rend le temps en ms avant le
 * prochain travail. */
uint32_t ui_process(void);

/* Redessine toute la page au prochain ui_process(). */
void ui_refresh(void);

/* Mesures pour la console */
typedef struct {
    uint32_t flush_count; /* morceaux d'image copiés */
    uint32_t process_max_ms;
    uint32_t mem_used_percent;
    uint32_t touch_presses;   /* appuis sur la dalle vus par LVGL */
    uint32_t touch_errors;    /* lectures I2C de la dalle en échec */
} ui_stats_t;

void ui_get_stats(ui_stats_t *stats);

#endif /* UI_H */
