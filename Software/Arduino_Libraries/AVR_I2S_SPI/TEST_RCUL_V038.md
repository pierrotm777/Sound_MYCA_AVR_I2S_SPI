# Sketch V0.3.8-RCUL — test de réception

Les fichiers `src/` de AVR_I2S_SPI V0.3.7 et AVR_FatLite V0.1.9 sont inchangés.
Installer cet exemple ou remplacer les deux .ino de l'exemple existant.
RculPWMFastRead V1.1.0, RculRxSerialFast V1.0.1 et RcNavyRcul doivent être installées.
RCUL sur D4 (ICP1), D0 moteur, D1 volume. Pas de lecture auxiliaire ni de mixage.

`d` en console : `RCUL:` nombre de trames SW16 valides (16 bits, débordement naturel);
`SW9-16 HEX: état/événements` affiche en hexadécimal l'état courant et les fronts montants
cumulés depuis le dernier `d` (ou le démarrage). Le second masque est effacé après affichage.
SW9=01, SW10=02, SW11=04, SW12=08, SW13=10, SW14=20, SW15=40, SW16=80.
Tester les boutons avant, pendant et après lecture moteur. Vérifier qualité, arrêt, volume et mémoire.

Test hôte de la fonction rculTick avec trames simulées: huit boutons, relâchement,
boutons simultanés, longueur et checksum invalides: PASS. Pas de compilation Arduino complète
ni mesure des temps sur AVR dans cet environnement.

Convention prévue pour la future lecture auxiliaire: `/AUXILIAR/9_BRUME.WAV`,
`/AUXILIAR/10_MOUET.WAV`, etc. Le numéro 9..16 est le numéro SW, suffixe descriptif,
nom de base de huit caractères au maximum. Cette résolution de noms et la lecture
auxiliaire ne sont pas encore implémentées dans ce test.
