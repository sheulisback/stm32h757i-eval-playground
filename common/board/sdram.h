/* SDRAM externe de la STM32H757I-EVAL : 8 M x 32 bits (32 Mo), FMC banque SDRAM 2. */
#ifndef SDRAM_H
#define SDRAM_H

#include <stdint.h>

#define SDRAM_ADDRESS 0xD0000000UL
#define SDRAM_SIZE    (32UL * 1024UL * 1024UL)

typedef struct {
    uint32_t errors;        /* mots de 32 bits relus différents */
    uint32_t first_address; /* adresse de la première erreur */
    uint32_t expected;
    uint32_t read;
} sdram_report_t;

/* Broches, contrôleur FMC, séquence de démarrage de la puce et région MPU. Rend 0 ou -1. */
int sdram_init(void);

/* Écrit puis relit toute la mémoire (contenu perdu). Dure plusieurs secondes : à appeler depuis
 * une tâche de faible priorité. */
void sdram_test(sdram_report_t *report);

#endif /* SDRAM_H */
