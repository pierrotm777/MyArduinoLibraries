# Plan de test de 08_FullConsoleTest

Envoyer une seule commande par ligne.

## Aide

```text
HELP
HELP SYSTEM
HELP SERVO
HELP SERVO SRC
HELP SX
HELP TRIG
HELP SSEQ ADD
```

## SYSTEM : variable directe, bool, entier, enum et limites

```text
SYSTEM?
SYSTEM ENABLE=0
SYSTEM CHANNEL=5
SYSTEM MODE=TEST
SYSTEM?
SYSTEM CHANNEL=14
SYSTEM?
```

La valeur 14 doit être refusée et le canal doit rester à 5.

## SERVO : objet indexé et source RCUL

```text
SERVO2 SRC=M3:C7
SERVO2 MIN=900
SERVO2 MAX=2200
SERVO2 INV=1
SERVO2 MODE=CONTINUOUS
SERVO2 SPEED=2.5
SERVO2?
SERVO2 SRC=MSG4/CH8
SERVO2?
SERVO2 MIN=400
SERVO2?
SERVO2 RESET
SERVO2?
```

L'alias doit ressortir sous la forme principale `M4:C8`. MIN=400 doit être
refusé. RESET doit restaurer les valeurs initiales.

## SX : sélecteur simple, enum et plage

```text
SX P3 FX=NEON
SX P3 DEFECT=40
SX P3?
SX PIN3 FX=FLASH
SX P3?
SX P3 DEFECT=120
SX P3?
```

`PIN3` est un alias de `P3`. DEFECT=120 doit être refusé.

## TRIG : sélecteur double et alias

```text
TRIG S2:T3 ENABLE=1
TRIG S2:T3 THR=1700
TRIG S2:T3 HYST=40
TRIG S2:T3?
TRIG SERVO2/TRIG3 THR=1800
TRIG S2:T3?
TRIG S5:T1 THR=1900
```

`SERVO2/TRIG3` désigne le même trigger que `S2:T3`. `S5:T1` doit être refusé.

## SSEQ : paramètres ordinaires et actions brutes

```text
SSEQ2 AUTO=1
SSEQ2 EDGE=BOTH
SSEQ2 SRC=M2:C5
SSEQ2?
SSEQ2 RUN
SSEQ2 ADD WAIT MS 1000
SSEQ2 STOP
```

La commande ADD doit transmettre intégralement `WAIT MS 1000` au callback.

## SERSEQ : listes fixes et atomiques

```text
SERSEQ1 LIST=S1,S2,S3
SERSEQ1?
SERSEQ1 LIST=SERVO2,SERVO4
SERSEQ1?
SERSEQ1 LIST=S1,S9
SERSEQ1?
SERSEQ1 LIST=S1,S1
SERSEQ1?
SERSEQ1 LIST=NONE
SERSEQ1?
```

`S9` et le doublon `S1,S1` doivent être refusés sans modifier la liste
précédente. `NONE` doit vider la liste.

## Commande globale

```text
SAVE
```

La simulation doit répondre `CONFIG SAVED (simulation)` puis `OK`.
