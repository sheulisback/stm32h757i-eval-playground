/* Table des clés publiques acceptées par MCUboot : la clé de DÉVELOPPEMENT
 * générée par imgtool (keys.c, généré par "imgtool getpub"). */
#include "bootutil/sign_key.h"

extern const unsigned char ecdsa_pub_key[];
extern const unsigned int ecdsa_pub_key_len;

const struct bootutil_key bootutil_keys[] = {
    {
        .key = ecdsa_pub_key,
        .len = &ecdsa_pub_key_len,
    },
};

const int bootutil_key_cnt = 1;
