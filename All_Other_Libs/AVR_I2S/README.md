> V0.3.1 : utiliser le nouvel exemple Sound_MYCA_AVR_I2S_SD avec AVR_FatLite V0.1.1 pour tester le WAV IDL depuis SD. Voir TEST_SD_IDL.md à la racine du paquet.

> **V0.3.0 expérimentale : DATA D2, IDL Flash seul.** Voir le fichier `TEST_D2.md` à la racine de l’archive avant installation. La documentation historique ci-dessous correspond au mode D16/I2C.

# AVR_I2S

Bibliothèque I2S pour AVR classiques à 16 MHz, avec horloges matérielles et émission logicielle. Le projet Sound_MYCA_AVR_I2S exploite le décodage IMA ADPCM, le mixage moteur/auxiliaire et la lecture TWI non bloquante des FRAM sur ATmega32U4.

Le README principal du projet décrit le montage, les bibliothèques associées et les réglages. Le sketch principal se trouve dans `examples/Sound_MYCA_AVR_I2S`.

| Carte | BCLK | LRCLK | DATA |
| --- | --- | --- | --- |
| Pro Micro (ATmega32U4) | D10 | D5 | D16 |
| ATmega328P / 328PB | D9 | D11 | D12 |
| Mega 2560 | D11 | D5 | D12 |

Le diagnostic temporel du mixeur est activable via `AVR_I2S_TIMING_DEBUG` dans `src/AVR_I2S.h` ; D7 est utilisé uniquement sur ATmega32U4. Les deux optimisations `AVR_I2S_MIX_FAST_DECODE` et `AVR_I2S_MIX_EXTRA_LEFT` sont activées par défaut. Les autres exemples sont conservés pour des tests indépendants, non validés comme applications de production.


### Variante 0.2.27
`AVR_I2S_MOTOR_PRECISE_GAIN 1` améliore expérimentalement l’arrondi du gain moteur à partir du prédicteur ADPCM 16 bits, avec sortie I2S inchangée sur 8 bits. `0` restaure le calcul 0.2.25. Le sketch associé ajoute le réglage progressif du volume sur D1. Validation matérielle et Flash à effectuer.
