/* Configuration de MCUboot v2.5.0 pour la STM32H757I-EVAL (périmètre V1). */
#ifndef MCUBOOT_CONFIG_H
#define MCUBOOT_CONFIG_H

/* Une seule image, échange "swap using move" (retour arrière possible) */
#define MCUBOOT_IMAGE_NUMBER            1
#define MCUBOOT_SWAP_USING_MOVE         1

/* Secteurs de 128 Ko : 7 dans le slot primaire, arrondi à 8 */
#define MCUBOOT_MAX_IMG_SECTORS         8
#define MCUBOOT_USE_FLASH_AREA_GET_SECTORS

/* Mot flash de 32 octets écrit une seule fois entre deux effacements :
 * chaque champ de la zone de suivi occupe son propre mot. */
#define MCUBOOT_BOOT_MAX_ALIGN          32

/* Signature ECDSA P-256 vérifiée avec tinycrypt (fourni avec MCUboot) */
#define MCUBOOT_SIGN_EC256
#define MCUBOOT_USE_TINYCRYPT

/* Vérifie aussi la signature de l'image du slot primaire à chaque démarrage */
#define MCUBOOT_VALIDATE_PRIMARY_SLOT

/* Anti-retour : version plus basse que l'image installée refusée (numéro de version) */
#define MCUBOOT_DOWNGRADE_PREVENTION
#define MCUBOOT_DOWNGRADE_PREVENTION_SECURITY_COUNTER 0

/* V1 : pas de chiffrement, pas de protection contre l'injection de fautes */
#define MCUBOOT_FIH_PROFILE_OFF

#define MCUBOOT_HAVE_ASSERT_H

/* Chien de garde inactif pendant le bootloader (démarré par l'application) */
#define MCUBOOT_WATCHDOG_FEED() do { } while (0)

#endif /* MCUBOOT_CONFIG_H */
