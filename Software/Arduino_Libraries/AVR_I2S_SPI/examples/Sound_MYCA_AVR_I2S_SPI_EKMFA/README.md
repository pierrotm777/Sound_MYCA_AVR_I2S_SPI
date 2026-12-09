# Sound_MYCA_AVR_I2S_SPI_EKMFA — 0.4.2g-EKMFA-EXP

Sketch expérimental basé sur le fichier EKMFA fourni et le complément Serial_Cmd.ino / AuxNames.h de la V0.4.2g.
Installer RcNavyEkmfaRx V1.5 fourni par l'utilisateur, avec EKMFA_DEFAULT_DURATIONS actif et EKMFA_RX_DEBUG désactivé. Dépendances RC Navy Rcul et Misclib. Conserver AVR_I2S_SPI 0.4.2, AVR_FatLite 0.1.12 et RculPWMFastRead. RculRxSerialFast n'est plus utilisé.

D0 moteur, D1 volume, D4 EKMFA (ICP1), A0-A3 alarmes. Aucun changement EEPROM du projet. Les valeurs nominales 200/50/50/250 ms sont celles de la bibliothèque; ses corrections internes restent actives. Pas d'accès EEPROM dans process() avec cette configuration.

Fonctions 1 à 8 : 1A, 1D, 2A, 2D, 3A, 3D, 4A, 4D -> fichiers 9_*.WAV à 16_*.WAV dans AUXILIAR (noms FAT 8.3). Une nouvelle commande identique au son actif le stoppe. Une autre commande est mise en attente. Les alarmes prioritaires gardent la priorité. La console ne déclenche aucun son. ENABLE_EKMFA_DEBUG=1 permet de lire le compteur et la dernière fonction avec d (aucune impression durant la lecture).

Tests hôtes : bibliothèque EkmfaRx.cpp fournie, mock Rcul et horloge 20 ms, code ekmfaTick extrait du sketch. 8 commandes, 5 impulsions ignorées, blocage console, fichier absent, interruption moteur, arrêt par répétition, mise en attente, priorité des alarmes. Tests réussis avec ENABLE_ALARMS=0 et 1. Pas de compilation Arduino AVR intégrale, ni mesure Flash, ni validation des timings audio. La boucle de réception ne rajoute pas de failsafe EKMFA spécifique; la gestion moteur existante reste inchangée.
