/* Assertion MCUboot : arrêt sur erreur (LEDs rouge et verte fixes). */
#ifndef MCUBOOT_ASSERT_H
#define MCUBOOT_ASSERT_H

void board_error(void);

#define ASSERT(x) do { if (!(x)) { board_error(); } } while (0)

/* Le code de MCUboot utilise aussi assert() en minuscules */
#undef assert
#define assert(x) ASSERT(x)

#endif /* MCUBOOT_ASSERT_H */
