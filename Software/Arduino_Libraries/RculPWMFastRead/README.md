# RculPWMFastRead

Bibliothèque autonome de lecture PWM asynchrone dédiée aux ATmega328P,
ATmega328PB, ATmega2560 et ATmega32U4. Alternative à RculPWMRead avec la
même API applicative Rcul ; aucun changement à RculPWMRead, SoftRcPulseIn,
TinyPinChange ou RcRxSerial. Elle utilise l'interface Rcul de RC Navy,
et reprend les conventions de RculPWMRead fourni par l'utilisateur.

## Remplacement dans un sketch existant

```cpp
#include <RculPWMFastRead.h>
RculPWMFastRead RcPwmInputMotor;
RculPWMFastRead RcPwmInputRcul;
RcRxSerial MyRcRxSerial(&RcPwmInputRcul, RC_RX_SERIAL_NO_FILTER, 0, 0);
```

Retirer les inclusions SoftRcPulseIn, RculPWMRead et TinyPinChange si elles
ne servent plus. Les appels attach(), detach(), available(), isSynchro(),
width_us(), start_us(), timeout(), RculIsSynchro(), RculGetWidth_us(),
RculSetWidth_us(), le constructeur avec inversion, les alias français et
les valeurs par défaut de clients sont conservés. Les huit bits de
synchronisation sont indépendants. attach() retourne 1 ou -1. La première
impulsion incomplète après attach est ignorée. timeout() est calculé depuis
attach ou la dernière impulsion complète, sans rebouclage à 256 ms.

## Broches

Les numéros de broche Arduino sont traduits en registres physiques à attach().
Les INT externes sont prioritaires par rapport aux PCINT. Pro Micro :
D0/PD2 = INT2, D1/PD3 = INT3. Uno : D2 = INT0, D3 = INT1.
Mega 2560 : D2, D3, D18, D19, D20, D21 sont des INT externes.
Les PCINT des quatre MCU sont gérés sur les GPIO exposés par le core.
Sur ATmega32U4 (8 ou 16 MHz), PD4/ICP1 (Pro Micro D4) est aussi accepté.
Une broche sans interruption matérielle est refusée ; sur Mega et 32U4,
toutes les broches Arduino ne disposent pas d'une interruption.
Pour le 328PB, utiliser un core exposant les GPIO supplémentaires (MiniCore).

## Timings

- Entrées INPUT_PULLUP par DDR/PORT, lectures directes PIN.
- Aucun digitalRead(), digitalWrite(), pinMode(), micros(), millis() ou
  attachInterrupt() dans la bibliothèque.
- ISR native dédiée par INT externe, sans liste chaînée ; les seuls parcours
  sont ceux des groupes PCINT partagés par le matériel.
- Timer0 Arduino lu sans modification. Préscaler /64 et compteur
  timer0_overflow_count du core AVR classique requis. Conversion des ticks
  identique à micros() du core Arduino AVR (4 us à 16 MHz, 8 us à 8 MHz).
  Pour les fréquences non standard vérifier la configuration du core ;
  la formule entière Arduino n'est pas exacte à toutes les fréquences.
- Les lectures multioctets et les bits clients sont atomiques. L'état SREG
  initial est restauré, y compris si l'appelant avait déjà masqué les IRQ.
- Comme pour micros(), plusieurs débordements Timer0 pendant une longue
  période sans IRQ ne peuvent pas être reconstruits. Les horodatages
  d'impulsions INT/PCINT restent des instants de service ISR. Sur ICP1,
  la largeur utilise les deux valeurs matérielles ICR1, avec résolution de
  0,5 us à 16 MHz. L’API renvoie des microsecondes entières.

## Coexistence des interruptions — important

Cette version privilégie la vitesse et définit les vecteurs INTn et PCINTn
natifs du MCU. Elle ne peut pas être liée à une autre bibliothèque qui
possède ces mêmes vecteurs (TinyPinChange, SoftwareSerial selon le core,
ou Arduino attachInterrupt/detachInterrupt sur d'autres broches).
Sur ATmega32U4, l’attachement à PD4 réquisitionne exclusivement Timer1
(TIMER1_CAPT_vect) ; ne pas utiliser Servo ou une autre lib Timer1.
Elle ne réquisitionne pas Timer3 ni la gestion USB/I2S.
Les lecteurs doivent rester vivants jusqu'à detach() ; ne pas copier un objet.
Ne pas utiliser les broches réservées à I2S, TWI, UART ou autre périphérique
simultanément pour la lecture RC.

## Exemples

- RculPWMFastReadDemo : lecture d'une entrée PWM.
- RculPWMFastReadRCUL : deux entrées, RcRxSerial et vérification checksum.
  Cet exemple est un diagnostic autonome, pas un callback audio temps réel.

## Capture RCUL sur Pro Micro

D4 (PD4/ICP1) utilise les horodatages matériels Timer1. Le miroir temporaire de l’ISR sur D7 a été retiré ; D7 reste disponible pour le diagnostic audio. La sélection du front suivant doit avoir lieu avant son arrivée.
