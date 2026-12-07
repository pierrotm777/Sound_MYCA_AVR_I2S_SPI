# RculRxSerialFast

Adaptation indépendante de RcRxSerial (RC Navy / P. Loussouarn, http://p.loussouarn.free.fr). Les crédits d’origine sont conservés dans les sources. L’archive originale fournie ne comporte pas de fichier de licence explicite : vérifier les droits avant toute redistribution publique.

## Utilisation

Installer le ZIP comme bibliothèque Arduino. Conserver la bibliothèque Rcul (Rcul.h) et la source d’impulsions habituelle. Remplacer `#include <RcRxSerial.h>` par `#include <RculRxSerialFast.h>`, puis le type `RcRxSerial` par `RculRxSerialFast`, y compris dans les appels statiques. Conserver le nom des objets, arguments, méthodes et constantes RC_RX_SERIAL_*. Ne pas inclure les deux en-têtes dans la même unité de compilation : ils exposent les mêmes types et constantes historiques.

```cpp
#include <RculPWMFastRead.h> // Exemple AVR, non requis par le décodeur
#include <RculRxSerialFast.h>
RculPWMFastRead RcPwmInputRcul;
RculRxSerialFast MyRcRxSerial(&RcPwmInputRcul, RC_RX_SERIAL_NO_FILTER, 0, 0);
// Dans le code existant :
// RxMsgAttr = MyRcRxSerial.msgAvailable((char *)RxMsg, sizeof(RxMsg));
// RculRxSerialFast::msgChecksumIsValid((char *)RxMsg, RxMsgAttr);
```

Aucune méthode publique ajoutée ou supprimée. Même interface Rcul, mêmes filtres, même traitement de R/I, même assemblage des messages, même checksum. Comme dans la bibliothèque d’origine, passer uniquement une trame suffisamment longue pour contenir un checksum (au moins un octet complet) à `msgChecksumIsValid()`.

## Optimisation

La classification des impulsions de 996 à 2004 µs utilise des comparaisons et soustractions bornées, sans boucle, division, ni lecture PROGMEM. Les limites inclusives partagées sont affectées au symbole inférieur, exactement comme dans l’original. Les symboles R/I prennent un chemin court.

## Compromis SRAM / vitesse

Sur ATmega328P, ATmega328PB, ATmega2560 et ATmega32U4, les huit champs de RxNibbleSt_t deviennent des octets indépendants (3 vers 8 octets sur AVR, soit +5 octets par instance). La classification est intégrée directement et le chemin de validation évite les accès répétés à l’état. Le compteur conserve son débordement modulo 8 et le filtre reste limité à 2 bits. Sur ATtiny et toutes les autres architectures, la structure compacte et le chemin de traitement V1.0.0 restent inchangés. Aucun nouvel appel public ni configuration utilisateur.

## Portabilité

Arduino et Rcul.h sont les seules dépendances du décodeur. Architectures visées : AVR ATmega et ATtiny, ESP32/C3/S3, Teensy, RP2040. STM32 non testé avec RCUL ; aucune validation matérielle annoncée. La source d’impulsions doit elle-même être compatible avec la carte. RculPWMFastRead reste spécifique aux quatre ATmega pris en charge par cette autre bibliothèque.

## Vérifications

Comparaison C++ sur PC : 65 536 largeurs d’impulsion et 1 600 000 appels simulés (filtres 0 à 3, modes octet et message), 13 442 attributs de messages comparés, checksums pairs et impairs. Résultats identiques à l’original pour les cas testés. V1.0.1 : tests comparatifs sur PC réussis pour les branches des quatre ATmega, ATtiny85 et la branche générique, plus des séries longues et filtres 0 à 255 pour les branches ATmega32U4 et ATtiny85. Aucun test de compilation sur cœur Arduino ni mesure de temps sur le matériel n’a été réalisé. Exemple de démonstration adapté de l’exemple original (dépendances RC Navy nécessaires).

