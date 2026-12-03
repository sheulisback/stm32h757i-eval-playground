/* Les quatre LEDs LD1 à LD4 de la STM32H757I-EVAL (module de l'application, hors bootloader). */
#ifndef LEDS_H
#define LEDS_H

#include "stm32h7xx_hal.h"

/* Dans l'ordre de LD1 à LD4 */
typedef enum {
    LED_GREEN,  /* LD1, PK3 */
    LED_ORANGE, /* LD2, PK4 */
    LED_RED,    /* LD3, PK5 */
    LED_BLUE,   /* LD4, PK6 */
    LED_COUNT
} led_t;

/* Configure les quatre broches, LEDs éteintes. */
void leds_init(void);

void leds_all_off(void);
void leds_on(led_t led);
void leds_toggle(led_t led);

const char *leds_name(led_t led);

/* LED dont le nom est donné, ou LED_COUNT si le nom est inconnu. */
led_t leds_find(const char *name);

#endif /* LEDS_H */
