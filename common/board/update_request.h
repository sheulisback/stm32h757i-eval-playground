/* Demande de mise à jour par clé USB, transmise de l'application au bootloader à travers
 * un reset : un mot magique dans le registre de sauvegarde n° 0 de la RTC (RTC_BKP0R,
 * 0x5800_4050). Ce registre appartient au domaine de sauvegarde : il n'est effacé ni par un
 * reset ni par le bootloader, seulement par update_request_take(). */
#ifndef UPDATE_REQUEST_H
#define UPDATE_REQUEST_H

#define UPDATE_REQUEST_MAGIC 0x55504454u /* "UPDT" */

/* Application : note la demande (à faire juste avant NVIC_SystemReset()). */
void update_request_set(void);

/* Bootloader : lit la demande et l'efface aussitôt. Renvoie 1 si une demande était présente. */
int update_request_take(void);

#endif /* UPDATE_REQUEST_H */
