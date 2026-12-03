/* Lecture de la flash protégée contre les erreurs ECC.
 *
 * int flash_read_guarded(void *dst, const void *src, uint32_t len);
 *
 * Copie len octets, un par un. Si un mot flash a un ECC incohérent (écriture
 * interrompue par une coupure), sa lecture provoque une faute bus. Le gestionnaire
 * BusFault (flash_map_backend.c) reconnaît une faute survenue dans cette fonction
 * et reprend l'exécution à flash_read_guarded_fault, qui renvoie -1 à l'appelant
 * au lieu de bloquer la carte. Retour normal : 0. */

    .syntax unified
    .thumb
    .text

    .global flash_read_guarded
    .global flash_read_guarded_end
    .global flash_read_guarded_fault

    .type   flash_read_guarded, %function
    .align  2
flash_read_guarded:
    cbz     r2, 2f
1:  ldrb    r3, [r1], #1
    strb    r3, [r0], #1
    subs    r2, r2, #1
    bne     1b
2:  movs    r0, #0
    bx      lr
flash_read_guarded_end:
    .size   flash_read_guarded, . - flash_read_guarded

    .type   flash_read_guarded_fault, %function
    .align  2
flash_read_guarded_fault:
    mov     r0, #-1
    bx      lr
    .size   flash_read_guarded_fault, . - flash_read_guarded_fault
