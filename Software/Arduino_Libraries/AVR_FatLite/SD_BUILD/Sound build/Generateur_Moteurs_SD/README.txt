GENERATEUR MOTEURS SD V1.0.0
Pour AVR_I2S_SPI V0.3.9 + AVR_FatLite V0.1.10

INSTALLATION WINDOWS
Décompresser l'archive et lancer Lancer.bat. Python 3 (avec Tcl/Tk) est
nécessaire. Le lanceur installe numpy, scipy et soundfile via pip si besoin.
Une connexion Internet peut être nécessaire la première fois. Aucun FFmpeg
n'est requis. L'ancien générateur I2C et le générateur auxiliaires restent indépendants.

UTILISATION
1. Choisir un nom moteur de 1 à 8 caractères (A-Z, 0-9, _ ou -).
2. Sélectionner les WAV STA (démarrage), IDL (boucle), STP (arrêt), ou
   utiliser Choisir dossier source pour un dossier contenant STA.WAV, IDL.WAV, STP.WAV.
3. Régler éventuellement le gain, le découpage (Fin=0 : fin du fichier),
   ou la normalisation à 90 % avant gain. Elle est désactivée par défaut
   pour préserver les rapports de volume. IDL ne subit aucun fondu.
4. Si STP manque, laisser sa ligne vide et cocher STP automatique.
   Ce son de substitution provient des dernières 0,5 s maximum d'IDL,
   avec fondu décroissant. Ce n'est pas un véritable enregistrement d'arrêt.
5. Analyser. Corriger les erreurs ou les écrêtages. La durée maximale est
   65535 / 8000 = 8,191875 s par phase. Aucun tronquage automatique.
6. Choisir la racine de la SD (ou un dossier de préparation), puis Générer.
   Le programme crée ENGINES/NOM/STA.WAV, IDL.WAV, STP.WAV.
   Si ENGINES est déjà le dossier choisi, il n'est pas ajouté une deuxième fois.
   Le remplacement de sons existants nécessite confirmation ; les sources
   ne sont jamais écrasées. Les autres moteurs et AUXILIAR sont conservés.
   Comme pour toute écriture SD, éjecter proprement la carte après export.
7. Sur Arduino, utiliser m pour lister les moteurs puis m NOM pour sélectionner
   et sauvegarder le nouveau moteur. Aucune recompilation nécessaire.

FORMAT DE SORTIE
RIFF/WAVE IMA ADPCM 0x0011, mono, 8000 Hz, 4 bits, blocs de 1024 octets,
2041 échantillons par bloc. Chunk fact = longueur réelle. Blocs complets,
padding ignoré à la lecture par FatLite. Même encodeur que le générateur
auxiliaires SD V2.0. Les niveaux de sortie sont affichés après décodage.

TESTS
python test_conversion.py : tests du codec, export et limites.
Voir RESULTATS_TESTS.txt pour les tests du lecteur AVR_FatLite sur PC.
Le lanceur Windows et l'écoute sur le Pro Micro restent à vérifier.
Ne modifie aucune bibliothèque Arduino ni le firmware V0.3.9 validé.
