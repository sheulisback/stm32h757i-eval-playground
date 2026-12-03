/* Carte microSD de la STM32H757I-EVAL (connecteur CN13), sur SDMMC1 en 4 bits.
 * Les signaux passent par un adaptateur de tension IP4856 (UM2525, § 6.12) piloté par les
 * broches de direction de SDMMC1. Détection de la carte : MFX GPIO15 (0 = carte en place).
 * Fonctions bloquantes, à appeler depuis une seule tâche. */
#ifndef SD_H
#define SD_H

#include <stdint.h>

#define SD_BLOCK_SIZE 512U

/* Ce que la carte dit d'elle-même */
typedef struct {
    uint32_t high_capacity;  /* 1 : SDHC ou SDXC, 0 : SDSC */
    uint32_t block_count;    /* nombre de blocs de 512 octets */
    uint32_t clock_khz;      /* horloge du bus après l'initialisation */
    uint32_t init_ms;        /* durée de l'initialisation */
    uint32_t manufacturer;   /* identifiant du fabricant (registre CID) */
    char oem[3];             /* deux lettres + 0 */
    char product[6];         /* cinq lettres + 0 */
    uint32_t revision;       /* 0xAB : version A.B */
    uint32_t serial;
    uint32_t year;
    uint32_t month;
} sd_info_t;

/* Configure les broches du MFX (détection, choix de tension). joystick_init() doit avoir
 * réussi. Rend 0 ou -1. */
int sd_setup(void);

/* 1 : carte en place, 0 : pas de carte, -1 : MFX illisible */
int sd_present(void);

/* Initialise la carte et remplit info. Peut être rappelée (carte changée). Rend 0 ou -1. */
int sd_open(sd_info_t *info);

/* Code d'erreur de la HAL après un échec (HAL_SD_ERROR_x) */
uint32_t sd_error(void);

/* Lit count blocs de 512 octets à partir du bloc block. Rend 0 ou -1. */
int sd_read(uint8_t *data, uint32_t block, uint32_t count);

/* Envoie count blocs à écrire à partir du bloc block. Rend 0 ou -1. La carte peut rester
 * occupée ensuite (jusqu'à 250 ms par bloc selon la norme) : attendre sd_ready(). */
int sd_write(const uint8_t *data, uint32_t block, uint32_t count);

/* 1 si la carte attend une commande (écriture précédente terminée), 0 sinon. */
int sd_ready(void);

#endif /* SD_H */
