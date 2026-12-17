# MiniCli2 0.5.1 — listes et HELP des objets mixtes

Par défaut, chaque commande réussie se termine maintenant par `OK`. Pour L&S :

```cpp
console.response("READY");
```

Pour désactiver explicitement l'accusé de réception :

```cpp
console.responseNone();
```

Pour tester l'ensemble de la bibliothèque avec un seul sketch, ouvrir
`08_FullConsoleTest`. Le plan de commandes se trouve dans `FULL_CONSOLE_TEST.md`.

## Listes fixes

```cpp
struct ServoSequenceCfg {
  FixedList<uint8_t,8> servos;
};

IndexSelectorCodec servoItem("S",1,4);
servoItem.alias("SERVO");
SelectorListCodec<8> servoList(servoItem);

serseq.bindCustom("LIST",servoSequences,&ServoSequenceCfg::servos,servoList);
```

Commandes acceptées :

```text
SERSEQ1 LIST=S1,S2,S3
SERSEQ1 LIST=SERVO1,SERVO3
SERSEQ1 LIST=NONE
SERSEQ1?
```

La liste n'est remplacée que si tous les éléments sont valides.

MiniCli2 conserve le parseur utilisé par Mini L&S et ajoute une API déclarative
typée. Le but est de décrire la console sans écrire un setter et une query pour
chaque paramètre ordinaire.

## Exemple SERVO

```cpp
struct ServoCfg { uint16_t minUs=1000,maxUs=2000; bool invert=false; uint8_t mode=0; };
ServoCfg servos[4];
const MiniCliSchema::Choice modes[]={{"NORMAL",0},{"CONTINUOUS",1}};

auto servo=console.indexedObject("SERVO",1,4);
servo.topic("Configuration des servos");
servo.bind("MIN",servos,&ServoCfg::minUs).range(500,2500).unit("us");
servo.bind("MAX",servos,&ServoCfg::maxUs).range(500,2500);
servo.bind("INV",servos,&ServoCfg::invert);
servo.bindEnum("MODE",servos,&ServoCfg::mode,modes,2);
servo.action("RESET",resetServo);
servo.describe("RESET","Retablit les valeurs par defaut")
     .example("RESET","SERVO2 RESET");
```

Commandes obtenues :

```text
SERVO2 MIN=1250
SERVO2 INV=1
SERVO2 MODE=CONTINUOUS
SERVO2 RESET
SERVO2?
```

La query est générée automatiquement, avec une ligne par paramètre.

## Aide par rubriques

Après `console.helpCommand()`, les commandes suivantes sont disponibles :

```text
HELP
HELP SERVO
HELP SERVO MIN
HELP SERVO RESET
```

`HELP` liste les rubriques et leur résumé. `HELP SERVO` liste uniquement les
commandes SERVO. Le troisième niveau donne la syntaxe, la plage, les valeurs
enum et l'exemple du champ demandé.

Pour une action complexe :

```cpp
sseq.rawAction("ADD",parseSseqAdd);
sseq.describe("ADD","Ajoute une etape a la sequence")
    .usage("ADD","ADD <ACT|WAIT|RUN|RAMP|LOOP> ...")
    .example("ADD","SSEQ1 ADD WAIT MS 1000");
```

## Fonctions disponibles

- `object()` et `indexedObject()` ;
- `bind()` pour bool, entiers signés/non signés et float ;
- variable directe ou membre d'un tableau de structures ;
- `bindEnum()` avec saisie et affichage par nom ;
- `bindSelected()` et `bindSelectedEnum()` pour `SX P1` ;
- `.range()`, `.decimals()`, `.unit()` et `.help()` ;
- query automatique dès qu'un binding est déclaré ;
- `helpCommand()` pour produire HELP depuis les mêmes métadonnées ;
- `param()` pour un callback métier ;
- `paramSelected()` / `actionSelected()` pour un callback recevant directement l’index du sélecteur (`SX P3` -> index 2), sans fonction adaptatrice ;
- `action()` et `rawAction()` pour RESET, RUN ou `SSEQ ADD ...` ;
- `selector()` pour `TRIG S1:T2` ou `SX P1` ;
- sous-objets, champs indexés et multi-KV explicite conservés ;
- aucune allocation dynamique.

## Sélecteur SX

```cpp
uint8_t sxFx[16];
const MiniCliSchema::Choice effects[]={{"OFF",0},{"NEON",1},{"FLASH",2}};
auto sx=console.object("SX");
sx.topic("Sorties et effets lumineux");
sx.selector(parsePin).selectorSyntax("P<n>");
sx.bindSelectedEnum("FX",sxFx,effects,3);
```

Cela accepte `SX P3 FX=NEON`.

## Source RCUL configurable

```cpp
PairNotation sourceNames("M",1,6,"C",1,16,":");
sourceNames.alias("MSG","CH","/");
RculSourceCodec sourceCodec(sourceNames,"NONE");

servo.bindCustom("SRC",servos,&ServoCfg::source,sourceCodec);
```

Les deux commandes sont acceptées :

```text
SERVO2 SRC=M3:C7
SERVO2 SRC=MSG3/CH7
```

La query utilise toujours la notation principale : `SERVO2 SRC=M3:C7`.

## Sélecteur TRIG configurable

```cpp
PairNotation triggerNames("S",1,4,"T",1,4,":");
triggerNames.alias("SERVO","TRIG","/");
PairSelectorCodec triggerSelector(triggerNames);

auto trig=console.indexedObject("TRIG",1,16);
trig.selector(triggerSelector);
trig.bind("THR",triggers,&TriggerCfg::threshold).range(500,2500);
```

Les syntaxes suivantes désignent le même déclencheur :

```text
TRIG S2:T3 THR=1700
TRIG SERVO2/TRIG3 THR=1700
```

Le stockage interne reste un tableau linéaire. La nomenclature peut évoluer
sans modifier le module TRIG.

## Fonctions restant en callback

```cpp
servo.param("SRC",setServoSource);   // source RCUL spécialisée
sseq.rawAction("ADD",parseSseqAdd);  // mini-langage de séquence
sseq.action("RUN",runSequence);
```

Cette séparation permet de migrer L&S progressivement sans refaire ses moteurs.

## Compatibilité et test

Les anciens `Field`, `ObjectSpec`, callbacks et queries restent acceptés. Une
console peut mélanger objets historiques et objets MiniCli2.

Installer le ZIP, ouvrir `04_AutoServo`, `06_RculSource` ou `07_TrigSelector`,
compiler et téléverser. Dans le
moniteur série à 115200 bauds, essayer `HELP`, `HELP SERVO`, `HELP SERVO MIN`,
`SERVO2 MIN=1250`, `SERVO2 MODE=CONTINUOUS`, puis `SERVO2?`.

Dans L&S, l'ancien traitement de `HELP ...` présent dans `preDispatch` devra
être désactivé uniquement au moment de la migration vers ce générateur, sinon
il interceptera la commande avant MiniCli2.

La bibliothèque a été compilée et testée fonctionnellement sur hôte en C++11.
La compilation du firmware L&S complet devra être vérifiée dans son environnement
Arduino, avec sa carte et ses autres bibliothèques.


## Grammaire commune recommandee (v0.6)

MiniCli2 0.6 privilegie quatre formes simples :

```text
OBJ PARAM=VALUE
OBJn PARAM=VALUE
OBJ SELECTEUR PARAM=VALUE
OBJn ACTION [arguments]
```

Queries :

```text
SERVO2?        # une instance
SERVO?         # toutes les instances si .queryAll()
SX P3?         # un selecteur
SX?            # tous les selecteurs si .queryAll(16)
TRIG S2:T3?    # un selecteur compose
```

Exemple de declaration :

```cpp
auto servo = console.indexedObject("SERVO",1,4);
servo.query(queryServo).queryAll();

auto sx = console.object("SX");
sx.selector(pinSelector).query(querySxPin).queryAll(16);
sx.paramSelected("FX", setFx);
sx.actionSelected("TOGGLE", togglePin);
```

Le but est de garder les firmwares declaratifs. `rawAction()` est reserve aux syntaxes reellement metier qui ne se reduisent pas proprement a `PARAM=VALUE`.

## Choisir entre `bind()`, `param()`, `action()` et `rawAction()`

MiniCli2 n'impose pas que toutes les commandes modifient directement une variable.
Le choix depend de ce que la commande doit reellement faire dans le firmware :

- `bind()` : la commande ne fait qu'ecrire une valeur de configuration. MiniCli2 ecrit directement dans la variable liee.
- `param()` : la commande recoit une valeur, mais cette valeur doit aussi declencher du traitement metier (reconfiguration materielle, rechargement audio, recalcul, etc.). MiniCli2 appelle alors le callback fourni par le firmware.
- `action()` : la commande est un ordre immediat sans valeur de configuration a affecter, par exemple `START`, `STOP`, `RESET` ou `PLAY`.
- `rawAction()` : a reserver aux rares commandes dont les arguments forment un mini-langage, par exemple `SSEQ1 ADD WAIT MS 1000`.

Exemple conceptuel :

```cpp
// Ecriture directe : AUDIO VOLUME=80 modifie directement volume.
audio.bind("VOLUME", &volume).range(0, 100);

// Traitement metier : AUDIO ENGINE=STEAM appelle setEngine().
audio.param("ENGINE", setEngine);

// Ordre immediat : AUDIO START appelle startEngine().
audio.action("START", startEngine);
```

Voir `examples/09_BindVsCallback` pour un sketch autonome montrant les trois cas cote a cote.
Lors d'une migration d'un firmware existant, un setter/callback qui ne fait qu'affecter une valeur peut souvent devenir un `bind()`. En revanche, une fonction qui effectue un vrai traitement doit rester une fonction appelee par MiniCli2.
# Sources directement bindables (0.6.9)

`RculSourceCodec` sert aux champs `M#:C# | NONE` lorsque la configuration
utilise `RculSource`. `MiniCliSourceCodec` sert aux champs qui acceptent
plusieurs familles de source, dans `MiniCliSourceValue` (64 octets). Chaque
instance reçoit le masque des familles acceptées et, si nécessaire, les
abréviations d'expression autorisées. `MiniCliSources` fournit aussi le
parseur typé pour les firmwares qui ont un format existant à conserver.

Exemples :

```cpp
MiniCliSourceValue src;
MiniCliSourceCodec servoSource(MiniCliSources::F_NONE | MiniCliSources::F_RCUL |
                               MiniCliSources::F_SBUS | MiniCliSources::F_EXPR,
                               true); // expressions avec operateurs
servo.bindCustom("SRC", &src, servoSource);
```
# Route SX compacte (0.6.10)

Pour les sorties qui acceptent seulement `NONE`, `M#:C#` ou `TRIG#:S#`,
`MiniCliRouteValue` (3 octets) avec `MiniCliRouteCodec` évite de réserver
64 octets pour une expression qui n'est pas autorisée. `MiniCliSourceValue`
reste destiné aux champs qui autorisent `EXPR:...`.
# Commandes globales à arguments (0.6.11)

Le schéma expose maintenant `commandArgs("TUTO", callback, userData)`.
Le callback `bool (*)(void* userData, const char* args, Stream& out)` reçoit
les arguments après le nom de la commande. Une commande reconnue doit
retourner `true`, même si elle affiche elle-même un message de sujet inconnu.
