# Protocole RculEspNow V1

## Normalisation du contrôle

Le maître décode son entrée physique avec `RcBusRx`, puis transforme les 16
largeurs d'impulsion en une trame SBUS25 standard. `CONTROL_SBUS` transporte
ainsi le même format pour toutes les sources physiques. Cette normalisation est
une fonction de base de la bibliothèque, pas une responsabilité de chaque firmware.

La conversion de référence est `1000..2000 us -> 172..1811`, avec saturation
sur 11 bits. Les valeurs manifestement invalides (`<800` ou `>2200 us`) sont
remplacées par les bornes sûres reprises de L&S.

## Règles générales

- Entiers transmis en little-endian (toutes les cibles V1 sont des ESP32).
- Structures compactées sans remplissage.
- Taille maximale V1 : 250 octets.
- CRC16 Modbus calculé sur l'en-tête avec `crc=0`, suivi du payload.
- Le compteur `sequence` est indépendant pour chaque type de paquet.
- Le couple `bootId + sequence` permet de distinguer redémarrage, doublon et
  paquet ancien.
- `modelId=0` et `nodeId=0` sont interdits.
- `destinationNode=255` désigne toutes les cartes du modèle.

## En-tête

| Champ | Taille | Description |
|---|---:|---|
| magic | 2 | `0x5245` |
| version | 1 | `1` |
| type | 1 | CONTROL=1, STATUS=2, ACTION=3, ACK=4 |
| modelId | 4 | Identité persistante du modèle |
| sourceNode | 1 | Carte émettrice |
| destinationNode | 1 | Carte cible ou 255 |
| bootId | 2 | Change à chaque démarrage |
| sequence | 4 | Séquence du type de paquet |
| payloadLength | 1 | Taille du payload |
| flags | 1 | Options du paquet |
| crc | 2 | CRC applicatif |

## CONTROL_SBUS

Payload de 28 octets : trame SBUS25, protocole physique d'origine, indicateurs
`frameLost/failsafe` et qualité 0..100. Ce paquet est périodique et ne reçoit
pas d'ACK applicatif.

## STATUS

État commun minimal d'une carte. La V1 ne transporte volontairement pas tout
le diagnostic métier historique.

## ACTION

Ordre ponctuel adressé. Pour Sound & Smoke V1 :

- domaine `RemoteSound` ;
- ressource 1..5 correspondant à `FX_ACTION_1..FX_ACTION_5` ;
- action `Play`, `Stop` ou `Toggle` ;
- `value` contient le nombre de répétitions pour `Play`.

Le `transactionId` est conservé lors d'une retransmission. Le destinataire doit
renvoyer le même ACK sans exécuter une seconde fois une transaction déjà
acceptée.

## ACK

Confirme une ACTION. Un ACK radio ESP-NOW et un ACK applicatif ne signifient
pas la même chose : le premier confirme la livraison MAC, le second confirme
que l'application a accepté la demande.
