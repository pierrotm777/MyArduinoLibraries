# EspBoatAudio 2.0.0

Bibliothèque complète, dérivée de la version 1.2.0 avec les derniers correctifs SD de cette session.

## Installation
Sauvegarder puis déplacer l'ancien dossier EspBoatAudio hors du dossier libraries Arduino.
Extraire le dossier EspBoatAudio de ce ZIP dans libraries, ou utiliser Ajouter la bibliothèque .ZIP.
Ne pas conserver deux bibliothèques exposant EspBoatAudio.h dans libraries.
Redémarrer Arduino IDE puis recompiler et téléverser Sound. Aucun changement du sketch requis.
Conserver le correctif de tâche ESP-NOW et de maintien du volume du sketch.

## Identification
library.properties : version=2.0.0.
ESPBOATAUDIO_VERSION_STRING et audio.version() : 2.0.0.
Au démarrage réussi : [AUDIO] EspBoatAudio 2.0.0 | ADPCM cache=2 blocks.
Le nom de la classe, le nom de la bibliothèque et EspBoatAudio.h sont conservés pour compatibilité.

## Modifications
- Deux blocs PCM décodés contigus par voix ADPCM RAM/cache, avec remplacement du bloc le moins récemment consulté.
- Allocation doublée du petit tampon de décodage, toujours en priorité en PSRAM. Les WAV compressés ne sont pas doublés.
- Pas de lecture du second échantillon lorsque la fraction d'interpolation est nulle ; le résultat numérique reste identique.
- Réutilisation du pic calculé dans render au lieu d'une seconde passe de diagnostic.
- Correctifs SD conservés : recherche cache avant SD dans les fonctions Auto, association au SdFat du sketch via setStorage, reprise de volume et seconde tentative d'ouverture.
- Exemples, TdgClock.h et interface publique conservés.

## Compatibilité et limites
L'interface publique a été comparée : signatures inchangées. Compatibilité source, pas ABI binaire : recompilation nécessaire.
Les fichiers WAV compatibles avec la version précédente restent au même format. L'ADPCM stéréo reste non supporté.
Mémoire supplémentaire : un bloc PCM décodé par voix ADPCM RAM/cache chargée (samplesPerBlock * 2 octets en mono).
Une allocation peut échouer plus tôt si la mémoire est presque épuisée.
Streaming, priorités, verrous, validation WAV et synchronisation TDG restent ceux de la base : cette version ne prétend pas corriger tous les points de l'audit.
Aucun cache de fichiers USER n'est activé automatiquement : garder vos options de préchargement.

## Vérifications effectuées
Tests PC avec le véritable décodeur ADPCM et readFrame : échantillons identiques au décodage de référence, blocs partiels, boucles, borne de fin et frontière répétée (2 décodages au lieu de 20).
AddressSanitizer et UndefinedBehaviorSanitizer sur ce test ; détection des fuites désactivée car non disponible dans l'environnement.
Contrôle syntaxique des fonctions sélectionnées, diagnostic activé puis désactivé, avec stubs matériels.
Tests de routage cache/SD/RAM/stream et répétitions conservés.
Pas de compilation complète avec le core ESP32 3.3.8, ni de validation matérielle ici.
Comparer AUDIO-DIAG avant/après avec les mêmes sons et réglages : decodes, decodeMaxUs, renderMaxUs, readFail, heap et psram.

## Retour arrière
Remettre votre bibliothèque précédente puis recompiler Sound. Aucun changement des réglages persistants.
