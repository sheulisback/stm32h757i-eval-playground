"""Fabrique une image falsifiée pour tester le refus par le bootloader : copie le fichier en
inversant un seul octet (XOR 0xFF) à l'offset donné. La signature d'origine est conservée,
elle ne correspond donc plus au contenu.

Usage : tamper_image.py <entrée> <sortie> <offset>
"""
import sys


def main():
    src, dst, offset = sys.argv[1], sys.argv[2], int(sys.argv[3], 0)
    data = bytearray(open(src, "rb").read())
    if offset >= len(data):
        sys.exit("offset hors du fichier")
    before = data[offset]
    data[offset] ^= 0xFF
    open(dst, "wb").write(data)
    print("octet 0x%X : 0x%02X -> 0x%02X" % (offset, before, data[offset]))


if __name__ == "__main__":
    main()
