# Rapport FreeRTOS — STM32H757I-EVAL (étapes E1 à E11)

Introduction de FreeRTOS dans l'application lancée par le bootloader MCUboot, sur le Cortex-M7 seul (Cortex-M4 arrêté), en conservant les mises à jour sûres de l'étape 1. Le travail a été mené par petites étapes, chacune testée sur la carte. Détail des tests : [rapport_tests.md](rapport_tests.md), sections 8 à 18.

## Synthèse

On résume ce que chaque étape apporte et son état sur la carte.

| Étape | Apport | Version | Commit | Tests |
| --- | --- | --- | --- | --- |
| E1 | Noyau FreeRTOS, tâche contrôleur (supervision), sous-tâche clignoteur, mises à jour sûres | 6.0.0 | `ec8fd4f` | 7/7 OK |
| E2 | Console série : réception par interruption, réveil par bits de notification | 6.1.0 | `edf9438` | 7/7 OK |
| E3 | Modèle partagé (MVC), commandes `led`, `start`, `stop`, `status`, `clear` | 6.2.0 | `aef6066`, `5f1845d` | 9/9 OK |
| E4 | Potentiomètre : ADC1 déclenché par TIM3, valeur lue en interruption | 6.3.0 | `9e499cb` | 5/5 OK |
| E5 | La vitesse de clignotement suit le potentiomètre (notification depuis l'interruption ADC) | 6.4.0 | `b68bd2c` | 7/7 OK |
| E6 | Groupe d'événements : confirmation de l'image quand clignoteur et potentiomètre sont prêts | 6.5.0 | `e9bb2ce` | 4/4 OK |
| E7 | Joystick détecté : MFX sur I2C1, interruption PI8, anti-rebond par minuterie logicielle | 6.6.0 | `50c5de7` | 8/9 OK |
| E8 | Joystick → quatre LEDs : marche/arrêt, choix, vitesse, répétition | 6.7.0 | `50c5de7` | 12/12 OK |
| E9 | Sous-tâche son, codec audio détecté, bus I2C1 partagé sous mutex | 6.8.0 | `e07d790` | 5/6 OK, 1 non testé |
| E10 | Note de 440 Hz par SAI1 et DMA, tâche son pilotée par un groupe d'événements | 6.9.0 | `e07d790` | 9/10 OK, 1 non testé |
| E11 | Volume réglé par le potentiomètre | 6.10.0 | `e07d790` | 6/6 OK |

| Élément | Valeur |
| --- | --- |
| Noyau | FreeRTOS-Kernel V11.3.3 (sous-module `third_party/FreeRTOS-Kernel`), portage `GCC/ARM_CM7/r0p1`, tas `heap_4` de 32 Ko |
| Code | `apps/freertos/` (un fichier par matériel, liste en tête de `main.c`), `apps/freertos/FreeRTOSConfig.h`, `common/board/` : `joystick.c`, `leds.c`, `i2c_bus.c`, `audio_codec.c`, `audio_out.c` |
| Taille | 46,8 Ko de flash (image signée : 48 Ko), 37,7 Ko de RAM dont 32 Ko de tas du noyau, 3,8 Ko de SRAM D2 (tampon audio) |
| Code commun modifié | `SysTick_Handler` en `weak` ; modules ADC, I2C et SAI de la HAL activés ; section `.dma_buffer` du script de liens. Bootloader inchangé (binaire identique) |

## Architecture

On montre qui prévient qui : les interruptions et les tâches ne communiquent que par notifications et par groupes d'événements, sans attente active.

```mermaid
flowchart LR
    UART["Interruption USART1<br/>caractère reçu"] -- "NOTIFY_UART" --> CTRL
    EXTI["Interruption EXTI0<br/>bouton WAKEUP"] -- "NOTIFY_WAKEUP" --> CTRL
    TIM3["TIM3 (50 ms)"] -- "TRGO matériel" --> ADC["ADC1<br/>PA0_C"]
    ADC -- "fin de conversion" --> ADCIRQ["Interruption ADC"]
    MFX["Joystick B4<br/>MFX (I2C1)"] -- "PI8" --> JOYIRQ["Interruption EXTI8"]
    JOYIRQ -- "NOTIFY_JOY" --> CTRL
    TMR["Minuteries logicielles<br/>anti-rebond, répétition"] -- "NOTIFY_JOY_STABLE<br/>NOTIFY_JOY_REPEAT" --> CTRL
    CTRL -- "lancement" --> TMR
    ADCIRQ -- "NOTIFY_POT<br/>(si écart ≥ 32)" --> CTRL
    CTRL["Tâche contrôleur<br/>priorité 2"] -- "écrit" --> MODEL[("Modèle<br/>LED : couleur, marche, demi-période<br/>son : marche, volume")]
    CTRL -- "SOUND_CHANGED<br/>SOUND_PROBE" --> SEVG[("Groupe d'événements<br/>son")]
    DMA["Interruption DMA1<br/>moitié jouée"] -- "SOUND_HALF_PLAYED<br/>SOUND_FULL_PLAYED" --> SEVG
    SEVG -- "OU des bits" --> SOUND["Sous-tâche son<br/>priorité 3"]
    MODEL -. "lu" .-> SOUND
    SOUND -- "remplit le tampon" --> SAI["DMA1 → SAI1 → codec<br/>casque CN17"]
    SOUND -- "NOTIFY_SOUND" --> CTRL
    CTRL -- "MODEL_CHANGED<br/>PERIOD_CHANGED" --> BLINK["Sous-tâche clignoteur<br/>priorité 1"]
    MODEL -. "lu" .-> BLINK
    BLINK -- "NOTIFY_HEARTBEAT" --> CTRL
    BLINK -- "EVT_BLINKER_READY" --> EVG[("Groupe d'événements<br/>système prêt")]
    ADCIRQ -- "EVT_POT_READY" --> EVG
    EVG -- "ET des deux bits" --> CTRL
    CTRL -- "rechargement" --> IWDG["Chien de garde IWDG1 (2 s)"]
    CTRL -- "boot_set_confirmed()" --> MCUBOOT["MCUboot"]
```

| Rôle MVC | Élément |
| --- | --- |
| Modèle | LED : couleur, marche/arrêt, demi-période. Son : marche/arrêt, fréquence, volume. Écrit par le contrôleur seul |
| Vue | Sous-tâche clignoteur (LED), sous-tâche son et messages de la console |
| Contrôleur | Tâche contrôleur : console, joystick, potentiomètre, bouton WAKEUP, supervision |

## E1 — Mises à jour sûres sous FreeRTOS

On vérifie que les mécanismes de l'étape 1 (confirmation MCUboot, retour arrière, chien de garde, mise à jour par clé USB) fonctionnent avec le noyau.

| Question | Réponse retenue |
| --- | --- |
| Qui utilise SysTick ? | Le noyau. La base de temps de la HAL passe sur TIM6 |
| Quand confirmer l'image ? | Après le démarrage du noyau, au premier signe de vie du clignoteur (E6 : clignoteur et potentiomètre prêts) |
| Qui recharge le chien de garde ? | Le contrôleur, seulement si le clignoteur donne signe de vie depuis moins d'une seconde |
| Comment lire WAKEUP ? | Interruption EXTI0, puis notification du contrôleur, puis anti-rebond de 50 ms dans la tâche |

Séquence d'une mise à jour par clé USB :

1. Appui sur WAKEUP : interruption EXTI0, notification du contrôleur.
2. Le contrôleur confirme l'appui, écrit « UPDT » dans un registre de sauvegarde, redémarre.
3. Le bootloader lit la clé, copie et vérifie `UPDATE.BIN`, MCUboot vérifie la signature et la version puis installe.
4. Au premier signe de vie, le contrôleur confirme l'image.

Capture (console, mise à jour réelle par clé USB) :

```
Mise a jour demandee : redemarrage
[BOOT] MCUboot
[USB] mise a jour demandee : recherche d'une cle (10 s max)
MSC Device capacity : 3046637056 Bytes
[USB] image MCUboot v6.0.3, 20362 octets
[USB] effacement du slot secondaire...
[USB] copie...
[USB] image copiee et verifiee, installation par MCUboot
[BOOT] lancement de l'image (6607 ms)
Application FreeRTOS v6.0.0 (noyau V11.3.3)
Image confirmee
```

Capture (variante dont le clignoteur se bloque, proposée en mise à jour) :

```
Application FreeRTOS v6.0.2 (noyau V11.3.3)
Clignoteur bloque : reset par le chien de garde
[BOOT] MCUboot
[BOOT] lancement de l'image (4475 ms)
Application FreeRTOS v6.0.0 (noyau V11.3.3)
Image confirmee
```

| Test | Résultat |
| --- | --- |
| Démarrage, confirmation, LED verte à 2 Hz | OK |
| 3 resets, 15 s sans reset IWDG1 | OK |
| Image jamais confirmée : retour arrière | OK |
| Clignoteur bloqué : reset IWDG1 puis retour arrière | OK |
| WAKEUP sans clé ; WAKEUP avec clé (6.0.3) | OK |

## E2 — Console série

On vérifie la réception des commandes par interruption et le réveil du contrôleur selon la source de l'événement.

| Choix | Raison |
| --- | --- |
| Réception par interruption USART1 et tampon circulaire de 64 octets | Aucun caractère perdu, aucune lecture périodique |
| Bits de notification (`NOTIFY_UART`, `NOTIFY_WAKEUP`) | Le contrôleur sait quelle source l'a réveillé |
| Un seul écrivain sur la console (le contrôleur) | Pas de mutex nécessaire |

![Console E2 dans Tera Term](images/e2_console_teraterm.png)

| Test | Résultat |
| --- | --- |
| `help`, commande inconnue, retour arrière, CR+LF, ligne vide | OK |
| Ligne de 100 caractères, collage rapide | OK (tronquée à 63, aucun caractère perdu) |
| 12 s de frappe continue | OK, pas de reset |
| WAKEUP après des commandes | OK |

## E3 — Pilotage du clignoteur par la console

On vérifie qu'une commande modifie le modèle et que le clignoteur l'applique immédiatement, sans attente active.

Séquence de `led rouge` :

1. Interruption USART1, notification du contrôleur.
2. Le contrôleur écrit `model.color = rouge`, puis notifie le clignoteur (`MODEL_CHANGED`).
3. Le clignoteur, endormi jusqu'à sa prochaine échéance, se réveille aussitôt et allume la LED rouge.
4. À chaque inversion, il envoie un signe de vie au contrôleur (`NOTIFY_HEARTBEAT`).

| Choix | Raison |
| --- | --- |
| `stop` met le clignoteur en pause (attente sans délai), sans supprimer la tâche | Aucun réveil à l'arrêt ; la supervision sait qu'il n'y a rien à surveiller |
| Signe de vie par notification, échéance de 500 ms du contrôleur | Le contrôleur ne se réveille que sur événement ; l'échéance sert uniquement au chien de garde |

| Situation | Réveils du contrôleur |
| --- | --- |
| E2 (avant) | 10 par seconde |
| E3, LED qui clignote | 4 par seconde (signes de vie) |
| E3, LED arrêtée | 2 par seconde (échéance du chien de garde) ; clignoteur : 0 |

![Commandes E3 dans Tera Term](images/e3_console_teraterm.png)

| Test | Résultat |
| --- | --- |
| `led rouge` / `led verte` : changement immédiat (lecture de GPIOK->ODR) | OK |
| `stop` 15 s : LEDs éteintes, pas de reset | OK |
| `start` après un long arrêt : pas de faux blocage | OK |
| `status`, `clear`, arguments invalides | OK |

## E4 — Potentiomètre lu par interruption

On vérifie la mesure du potentiomètre RV1 sans tâche ni lecture périodique logicielle.

| Élément | Choix |
| --- | --- |
| Entrée | PA0_C (ADC12_INP0, ADC1 canal 0), séparée de PA0 (WAKEUP) : interrupteur `SYSCFG_PMCR.PA0SO` ouvert, lu sur la carte (0x0F000000) |
| Déclenchement | TIM3 envoie TRGO à l'ADC toutes les 50 ms (matériel seul) |
| ADC | 12 bits, horloge HSI 64 MHz / 4 = 16 MHz, échantillonnage long (source 10 kΩ), étalonnage au démarrage |
| Interruption | Fin de conversion : lecture de `ADC1->DR`, valeur rangée |

Capture (commande `pot` envoyée chaque seconde pendant la rotation de RV1, extrait) :

```
  5,8 s  pot= 4037  PA0=0
  6,9 s  pot= 2834  PA0=0
  8,0 s  pot= 1730  PA0=0
  9,0 s  pot=  101  PA0=0
 11,2 s  pot=    2  PA0=0
 13,3 s  pot= 1267  PA0=0
 14,4 s  pot= 1890  PA0=0
 16,5 s  pot= 4095  PA0=0
```

| Test | Résultat |
| --- | --- |
| Course complète | OK (0 à 4095) |
| Cadence | OK (20 conversions par seconde) |
| PA0 pendant la rotation | OK (reste à 0) |
| Bootloader recompilé avec l'ADC | OK (binaire identique, même SHA-256) |

## E5 — Vitesse réglée par le potentiomètre (remplacée par le joystick en E8)

On vérifie que l'interruption ADC prévient le contrôleur seulement quand le potentiomètre bouge, et que la vitesse suit.

Séquence :

1. Fin de conversion : l'interruption compare la valeur à la dernière valeur notifiée.
2. Écart d'au moins 32 points (environ 1 %) : bit `NOTIFY_POT` au contrôleur ; sinon rien (bruit ignoré).
3. Le contrôleur convertit en demi-période (0 → 50 ms, 4095 → 500 ms), écrit le modèle, notifie `PERIOD_CHANGED`.
4. Le clignoteur recalcule son échéance depuis sa dernière inversion, sans toucher aux LEDs.

Capture (`pot` et `status` pendant la rotation, extrait) :

```
  6,3 s  pot= 4095  notifications=  41  demi-periode= 500 ms
  7,4 s  pot= 3732  notifications=  45  demi-periode= 334 ms
  8,5 s  pot=    0  notifications=  64  demi-periode=  50 ms
 14,1 s  pot= 2033  notifications=  74  demi-periode= 281 ms
 20,7 s  pot= 4094  notifications=  88  demi-periode= 498 ms
```

| Test | Résultat |
| --- | --- |
| Potentiomètre immobile 55 s (bruit 4088 à 4095) | OK (0 notification) |
| Butées et milieu | OK (50 ms, 251 à 281 ms, 500 ms) |
| Allers-retours rapides 40 s et 45 s, avec commandes toutes les 0,5 s | OK, pas de reset |
| Changement de couleur, `stop` puis `start` | OK, demi-période conservée |

## E6 — Groupe d'événements

On vérifie que l'image n'est confirmée que lorsque toutes les parties du système fonctionnent.

Séquence :

1. Le clignoteur pose `EVT_BLINKER_READY` à sa première inversion.
2. L'interruption ADC pose `EVT_POT_READY` à la première conversion.
3. Le contrôleur attend les deux bits (ET), 1,5 s au plus, puis confirme l'image ; sinon il indique ce qui manque et ne confirme pas.

Capture (démarrage normal, puis variante dont le clignoteur est bloqué) :

```
Application FreeRTOS v6.5.0 (noyau V11.3.3)
Image confirmee (clignoteur et potentiometre prets)

Application FreeRTOS v6.5.2 (noyau V11.3.3)
Demarrage incomplet (clignoteur absent, potentiometre pret) : image non confirmee
Clignoteur bloque : reset par le chien de garde
Application FreeRTOS v6.5.0 (noyau V11.3.3)
Image confirmee (clignoteur et potentiometre prets)
```

| Mécanisme FreeRTOS | Utilisation | Raison |
| --- | --- | --- |
| Notification de tâche (bits) | UART, WAKEUP, ADC (E5), signe de vie, ordres au clignoteur | Un seul destinataire ; le plus léger |
| Groupe d'événements | Clignoteur prêt ET potentiomètre prêt | Plusieurs sources, condition ET, états qui restent posés |
| Groupe d'événements (E10) | Modèle du son modifié OU moitié du tampon jouée | Une seule attente pour les ordres et le flux audio |
| Minuterie logicielle (E7) | Anti-rebond et répétition du joystick | Le contrôleur reste disponible |
| Mutex (E9) | Bus I2C1 partagé par le contrôleur et la tâche son | Ressource à réserver, héritage de priorité |

## E7 — Joystick détecté

On vérifie la détection du joystick B4, relié au circuit d'extension MFX et non directement au microcontrôleur.

| Élément | Choix |
| --- | --- |
| Liaison | MFX à l'adresse I2C 0x84 : I2C1, PB6 (SCL), PB7 (SDA), 100 kHz |
| Broches MFX | GPIO0 centre, GPIO1 bas, GPIO2 gauche, GPIO3 droite, GPIO4 haut |
| Interruption | MFX → PI8 (EXTI8), front descendant de chaque direction |
| Anti-rebond | minuterie logicielle de 30 ms, puis relecture du joystick |
| MFX absent | message, l'application démarre et l'image est confirmée |

Séquence d'un appui :

1. Le MFX lève PI8 : interruption EXTI8, notification `NOTIFY_JOY` du contrôleur.
2. Le contrôleur lit et acquitte l'appui en I2C, puis lance la minuterie.
3. À l'échéance, la minuterie notifie `NOTIFY_JOY_STABLE` ; le contrôleur relit le joystick et garde les directions encore appuyées.

| Choix | Raison |
| --- | --- |
| Pas d'I2C dans l'interruption | la lecture bloque, elle se fait dans la tâche |
| Minuterie au lieu d'un délai | le contrôleur reste disponible pour la console |
| PI8 relue à chaque réveil du contrôleur | un acquittement manqué laisserait PI8 à 1 sans nouveau front |

Capture (extrait) :

```
361,64  Joystick : appui
365,08  Joystick : haut
367,34  MFX 0x84, version 0x0303, 115 interruptions, 96 appuis, 0 erreurs I2C
```

| Test | Résultat |
| --- | --- |
| Directions, appuis comptés (haut 1, bas 2, gauche 3, centre 10) | OK |
| Droite 4 fois | 3 appuis reçus |
| Maintien, 3 resets, WAKEUP sans clé | OK |

## E8 — LEDs pilotées par le joystick

On vérifie que le joystick modifie le modèle et que le clignoteur l'applique aussitôt.

| Geste | Action |
| --- | --- |
| Centre | marche/arrêt du clignotement |
| Gauche / droite | LED voisine parmi LD4, LD3, LD2, LD1 (ordre de la carte), en boucle |
| Haut / bas | demi-période −50 / +50 ms, de 50 à 500 ms |
| Direction maintenue | répétition après 400 ms, puis toutes les 150 ms |

Séquence de « droite » maintenu :

1. Appui confirmé : le contrôleur change la LED (`MODEL_CHANGED`) et lance la minuterie de répétition (400 ms).
2. À l'échéance, notification `NOTIFY_JOY_REPEAT` ; le contrôleur relit le joystick.
3. Direction encore appuyée : LED suivante, minuterie relancée pour 150 ms ; sinon, arrêt.

| Choix | Raison |
| --- | --- |
| Quatre LEDs dans `leds.c`, hors `board.c` | binaire du bootloader inchangé |
| Centre ignoré si une direction est appuyée | pousser le joystick peut enfoncer le centre |
| `NOTIFY_POT` supprimé (rétabli en E11 pour le volume), potentiomètre lu par la commande `pot` | une seule source règle la vitesse |
| Chien de garde rechargé après l'attente de démarrage | sans `NOTIFY_POT`, 1,5 s d'attente puis 0,5 s d'échéance atteignaient les 2 s du chien de garde |

Capture (extrait) :

```
 83,24  Joystick : droite -> LED rouge, clignote, demi-periode 500 ms
 83,64  Joystick : droite (maintenu) -> LED orange, clignote, demi-periode 500 ms
 83,81  Joystick : droite (maintenu) -> LED verte, clignote, demi-periode 500 ms
 89,84  Joystick : haut -> LED rouge, clignote, demi-periode 450 ms
 90,28  Joystick : haut (maintenu) -> LED rouge, clignote, demi-periode 400 ms
```

| Test | Résultat |
| --- | --- |
| Sorties PK3 à PK6, commande `led` | OK |
| Gauche/droite, haut/bas (limites 50 et 500 ms), centre | OK |
| 18 maintiens | OK, aucun pas supplémentaire au relâchement |
| Potentiomètre sans effet, `stop` 15 s puis `start` | OK |
| 70 interruptions | OK (63 appuis, 7 rejetés par l'anti-rebond, 0 erreur I2C) |

## E9 — Tâche son, codec et bus I2C partagé

On vérifie que la sous-tâche son pilote le codec audio sur le bus déjà utilisé par le joystick.

| Élément | Choix |
| --- | --- |
| Codec | WM8994 (identifiant 0x8994), I2C1, adresse 0x34 |
| Tâche son | créée par le contrôleur, priorité 3, sans écriture sur la console |
| Mutex | pris dans `i2c_bus.c` à chaque échange, abandon après 100 ms |

Séquence de la commande `son` :

1. Le contrôleur demande une lecture du codec à la tâche son.
2. La tâche son prend le mutex, lit le codec, rend le mutex, range le résultat.
3. Elle notifie le contrôleur (`NOTIFY_SOUND`), qui affiche l'état.

| Test | Résultat |
| --- | --- |
| Codec au démarrage, 3 resets | OK |
| 257 `son` et 257 `joy` mélangés | OK, 0 erreur I2C |
| Mutex demandé par les deux tâches au même instant | non testé |

## E10 — Note jouée par SAI1 et DMA

On vérifie que la tâche son suit le même principe que le clignoteur : une attente, réveillée par un changement du modèle ou par le flux audio.

| Élément | Choix |
| --- | --- |
| Liaison | SAI1 bloc A, I2S 16 bits stéréo 48 kHz : PE2 (MCLK), PE4 (FS), PE5 (SCK), PE6 (données) |
| Horloge | PLL2 : 49,152 MHz, MCLK 12,288 MHz (256 × 48 kHz) |
| Tampon | 2 × 10 ms en SRAM D2, joué en boucle par le DMA1 |
| Note | sinus de 440 Hz, montée et descente progressives |

| Événement | Posé par | Effet dans la tâche son |
| --- | --- | --- |
| `SOUND_CHANGED` | contrôleur | relit le modèle, démarre le son |
| `SOUND_HALF_PLAYED`, `SOUND_FULL_PLAYED` | interruption DMA | remplit la moitié qui vient d'être jouée |
| `SOUND_PROBE` | contrôleur | relit le codec |

Séquence de `son on` :

1. Interruption USART1, notification du contrôleur, qui écrit le modèle et pose `SOUND_CHANGED`.
2. La tâche son lance le SAI et le DMA en silence, puis configure le codec.
3. Toutes les 10 ms, l'interruption DMA pose un événement ; la tâche remplit la moitié libre et se rendort.
4. `son off` : le volume descend, puis le codec est rendu muet et le DMA arrêté ; plus aucun réveil.

Capture (extrait) :

```
Son en marche, 440 Hz, 1477 remplissages, 0 retards, 0 erreurs DMA, servo 0x1303
Son en marche, 440 Hz, 3510 remplissages, 0 retards, 0 erreurs DMA, servo 0x1303
```

| Test | Résultat |
| --- | --- |
| Cadence sur 20 s | OK (100,04 remplissages par seconde) |
| Retards, erreurs DMA, y compris pendant une rafale de commandes | OK (0 et 0) |
| 30 marche/arrêt, reset pendant le son | OK |
| Écoute au casque (CN17) | OK |
| Joystick pendant le son | non testé |

## E11 — Volume réglé par le potentiomètre

On vérifie que le potentiomètre règle le volume sans commande à la console.

Séquence :

1. Interruption ADC : écart d'au moins 32 points, notification `NOTIFY_POT` du contrôleur.
2. Le contrôleur convertit la position en volume (au carré), écrit le modèle, pose `SOUND_CHANGED`.
3. La tâche son rejoint ce volume progressivement ; en butée basse, elle arrête le son.

Capture (extrait) :

```
   0,1  pot=   9  Son arrete, 440 Hz, volume 0/1000, 0 remplissages, 0 retards
  33,8  pot= 791  Son en marche, 440 Hz, volume 43/1000, 3 remplissages, 0 retards
  34,8  pot=4095  Son en marche, 440 Hz, volume 1000/1000, 105 remplissages, 0 retards
  36,9  pot=   6  Son arrete, 440 Hz, volume 0/1000, 303 remplissages, 0 retards
```

| Test | Résultat |
| --- | --- |
| Course complète, butée basse, relance | OK |
| 60 s au volume maximal | OK (0 retard, 0 erreur DMA) |

## Mises à jour sûres à chaque étape

On vérifie qu'aucune étape n'a dégradé la sûreté des mises à jour.

| Étape | Image jamais confirmée | Clignoteur bloqué | WAKEUP |
| --- | --- | --- | --- |
| E1 | retour à 6.0.0 | IWDG1, retour à 6.0.0 | OK (avec et sans clé) |
| E2 | retour à 6.1.0 | IWDG1, retour à 6.1.0 | OK |
| E3 | retour à 6.2.0 | IWDG1, retour à 6.2.0 | OK |
| E4 | retour à 6.3.0 | IWDG1, retour à 6.3.0 | — |
| E5 | retour à 6.4.0 | IWDG1, retour à 6.4.0 | — |
| E6 | retour à 6.5.0 | IWDG1, retour à 6.5.0 | — |
| E7 | retour à 6.6.0 | IWDG1, retour à 6.6.0 | OK (sans clé) |
| E8 | retour à 6.7.0 | IWDG1, retour à 6.7.0 | — |
| E9 | retour à 6.8.0 | IWDG1, retour à 6.8.0 | — |
| E10 | retour à 6.9.0 | IWDG1, retour à 6.9.0 | — |
| E11 | retour à 6.10.0 | IWDG1, retour à 6.10.0 | — |

## Points ouverts

| Point | État |
| --- | --- |
| Un redémarrage isolé pendant un premier essai de rotation du potentiomètre (E5) | Non reproduit sur deux essais de 40 et 45 s. Redémarrage immédiat, compatible avec un appui sur RESET, voisin de RV1 |
| Un appui de droite sur quatre non reçu (E7) | Origine non établie ; les appuis rejetés sont comptés par direction depuis E8 (commande `joy`) |
| Un changement de LED supplémentaire au relâchement de droite (E8) | Observé une fois, non reproduit sur 18 maintiens |
| Mutex du bus I2C1 disputé par les deux tâches (E9) | Non testé : en E9 à E11, la tâche son n'utilise le bus que sur ordre du contrôleur |
| Joystick pendant le son (E10) | Non testé |
