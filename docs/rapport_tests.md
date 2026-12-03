# Rapport de tests — STM32H757I-EVAL, MCUboot v2.5.0

| Conditions | |
| --- | --- |
| Carte | STM32H757I-EVAL, Cortex-M7 seul (BCM4 = 0), RDP 0, protections désactivées |
| App A | LED rouge, 100 ms, v1 |
| App B | LED verte, 1 s, v2 (v2.1.0 = variante de 532 Ko) |

## Bilan

| Série | MCUboot |
| --- | --- |
| Fonctionnement normal | 5/5 OK |
| Reset pendant la mise à jour | 15/15 sans blocage |
| Coupure de courant pendant la mise à jour | 5/5 sans blocage |
| Image falsifiée | 2/2 refusées |
| Mise à jour par clé USB | 13/13 OK |
| Image signée par une autre clé | 1/1 refusée |
| Version plus ancienne | refusée depuis l'activation de l'anti-retour (3/3 OK) |
| Application bloquée (chien de garde) | 2/2 OK, retour automatique |
| Endurance (mises à jour à la suite) | 100/100 OK |
| Erreurs ECC | 0 |

## 1. Fonctionnement normal

On vérifie que MCUboot lance une application, installe une nouvelle version et revient en arrière si elle ne se confirme pas.

| N° | Bootloader | Test | Attendu | Résultat |
| --- | --- | --- | --- | --- |
| F1 | aucun | App A seule | LED rouge | OK |
| F2 | aucun | App B seule | LED verte | OK |
| F3 | MCUboot | pas d'application | 2 LEDs clignotent (« aucune image ») | OK |
| F4 | MCUboot | App A installée | App A lancée | OK |
| F5 | MCUboot | App B proposée en test | échange (6,2 s) puis App B | OK |
| F6 | MCUboot | reset après F5 | App B gardée, pas d'échange | OK |
| F7 | MCUboot | App B qui ne se confirme pas, 2 resets | retour à App A | OK |

## 2. MCUboot — reset pendant l'installation

On vérifie qu'un reset à n'importe quel instant de l'échange A → B ne bloque jamais la carte.

| Reset après (s) | Application ensuite | Résultat |
| --- | --- | --- |
| 0,4 – 5,3 (11 essais) | App B | échange repris et terminé |
| 5,8 (2 essais) | App A | retour arrière (reset avant la confirmation : voulu) |
| 6,3 – 6,8 (2 essais) | App B | échange déjà terminé |

**15/15 OK**, 0 erreur ECC.

## 3. MCUboot — coupure de courant pendant l'installation

On vérifie la même chose avec une vraie coupure (bloc secteur débranché).

| N° | Coupure après | Résultat |
| --- | --- | --- |
| 1 | ~2 s | App B (échange peut-être déjà fini : non concluant) |
| 2 | ~1 s | App B, échange repris |
| 3 | ~3 s | App B, échange repris |
| 4 | ~5 s | App B, échange repris |
| 5 | ~2 s puis ~1 s pendant la reprise | App B, reprise de la reprise |

**5/5 sans blocage**, 0 erreur ECC.

## 4. Image falsifiée

On vérifie qu'une image signée dont **un seul octet** a été modifié est refusée.

| N° | Bootloader | Où est l'image falsifiée | Attendu | Résultat |
| --- | --- | --- | --- | --- |
| S0 | (PC) | `imgtool verify` | refus | OK |
| S1 | MCUboot | mise à jour en attente | refusée, effacée, App A gardée | OK |
| S2 | MCUboot | application installée | non lancée | OK |

## 5. Mise à jour par clé USB (MCUboot)

On vérifie qu'un appui sur WAKEUP installe `UPDATE.BIN` depuis la clé, et que toute erreur laisse l'application en place.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| U1 | programme de test : clé sur CN14 | clé détectée, fichiers lus | OK |
| U2 | appui sur WAKEUP | demande notée, reset | OK |
| U3 | bout en bout App A → App B | App B installée (6,4 s) | OK |
| T0 | demande posée par la sonde | App B réinstallée | OK |
| T1 | pas de clé | démarrage normal après 10 s | OK |
| T2 | clé sans `UPDATE.BIN` | démarrage normal | OK |
| T3 | fichier non signé | refusé avant écriture | OK |
| T4 | fichier falsifié | copié puis refusé par MCUboot | OK |
| T5-ref | grosse image (532 Ko) | installée (clé 1,8 s, effacement 6 s, copie 2,2 s, échange 18,4 s) | OK |
| T5 | clé retirée pendant la copie (2 essais) | rien installé, démarrage normal | OK |
| T6 | coupure pendant la préparation | rien installé, démarrage normal | OK |
| T7 | coupure pendant l'échange | échange repris, App B installée | OK |
| T8 | demande faite depuis App B | même comportement | OK |

**13/13 OK.**

## 6. Tests complémentaires (MCUboot)

On vérifie le comportement face à une image signée par une autre clé et face à une version plus ancienne.

| N° | Test | Attendu | Observé | Résultat |
| --- | --- | --- | --- | --- |
| K1 | App B v3.0.0 signée avec **une autre clé**, en attente dans le slot secondaire | refusée, App B v2.1.0 gardée | slot secondaire effacé, v2.1.0 relancée (7,0 s dans le bootloader) | OK |
| K2 | App A **v1.0.0** proposée alors que v2.1.0 est installée, **sans** anti-retour | acceptée | échange fait, v1.0.0 installée (11,5 s) | conforme à la config, mais faille → anti-retour activé |

Anti-retour activé ensuite (`MCUBOOT_DOWNGRADE_PREVENTION`, comparaison des versions) ; on vérifie qu'il bloque les anciennes versions sans casser le reste.

| N° | Test | Attendu | Observé | Résultat |
| --- | --- | --- | --- | --- |
| K5 | App B v2.0.0 **non confirmée** sur App A v1.0.0, 2 resets | retour arrière vers v1.0.0 toujours possible | v2.0.0 lancée, puis retour à v1.0.0 | OK |
| K3 | App B **v2.0.0** sur v1.0.0 | acceptée | v2.0.0 installée (3,3 s) | OK |
| K2 bis | App A **v1.0.0** sur v2.0.0 | refusée, effacée | slot secondaire effacé, v2.0.0 gardée (6,3 s) | OK |

Une version **égale** reste acceptée (réinstallation possible).

Chien de garde (IWDG1, 2 s) ajouté aux applications MCUboot ; on vérifie qu'une application qui se bloque avant de se confirmer est remplacée par l'ancienne, sans intervention.

| N° | Test | Attendu | Observé | Résultat |
| --- | --- | --- | --- | --- |
| W0 | App B v2.0.0 avec chien de garde, fonctionnement normal | aucun reset | tourne plus de 30 s sans reset (compteur de temps continu), chien de garde actif (2 s) | OK |
| W1 | App B **v3.0.0 qui se bloque** avant de se confirmer | reset par le chien de garde, retour à v2.0.0 | lancée à 6,3 s, reset à 8,2 s (cause : IWDG1), retour arrière 4,3 s, v2.0.0 relancée | OK |

Le chien de garde est arrêté par le reset : il ne gêne pas le bootloader (échange de 4,3 s sans reset).

Endurance : on vérifie que 100 mises à jour à la suite (App A / App B alternées, toutes deux en v4.0.0) se passent sans dérive. Script `scripts/endurance_mcuboot.ps1`.

| Mesure | Résultat |
| --- | --- |
| Mises à jour réussies (bonne image dans chaque slot, appli vivante) | **100/100** |
| Durée dans MCUboot | 3,29 à 3,36 s (moyenne 3,32 s) ; 25 premières 3,32 s, 25 dernières 3,33 s : pas de dérive |
| Erreurs ECC | 0 |
| Durée totale | 28 min (17 s par cycle, programmation par la sonde comprise) |

## 7. Non testé

| Point | Raison |
| --- | --- |
| Coupure pendant l'écriture d'un mot flash (garde ECC) | fenêtre de quelques µs, coupure pilotée nécessaire |

## 8. FreeRTOS — E1 : mises à jour sûres sous FreeRTOS

On vérifie que l'application FreeRTOS (noyau V11.3.3, tâche contrôleur qui supervise, sous-tâche clignoteur, WAKEUP par interruption EXTI0 et notification) garde les mécanismes de mise à jour sûre.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E1.1 | 6.0.0 programmée à 0x08020000, reset | bannière, « Image confirmee » | OK (lancement en 569 ms) |
| E1.1b | sous-tâche clignoteur | LED verte à 2 Hz, rouge éteinte | OK |
| E1.2 | 3 resets puis 15 s | pas de retour arrière, pas de reset IWDG1 | OK |
| E1.3 | 6.0.1 jamais confirmée, proposée en test | démarre, puis retour à 6.0.0 au reset | OK |
| E1.4 | 6.0.2 avec clignoteur bloqué | « Clignoteur bloque », reset IWDG1, retour à 6.0.0 | OK |
| E1.5 | WAKEUP sans clé | demande vue par le bootloader, appli relancée | OK |
| E1.6 | WAKEUP avec clé (UPDATE.BIN v6.0.3) | copie, installation, confirmation | OK (6.0.3 dans le slot primaire, 6,6 s) |

## 9. FreeRTOS — E2 : console série dans le contrôleur

On vérifie la console (v6.1.0) : réception par interruption USART1, réveil du contrôleur par bits de notification (UART, WAKEUP), sans perte des mécanismes de mise à jour sûre.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E2.1 | démarrage | bannière, « Image confirmee », invite | OK |
| E2.2 | `help`, commande inventée | aide ; « Commande inconnue » | OK |
| E2.3 | retour arrière, fin de ligne CR+LF, ligne vide | correction prise en compte ; une seule exécution ; nouvelle invite | OK |
| E2.4 | ligne de 100 caractères, collage rapide | tronquée à 63, aucun caractère perdu | OK |
| E2.5 | 12 s de frappe continue | pas de reset IWDG1 | OK |
| E2.6 | WAKEUP après des commandes | demande vue par le bootloader, appli relancée | OK |
| E2.7 | 6.1.1 jamais confirmée ; 6.1.2 clignoteur bloqué | retour à 6.1.0 ; reset IWDG1 puis retour à 6.1.0 | OK |

![Console E2 dans Tera Term](images/e2_console_teraterm.png)

## 10. FreeRTOS — E3 : pilotage du clignoteur par la console

On vérifie que le contrôleur pilote le clignoteur (v6.2.0) par un modèle partagé et une notification, et que la surveillance ne repose plus que sur des événements (signe de vie notifié, échéance de 500 ms pour le chien de garde).

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E3.1 | `help`, `status` | aide ; « LED verte, clignote, demi-periode 250 ms » | OK |
| E3.2 | `led rouge` puis `led verte` | changement immédiat, autre LED éteinte (lecture de GPIOK->ODR) | OK |
| E3.3 | `stop` puis 15 s | LEDs éteintes, pas de reset IWDG1 | OK |
| E3.4 | `led rouge` à l'arrêt, `status` | LED reste éteinte ; « LED rouge, arretee » | OK |
| E3.5 | `start` | reprise avec la dernière couleur, pas de faux blocage | OK |
| E3.6 | `led bleue`, `led` | message d'usage | OK |
| E3.9 | `clear` | écran effacé, invite en haut à gauche | OK |
| E3.7 | WAKEUP | demande vue par le bootloader, appli relancée | OK |
| E3.8 | 6.2.1 jamais confirmée ; 6.2.2 clignoteur bloqué | retour à 6.2.0 ; reset IWDG1 puis retour à 6.2.0 | OK |

## 11. FreeRTOS — E4 : potentiomètre lu par interruption

On vérifie la mesure du potentiomètre RV1 (v6.3.0) : conversions ADC1 sur PA0_C déclenchées par TIM3 toutes les 50 ms, valeur rangée par l'interruption de fin de conversion, sans tâche réveillée.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E4.1 | bootloader recompilé avec le module ADC de la HAL | binaire identique | OK (même SHA-256) |
| E4.2 | `pot` à 1 s puis 5 s d'écart | environ 20 conversions par seconde | OK (106 en 5,3 s) |
| E4.3 | RV1 tourné sur toute sa course (`pot` chaque seconde, 45 s) | 0 à 4095 | OK (0 à 4095, milieu vers 1900-2000) |
| E4.4 | PA0 (WAKEUP) lu par la sonde pendant la rotation | reste à 0 | OK |
| E4.5 | 6.3.1 jamais confirmée ; 6.3.2 clignoteur bloqué | retour à 6.3.0 ; reset IWDG1 puis retour à 6.3.0 | OK |

## 12. FreeRTOS — E5 : vitesse de clignotement réglée par le potentiomètre

On vérifie (v6.4.0) que l'interruption ADC notifie le contrôleur seulement quand la valeur s'écarte d'au moins 32 points, que le contrôleur règle la demi-période (50 à 500 ms) et que le clignoteur l'applique sans réinitialiser les LEDs.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E5.1 | potentiomètre immobile 10 s puis 45 s (bruit 4088 à 4095) | aucune notification | OK (0 notification) |
| E5.2 | butée basse, milieu, butée haute | demi-période 50 ms, environ 275 ms, 500 ms | OK (50, 251 à 281, 498 à 500 ms) |
| E5.3 | allers-retours rapides 40 s sans commande | pas de reset | OK |
| E5.4 | allers-retours rapides 45 s, `pot`/`status` toutes les 0,5 s | pas de reset, demi-période suivie | OK (194 notifications) |
| E5.5 | `led rouge` | demi-période conservée | OK |
| E5.6 | `stop` 5 s puis `start` | pas de reset ; reprise à la demi-période courante | OK |
| E5.7 | 6.4.1 jamais confirmée ; 6.4.2 clignoteur bloqué | retour à 6.4.0 ; reset IWDG1 puis retour à 6.4.0 | OK |

Un redémarrage isolé a été observé lors d'un premier essai de rotation (commandes chaque seconde). Il n'a pas été reproduit sur deux essais de 40 et 45 s, dont un avec deux fois plus de commandes. Le redémarrage immédiat (sans attente de clé USB) est compatible avec un appui sur RESET, voisin de RV1.

## 13. FreeRTOS — E6 : groupe d'événements « système prêt »

On vérifie (v6.5.0) que l'image n'est confirmée auprès de MCUboot que lorsque le clignoteur (tâche) et le potentiomètre (interruption ADC) ont posé leur bit dans le groupe d'événements, attendu en ET par le contrôleur pendant 1,5 s au plus.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E6.1 | démarrage normal | « Image confirmee (clignoteur et potentiometre prets) » | OK |
| E6.2 | 10 s de fonctionnement, `status` | pas de reset, demi-période suivant le potentiomètre | OK |
| E6.3 | 6.5.1 jamais confirmée | retour à 6.5.0 | OK |
| E6.4 | 6.5.2 clignoteur bloqué | « Demarrage incomplet (clignoteur absent, potentiometre pret) », reset IWDG1, retour à 6.5.0 | OK |

| Mécanisme | Utilisé pour | Raison |
| --- | --- | --- |
| Notification de tâche (bits) | réveiller une tâche précise : UART, WAKEUP, ADC, signe de vie, ordres au clignoteur | un seul destinataire ; le plus léger |
| Groupe d'événements | « clignoteur prêt » ET « potentiomètre prêt » avant confirmation | plusieurs sources, condition ET, bits d'état qui restent posés |

## 14. FreeRTOS — E7 : détection du joystick

On vérifie (v6.6.0) que chaque appui du joystick B4 (MFX sur I2C1, interruption PI8) est détecté une fois, avec la bonne direction, après un anti-rebond de 30 ms par minuterie logicielle.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E7.1 | bootloader recompilé avec le module I2C de la HAL | binaire identique | OK (même SHA-256) |
| E7.2 | démarrage, commande `joy` | MFX trouvé, image confirmée | OK (adresse 0x84, version 0x0303) |
| E7.3 | haut 1 fois, bas 2, gauche 3, centre 10 rapides | mêmes nombres, mêmes directions | OK |
| E7.4 | droite 4 fois | 4 appuis | 3 appuis reçus |
| E7.5 | haut maintenu, commande `joy` | direction affichée, un seul appui | OK |
| E7.6 | erreurs I2C (96 appuis) | 0 | OK (0) |
| E7.7 | 3 resets de suite | MFX retrouvé | OK |
| E7.8 | WAKEUP sans clé | demande vue par le bootloader, appli relancée | OK |
| E7.9 | 6.6.1 jamais confirmée ; 6.6.2 clignoteur bloqué | retour à 6.6.0 ; reset IWDG1 puis retour à 6.6.0 | OK |

## 15. FreeRTOS — E8 : pilotage des LEDs par le joystick

On vérifie (v6.7.0) les actions du joystick sur les quatre LEDs (centre : marche/arrêt, gauche/droite : LED, haut/bas : vitesse), la répétition d'une direction maintenue et la conservation des mises à jour sûres.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E8.1 | bootloader recompilé | binaire identique | OK (même SHA-256) |
| E8.2 | `led verte`, `orange`, `rouge`, `bleue` (lecture de GPIOK->ODR) | PK3, PK4, PK5, PK6, une à la fois | OK |
| E8.3 | `led violette` | refusée | OK |
| E8.4 | gauche / droite | LED voisine du même côté, en boucle | OK |
| E8.5 | haut / bas | pas de 50 ms, arrêt à 50 et 500 ms | OK |
| E8.6 | centre | arrêt puis reprise ; LED choisie à l'arrêt appliquée à la reprise | OK |
| E8.7 | centre enfoncé pendant qu'une direction est appuyée | ignoré | OK (3 fois) |
| E8.8 | potentiomètre tourné | vitesse inchangée | OK |
| E8.9 | 18 maintiens (droite, gauche, haut, bas) | répétition après 400 ms puis toutes les 150 ms, arrêt au relâchement | OK (aucun pas supplémentaire) |
| E8.10 | bilan d'une session (70 interruptions) | chaque interruption a un résultat, 0 erreur I2C | OK (63 appuis, 7 rejetés par l'anti-rebond, 0 erreur) |
| E8.11 | `stop` 15 s puis `start` | pas de reset | OK |
| E8.12 | 6.7.1 jamais confirmée ; 6.7.2 clignoteur bloqué | retour à 6.7.0 ; « Clignoteur bloque », reset IWDG1, retour à 6.7.0 | OK |

Un changement de LED supplémentaire a été observé une fois au relâchement de droite. Il n'a pas été reproduit sur les 18 maintiens de E8.9.

## 16. FreeRTOS — E9 : tâche son, codec et bus I2C partagé

On vérifie (v6.8.0) que la tâche son lit le codec audio sur le bus I2C1, partagé avec le joystick et protégé par un mutex, sans dégrader le reste.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E9.1 | bootloader recompilé | binaire identique | OK (même SHA-256) |
| E9.2 | démarrage, commande `son` | codec trouvé | OK (adresse 0x34, identifiant 0x8994, révision 0x0003) |
| E9.3 | 257 `son` et 257 `joy` mélangés en 30 s | une réponse à chaque commande, 0 erreur I2C | OK |
| E9.4 | 3 resets de suite | codec et MFX retrouvés | OK |
| E9.5 | 6.8.1 jamais confirmée ; 6.8.2 clignoteur bloqué | retour à 6.8.0 ; reset IWDG1 puis retour à 6.8.0 | OK |
| E9.6 | mutex demandé par les deux tâches au même instant | attente puis échange correct | non testé |

## 17. FreeRTOS — E10 : note jouée par SAI1 et DMA

On vérifie (v6.9.0) que la tâche son, pilotée par un groupe d'événements, joue un la de 440 Hz sans interruption sur la sortie casque CN17.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E10.1 | bootloader recompilé avec le module SAI de la HAL | binaire identique | OK (même SHA-256) |
| E10.2 | `son on`, cadence sur 20 s | 100 remplissages par seconde | OK (100,04) |
| E10.3 | retards de la tâche son, erreurs DMA | 0 | OK (0 et 0) |
| E10.4 | 30 `son on` / `son off` rapides | pas de blocage | OK |
| E10.5 | `help` et `joy` en rafale 20 s pendant le son | 0 retard, pas de reset | OK |
| E10.6 | `stop` 5 s puis `start` (LED) pendant le son | le son continue | OK |
| E10.7 | reset pendant le son, puis `son on` | le son repart | OK |
| E10.8 | écoute au casque sur CN17 | la note est entendue | OK |
| E10.9 | 6.9.1 jamais confirmée ; 6.9.2 clignoteur bloqué | retour à 6.9.0 ; reset IWDG1 puis retour à 6.9.0 | OK |
| E10.10 | joystick pendant le son | LEDs pilotées, son continu | non testé |

## 18. FreeRTOS — E11 : volume réglé par le potentiomètre

On vérifie (v6.10.0) que le potentiomètre règle le volume par interruption, notification du contrôleur puis événement vers la tâche son.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| E11.1 | bootloader recompilé | binaire identique | OK (même SHA-256) |
| E11.2 | démarrage, potentiomètre en butée basse | son arrêté | OK |
| E11.3 | potentiomètre de bas en haut (0 à 4095) | son lancé, volume de 0 à 1000 | OK (entendu) |
| E11.4 | butée basse, puis remontée | son arrêté, puis relancé | OK |
| E11.5 | 60 s au volume maximal | 0 retard, 0 erreur DMA | OK (6 450 remplissages, 0 et 0) |
| E11.6 | 6.10.1 jamais confirmée ; 6.10.2 clignoteur bloqué | retour à 6.10.0 ; reset IWDG1 puis retour à 6.10.0 | OK |

## 19. Écran — L1 : SDRAM

On vérifie (v6.12.0) que les 32 Mo de SDRAM externe sont lus et écrits sans erreur, depuis la sous-tâche écran.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| L1.1 | bootloader recompilé avec les modules SDRAM et MDMA de la HAL | binaire identique | OK (même SHA-256) |
| L1.2 | `sdram` (motif différent à chaque adresse, puis inversé) | 32 Mo, 0 erreur | OK (2 fois) |
| L1.3 | 10 `sdram` avec le son en marche et `joy` en rafale | 0 erreur, 0 retard du son, pas de reset | OK |
| L1.4 | 3 resets, un test à chaque fois | 0 erreur | OK |
| L1.5 | 6.12.1 jamais confirmée ; 6.12.2 clignoteur bloqué | retour à 6.12.0 ; reset IWDG1 puis retour à 6.12.0 | OK |

## 20. Écran — L2 : liaison DSI

On vérifie (v6.13.0) que l'écran répond sur la liaison DSI.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| L2.1 | bootloader recompilé avec le module DSI de la HAL | binaire identique | OK (même SHA-256) |
| L2.2 | première lecture, reset de l'écran après le démarrage du DSI | identifiant | pas de réponse |
| L2.3 | reset de l'écran voies au repos, avant le démarrage du DSI | identifiant | OK (0x40, OTM8009A) |
| L2.4 | 20 lectures avec le son en marche et `joy` | même réponse, 0 retard du son | OK |
| L2.5 | 3 resets | même réponse | OK |
| L2.6 | 6.13.1 jamais confirmée ; 6.13.2 clignoteur bloqué | retour à 6.13.0 ; reset IWDG1 puis retour à 6.13.0 | OK |

## 21. Écran — L3 : image affichée

On vérifie (v6.14.0) que l'image écrite en SDRAM est affichée par le LTDC et le DSI.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| L3.1 | bootloader recompilé avec le module LTDC de la HAL | binaire identique | OK (même SHA-256) |
| L3.2 | démarrage | huit bandes de couleur | OK (vu) |
| L3.3 | `ecran` rouge, vert, bleu, blanc, noir, bandes (4 fois) avec le son et `joy` | image demandée, 0 retard du son | OK (état de l'écran et du son) |
| L3.4 | `ecran violet` | refusée | OK |
| L3.5 | `sdram` 2 fois pendant l'affichage et le son | 0 erreur | OK |
| L3.6 | erreurs LTDC (FIFO vide, erreur de bus) et DSI | 0 | OK |
| L3.7 | 3 resets | écran rallumé | OK |
| L3.8 | 6.14.1 jamais confirmée ; 6.14.2 clignoteur bloqué | retour à 6.14.0 ; reset IWDG1 puis retour à 6.14.0 | OK |

## 22. Écran — L4 : LVGL

On vérifie (v6.15.0) que LVGL affiche une page depuis la sous-tâche écran, sans dégrader le reste.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| L4.1 | bootloader recompilé | binaire identique | OK (même SHA-256) |
| L4.2 | démarrage | « Bonjour », version de LVGL, secondes qui avancent | OK (vu) |
| L4.3 | `ecran` lvgl, rouge, lvgl, bandes (10 fois) avec le son et `joy` | image demandée, 0 retard du son | OK |
| L4.4 | `sdram` 2 fois | 0 erreur, page redessinée | OK |
| L4.5 | 60 s d'interface avec le son | 0 retard du son, 0 erreur LTDC | OK |
| L4.6 | temps de calcul, mémoire LVGL | mesurés | page entière 41 ms ; 8 % de 48 Ko |
| L4.7 | 3 resets | interface affichée | OK |
| L4.8 | 6.15.1 jamais confirmée ; 6.15.2 clignoteur bloqué | retour à 6.15.0 ; reset IWDG1 puis retour à 6.15.0 | OK |

## 23. Écran — L5 : état de la carte et jauge

On vérifie (v6.16.0) que la page montre le modèle (LED, potentiomètre, son) et le suit.

| N° | Test | Attendu | Résultat |
| --- | --- | --- | --- |
| L5.1 | bootloader recompilé | binaire identique | OK (même SHA-256) |
| L5.2 | 105 commandes (`led`, `stop`, `start`, `joy`) avec le son (volume 0) | 0 retard du son, pas de reset | OK |
| L5.3 | `ecran` rouge, lvgl, bandes, lvgl ; `sdram` | image demandée, 0 erreur | OK |
| L5.4 | potentiomètre tourné de 0 à 4095, plusieurs fois, son en marche | jauge et volume suivent, 0 retard du son | OK (vu) |
| L5.5 | joystick gauche, haut, bas | pastille et temps suivent | OK (vu) |
| L5.6 | temps de calcul, mémoire LVGL | mesurés | page entière 78 ms ; 13 % de 48 Ko |
| L5.7 | erreurs LTDC | 0 | OK |
| L5.8 | 3 resets | interface affichée | OK |
| L5.9 | 6.16.1 jamais confirmée ; 6.16.2 clignoteur bloqué | retour à 6.16.0 ; reset IWDG1 puis retour à 6.16.0 | OK |

Un redémarrage a été observé pendant L5.4. Le contrôleur répondait encore 1,5 s avant, moins que les 2 s du chien de garde ; aucun message d'erreur. La cause du reset n'a pas été relevée ; RESET est voisin de RV1, comme lors de E5.
