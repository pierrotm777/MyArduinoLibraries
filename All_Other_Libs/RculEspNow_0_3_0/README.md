# RculEspNow 0.2.0

Base commune ESP-NOW pour l'écosystème RCUL, avec normalisation native de
l'entrée radio du maître en SBUS25.

## Fonction de base du maître

`RcBusRx` reste le décodeur physique multiprotocole. `RcBusMaster` lit directement
ses 16 voies avec `RcBusRx.width_us(1..16)`, les convertit au format SBUS 11 bits,
construit une trame SBUS de 25 octets et l'envoie à tous les pairs du même modèle.

Le flux est :

`SBUS / iBUS / SRXL / SUMD / JETI / CRSF -> RcBusRx -> SBUS25 -> ESP-NOW`

Une carte distante reçoit toujours le même format virtuel. Le protocole physique
d'origine reste indiqué dans le paquet pour les diagnostics. La liste réelle des
entrées disponibles dépend toutefois de la version de `RcBusRx` : les codes L&S
analysés configurent actuellement SBUS, iBUS, SRXL, SUMD et JETI. CRSF est prévu
par le contrat, mais ne sera opérationnel que si `RcBusRx` sait le décoder.

```cpp
RculEspNow::RcBusMaster rcMaster;
RculEspNow::RcBusMaster::Config input{};
input.sourceProtocol = RculEspNow::SourceProtocol::Ibus;
input.periodMs = 10;
input.callRcBusProcess = false; // la tâche RC de L&S le fait déjà
rcMaster.begin(link, input);

// Après RcBusRx.process() :
rcMaster.tick(millis());
```

Pour un changement à chaud, appeler `setSourceProtocol()`. SBUS et SUMD ont une
lecture automatique des drapeaux disponibles dans les sources actuelles. Pour
un autre protocole, `setSourceState(frameLost, failsafe)` permet au firmware de
transmettre un état que sa version de `RcBusRx` expose différemment.

## Périmètre volontairement limité

La version 0.2.0 transporte toujours seulement quatre messages :

- `CONTROL_SBUS` : trame SBUS virtuelle de 25 octets ;
- `STATUS` : état commun minimal d'une carte ;
- `ACTION` : ordre ponctuel, notamment vers Sound & Smoke ;
- `ACK` : résultat d'une action.

La conversion multiprotocole vers SBUS25 n'ajoute donc pas de paquet. La
bibliothèque ne contient ni RCUL, ni moteur de séquences, ni logique servo,
éclairage ou audio. Light & Servo reste maître du contrôle et des séquences.

## Sécurité fonctionnelle

Un paquet n'est accepté que si sa version, sa longueur, son CRC, son `modelId`,
sa destination et sa source sont valides. Une carte esclave peut en plus exiger
la MAC exacte de son maître.

Le callback ESP-NOW copie uniquement la trame dans une queue statique. Le
décodage et les callbacks applicatifs sont exécutés par `tick()`.

## Sound & Smoke

Le premier contrat prévu pour les séquences distantes réutilise les cinq sons
`FX_ACTION_1` à `FX_ACTION_5` existants. L'ordre radio transporte un numéro
d'action, `PLAY` ou `STOP`, et un nombre de répétitions. La bibliothèque ne
lance jamais directement un son dans le callback radio.

## Ordre de validation

1. Compiler et exécuter les tests de protocole et de conversion SBUS25.
2. Tester `MasterSbus` avec `SlaveSbus` sur deux ESP32.
3. Vérifier la perte du maître et le timeout local.
4. Tester `RemoteSoundReceiver` avec l'adaptateur Sound & Smoke.
5. Intégrer ensuite seulement la bibliothèque dans les firmwares existants.
