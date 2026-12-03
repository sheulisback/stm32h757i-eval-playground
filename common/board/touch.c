/* Dalle tactile de l'écran MB1166 (voir touch.h). */
#include "touch.h"
#include "i2c_bus.h"

/* Adresses possibles du contrôleur (8 bits) selon la révision de l'écran */
static const uint8_t touch_addresses[] = {0x70U, 0x54U};

/* Registres FocalTech */
#define REG_TD_STATUS  0x02U /* nombre de doigts (bits 3:0), suivi du premier point */
#define REG_CHIP_ID    0xA8U

#define POINT_BYTES    5U    /* TD_STATUS, XH, XL, YH, YL */
#define MAX_POINTS     2U

/* La dalle est en portrait (480 x 800) et l'affichage en paysage (800 x 480).
 * Mesuré sur la mire (ecran mire, 4 tours de 5 croix) : x écran = y brut (écart < 8 points),
 * y écran = 452 - x brut (pente 0,996 ; sans correction, 27 points trop bas partout). */
#define SCREEN_WIDTH   800U
#define SCREEN_HEIGHT  480U
#define SCREEN_Y_ZERO  452U /* x brut qui correspond à y écran = 0 */

static uint8_t touch_addr; /* 0 : contrôleur absent */
static uint8_t chip_id;

int touch_init(void)
{
    for (unsigned i = 0; i < sizeof(touch_addresses); i++) {
        uint8_t id = 0;

        if (i2c_bus_probe(touch_addresses[i]) == 0 &&
            i2c_bus_read8(touch_addresses[i], REG_CHIP_ID, &id, 1U) == 0) {
            touch_addr = touch_addresses[i];
            chip_id = id;
            return 0;
        }
    }
    touch_addr = 0U;
    return -1;
}

uint32_t touch_address(void)
{
    return touch_addr;
}

uint32_t touch_chip_id(void)
{
    return chip_id;
}

int touch_read(touch_point_t *point)
{
    uint8_t buf[POINT_BYTES];

    if (touch_addr == 0U || i2c_bus_read8(touch_addr, REG_TD_STATUS, buf, POINT_BYTES) != 0) {
        return -1;
    }
    point->count = buf[0] & 0x0FU;
    if (point->count == 0U || point->count > MAX_POINTS) { /* > 2 : valeur invalide, ignorée */
        point->pressed = 0U;
        point->count = 0U;
        return 0;
    }
    point->pressed = 1U;
    point->x = (uint16_t)(((buf[1] & 0x0FU) << 8) | buf[2]);
    point->y = (uint16_t)(((buf[3] & 0x0FU) << 8) | buf[4]);
    return 0;
}

void touch_to_screen(const touch_point_t *point, uint16_t *x, uint16_t *y)
{
    uint32_t sx = point->y;
    uint32_t sy = (point->x < SCREEN_Y_ZERO) ? (SCREEN_Y_ZERO - point->x) : 0U;

    *x = (uint16_t)((sx < SCREEN_WIDTH) ? sx : (SCREEN_WIDTH - 1U));
    *y = (uint16_t)sy;
}
