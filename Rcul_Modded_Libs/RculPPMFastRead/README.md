# RculPPMFastRead V1.0.0

Récepteur CPPM pour Arduino AVR, inspiré des bibliothèques Cppm et RculPPMRead de RC Navy (http://p.loussouarn.free.fr/). Implémentation de réception réécrite, sans générateur CPPM. Bibliothèque séparée : ne remplace ni RculPWMFastRead ni RculRxSerialFast.

## Objectif

- Pro Micro/ATmega32U4, D2 (PD1/INT1) en priorité, pour Xany + DFPlayer.
- Un seul flux CPPM, 1 à 16 voies, numérotées à partir de 1.
- Fronts montants uniquement : modulation positive ou négative (largeur du marqueur constante).
- Interruptions Arduino partagées via attachInterrupt(), pas de vecteur ISR privé.
- Aucun timer réservé ou reconfiguré, aucun malloc, aucun délai bloquant.
- Dépendance : Rcul.h de RC Navy. RculRxSerialFast pour l'exemple Xany.
- Lecture atomique, deux banques de données, publication à la fin d'une trame valide. Les clients RCUL 0 à 7 ont chacun un drapeau de synchronisation.

## Broches

`attach(pin)` renvoie 1 si la broche est prise en charge, 0 sinon. Utilise en priorité digitalPinToInterrupt(). La broche doit être libre de toute autre fonction, notamment le lecteur PWM sur D2.

| Carte | Interruptions externes (par défaut) | PCINT en option |
| --- | --- | --- |
| Pro Micro / Leonardo 32U4 | D0, D1, D2, D3, D7 | D8–D11, D14–D17 (certaines non sorties ou LED sur Pro Micro) |
| Uno / Nano 328P | D2, D3 | D4–D13, A0–A5, D0–D1 si libres |
| Mega 2560 | D2, D3, D18–D21 | D10–D13, D50–D53, A8–A15, autres selon le core |

Le core et la version de TinyPinChange déterminent les broches effectivement acceptées. D4 du Pro Micro (ICP1) n'est pas activée par cette version : la bibliothèque ne prend pas Timer1. Les autres broches sans interruption ne sont pas prises en charge. La résolution de micros() vaut typiquement 4 µs à 16 MHz, 8 µs à 8 MHz. Ce n'est pas de la capture matérielle : de longues interruptions masquées (SoftSerial, I2S, etc.) peuvent dégrader les mesures. Aucun changement de brochage nécessaire pour D2.

## Configuration

Dans `src/RculPPMFastReadConfig.h` :

```cpp
#define RCUL_PPM_FAST_MAX_CHANNELS 16
#define RCUL_PPM_FAST_SINGLE_CHANNEL 0
#define RCUL_PPM_FAST_PCINT 0
```

Pour le module Xany, mettre `RCUL_PPM_FAST_SINGLE_CHANNEL 1` et laisser `RCUL_PPM_FAST_PCINT 0` : seules les valeurs de la voie choisie sont stockées (les voies sont toujours comptées). Le tampon passe de 64 à 4 octets si MAX_CHANNELS=16. Si la voie choisie n'existe pas dans la trame, aucune nouvelle trame n'est publiée dans ce mode. `trackChId()` doit être appelée avec le numéro de voie voulu, avant attach ou lors d'un changement de voie. En mode toutes voies, elle sélectionne uniquement la voie de repli pour RCUL_NO_CH.

Pour les broches PCINT, mettre `RCUL_PPM_FAST_PCINT 1`, installer une version récente de RC Navy TinyPinChange avec RegisterIsr, UnregisterIsr, RisingEdge, EnablePin, DisablePin, Init. Le chemin PCINT utilise son répartiteur et n'installe pas de vecteur natif supplémentaire. Ne pas utiliser une broche déjà attribuée à SoftSerial ou à une autre ISR. Le backend optionnel n'a été testé qu'avec un simulateur de ces fonctions, pas avec la version locale de TinyPinChange sur AVR.

Les réglages doivent être identiques dans toutes les unités de compilation : modifier le fichier de configuration de la bibliothèque, pas uniquement un #define du sketch. Limites par défaut : voie 600–2400 µs, synchro >= 3000 µs, période <= 60 ms.

## API

```cpp
#include <RculPPMFastRead.h>
RculPPMFastRead TinyCppmReader;
// setup
TinyCppmReader.trackChId(5);
if (!TinyCppmReader.attach(2)) { /* erreur */ }
// loop
if (TinyCppmReader.isSynchro()) {
  uint16_t width = TinyCppmReader.width_us(5);
}
```

- `attach(pin)`, `detach()` : une seule entrée active globale. Attacher de préférence dans setup; détacher l'autre lecteur avant de changer de mode PWM/CPPM.
- `trackChId(ch)` : sélectionner la voie de 1 à MAX_CHANNELS.
- `detectedChannelNb()` : nombre de voies de la dernière trame publiée.
- `width_us(ch)` : largeur de la dernière trame publiée, ou 1500 pour une voie absente/non mémorisée.
- `cppmPeriod_us()` / `ppmPeriod_us()` : période entre deux synchros, 0 avant la première trame valide.
- `isSynchro(client=7)` / `available(client=7)` : nouveau cadre depuis la dernière lecture du client. Indicateur, pas une file de trames.
- `signalPresent(timeoutMs=100)` : présence d'une trame valide récente. Ne remplace pas le failsafe des messages Xany valides.
- `RculIsSynchro`, `RculGetWidth_us`, `RculSetWidth_us` (sans effet) : interface Rcul.

Une trame n'est publiée qu'après réception d'un intervalle de synchro initial, de voies valides, puis d'une nouvelle synchro. Une impulsion hors plage ou trop de voies invalide la trame en cours. Les anciennes données restent disponibles, mais sans nouveau drapeau et avec expiration via signalPresent(). Une interruption du flux de plus de 60 ms réinitialise la synchronisation à la prochaine arête. La soustraction unsigned 32 bits supporte le débordement habituel de micros(). Comme avec la plupart des horloges 32 bits, un intervalle sans consultation/activité supérieur à un tour complet de micros() ne peut pas être distingué sans une horloge supplémentaire.

## Intégration dans Sound_MYCA_ProMicro_Xany

Exemple de principe (adapter à la version actuelle du sketch) :

```cpp
#include <RculPPMFastRead.h>
RculPPMFastRead TinyCppmReader;
// setup : choisir PWM OU CPPM, jamais les deux sur D2
if (Nv.InputType == 2) {
  TinyCppmReader.trackChId(Nv.XanyChannel);
  TinyCppmReader.attach(INPUT_PIN_A);
}
// dans reassignScr()
// case 2:
//   MyRcRxSerial.reassignRculSrc(&TinyCppmReader, Nv.XanyChannel, 0);
//   break;
```

Le client 0 est réservé au décodeur Xany. Pour le diagnostic de présence CPPM, utiliser `TinyCppmReader.isSynchro(7)` ou `signalPresent()`, pas `PwmRcInput.available()`. Conserver le timeout sur messages Xany valides. Si le choix de source est modifié en fonctionnement, détacher l'ancien lecteur avant d'attacher le nouveau. Ne pas écraser le choix EEPROM de source par une affectation forcée à PWM. Vérifier également que la voie choisie est valide pour la trame reçue.

## Validation

Tests sur PC avec simulation de l'horloge Arduino et des interruptions, et la vraie source RculRxSerialFast V1.0.1 fournie par l'utilisateur : quatre variantes (mono/toutes voies × INT/PCINT), démarrage, publication atomique au sens de la logique séquentielle, rejet d'une impulsion invalide, dépassement du nombre de voies, drapeaux clients, reprise après perte, débordement micros(), détachement et décodage SW16+PROP/checksum. Les tests ne valident pas les durées ISR ou la concurrence réelle du matériel. La compilation AVR et les mesures Flash/SRAM restent à réaliser sur la carte; aucun gain Flash annoncé sans mesure.

Les tests host sont fournis, avec stubs de Rcul et Arduino. `tests/run_host_tests.sh /chemin/vers/RculRxSerialFast` (ce dossier doit contenir le .h et le .cpp d'origine). Le simulateur ne doit pas être installé comme bibliothèque Arduino.
