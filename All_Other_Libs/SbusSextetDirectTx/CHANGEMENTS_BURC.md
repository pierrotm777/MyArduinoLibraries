# Export de compatibilité BURC 2.6.1

Conserve setFrameHook/setParallelSymbol pour les voies Sextet parallèles. Retire toute référence à SextetModel/sx::model. Ajoute setOutputHooks(begin,frame,ready) pour une sortie alternative ; le sketch configure le PPM, la bibliothèque ne lit jamais le JSON. Sans hooks : fonctionnement SBUS normal.

La version 1.0.0 du fichier library.properties identifie cet export de compatibilité, pas une version officielle amont. Les versions installées avaient été fournies sans library.properties. Les noms de dossier sont conservés pour les mises à jour.
