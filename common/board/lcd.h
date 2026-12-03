/* Écran 4" 800 x 480 (carte MB1166, puce OTM8009A) sur la liaison MIPI DSI.
 * L'image est en SDRAM (16 bits par pixel, RGB565), relue en continu par le LTDC.
 * Fonctions bloquantes, pour la tâche écran seule. sdram_init() doit avoir réussi. */
#ifndef LCD_H
#define LCD_H

#include <stdint.h>

#include "sdram.h"

#define LCD_WIDTH        800U
#define LCD_HEIGHT       480U
#define LCD_FRAMEBUFFER  SDRAM_ADDRESS
#define LCD_FRAME_BYTES  (LCD_WIDTH * LCD_HEIGHT * 2UL) /* 768 Ko */

/* Couleurs RGB565 */
#define LCD_BLACK    0x0000U
#define LCD_RED      0xF800U
#define LCD_GREEN    0x07E0U
#define LCD_BLUE     0x001FU
#define LCD_YELLOW   0xFFE0U
#define LCD_CYAN     0x07FFU
#define LCD_MAGENTA  0xF81FU
#define LCD_WHITE    0xFFFFU

#define LCD_OTM8009A_ID 0x40U

/* DSI, LTDC, puce de l'écran, image noire, rétroéclairage. Rend 0, ou le numéro de l'étape en
 * échec (LCD_ERROR_x). */
typedef enum {
    LCD_OK,
    LCD_ERROR_DSI,   /* liaison DSI */
    LCD_ERROR_ID,    /* puce muette ou inattendue */
    LCD_ERROR_LTDC,  /* contrôleur d'affichage */
    LCD_ERROR_PANEL, /* réglage de la puce */
} lcd_status_t;

lcd_status_t lcd_init(void);

/* Identifiant lu par lcd_init() (0 : pas de réponse). */
uint32_t lcd_id(void);

/* Remplit l'écran d'une couleur RGB565. */
void lcd_fill(uint16_t color);

/* Huit bandes verticales et un repère de couleur à chaque coin :
 * haut gauche rouge, haut droite vert, bas gauche bleu, bas droite blanc. */
void lcd_bars(void);

/* Mire du tactile : fond noir, 5 croix blanches centrées en (40, 40), (760, 40), (760, 440),
 * (40, 440) et (400, 240). */
void lcd_targets(void);

#endif /* LCD_H */
