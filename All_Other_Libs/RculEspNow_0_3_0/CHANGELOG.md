# Changelog

## 0.2.0

- Ajout de `RcBusMaster`, pont direct entre `RcBusRx` et ESP-NOW.
- Conversion intégrée des 16 voies en microsecondes vers SBUS25.
- Conservation du protocole physique d'origine dans `CONTROL_SBUS`.
- États frame-lost/failsafe SBUS et failsafe SUMD repris automatiquement.
- Possibilité de fournir explicitement l'état des autres protocoles.
- Exemple maître basé sur l'entrée réelle et tests de conversion SBUS.

## 0.1.0

- En-tête commun V1 compact de 20 octets.
- Messages CONTROL_SBUS, STATUS, ACTION et ACK.
- CRC16, `modelId`, source, destination, `bootId` et séquences 32 bits.
- Queue RX statique ; aucun dispatch applicatif dans le callback ESP-NOW.
- Liste statique de 12 peers.
- Filtrage optionnel de la MAC maître pour CONTROL_SBUS et ACTION.
- Adaptateur SBUS par callback, compatible avec une injection `VirtualUart`.
- Contrat RemoteSound initial basé sur les cinq FX_ACTION existants.
- Exemples et test du codec hors ESP32.
