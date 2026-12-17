# MiniCli2 v0.6.11 (global commands with arguments)

- `MiniCliSchema::commandArgs(name, callback, userData)` exposes the existing
  `MiniCli::GlobalCmd::FnArgs` dispatch through the schema builder. HELP and
  existing global commands are unchanged.

# MiniCli2 v0.6.10 (compact SX routing)

- `MiniCliRouteValue` (3 octets) et `MiniCliRouteCodec` pour binder directement
  `NONE`, `M#:C#` ou `TRIG#:S#` sans réserver de place pour les expressions.

# MiniCli2 v0.6.9 (prototype direct bindings)

- `MiniCliSourceValue` (64 octets) et `MiniCliSourceCodec` pour lier
  directement les sources RCUL, SBUS, LIM, TRIG, CONST ou expression.
- Le codec limite les formes autorisées selon le champ, efface les champs
  inutilisés et refuse sans modifier la configuration les textes trop longs.

# MiniCli2 v0.6.8 (candidate Mini L&S)

- `MiniCliSources` analyses RCUL `M#:C#`, `SBUS:#`, `LIM:#`,
  `TRIG#:S#`, `CONST:#`, `NONE` et `EXPR:...` avec limites et formes
  autorisées par objet. Les abréviations d'expression et `OFF` sont optionnelles.
- `MiniCliRculPairCodec<T>` lie les couples RCUL compacts aux structures
  persistantes existantes sans modifier leur représentation.
- Ajouts uniquement : les bindings et codecs MiniCli2 0.6.7 restent disponibles.

# MiniCli2 v0.6.7
- Add `09_BindVsCallback`, a focused example explaining when MiniCli2 writes a variable directly with `bind()`, when to use `param()` for a value requiring business processing, and when to use `action()` for an immediate command.
- Add the same architectural rule to README so migration of callback-heavy firmwares such as Sound & Smoke does not imply converting every command to direct binding.
- Renumber following examples to 10..13. No parser or grammar change.

# MiniCli2 v0.6.6
- Reorganise `examples/` as a progressive learning path with 12 focused examples.
- Add simple examples for typed bindings, indexed objects, `queryAll()`, enums, text, selectors, selected bindings, actions, HELP and `RculSourceCodec`.
- Add the autonomous Mini L&S v0.4.3 bench as `12_CompleteExample`.
- No parser or grammar change.

# MiniCli2 v0.6.5
- Add built-in fixed-capacity `MiniCliText<N>` and `MiniCliTextCodec<N>` (no dynamic allocation).
- Add declarative `bindText()` and `bindSelectedText()` helpers.
- Fix selector `queryAll()` prelude printing the object name when no global binding exists (`TRIGTRIG`).
- No grammar/parser change.

# 0.6.4
- Fix compilation regression in 0.6.3: declare queryAllPrelude() and printObjectGlobals() in MiniCliSchema.
- Keeps selector QUERY separation: global object bindings appear once in OBJ?, never in OBJ selector?.

## 0.6.3

- QUERY des objets a selecteur : les bindings globaux ne sont plus affiches comme `=?` dans `OBJ SELECTEUR?`.
- `OBJ?` affiche les bindings globaux une seule fois, puis les valeurs de chaque selecteur.

# Changelog

## 0.6.2
- QUERY automatique compacte : plusieurs `FIELD=value` par ligne.
- Retour a la ligne automatique a 92 caracteres avec indentation sous les parametres.
- Les unites sont collees aux valeurs dans les QUERY (`1500us`, `180deg/s`).
- Aucun buffer dynamique et aucune connaissance des objets applicatifs dans le moteur.
- Les queries personnalisees restent disponibles lorsqu’un firmware en a reellement besoin.

## 0.6.1

- Ajout de `bindSelected(name, items, &Type::member)` pour les objets a selecteur.
- Ajout de `bindSelectedEnum(...)` sur membre de structure.
- Ajout de `bindSelectedCustom(...)` sur membre de structure.
- Ces API reutilisent le moteur de binding existant : validation, range, enum, codec, HELP et query automatiques.
- Objectif : supprimer les callbacks repetitifs `sxInv`, `sxMode`, `sxFx`, `sxFxOn`, etc.
- Aucun changement de grammaire ni du parser.


## 0.6.0

Version orientee vers une grammaire RCUL commune et declarative.

- Ajout de `queryAll()` pour les objets indexes : `SERVO?` peut interroger toutes les instances.
- Ajout de `queryAll(count)` pour les objets a selecteur : `SX?` peut interroger P1..Pn sans `preDispatch`.
- Conservation des queries unitaires : `SERVO2?`, `SX P3?`, `TRIG S2:T3?`.
- `paramSelected()` transmet directement l'index du selecteur au callback.
- `actionSelected()` possede maintenant une signature native sans fausse valeur : `SX P3 TOGGLE`.
- L'ancienne signature `actionSelected(..., SelectedCallbackFn)` reste acceptee pour faciliter les migrations 0.5.x.
- `rawAction()` reste l'echappatoire volontaire pour les mini-langages metier (`SSEQ1 ADD ...`).
- Aucun changement impose a la grammaire applicative : les firmwares pourront etre harmonises progressivement.

# Historique

## 0.5.2

- ajout de `paramSelected()` : le callback recoit directement `ctx.objIdx0` sans adaptateur intermediaire ;
- ajout de `actionSelected()` pour les actions portant sur un objet selectionne ;
- aucune modification de la grammaire ni du moteur de parsing ;
- compatibilite source conservee avec les declarations 0.5.1.

## 0.5.1

- correction du HELP des objets mixtes ;
- un champ global lie directement ne recoit plus le selecteur des champs selectionnes ;
- exemple : `SX ENABLE=<value>` est distingue de `SX P<1..16> FX=<value>`.

## 0.5.0

- `FixedList<T,N>` sans allocation dynamique ;
- `SelectorListCodec<N>` réutilisant un sélecteur et ses alias ;
- parsing atomique : aucune modification partielle après erreur ;
- refus configurable des doublons et nombre minimal d'éléments ;
- capacité maximale et valeur vide `NONE` ;
- QUERY et HELP automatiques des listes ;
- ajout de `SERSEQ LIST=S1,S2,S3` au test complet ;
- plages affichées sans décimales inutiles.

## 0.4.2

- exemple unique `08_FullConsoleTest` couvrant les fonctions principales ;
- nouveau `IndexSelectorCodec` pour `SX P1` avec alias comme `PIN1` ;
- QUERY des objets sélectionnés restitue maintenant le sélecteur principal ;
- HELP documente la nomenclature principale et tous ses alias ;
- tests réunis pour SYSTEM, SERVO, RCUL, SX, TRIG, SSEQ, SAVE et HELP.

## 0.4.1

- réponse `OK` automatique après chaque commande réussie ;
- aucune réponse OK après une commande en erreur ;
- `response("READY")` pour reprendre la réponse historique de L&S ;
- `responseNone()` pour une console volontairement silencieuse ;
- ancien callback `onOk()` toujours compatible.

## 0.4.0

- `PairNotation` configurable avec une notation principale et quatre alias ;
- type canonique `RculSource` et codec pour `M1:C1` ;
- valeur spéciale configurable, par défaut `NONE` ;
- `bindCustom()` pour ajouter ultérieurement d'autres types métier ;
- `PairSelectorCodec` pour `TRIG S1:T2` ;
- QUERY et HELP utilisent automatiquement la notation principale ;
- les alias restent acceptés sans modifier les modules métier.

## 0.3.0

- aide organisée comme L&S : `HELP`, `HELP SERVO`, `HELP SERVO MIN` ;
- résumé de rubrique avec `topic()` ;
- documentation des actions avec `describe()`, `usage()` et `example()` ;
- affichage de la syntaxe des sélecteurs avec `selectorSyntax()` ;
- commandes globales avec arguments ajoutées au moteur sans casser les anciennes.

## 0.2.0

- bindings directs sur variables et tableaux de structures ;
- bool, uint8/16/32, int8/16/32 et float ;
- limites natives et plages personnalisées ;
- énumérations nommées ;
- tableaux pilotés par sélecteur (`SX P1`) ;
- query et HELP automatiques ;
- compatibilité source C++11 des anciennes déclarations ;
- callbacks, actions brutes, sous-objets, selectors et multi-KV conservés ;
- aucune allocation dynamique.

## 0.1.0

- façade initiale de déclaration des objets et champs.
