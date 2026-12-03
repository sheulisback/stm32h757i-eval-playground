# Rapport stockage — STM32H757I-EVAL (étapes S0 à S2)

Écriture et relecture d'états sur la carte microSD, avec le système de fichiers LittleFS à terme.

## Synthèse

On résume ce que chaque étape apporte et son état sur la carte.

| Étape | Apport | Version | Commit | Tests |
| --- | --- | --- | --- | --- |
| S0 | Titre de la page : nom de la carte « STM32H757I-EVAL » | 6.28.0 | `9493303` | 1/1 OK |
| S1 | Carte microSD détectée et lue (lecture seule), commande `sd` | 6.28.0 | `9493303` | 6/6 OK |
| S2 | Sous-tâche stockage, écriture vérifiée en fin de carte, commande `sd test` | 6.29.0 | `4e701b1` | 6/6 OK |

| Élément | Valeur |
| --- | --- |
| Connecteur | CN13, carte microSD SDHC/SDXC |
| Bus | SDMMC1 en 4 bits, 25 MHz (horloge noyau PLL1Q 200 MHz, diviseur 4) |
| Adaptateur de tension | IP4856 (UM2525, § 6.12), piloté par les broches de direction de SDMMC1 |
| Détection | MFX GPIO15 (0 = carte en place) |
| Tension des signaux de la carte | MFX GPIO13 (SD_LDO_SEL) à 0 : 2,9 V, sans passage en 1,8 V |
| Code | `common/board/sd.c`, `common/board/joystick.c` (broches du MFX), section 7 bis de `apps/freertos/app_freertos.c` |
| Débits mesurés (32 Ko) | écriture environ 5 Mo/s, lecture 9 à 11 Mo/s |
| Taille de l'image signée | 353 Ko |

## S1 — Lecture de la carte microSD (6.28.0)

On identifie la carte et on lit son premier bloc, sans rien écrire.

| Signal | Broche | Fonction |
| --- | --- | --- |
| D0 à D3 | PC8 à PC11 | données (AF12, rappel à 1) |
| CMD | PD2 | commande (AF12, rappel à 1) |
| CK | PC12 | horloge (AF12) |
| D0DIR, D123DIR | PC6, PC7 | sens des données pour l'adaptateur (AF8) |
| CDIR, CKIN | PB9, PB8 | sens de la commande, retour d'horloge (AF7) |

Séquence de la commande `sd`, dans le contrôleur :

1. `sd_present()` lit le GPIO15 du MFX sur I2C1.
2. `sd_open()` appelle `HAL_SD_Init()` : identification à 400 kHz, puis bus 4 bits à 25 MHz.
3. La console affiche la taille, le fabricant (registre CID) et la durée de l'initialisation.
4. `sd_read()` lit le bloc 0 et la console affiche le type de la première partition.

| Choix | Raison |
| --- | --- |
| `USE_SD_DIRPOL` dans `stm32h7xx_hal_conf.h`, `USE_SD_TRANSCEIVER` laissé à 0 | Polarité des broches de direction attendue par l'IP4856, sans la procédure de passage en 1,8 V |
| Contrôle de flux matériel de SDMMC1 | L'horloge de la carte s'arrête quand la FIFO est pleine : pas de données perdues si une interruption retarde la lecture |
| Fonctions `mfx_gpio_*` ajoutées à `joystick.c` | Le MFX est déjà configuré par le pilote du joystick |
| Carte initialisée à la demande, pas au démarrage | Le démarrage ne dépend pas de la présence de la carte |

| Test | Résultat |
| --- | --- |
| Détection au démarrage | OK : « Carte SD : en place » |
| `sd`, carte SanDisk SC16G | OK : 15 193 Mo, FAT32 à partir du bloc 8192, initialisation en 135 ms, bloc 0 lu en 5 ms |
| `sd` carte retirée | OK : « Pas de carte SD » |
| `sd` carte remise, sans redémarrer | OK : carte relue |
| 6.28.1 jamais confirmée | retour à 6.28.0 au reset suivant |
| 6.28.2 clignoteur bloqué | chien de garde, retour à 6.28.0 ; `sd` OK ensuite |

## S2 — Sous-tâche stockage et test d'écriture (6.29.0)

On écrit pour la première fois sur la carte, depuis une tâche dédiée qui ne bloque jamais le contrôleur.

| Opération | Durée selon la norme SD |
| --- | --- |
| Initialisation | jusqu'à 1 s |
| Écriture d'un bloc | jusqu'à 250 ms (carte occupée) |

Le contrôleur doit recharger le chien de garde toutes les 2 s et répondre au joystick, au tactile et à la console : il ne touche plus la carte.

Séquence de `sd test` :

1. Le contrôleur vérifie que la tâche stockage est libre, puis pose `NOTIFY_SD_TEST` et reprend aussitôt son travail.
2. La tâche stockage (priorité basse) détecte et initialise la carte.
3. Elle sauvegarde les 64 derniers blocs (32 Ko), y écrit un motif, relit et compare.
4. Elle remet le contenu d'origine, même si une étape a échoué, puis le relit et le compare.
5. Elle remplit le compte rendu et pose `NOTIFY_STORAGE` ; le contrôleur l'affiche.

La commande `sd` passe aussi par la tâche stockage (`NOTIFY_SD_INFO`).

| Choix | Raison |
| --- | --- |
| Une seule tâche touche la carte | Pas d'accès concurrents à SDMMC1 |
| Attente de fin d'écriture avec `taskYIELD()` | Les tâches de même priorité (clignoteur, écran) continuent |
| Durées au compteur de cycles DWT | Une écriture de 32 Ko dure quelques ms : le tick de 1 ms est trop grossier |
| 3 tampons de 32 Ko en SRAM AXI (`.axi_buffer`) | La DTCM est occupée à 85 Ko sur 128 Ko ; accès par le processeur seul, sans DMA |
| Motif propre à chaque bloc et à chaque test | Un bloc écrit au mauvais endroit ou resté d'un test précédent se voit |

| Test | Résultat |
| --- | --- |
| `sd test`, 6 fois avec le résultat relevé | OK : 0 octet différent, contenu d'origine remis à l'identique |
| Durées (32 Ko) | écriture 6,0 à 10,8 ms, relecture 2,9 à 7,1 ms, bloc 0 seul 1,3 ms |
| `status` pendant un test | réponse avant la fin du test |
| `sd` pendant un test | « Carte SD occupee » |
| 6.29.1 jamais confirmée | retour à 6.29.0 au reset suivant |
| 6.29.2 clignoteur bloqué | chien de garde, retour à 6.29.0 ; `sd test` OK ensuite |
