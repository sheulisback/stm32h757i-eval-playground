/* Carte STM32H757I-EVAL, Cortex-M7 seul : alimentation, horloge et LEDs. */
#ifndef BOARD_H
#define BOARD_H

#include "stm32h7xx_hal.h"

typedef enum {
    BOARD_LED_GREEN, /* LD1, PK3 */
    BOARD_LED_RED,   /* LD3, PK5 */
} board_led_t;

/* HAL, LEDs (éteintes), alimentation direct SMPS, horloge 400 MHz sur HSE 25 MHz.
 * En cas d'échec de configuration : les deux LEDs restent allumées fixes. */
void board_init(void);

/* HAL et LEDs seulement : horloge HSI 64 MHz du démarrage (utilisé par le bootloader). */
void board_init_basic(void);

/* Alimentation direct SMPS et horloge 400 MHz (partie de board_init, utilisable seule). */
void board_clock_config(void);

/* Remet LEDs et HAL dans l'état du reset, avant de lancer une application. */
void board_deinit(void);

void board_led_on(board_led_t led);
void board_led_off(board_led_t led);
void board_led_toggle(board_led_t led);

/* Bouton WAKEUP (B2, PA0) : 1 quand il est appuyé (rappel au niveau bas sur la carte). */
void board_button_init(void);
int board_button_pressed(void);

/* Arrêt définitif sur erreur : interruptions coupées, LEDs rouge et verte allumées. */
void board_error(void);

#endif /* BOARD_H */
