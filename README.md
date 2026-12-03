# stm32h757i-eval-playground

Projet complet sur la carte d'évaluation **STM32H757I-EVAL** de ST : bootloader avec mise à jour sûre, application FreeRTOS, écran tactile LVGL, son et carte microSD. Tout se compile en ligne de commande (CMake + GCC), sans IDE.

| Brique | Ce qu'elle fait |
| --- | --- |
| **MCUboot** v2.5.0 | Vérifie la signature de l'application, l'installe par échange de slots, revient en arrière si la nouvelle version ne se confirme pas, refuse les versions plus anciennes |
| Mise à jour par **clé USB** | Appui sur WAKEUP : `UPDATE.BIN` est copié depuis la clé, puis installé par MCUboot |
| **FreeRTOS** V11.3.3 | Un contrôleur (seul à modifier l'état), des tâches de vue (clignoteur, son, écran, stockage), un chien de garde |
| **Écran** 4" 800 x 480 | SDRAM 32 Mo, DSI, LTDC, interface **LVGL** v9.5.0 avec dalle tactile |
| **Son** | Codec WM8994, SAI1 + DMA, mélodie à deux voix, volume au potentiomètre |
| **Carte microSD** | SDMMC1 en 4 bits, test d'écriture vérifié (LittleFS à venir) |
| Console série | Commandes pour tout piloter et tout tester (115200 bauds) |

## Matériel

| Élément | Réglage |
| --- | --- |
| Carte | STM32H757I-EVAL, écran MB1166 sur CN15 |
| Option byte BCM4 | 0 : Cortex-M4 à l'arrêt (`scripts/bcm4_off.gdb`) |
| Cavaliers JP7, JP8 | 2-3 : USART1 vers le port COM virtuel du ST-LINK |
| Liaison PC | USB sur CN23 (ST-LINK) : programmation et console |
| Mise à jour USB | clé FAT32 sur CN14 (adaptateur OTG), carte sur bloc secteur |

## Outils

| Outil | Version utilisée |
| --- | --- |
| [STM32CubeCLT](https://www.st.com/en/development-tools/stm32cubeclt.html) | 1.22.0 (GCC, CMake, Ninja, STM32_Programmer_CLI) |
| Python | 3 |
| imgtool | `pip install imgtool` |

## Compiler

    git clone --recurse-submodules https://github.com/sheulisback/stm32h757i-eval-playground.git
    cd stm32h757i-eval-playground
    cmake --preset default
    cmake --build --preset default

| Fichier produit (`build/`) | Rôle | Adresse |
| --- | --- | --- |
| `mcuboot/mcuboot_bl.bin` | bootloader | 0x08000000 |
| `apps/app_freertos_signed.bin` | application FreeRTOS signée | 0x08020000 (slot primaire) |
| `apps/app_freertos_secondary_test.hex` | même application, proposée « à tester » | slot secondaire |
| `apps/app_freertos_noconfirm_*`, `apps/app_freertos_hang_*` | variantes qui ne se confirment pas ou se bloquent | tests du retour arrière |
| `apps/app_{a,b}_mcuboot_*` | applications minimales (LED rouge / verte) | tests du bootloader |

## Programmer la carte

Première fois (efface toute la flash, puis bootloader et application) :

    STM32_Programmer_CLI -c port=SWD -e all
    STM32_Programmer_CLI -c port=SWD -d build/mcuboot/mcuboot_bl.bin 0x08000000 -v
    STM32_Programmer_CLI -c port=SWD -d build/apps/app_freertos_signed.bin 0x08020000 -v -hardRst

Mise à jour d'une application (MCUboot fait l'échange au redémarrage) :

    STM32_Programmer_CLI -c port=SWD -d build/apps/app_freertos_secondary_test.hex -v -hardRst

Mise à jour par clé USB : copier `app_freertos_signed.bin` sur la clé sous le nom `UPDATE.BIN`, brancher la clé sur CN14, appuyer sur WAKEUP.

Les versions doivent toujours augmenter : MCUboot refuse une version plus ancienne que celle installée.

## Clé de signature

`mcuboot/keys/dev-ecdsa-p256.pem` est une **clé de démonstration** : elle permet de tout compiler et de tout essayer tout de suite. Elle est publique, donc n'importe qui peut signer une image que ce bootloader acceptera. Pour un vrai produit, générer sa propre clé et ne jamais la publier :

    imgtool keygen -k mcuboot/keys/dev-ecdsa-p256.pem -t ecdsa-p256
    imgtool getpub -k mcuboot/keys/dev-ecdsa-p256.pem > mcuboot/port/src/keys.c

Puis recompiler, et reprogrammer **le bootloader et l'application** (le bootloader contient la clé publique).

## Console

Port COM du ST-LINK, 115200 bauds, 8N1. Taper `help` :

| Commande | Effet |
| --- | --- |
| `led <couleur>`, `start`, `stop`, `status` | LED et clignotement |
| `pot`, `joy` | potentiomètre, joystick |
| `tactile [on\|off]` | dalle tactile, suivi des appuis |
| `son`, `son on\|off` | codec, mélodie |
| `sdram` | test de la SDRAM |
| `ecran [image]` | interface LVGL ou images de test (`mire` pour vérifier le tactile) |
| `sd`, `sd test` | carte microSD : identification, test d'écriture |

## Contenu

| Dossier | Contenu |
| --- | --- |
| `apps/` | application FreeRTOS (`apps/freertos/`), applications minimales `blinky.c`, test USB `usb_probe.c` |
| `common/` | carte : horloge, LEDs, console, joystick et MFX, son, SDRAM, écran, tactile, microSD ; configuration de la HAL |
| `mcuboot/` | portage de MCUboot (flash, carte de la mémoire), mise à jour par clé USB, clé de démonstration |
| `scripts/` | option byte BCM4, préparation des images, tests automatiques (resets, coupures, endurance, image falsifiée) |
| `docs/` | rapports : tests, FreeRTOS, écran, stockage |
| `third_party/` | sous-modules : MCUboot, HAL et CMSIS ST, USB Host, FatFs, FreeRTOS, pilote de l'écran, LVGL |

## Rapports

| Rapport | Sujet |
| --- | --- |
| [docs/rapport_tests.md](docs/rapport_tests.md) | Tests du bootloader : resets et coupures pendant la mise à jour, image falsifiée, clé USB, endurance |
| [docs/rapport_freertos.md](docs/rapport_freertos.md) | Architecture FreeRTOS, étape par étape |
| [docs/rapport_ecran.md](docs/rapport_ecran.md) | SDRAM, DSI, LTDC, LVGL, tactile |
| [docs/rapport_stockage.md](docs/rapport_stockage.md) | Carte microSD |

## Licence

Code du projet sous licence [MIT](LICENSE). Les sous-modules de `third_party/` gardent leur propre licence : MCUboot (Apache 2.0), FreeRTOS et LVGL (MIT), HAL, CMSIS et pilotes ST (BSD-3-Clause ou licence ST, voir chaque dossier).
