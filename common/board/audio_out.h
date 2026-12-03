/* Sortie audio numérique vers le codec : SAI1 bloc A + DMA1 en mode circulaire.
 * Stéréo 16 bits, 48 kHz. Le SAI fournit aussi l'horloge MCLK (12,288 MHz) du codec. */
#ifndef AUDIO_OUT_H
#define AUDIO_OUT_H

#include <stdint.h>

#define AUDIO_OUT_RATE_HZ 48000U

/* À placer sur un tampon lu par le DMA : SRAM D2 (le DMA1 n'accède pas à la DTCM).
 * Contenu non initialisé au démarrage. */
#define AUDIO_DMA_BUFFER __attribute__((section(".dma_buffer"), aligned(32)))

/* Horloges (PLL2), broches, SAI et DMA. irq_priority : priorité de l'interruption DMA.
 * Rend 0, ou -1 en cas d'erreur. */
int audio_out_init(uint32_t irq_priority);

/* Joue le tampon en boucle (samples : nombre d'échantillons de 16 bits, gauche et droite
 * comptés). Rend 0 ou -1. */
int audio_out_start(int16_t *buffer, uint32_t samples);

/* Arrête le DMA, le SAI et l'horloge du codec. */
void audio_out_stop(void);

/* Erreurs SAI ou DMA depuis le démarrage. */
uint32_t audio_out_errors(void);

/* Appelée par l'interruption DMA quand une moitié du tampon vient d'être jouée (0 : première,
 * 1 : seconde). Version "weak" sans effet. */
void audio_out_half_played(uint32_t half);

#endif /* AUDIO_OUT_H */
