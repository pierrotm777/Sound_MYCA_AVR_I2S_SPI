GENERATEUR AUXILIAIRES SD V2.1.0
Compatible AVR_I2S_SPI V0.3.9b et V0.4.0 / AVR_FatLite V0.1.10 et V0.1.11
====================================================

INSTALLATION WINDOWS
1. Décompresser l'archive dans un dossier de ton choix.
2. Lancer Lancer.bat. Python 3 avec Tcl/Tk est requis.
   Le lanceur utilise py -3 (ou python), et installe numpy, scipy,
   soundfile avec pip si nécessaire (Internet au premier lancement).

UTILISATION
1. Choisir les WAV à associer à SW9 ... SW16. Les lignes vides sont ignorées.
2. Nom libre : généré à partir du nom source, modifiable. Le programme
   supprime les caractères non compatibles, les accents et raccourcit le nom.
   Le numéro reste celui du bouton (9_BRUME.WAV, 10_MOUET.WAV, etc.).
   FAT 8.3 : 6 caractères libres pour SW9, 5 pour SW10 à SW16.
3. Normaliser (90 % de la crête) si souhaité ; gain 100 % = pas de changement
   supplémentaire. La normalisation n'est pas une égalisation perceptuelle.
   Début/Fin en secondes (virgule ou point). Fin=0 : fin du fichier.
   Les sources stéréo/multicanal sont moyennées en mono.
   Vitesse % : réglage indépendant par bouton, entier de 50 à 100.
   100 % (défaut) = conversion identique à V2.0 ; 80 % = fréquences
   abaissées de 20 % et durée multipliée par 1,25. Début/Fin s'appliquent
   au fichier source, avant ralentissement. Le fichier source reste intact.
   Exemple : mouette et dauphin à 80 %, brume et klaxon à 100 %.
   Bouton Écouter : préécoute du WAV ADPCM décodé en PCM 16 bits à 8 kHz
   avec les réglages de la ligne. Le son n'est pas celui de l'original,
   mais ne simule pas la sortie I2S 8 bits du Pro Micro ni son volume.
   Lecture intégrée sous Windows via winsound ; aucune dépendance nouvelle.
   Arrêter écoute : interrompt la préécoute. Les fichiers temporaires sont
   supprimés à l'arrêt, à la prochaine écoute ou à la fermeture.
4. Analyser : durée, nom final, taille, crête décodée et nombre d'échantillons
   écrêtés avant encodage. Aucun fichier écrit.
5. Générer les WAV SD : choisir la racine de la carte SD ou un dossier de
   préparation. Le sous-dossier AUXILIAR est créé automatiquement. Si le
   dossier choisi est déjà AUXILIAR, il est utilisé directement.
   En cas de WAV existants pour un bouton exporté, une confirmation est
   demandée : les anciens noms de ce bouton sont remplacés pour éviter les
   doublons. Les autres boutons et le dossier ENGINES ne sont pas modifiés.
   Le programme refuse d'écraser un fichier source sélectionné.
   En cas d'erreur d'écriture, les fichiers déjà exportés peuvent être présents.
6. Si export dans un dossier de préparation : copier les WAV dans AUXILIAR
   sur la carte SD, sans laisser deux fichiers avec le même préfixe numérique.
   Ne pas copier ce programme Python sur la SD.
   Avec la V0.4.0, les WAV doivent être contigus. Préférer une carte SDHC
   (8 Go maximum recommandés) formatée FAT32 avec SD Card Formatter,
   puis copier ENGINES et AUXILIAR en une opération séquentielle.
   Après tout remplacement, contrôler les WAV avec SD_WAV_Check. La copie
   après formatage réduit fortement la fragmentation sans la garantir.
7. Éjecter la SD proprement ; couper l'alimentation avant de la remettre.
   Sur le Pro Micro, la commande a affiche les auxiliaires reconnus.

FORMAT DE SORTIE
RIFF/WAVE IMA ADPCM 0x0011 ; mono ; 8 000 Hz ; 4 bits ; blocs 1 024 octets ;
2 041 échantillons par bloc. Fact contient le nombre exact d'échantillons
utiles ; le dernier bloc est complété sans allonger la durée logique.
Limite du firmware actuel : 65 535 échantillons par fichier (8,191875 s
à 8 kHz), après application de la vitesse. Le générateur ne tronque pas
automatiquement : régler Fin ou augmenter la vitesse.
La durée réelle de lecture dépend de l'horloge audio du firmware.

Pas de FRAM_Sounds.bin, pas de FramSounds.h, pas de recompilation Arduino.
Le générateur FRAM d'origine reste indépendant et inchangé.

Vérification locale : python test_conversion.py
