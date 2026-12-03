/* Configuration de la bibliothèque ST USB Host (stm32_mw_usb_host v3.5.5) pour la
 * STM32H757I-EVAL : une seule classe (stockage de masse, clé USB), sans OS,
 * mémoire allouée statiquement (pas de tas). D'après l'exemple ST
 * STM32H747I-EVAL/Applications/USB_Host/MSC_Standalone (STM32CubeH7 v1.13.0). */
#ifndef USBH_CONF_H
#define USBH_CONF_H

#include <stdio.h>
#include <string.h>
#include "stm32h7xx_hal.h"

#define USBH_MAX_NUM_ENDPOINTS        2U
#define USBH_MAX_NUM_INTERFACES       2U
#define USBH_MAX_NUM_CONFIGURATION    1U
#define USBH_MAX_NUM_SUPPORTED_CLASS  1U
#define USBH_KEEP_CFG_DESCRIPTOR      0U
#define USBH_MAX_SIZE_CONFIGURATION   0x200U
#define USBH_MAX_DATA_BUFFER          0x200U
#define USBH_DEBUG_LEVEL              1U   /* 1 : messages d'information sur la console */
#define USBH_USE_OS                   0U

/* Pas de tas : un seul bloc statique, pour les données de la classe MSC */
void *USBH_static_malloc(uint32_t size);
void USBH_static_free(void *p);
#define USBH_malloc  USBH_static_malloc
#define USBH_free    USBH_static_free
#define USBH_memset  memset
#define USBH_memcpy  memcpy

#if (USBH_DEBUG_LEVEL > 0U)
#define USBH_UsrLog(...)  do { printf(__VA_ARGS__); printf("\n"); } while (0)
#else
#define USBH_UsrLog(...)  do { } while (0)
#endif

#if (USBH_DEBUG_LEVEL > 1U)
#define USBH_ErrLog(...)  do { printf("ERREUR USB : "); printf(__VA_ARGS__); printf("\n"); } while (0)
#else
#define USBH_ErrLog(...)  do { } while (0)
#endif

#if (USBH_DEBUG_LEVEL > 2U)
#define USBH_DbgLog(...)  do { printf("USB : "); printf(__VA_ARGS__); printf("\n"); } while (0)
#else
#define USBH_DbgLog(...)  do { } while (0)
#endif

#endif /* USBH_CONF_H */
