# AVR_FatLite 0.1.11 — profil FAT32 / SDHC contigu

Bibliothèque indépendante en lecture seule pour AVR. Profil spécialisé pour le projet Sound_MYCA_AVR_I2S_SPI V0.4.0 : SDHC, FAT32 (MBR ou volume direct); FAT16, SDSC et exFAT non supportés. L'API `open/read/list/seek/wavInfo` reste disponible; `wavIma8k` est le lecteur compact de la configuration audio. Le lecteur temps réel `AVR_SD_Stream` nécessite des fichiers contigus et n'accède pas à la FAT durant la lecture.

## Exemples Arduino
- `SD_WAV_Check` : contrôle de tous les WAV des dossiers ENGINES et AUXILIAR sur la carte réelle, diagnostic précis, moniteur série 115200 bauds, `t` pour recommencer. Pas de son ni d'écriture sur carte. Utiliser avant de charger le sketch audio.
- `SD_WAV_Test` : test historique de lecture individuelle et alternée sur les WAV VAPEUR/IDL et AUXILIAR/TEST fournis dans SD_TEST.

Brochage Pro Micro : CS SD D9, SCK D15, MOSI D16, MISO D14. D8 réservé CS FRAM, maintenu haut. Masse commune. Alimentation et adaptation de niveaux compatibles avec le lecteur SD (carte nue en 3,3 V). Le MAX98357A peut rester branché sur D2 DATA, D5 LRCLK et D10 BCLK.

Carte recommandée 4 à 8 Go, formatée FAT32 avec SD Card Formatter. Copier ENGINES et AUXILIAR après formatage. Le contrôle de contiguïté est indispensable : le formatage ne la garantit pas. Pour les détails de préparation, le format audio, les limitations et les tests, consulter le README de la bibliothèque AVR_I2S_SPI jointe.

Tests hôte reproductibles dans `tests/` : `python run_host.py`, `python run_sdhc.py`, `python run_check.py`, `python run_all_motors.py CHEMIN_VERS_ENGINES_ADPCM_8kHz_V035c.zip` (depuis tests ou répertoire de la bibliothèque avec chemin adapté). Nécessitent Python 3 et g++. Les résultats ne constituent pas une validation des timings AVR.
