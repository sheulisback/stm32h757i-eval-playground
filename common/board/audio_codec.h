/* Codec audio U22 (WM8994) de la STM32H757I-EVAL, commandé par le bus I2C1.
 * i2c_bus_init() doit avoir été appelée. Fonctions bloquantes, pour la tâche son seule.
 * Toutes rendent 0, ou -1 en cas d'erreur I2C. */
#ifndef AUDIO_CODEC_H
#define AUDIO_CODEC_H

#include <stdint.h>

#define AUDIO_CODEC_ADDRESS 0x34U   /* 0b0011010 sur 7 bits (UM2525, 6.8) */
#define AUDIO_CODEC_ID      0x8994U /* WM8994 */

/* Lit l'identifiant et la révision ; -1 aussi si le codec n'est pas celui attendu. */
int audio_codec_detect(void);

/* Dernières valeurs lues (0 si le codec n'a pas répondu). */
uint16_t audio_codec_id(void);
uint16_t audio_codec_revision(void);

/* Configure l'entrée I2S 48 kHz 16 bits et la sortie casque (CN17), muette. L'horloge MCLK doit
 * être présente. Dure environ 0,5 s. */
int audio_codec_start(void);

/* 1 : sortie casque muette, 0 : audible au volume de départ. */
int audio_codec_mute(int mute);

/* État du réglage de la tension continue de sortie, lu à la fin de audio_codec_start(). */
uint16_t audio_codec_dc_servo(void);

#endif /* AUDIO_CODEC_H */
