"""Prépare une image MCUboot à programmer dans le slot secondaire par ST-LINK.

imgtool --pad produit un binaire de la taille du slot : l'image, des 0xFF, puis le
"magic" de la zone de suivi. Sur STM32H7, un mot flash de 32 octets écrit avec des
0xFF n'est plus vierge (ECC programmé) : MCUboot ne pourrait plus y écrire ses
drapeaux sans erreur ECC. On ne garde donc que :
  - l'image signée : en-tête + code + TLV (empreinte, signature) ;
  - le dernier mot de 32 octets (magic).

Usage : mcuboot_secondary_hex.py <signé_pad.bin> <adresse_slot> <sortie.hex>
"""
import struct
import sys

from intelhex import IntelHex

WORD = 32  # mot flash STM32H7
IMAGE_MAGIC = 0x96F3B83D
TLV_INFO_MAGIC = 0x6907
TLV_PROT_INFO_MAGIC = 0x6908


def image_length(data):
    """Longueur de l'image signée, d'après l'en-tête MCUboot et les zones TLV."""
    magic, _load_addr, hdr_size, prot_tlv_size, img_size = struct.unpack_from("<IIHHI", data, 0)
    if magic != IMAGE_MAGIC:
        sys.exit("en-tête MCUboot introuvable")
    end = hdr_size + img_size
    # TLV protégées (comptées dans l'en-tête), puis TLV non protégées
    if prot_tlv_size:
        tlv_magic, _ = struct.unpack_from("<HH", data, end)
        if tlv_magic != TLV_PROT_INFO_MAGIC:
            sys.exit("zone TLV protégée invalide")
        end += prot_tlv_size
    tlv_magic, tlv_total = struct.unpack_from("<HH", data, end)
    if tlv_magic != TLV_INFO_MAGIC:
        sys.exit("zone TLV invalide")
    return end + tlv_total


def main():
    padded_path, slot_addr, out_path = sys.argv[1:4]
    slot_addr = int(slot_addr, 0)

    with open(padded_path, "rb") as f:
        padded = f.read()

    length = image_length(padded)
    if any(b != 0xFF for b in padded[length:-WORD]):
        sys.exit("données inattendues entre l'image et le magic")

    ih = IntelHex()
    ih.frombytes(padded[:length], offset=slot_addr)
    ih.frombytes(padded[-WORD:], offset=slot_addr + len(padded) - WORD)
    ih.write_hex_file(out_path)


if __name__ == "__main__":
    main()
