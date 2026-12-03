/* Bus I2C1 de la STM32H757I-EVAL : MFX (joystick) et codec audio.
 * Fonctions bloquantes, interdites en interruption. Adresses sur 8 bits.
 * Toutes rendent 0, ou -1 en cas d'erreur.
 * Chaque échange est encadré par i2c_bus_lock() et i2c_bus_unlock(). */
#ifndef I2C_BUS_H
#define I2C_BUS_H

#include "stm32h7xx_hal.h"

/* Libère le bus si un circuit le bloque, puis configure I2C1 (peut être rappelée). */
int i2c_bus_init(void);

/* Un circuit répond-il à cette adresse ? */
int i2c_bus_probe(uint8_t address);

/* Registres numérotés sur 8 bits, octets (MFX) */
int i2c_bus_read8(uint8_t address, uint8_t reg, uint8_t *data, uint16_t len);
int i2c_bus_write8(uint8_t address, uint8_t reg, uint8_t value);

/* Registres numérotés sur 16 bits, valeurs de 16 bits, octet de poids fort en premier (codec) */
int i2c_bus_read16(uint8_t address, uint16_t reg, uint16_t *value);
int i2c_bus_write16(uint8_t address, uint16_t reg, uint16_t value);

/* Prise et libération du bus. Versions "weak" sans effet (un seul utilisateur) ; une application
 * FreeRTOS les remplace par un mutex. i2c_bus_lock() rend 0, ou -1 si le bus reste occupé. */
int i2c_bus_lock(void);
void i2c_bus_unlock(void);

#endif /* I2C_BUS_H */
