/* Étage « mise à jour par clé USB » du bootloader, exécuté avant MCUboot quand
 * l'application l'a demandé (voir common/board/update_request.h). */
#ifndef USB_UPDATE_H
#define USB_UPDATE_H

/* Cherche UPDATE.BIN sur une clé USB (CN14), le contrôle, le copie dans le slot secondaire
 * et le marque « à tester ». MCUboot fait ensuite la vérification de signature et l'échange.
 * En cas d'absence de clé ou d'erreur, ne laisse aucune image partielle et revient sans rien
 * changer. Renvoie 0 si une mise à jour a été préparée, -1 sinon. */
int usb_update_run(void);

#endif /* USB_UPDATE_H */
