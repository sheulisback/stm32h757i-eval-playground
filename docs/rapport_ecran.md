# Rapport écran — STM32H757I-EVAL (étapes L1 à L7)

Affichage sur l'écran 4" 800 x 480 depuis une sous-tâche FreeRTOS, puis interface graphique LVGL. Détail des tests : [rapport_tests.md](rapport_tests.md), sections 19 à 23.

## Synthèse

On résume ce que chaque étape apporte et son état sur la carte.

| Étape | Apport | Version | Commit | Tests |
| --- | --- | --- | --- | --- |
| L1 | SDRAM externe de 32 Mo, commande `sdram`, sous-tâche écran | 6.12.0 | `02ca8c0` | 5/5 OK |
| L2 | Liaison DSI, identifiant de l'écran lu | 6.13.0 | `02ca8c0` | 5/6 OK (un essai sans réponse, corrigé) |
| L3 | Image affichée : LTDC, DSI en mode vidéo, rétroéclairage, commande `ecran` | 6.14.0 | `02ca8c0` | 8/8 OK |
| L4 | LVGL v9.5.0 dans la sous-tâche écran, page « Bonjour » | 6.15.0 | `957043c` | 8/8 OK |
| L5 | Page « Etat de la carte » : LED, jauge du potentiomètre, son | 6.16.0 | `3659e04` | 9/9 OK |
| L6 | Titre de la page, mélodie à deux voix, son réglé dès le démarrage | 6.19.0 | `46fbdd8` | 6/6 OK |
| L7a, L7b | Dalle tactile lue en I2C, pointeur LVGL, mire et correction de position | 6.22.0 à 6.26.0 | `fe036c8` | 6/6 OK |
| L7c | Pastille et boutons tactiles qui passent par le contrôleur | 6.27.0 | `cd22375` | 6/6 OK |

| Élément | Valeur |
| --- | --- |
| Écran | 4" 800 x 480, carte MB1166, puce OTM8009A (identifiant 0x40) |
| Dalle tactile | contrôleur FocalTech FT6206 (identifiant 0x11), I2C1 à l'adresse 0x70, 1 ou 2 doigts |
| Pilote de la puce | `third_party/stm32h7/stm32_otm8009a` v2.0.2 (ST, BSD-3-Clause), sous-module |
| LVGL | `third_party/lvgl` v9.5.0 (MIT), sous-module sans historique, configurée par `apps/freertos/lv_conf.h` |
| Code | `common/board/sdram.c`, `common/board/lcd.c`, `common/board/touch.c`, `apps/freertos/ui.c`, `apps/freertos/display_task.c`, `inputs.c` (tactile), `controller.c` |
| Image | RGB565, 768 Ko, en SDRAM à 0xD0000000 |
| Taille de l'image signée | 344 Ko (341 Ko avant le tactile, 56,4 Ko avant LVGL) |

## Chemin d'une image

On montre qui écrit et qui relit l'image.

```mermaid
flowchart LR
    CTRL["Contrôleur"] -- "écrit" --> MODEL[("Modèle<br/>image demandée")]
    CTRL -- "NOTIFY_LCD_CHANGED" --> DISP["Sous-tâche écran<br/>priorité 1"]
    MODEL -. "lu" .-> DISP
    DISP -- "écrit les pixels" --> FB[("SDRAM<br/>768 Ko")]
    LTDC["LTDC<br/>62 images par seconde"] -- "relit en continu" --> FB
    LTDC --> DSI["DSI 2 voies<br/>500 Mbit/s"] --> LCD["Écran OTM8009A"]
    DISP -- "NOTIFY_DISPLAY" --> CTRL
```

## L1 — SDRAM

On vérifie la mémoire qui contiendra l'image.

| Élément | Choix |
| --- | --- |
| Banque | FMC SDRAM banque 2 (PH6 SDNE1, PH7 SDCKE1), 32 bits, 100 MHz |
| Rafraîchissement | toutes les 15,6 µs, par le FMC |
| MPU | région de 32 Mo : mémoire normale, sans cache, sans exécution |

| Test | Résultat |
| --- | --- |
| 32 Mo, deux motifs, y compris avec le son et après reset | OK (0 erreur) |

## L2 — Liaison DSI

On vérifie que l'écran répond avant d'afficher.

| Élément | Choix |
| --- | --- |
| Horloge | quartz 25 MHz, PLL du DSI : 500 Mbit/s par voie, 2 voies |
| Commandes | basse vitesse |
| Reset de l'écran | PF10, voies au repos, avant `HAL_DSI_Start` |

| Essai | Résultat |
| --- | --- |
| Reset après le démarrage du DSI | pas de réponse |
| Reset avant le démarrage du DSI | identifiant 0x40 |

## L3 — Image affichée

On vérifie la chaîne complète, de la SDRAM à l'écran.

| Élément | Choix |
| --- | --- |
| Horloge des pixels | PLL3 : 27,5 MHz |
| DSI | mode vidéo en rafale, RGB888 |
| LTDC | couche RGB565, convertie en RGB888 |
| Rétroéclairage | PA6, allumé après la première image |

Séquence de `ecran rouge` :

1. Interruption USART1, notification du contrôleur, qui écrit le modèle et notifie la tâche écran (`NOTIFY_LCD_CHANGED`).
2. La tâche écran remplit l'image en SDRAM ; le LTDC la relit et l'envoie à l'écran.
3. La tâche écran notifie le contrôleur (`NOTIFY_DISPLAY`), qui affiche l'état.

| Test | Résultat |
| --- | --- |
| Huit bandes de couleur | OK (vu) |
| 24 changements d'image avec le son et `joy` | OK (0 retard du son) |
| Erreurs LTDC et DSI | OK (0) |

## L4 — LVGL

On vérifie que LVGL s'appuie sur FreeRTOS et sur l'image en SDRAM.

| LVGL demande | Fourni par |
| --- | --- |
| Le temps | tick FreeRTOS de 1 ms |
| L'affichage | copie de chaque morceau calculé dans l'image en SDRAM (`flush`) |
| Une tâche | sous-tâche écran : appelle LVGL, puis dort jusqu'à son prochain travail ou un ordre du contrôleur |

| Élément | Choix |
| --- | --- |
| Tampon de dessin | 48 lignes (75 Ko) en SRAM AXI |
| Mémoire des objets | 48 Ko en DTCM |
| Accès à LVGL | tâche écran seule, sans verrou |
| Caches du processeur | non activés |

Séquence d'un changement :

1. Une minuterie LVGL modifie le texte des secondes.
2. LVGL calcule le rectangle à refaire dans le tampon de dessin, puis appelle `flush`.
3. `flush` copie le rectangle dans l'image ; le LTDC l'affiche.

| Test | Résultat |
| --- | --- |
| « Bonjour » et secondes | OK (vu) |
| Page entière | 41 ms |
| 60 s d'interface avec le son | OK (0 retard, 0 erreur LTDC) |

## L5 — État de la carte et jauge

On vérifie que l'écran est une vue du modèle, comme la LED et le son.

Séquence quand le potentiomètre tourne :

1. Interruption ADC : écart d'au moins 32 points, notification `NOTIFY_POT` du contrôleur.
2. Le contrôleur écrit le modèle (volume, position) et notifie la tâche écran (`NOTIFY_UI_CHANGED`).
3. La tâche écran copie le modèle dans `ui_state_t` ; `ui_update` change les textes, la pastille et l'arc.
4. LVGL ne redessine que ces zones.

| Choix | Raison |
| --- | --- |
| `NOTIFY_UI_CHANGED` séparé de `NOTIFY_LCD_CHANGED` | mise à jour sans message sur la console ni page entière redessinée |
| `ui_state_t`, copie du modèle | `ui.c` ne dépend ni de la LED ni du son |
| Jauge non cliquable | affichage seul |

| Test | Résultat |
| --- | --- |
| Potentiomètre et joystick | OK (vu) |
| Page entière | 78 ms |

## L6 — Titre, mélodie et son au démarrage

On remplace la note continue par une mélodie et on corrige le son absent après un reset.

| Élément | Détail |
| --- | --- |
| Mélodie | `apps/freertos/melody.c` : chant et basse, ré mineur, 120 à la noire, boucle de 16 s, calculée à partir d'une table de sinus |
| Son au démarrage | le contrôleur applique la position du potentiomètre au son (`sound_apply_pot`) après la confirmation ; avant, le son attendait un mouvement du potentiomètre |

| Test | Résultat |
| --- | --- |
| Mise à jour 6.19.0 et confirmation | OK |
| Mélodie au démarrage, potentiomètre à 100 %, puis après RESET | OK (entendue) |
| Charge 35 s (console, joystick, 15 marches/arrêts du son) | OK : 0 redémarrage, 0 retard, 0 erreur DMA |
| Vitesse de clignotement de 50 à 450 ms | OK |
| 6.19.1 jamais confirmée | retour à 6.19.0 |
| 6.19.2 clignoteur bloqué | chien de garde, retour à 6.19.0 |

## L7 — Écran tactile

On rend la page tactile sans que l'écran modifie le modèle lui-même.

### L7a — Lecture de la dalle (6.22.0)

| Élément | Détail |
| --- | --- |
| Câblage | I2C1 (PB6, PB7), partagé avec le MFX (0x84) et le codec (0x34) ; TOUCH_INT sur le GPIO14 du MFX (UM2525, tableau 16), non utilisé |
| Pilote | `common/board/touch.c` : `touch_init()` cherche le contrôleur en 0x70 puis 0x54, `touch_read()` lit le nombre de doigts et X/Y (registres 0x02 à 0x06) |
| Commande | `tactile` (état), `tactile on|off` (suivi des appuis toutes les 50 ms par une minuterie logicielle, `NOTIFY_TOUCH`) |

La dalle est montée en portrait (480 x 800) alors que l'affichage est en paysage : X écran = Y brut.

### L7b — Pointeur LVGL et mire (6.23.0 à 6.26.0)

Séquence, toutes les 33 ms dans la tâche écran :

1. `ui_process()` fait travailler LVGL, qui appelle `touch_read_cb()` (`apps/freertos/ui.c`).
2. `touch_read()` lit la dalle sous le mutex I2C ; `touch_to_screen()` convertit en coordonnées de l'écran.
3. LVGL déclenche les événements de l'élément touché.

| Version | Constat | Correction |
| --- | --- | --- |
| 6.23.0 | Curseur décalé : LVGL place le coin haut-gauche du curseur sur le point touché | Décalage d'un demi-curseur |
| 6.25.0 | Le curseur descend encore à chaque appui sur lui-même | Mire `ecran mire` : 5 croix à positions connues (`lcd_targets()`) |
| 6.26.0 | Sur la mire (4 tours), Y lu 27 points trop bas partout, X juste (écart < 8 points), pente 0,996 | `y écran = 452 - x brut` dans `touch_to_screen()` |

| Test | Résultat |
| --- | --- |
| Contrôleur trouvé au démarrage | OK (0x70, identifiant 0x11) |
| Coins et centre, coordonnées brutes | OK (5 tours, 0 erreur I2C) |
| Mire après correction (2 tours, 10 appuis) | écart moyen en Y : -1 point ; écart maximal : 14 points |
| Curseur touché plusieurs fois de suite | reste en place (vu) |

### L7c — Boutons (6.27.0)

| Élément touché | Effet | Équivalent |
| --- | --- | --- |
| Pastille de la carte LED | couleur suivante | joystick à gauche |
| « Marche / Arret » de la carte LED | clignotement en marche ou arrêté | appui central du joystick |
| « Marche / Arret » de la carte Son | mélodie en marche ou arrêtée | `son on` / `son off` ; le potentiomètre reprend la main à son prochain mouvement |

Séquence d'un appui :

1. LVGL appelle `clicked()` dans la tâche écran ; `ui_action()` range l'action et notifie le contrôleur (`NOTIFY_UI_ACTION`).
2. Le contrôleur appelle `ui_apply_actions()` : `model_set_color()`, `model_set_running()` ou `sound_notify()`.
3. Le clignoteur, le son et l'écran sont prévenus comme pour le joystick.

| Choix | Raison |
| --- | --- |
| Dalle lue par scrutation (33 ms), sans l'interruption du MFX | Le MFX lève déjà PI8 pour le joystick ; 33 ms suffisent pour un doigt |
| Actions transmises au contrôleur | Le contrôleur reste le seul à écrire le modèle |
| `LV_USE_BUTTON` activé dans `lv_conf.h` | Widget bouton de LVGL |

| Test | Résultat |
| --- | --- |
| Pastille, environ 40 appuis | OK : une couleur par appui |
| Marche / arrêt de la LED | OK |
| Marche / arrêt du son, environ 20 appuis | OK : 0 retard, 0 erreur DMA sur plus de 10 000 remplissages |
| Joystick et tactile mélangés | OK : 67 appuis, 0 erreur I2C ; travail LVGL 130 ms au plus |
| 6.27.1 jamais confirmée | retour à 6.27.0 au reset suivant |
| 6.27.2 clignoteur bloqué | chien de garde, retour à 6.27.0 |

## Point ouvert

| Point | État |
| --- | --- |
| Un redémarrage pendant la rotation du potentiomètre (L5) | Cause non relevée ; le contrôleur répondait 1,5 s avant (chien de garde : 2 s) ; RESET est voisin de RV1 |
