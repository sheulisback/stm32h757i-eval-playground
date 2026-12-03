/* Clé USB sur le connecteur CN14 de la STM32H757I-EVAL : USB hôte (classe stockage de masse)
 * + système de fichiers FAT (FatFs, lecture seule). Fonctionne sans interruption de la boucle
 * principale : les attentes appellent elles-mêmes le traitement USB. */
#ifndef USB_DISK_H
#define USB_DISK_H

#include <stdint.h>
#include "ff.h"

/* Démarre l'USB hôte (la clé est alimentée). */
int usb_disk_start(void);

/* Attend qu'une clé soit branchée, reconnue et montée. 0 si prête, -1 après timeout_ms. */
int usb_disk_wait_mounted(uint32_t timeout_ms);

/* Chemin du volume monté (à préfixer aux noms de fichiers, ex. "0:/UPDATE.BIN"). */
const char *usb_disk_path(void);

/* Démonte, arrête l'USB et coupe l'alimentation de la clé. */
void usb_disk_stop(void);

#endif /* USB_DISK_H */
