# SerialPrintfLite V1.2.0 — options indépendantes et Serial.printf expérimental

Compatible avec l'API V1.1.0 / V1.0.1. AVR : profil minimal par défaut ; autres architectures : profil complet. Modifier `src/SerialPrintfLiteConfig.h` pour toute la bibliothèque (un #define limité au croquis ne suffit pas).

| Option | Défaut AVR minimal | Fonction |
|---|---:|---|
| SERIAL_PRINTF_LITE_MINIMAL | 1 | Formatteur compact |
| SERIAL_PRINTF_LITE_BINARY | 0 | `%b`, `%B` |
| SERIAL_PRINTF_LITE_OCTAL | 0 | `%o` |
| SERIAL_PRINTF_LITE_POINTER | 0 | `%p` |
| SERIAL_PRINTF_LITE_FLOAT | 0 | `%f`, `%F` (0 à 6 décimales) |
| SERIAL_PRINTF_LITE_LONG_LONG | 0 | Entiers 64 bits, `%lld`, `%llu`, etc. |
| SERIAL_PRINTF_LITE_CHUNK | 16 | Tampon local du profil complet uniquement |

Chaque conversion optionnelle peut être activée indépendamment dans les deux profils. Binaire, octal et pointeurs sont activés par défaut en mode complet. Le profil minimal conserve `%d`, `%i`, `%u`, `%x`, `%X`, le modificateur `l`, `%s`, `%S`, `%c`, `%%`, les largeurs fixes 0..255 et les flags `-`, `0`, `+`, espace. Pas de largeur dynamique ni de précision sauf celle des flottants lorsqu'ils sont activés. Un format non pris en charge en mode minimal retourne -1 ; les caractères déjà envoyés ne sont pas annulés. Le profil complet conserve les options de largeur, précision et longueurs décrites plus bas. En mode complet, les conversions binaires, octales et pointeurs désactivées retournent aussi -1.

## Option : écrire Serial.printf() sans patch Arduino

```cpp
#include <SerialPrintfLiteSerial.h> // après les autres includes
void setup() {
  Serial.begin(115200);
  Serial.println(F("Start"));
  Serial.printf(F("PWM=%u | SW16=%04X\r\n"), 1500U, 0xA5F0U);
}
void loop() {}
```

Ce header facultatif définit une macro `Serial` qui construit un adaptateur temporaire contenant une référence au vrai port. Les méthodes ordinaires (begin, print, println, write, available, read, peek, flush, etc.) sont transférées au port natif ; printf et printf_P utilisent la bibliothèque. Pas de nouvel UART, de tampon global ou d'allocation dynamique. Le compilateur peut supprimer l'adaptateur temporaire par inlining ; aucune mesure AVR ne confirme encore le coût exact.

Ce n'est pas une modification de HardwareSerial/Serial_ et ce n'est pas une substitution complète de type : `&Serial`, `decltype(Serial)`, `::Serial`, les références directes de type déduit et certaines surcharges peuvent être incompatibles avec la macro. Utiliser `Serial.native()` pour retrouver l'objet original (`&Serial.native()` pour son adresse), ou `#undef Serial` pour désactiver l'alias dans le reste du fichier. Inclure ce header en dernier, après les autres bibliothèques. Ne pas l'utiliser sur une carte où Serial est déjà une macro ou possède un printf natif. L'ancien `Debug.printf()` reste disponible, sans macro Serial, en incluant seulement `SerialPrintfLite.h`.

Exemple `SerialAlias` fourni. Tests C++ hôte : 32 combinaisons minimales, 13 complètes, 2 tests de l'alias. Pas de compilation ni mesure sur AVR dans cet environnement.

## Exemples Arduino — guide de démarrage

Les 13 croquis sont accessibles dans **Fichier > Exemples > SerialPrintfLite**. Ouvrir le moniteur série à 115200 bauds. Les nouveaux exemples sont indépendants, courts et commentés en anglais comme les sources ; aucun matériel supplémentaire n'est requis. `XanyDebug` utilise des valeurs simulées.

| Exemple | Objectif |
|---|---|
| `BasicPrint` | Appels `print()`, `SPL_PRINT()` et `SPL_DEBUG()` sans adaptateur. |
| `PortAdapter` | Objet `Port Debug(Serial)` permanent, sans redéfinir Serial. |
| `TemporaryPort` | `on(Serial).printf()` sans objet global. |
| `SerialAdapter` | `onSerial(Serial)` explicite, méthodes série et `printf()` sans alias actif. |
| `SerialAlias` | `Serial.printf()` direct, avec alias facultatif. Démonstration de réception/écho. |
| `FlashStrings` | `F()`, `%s`, `%S`, tableau PROGMEM et `PSTR()` sur AVR. |
| `IntegerFormats` | Entiers 8/16/32 bits, types des arguments, signes, largeur et hexadécimal. |
| `OptionalFormats` | Binaire, octal, pointeur, flottants et 64 bits selon la configuration. |
| `XanyDebug` | Rapport PWM/SW16/PROP non bloquant côté temporisation, une fois par seconde. |
| `CustomPrint` | Sortie vers un autre objet Print, sans buffer (compteur d'octets). |
| `SerialDebug` | Exemple général de debug via macro PRINTF, avec options. |
| `MethodStyle` | Exemple historique `Port` et `on()`. |
| `MemoryComparison` | Comparaison mémoire : référence, SerialPrintfLite, snprintf_P et fprintf_P direct (AVR pour les modes natifs). |

### Quel style choisir ?

```cpp
// #include <SerialPrintfLite.h>
SerialPrintfLite::print(Serial, F("PWM=%u\r\n"), 1500U);
SerialPrintfLite::Port Debug(Serial);
Debug.printf(F("PWM=%u\r\n"), 1500U);
SerialPrintfLite::on(Serial).printf(F("PWM=%u\r\n"), 1500U);
```

Ces trois écritures utilisent le même formatteur, sans redéfinir Serial. `Port` ne fournit que les méthodes de formatage. `on()` construit un `Port` temporaire.

```cpp
// Alternative pour AVR : inclure en dernier.
#include <SerialPrintfLiteSerial.h>
// Dans setup() après Serial.begin(115200) :
Serial.printf(F("PWM=%u\r\n"), 1500U);
```

Ce dernier style utilise l'adaptateur `onSerial()` et la macro `Serial`, pas une modification du cœur Arduino. `Serial.native()` donne accès au véritable objet. L'exemple `SerialAdapter` montre également l'usage de `onSerial()` sans garder l'alias actif (`#undef Serial`). Ces deux exemples sont destinés aux cœurs où Serial est un objet et non une macro, notamment AVR classique. Sur ESP32, préférer le `Serial.printf()` natif ou les API `Port`/`on()` de la bibliothèque.

### Formats utiles et options

- `%d` : `int` signé ; `%u`, `%x`, `%X` : `unsigned int` ; `%ld` : `long` ; `%lu` : `unsigned long`. Utiliser des conversions explicites pour les types de taille fixe si nécessaire. Sur AVR, `int` et `long` n'ont pas la même taille.
- `%s` : chaîne RAM ; `%S` : pointeur `const char*` vers une chaîne Flash. `F()` sur le format évite sa copie en SRAM sur AVR.
- `%04X` : hexadécimal sur au moins quatre caractères, complété par des zéros ; `%+d` : signe explicite ; `%%` : pourcentage littéral.
- Pour activer `%b`, `%o`, `%p`, `%f` ou `%llu`, modifier les options correspondantes dans `src/SerialPrintfLiteConfig.h`. `OptionalFormats` affiche quels formats sont actifs. Pas besoin de quitter le profil minimal pour activer une option.
- Le retour est le nombre d'octets acceptés par le flux ou -1 en cas d'erreur. Une sortie peut être partielle ; ne pas appeler le formatteur dans une ISR. Même sans `delay()`, l'émission série peut bloquer si le port est saturé.

Pour le Nano ou Pro Micro, commencer par `SerialAlias` ou `PortAdapter`, puis `FlashStrings` et `XanyDebug`. Pour mesurer la taille Flash/SRAM, utiliser `MemoryComparison` sur la même carte, avec les mêmes options et versions du compilateur.

Cette édition enrichit uniquement les exemples et la documentation ; les sources et le numéro de version de la bibliothèque restent en V1.2.0.

---

## Original full-profile documentation (V1.0.1)

# SerialPrintfLite 1.0.1

Petit formatteur C++ pour le debug Arduino, sans dépendance à printf/vfprintf/snprintf, sans malloc, sans objet ni tampon global. Priorité AVR (Pro Micro ATmega32U4, Uno, Nano, Mega) ; utilise l'interface Arduino Print pour Serial, Serial1 ou d'autres flux. ESP32, ESP8266, RP2040 et autres cœurs Arduino : compatibilité prévue, non compilée sur ces cibles pour cette version.

## Installation

Arduino IDE > Croquis > Inclure une bibliothèque > Ajouter la bibliothèque .ZIP. Ouvrir Fichier > Exemples > SerialPrintfLite > SerialDebug. Pas de begin() propre à la lib : initialiser Serial comme d'habitude.

```cpp
#include <SerialPrintfLite.h>
#define PRINTF(fmt, ...) do{if(Serial){SerialPrintfLite::print(Serial,F(fmt),##__VA_ARGS__);}}while(0)
```

Remplace la macro du projet DFPlayer sans changer ses appels. Supprimer `PrintBuf` et `PRINT_BUF_SIZE` si aucun autre code ne les utilise. Les formats existants du projet sont pris en charge, y compris `%S`. Pas de modification des bibliothèques RCUL / DFPlayer.

```cpp
PRINTF("PWM=%u | SW=%04X | Prop=%u%%\r\n", 1500U, 0xA5U, 75U);
PRINTF("Alarm=%S\r\n", (const char*)F("ON"));
SerialPrintfLite::print(Serial, "Format RAM: %d\n", 42);
SerialPrintfLite::print_P(Serial, PSTR("Format Flash: %u\n"), 42U); // AVR
```

`SPL_PRINT(Serial, "...", ...)` et `SPL_DEBUG("...", ...)` sont fournis, mais la lib n'impose pas de macro PRINTF. `print` accepte un format RAM ou F(), `print_P` un pointeur de format PROGMEM. `vprint` et `vprint_P` acceptent va_list. Retour : nombre d'octets écrits (pas de zéro final), ou -1 si format inconnu/interdit, erreur d'écriture ou dépassement de INT_MAX. Une erreur peut laisser un préfixe déjà transmis. Aucune fin de ligne ajoutée.

## Syntaxe proche de Serial.printf()

Sans modifier Arduino :

```cpp
SerialPrintfLite::Port Debug(Serial);
Debug.printf(F("PWM=%u\r\n"), 1500U);
// Ou sans objet global :
SerialPrintfLite::on(Serial).printf(F("PWM=%u\r\n"), 1500U);
```

`Port` contient seulement une référence au flux (2 octets typiquement sur AVR) et aucun tampon. Les méthodes `printf` acceptent un format RAM ou F(), `printf_P` accepte PSTR(). Pour `Serial.printf()`, voir l’alias facultatif ci-dessus ou la modification facultative de `Print.h` documentée dans `extras/Print_h_integration.md`. Aucun patch n'est appliqué automatiquement. Sur un cœur qui possède déjà `Serial.printf()`, ne pas modifier Print.h. Le format `F()` est recommandé sur AVR pour éviter les chaînes de format en SRAM.

## Formats

- `%d %i %u %x %X %o %b %B` : entier signé, non signé, hexa, octal, binaire (extension).
- `%c %s %S %p %%` : caractère, chaîne RAM, chaîne Flash, pointeur (0x...), pourcentage.
- Flags `- + espace # 0` (selon conversion), largeur et précision, y compris `*` ; longueur `hh h l z t`. `ll` est optionnel.
- `%S` attend un pointeur `const char*` sur une chaîne Flash ; utiliser PSTR sur AVR ou `(const char*)F("...")`. `%s` attend une chaîne RAM. Sur ESP32 et architectures mémoire unifiée, Flash est lue directement. Respecter les types des arguments, notamment `%u` = unsigned int, `%lu` = unsigned long. `z` et `t` supposent les types signés/non signés correspondants à size_t/ptrdiff_t de la cible (cas des cœurs visés).
- `%n`, formats positionnels, caractères larges et formats inconnus : non pris en charge ; retour -1. Ce n'est pas une réimplémentation intégrale de la norme printf.

## Options (src/SerialPrintfLiteConfig.h)

| Option | Défaut | Effet |
|---|---:|---|
| SERIAL_PRINTF_LITE_FLOAT | 0 | 1 : `%f` et `%F`, précision limitée à 6 décimales, amplitude <= 4294967040, arrondi décimal simple ; `ovf`, `nan`, `inf` sinon. Pas de notation scientifique. |
| SERIAL_PRINTF_LITE_LONG_LONG | 0 | 1 : formats `%ll` 64 bits. |
| SERIAL_PRINTF_LITE_CHUNK | 16 | Petit tampon sur la pile pour les écritures groupées, 0 pour envoyer chaque octet directement. |

Modifier le fichier de configuration de la bibliothèque (ou passer les mêmes -D à tous les fichiers compilés), pas seulement un #define dans le sketch. Lorsque les options sont désactivées, `%f/e/g/a` (majuscules comprises) affichent `<float>`, `%ll` affiche `<64bit>` ; leurs arguments sont consommés pour préserver les champs suivants. `%e/g/a` restent non implémentés même avec l'option float. Les options flottantes/64 bits peuvent augmenter sensiblement la Flash. Le tampon numérique local contient 32 octets sur AVR par défaut (64 avec ll), en plus des autres variables de pile. Aucun tampon global, aucun heap. Les appels peuvent bloquer si le flux bloque : ne pas utiliser dans une ISR, ni pendant les fenêtres critiques du générateur I2S SPI.

Les gains de Flash ne sont pas garantis par rapport à avr-libc : dépend du compilateur et des autres fonctions déjà liées. L'exemple MemoryComparison compare les deux solutions avec les mêmes formats ; compiler les trois modes sur la même carte. Le mode 0 est seulement un repère (le compilateur peut éliminer du code devenu inutilisé).

## Validation

Tests C++ hôte avec un substitut minimal de Print : formats entiers, cas limites, chaînes, largeur/précision, erreurs de flux, options flottants et 64 bits. Ils ne mesurent pas la taille AVR ni les timings USB. La compilation Arduino et le test sur le Pro Micro restent à faire.
