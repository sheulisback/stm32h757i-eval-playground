/* Mélodie à deux voix (chant et basse), jouée en boucle. Pour la tâche son seule. */
#ifndef MELODY_H
#define MELODY_H

#include <stdint.h>

/* Calcule les tables (sinus, hauteurs des notes). rate_hz : échantillons par seconde. */
void melody_init(uint32_t rate_hz);

/* Reprend la mélodie au début. */
void melody_restart(void);

/* Échantillon suivant, entre -32768 et 32767. */
int32_t melody_next(void);

#endif /* MELODY_H */
