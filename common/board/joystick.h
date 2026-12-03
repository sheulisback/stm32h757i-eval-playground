/* Joystick B4 de la STM32H757I-EVAL, relié au circuit d'extension MFX (bus I2C1).
 * Fonctions bloquantes, à appeler depuis une seule tâche. */
#ifndef JOYSTICK_H
#define JOYSTICK_H

#include "stm32h7xx_hal.h"

/* Directions : numéros des broches GPIO du MFX (UM2525, tableau 17) */
#define JOYSTICK_SEL    (1UL << 0) /* appui central */
#define JOYSTICK_DOWN   (1UL << 1)
#define JOYSTICK_LEFT   (1UL << 2)
#define JOYSTICK_RIGHT  (1UL << 3)
#define JOYSTICK_UP     (1UL << 4)
#define JOYSTICK_ALL    (0x1FUL)

/* Sortie d'interruption du MFX : PI8 (EXTI8), à 1 tant qu'un événement n'est pas acquitté */
#define JOYSTICK_IRQ_PORT GPIOI
#define JOYSTICK_IRQ_PIN  GPIO_PIN_8

/* Configure I2C1 et le MFX : un événement par appui. Rend 0 si le MFX a répondu. */
int joystick_init(void);

/* Adresse I2C (8 bits) et version du programme du MFX ; 0 si le MFX n'a pas répondu. */
uint32_t joystick_address(void);
uint32_t joystick_firmware(void);

/* Lit et acquitte les appuis signalés depuis le dernier appel (masque JOYSTICK_x).
 * Rend 0 ou -1 (erreur I2C). */
int joystick_take_events(uint32_t *events);

/* Directions appuyées à cet instant (masque JOYSTICK_x). Rend 0 ou -1 (erreur I2C). */
int joystick_read(uint32_t *pressed);

/* 1 si le MFX demande à être lu (PI8 à 1). */
int joystick_irq_active(void);

/* Autres broches GPIO 0 à 15 du MFX (masque : bit n = MFX_GPIOn), utilisées par la carte
 * microSD. joystick_init() doit avoir réussi. Rendent 0 ou -1 (erreur I2C). */
int mfx_gpio_input_pullup(uint32_t mask);
int mfx_gpio_output(uint32_t mask, int high);
int mfx_gpio_read(uint32_t *state);

#endif /* JOYSTICK_H */
