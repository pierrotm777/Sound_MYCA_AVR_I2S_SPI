# Sound_MYCA_AVR_I2S_SPI V0.4.0 — FAT32 / SDHC / fichiers contigus

Version expérimentale dérivée de V0.3.9b, validée par Pierre (28028 octets Flash, 1609 SRAM). Conserver son archive intacte, et la branche AVR_I2S I2C séparée.

## Installation
Remplacer les dossiers AVR_I2S_SPI (0.4.0) et AVR_FatLite (0.1.11), puis ouvrir le nouvel exemple `Sound_MYCA_AVR_I2S_SPI`. Garder RculPWMFastRead 1.1.0, RculRxSerialFast 1.0.1 et RcNavyRcul. EEPROM et câblage inchangés. Le code I2S .cpp et les routines USB restent identiques à 0.3.9b. L'assemblage AVR complet n'a pas été effectué ici.

## Carte SD
- Cartes SDHC 4 à 8 Go recommandées pour ce projet, FAT32 (SD Card Formatter). FAT16, SDSC et exFAT non pris en charge dans cette version spécialisée.
- Sauvegarder la carte sur PC avant formatage. Formatage rapide, puis copie des dossiers en une opération, idéalement séquentielle. Éjecter proprement. Une copie après formatage favorise la contiguïté sans la garantir.
- WAV contigus obligatoires dans le lecteur temps réel : la FAT vérifie les liens de clusters avant lecture. Un WAV fragmenté est refusé. `d` indique `SD FRAGMENTED` si cette erreur a été rencontrée lors de la préparation. Vérifier la carte avec l'exemple ci-dessous. WinContig peut également servir à analyser les fichiers; éviter les défragmentations répétées.
- Dossiers `/ENGINES/NOM/STA.WAV`, `IDL.WAV`, `STP.WAV`; NOM 1 à 8 caractères A-Z, 0-9, tiret ou underscore. `/AUXILIAR/9_BRUME.WAV` à `16_SON.WAV` : préfixe 9 à 16, un fichier par bouton, nom FAT 8.3. Les noms affichés sont les noms courts FAT, pas les noms longs Windows.
- Format audio inchangé : IMA ADPCM WAV format 17, mono 8000 Hz, 4 bits, blocs 1024 octets / 2041 échantillons, chunk fact obligatoire, 65535 échantillons au maximum (8,19 s). Les musiques de 5 min sont une évolution ultérieure, non supportée ici.

## Optimisations
- FAT32 seul (partition MBR ou volume direct), calcul de cluster par décalage. SDHC (adressage par secteur) uniquement. Le SPI Arduino reste utilisé à l'initialisation et le SPI matériel pendant la lecture.
- Suppression du tableau des 48 plages de secteurs, remplacé par trois descripteurs contigus STA/IDL/STP, réutilisés pour l'auxiliaire. Tampon audio 256 octets et cache FAT 512 octets conservés. Compteurs de remplissage/secteurs réservés aux tests PC.
- Gain statique estimé environ 238 octets sur AVR, à vérifier avec la compilation. Gain Flash non mesuré. Les commandes `m`, `a`, `d`, volumes et mode plane/boat restent. Pas de mixage; priorité auxiliaire et arrêt par nouvelle activation du même bouton comme en 0.3.9b.

## Contrôle de tous les WAV (sans coût Flash dans le firmware audio)
1. Installer AVR_FatLite 0.1.11 et ouvrir `Fichier > Exemples > AVR_FatLite > SD_WAV_Check`.
2. Compiler/téléverser sur le même Pro Micro, câblage inchangé. Moniteur série 115200. Le contrôle démarre automatiquement, `t` relance le test. Aucune écriture sur la SD, aucun son.
3. Le programme contrôle tous les WAV directement dans les sous-dossiers de ENGINES et dans AUXILIAR, les phases manquantes, les noms et doublons de boutons. Les WAV supplémentaires (SLW par exemple) sont signalés WARN non utilisés et tout de même vérifiés. Les autres dossiers ne sont pas examinés.
4. Il utilise le vrai `wavIma8k`, la vérification de contiguïté de FatLite et relit tous les octets du chunk data. Un diagnostic supplémentaire distingue format, fréquence, canaux, résolution, blocs, fact, durée, taille RIFF/data, erreurs FAT et index ADPCM invalide. Ce test ne décode pas les échantillons et ne contrôle pas les timings I2S ni le CRC SD; il ne garantit pas la qualité auditive. Les erreurs de nom et les contrôles des données sont indépendants : un fichier peut afficher ERR pour son nom et OK samples pour ses données. Le total ERR compte les problèmes signalés et non des fichiers uniques.
5. Corriger les erreurs indiquées, tester de nouveau, puis recharger `Sound_MYCA_AVR_I2S_SPI` pour revenir au fonctionnement audio. L'exemple de diagnostic est indépendant et n'est pas lié au programme audio.

## Validation sur PC et essais matériels
- Voir `AVR_FatLite/tests/RESULTATS_V040_*.txt`. FAT32 avec/sans MBR, clusters 1 et 64 secteurs, rejet FAT16/fragmentation, initialisation SDHC simulée et rejet SDSC. Les 16 moteurs convertis testés sur deux volumes FAT32, deux cycles chacun. Test de logique RCUL priorité auxiliaire. Contrôle WAV testé avec cartes synthétiques contenant des erreurs volontaires.
- Ces tests ne mesurent pas la taille du binaire Arduino ni les timings physiques. Sur le montage : vérifier la compilation, les volumes, STA/IDL/STP, le changement de moteur, SW9..16 avec le moteur actif et le deuxième front montant d'arrêt auxiliaire. Comparer Flash/SRAM à V0.3.9b. Le décodeur audio n'a pas été modifié; la qualité sonore reste à valider.
