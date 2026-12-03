# Mise a 0 de BCM4 (bit 22 de FLASH_OPTSR) sur STM32H757, sequence RM0399
set confirm off
set pagination off
set mem inaccessible-by-default off
target extended-remote localhost:61234

echo \n=== Avant : OPTCR / OPTSR_CUR / OPTSR_PRG ===\n
x/3xw 0x52002018

# 1-2. Deverrouillage des option bytes (FLASH_OPTKEYR)
set {unsigned int}0x52002008 = 0x08192A3B
set {unsigned int}0x52002008 = 0x4C5D6E7F
echo \n=== OPTCR apres deverrouillage (attendu 0x00000000) ===\n
x/1xw 0x52002018
if (*(unsigned int *)0x52002018 & 1) != 0
  echo \n!!! OPTCR toujours verrouille : arret, rien n'est modifie\n
  set {unsigned int}0x52002018 = 0x00000001
  detach
  quit 2
end
if *(unsigned int *)0x5200201C != 0x1BC6AAF0
  echo \n!!! OPTSR_CUR inattendu : arret, rien n'est modifie\n
  set {unsigned int}0x52002018 = 0x00000001
  detach
  quit 3
end

# 3. Nouvelle valeur : 0x1BC6AAF0 avec seulement le bit 22 (BCM4) a 0
set {unsigned int}0x52002020 = 0x1B86AAF0
echo \n=== OPTSR_PRG (attendu 0x1b86aaf0) ===\n
x/1xw 0x52002020
if *(unsigned int *)0x52002020 != 0x1B86AAF0
  echo \n!!! OPTSR_PRG different de 0x1B86AAF0 : arret avant OPTSTART, rien n'est applique\n
  set {unsigned int}0x52002018 = 0x00000001
  detach
  quit 4
end

# 4. OPTSTART
set {unsigned int}0x52002018 = 0x00000002
shell ping -n 2 127.0.0.1 > NUL

echo \n=== Apres : OPTCR / OPTSR_CUR / OPTSR_PRG (attendu OPTSR_CUR = 0x1b86aaf0) ===\n
x/3xw 0x52002018

# Reverrouillage
set {unsigned int}0x52002018 = 0x00000001
detach
quit
