/* Console série de la STM32H757I-EVAL : USART1 (PB14 TX, PB15 RX), 115200 bauds 8N1.
 * Reliée au port COM virtuel du ST-LINK si les cavaliers JP7 et JP8 sont en position 2-3.
 * Après console_init(), printf() écrit sur cette console. */
#ifndef CONSOLE_H
#define CONSOLE_H

void console_init(void);
void console_deinit(void);

#endif /* CONSOLE_H */
