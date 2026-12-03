/* Dalle tactile capacitive de l'écran MB1166, sur le bus I2C1 (UM2525, tableau 16).
 * Contrôleur de la famille FocalTech FT6x06 / FT5x36 : mêmes registres de lecture.
 * Fonctions bloquantes, à appeler depuis une seule tâche, après i2c_bus_init(). */
#ifndef TOUCH_H
#define TOUCH_H

#include <stdint.h>

/* Un point lu sur la dalle, en coordonnées brutes du contrôleur */
typedef struct {
    uint8_t  pressed; /* 1 : un doigt est posé */
    uint8_t  count;   /* nombre de doigts détectés (0 à 2) */
    uint16_t x;
    uint16_t y;
} touch_point_t;

/* Cherche le contrôleur aux adresses connues. Rend 0 s'il a répondu. */
int touch_init(void);

/* Adresse I2C (8 bits) et identifiant du contrôleur ; 0 s'il n'a pas répondu. */
uint32_t touch_address(void);
uint32_t touch_chip_id(void);

/* Lit le premier doigt. Rend 0, ou -1 (contrôleur absent ou erreur I2C). */
int touch_read(touch_point_t *point);

/* Coordonnées brutes -> coordonnées de l'écran 800 x 480 (paysage), bornées. */
void touch_to_screen(const touch_point_t *point, uint16_t *x, uint16_t *y);

#endif /* TOUCH_H */
