# XenonOS

**Un noyau de système d'exploitation indépendant pour Xbox 360, écrit de zéro
en C et en assembleur PowerPC, avec un pilote fonctionnel pour le module wifi
interne de la console.**

Ni Linux, ni code Microsoft, ni kit de développement, ni bibliothèque
libxenon liée. XenonOS est chargé par
[XeLL](https://github.com/Free60Project/xell-reloaded) sous le nom
`xenon.elf`, puis tourne seul sur la machine.

*English version: [README.md](README.md). La documentation détaillée est dans
[`docs/`](docs).*

> **État : projet de loisir, défi technique.** Il a tourné sur deux
> consoles (cartes « Trinity » et « Corona »). Il ne remplace ni Linux ni le système
> d'origine, et ne fait pas tourner les jeux Xbox 360.

![Lanceur graphique (simulation sur PC)](docs/images/lanceur.png)

*Toutes les images de cette page sont produites par le vrai code du noyau,
compilé pour un PC et dessinant dans une mémoire d'écran simulée. Ce ne sont
**pas** des photos d'une console.*

## Ce qu'il fait

| Domaine | Ce qui fonctionne sur le vrai matériel |
| --- | --- |
| Démarrage | Chargé par XeLL, prise en main du processeur, écran d'erreur fatale |
| Fils du processeur | Les six fils matériels entrent dans le noyau ; les cinq secondaires font des calculs d'essai à la demande (pas encore de répartition du travail). Températures lues auprès du contrôleur d'alimentation |
| Affichage | Console texte et dessin de pixels dans la mémoire d'écran laissée par XeLL (sans accélération) |
| USB (OHCI) | Identification des appareils, manette sans fil Xbox 360 par le récepteur interne |
| Stockage | Clé USB, FAT32, explorateur de fichiers en lecture seule |
| Lecteur de disque | Lecture seule : CD de données (ISO 9660, noms longs Joliet) dans l'explorateur. Pas de disques de jeux |
| Programmes | Chargement et lancement de petits programmes (`.XOA`) depuis la clé ; un jeu d'exemple |
| Son | Notes par le contrôleur audio de la console |
| Images | Visionneuse BMP |
| Sauvegardes | Réécriture d'un fichier `.SAV` de 512 octets déjà présent, rien d'autre |
| Ethernet | Journal du noyau vers un PC et commandes à distance, en UDP |
| **Wifi** | **Module interne Marvell 88W8786U : lancement du micrologiciel, recherche passive, poignée de main WPA2 (CCMP), DHCP, ARP et ping, journal et commandes par le wifi, réseaux retenus avec reconnexion au démarrage** |

Jalon par jalon, avec ce qui a réellement été constaté sur la console :
[docs/JALONS.md](docs/JALONS.md) et [docs/VALIDATION.md](docs/VALIDATION.md).

| Réseaux entendus | Clavier à l'écran | Connexion |
| --- | --- | --- |
| ![Liste des réseaux](docs/images/reseaux-wifi.png) | ![Clavier](docs/images/clavier.png) | ![Résultat de la connexion](docs/images/connexion-wifi.png) |

## Le pilote wifi

À la connaissance de l'auteur, et sans vérification exhaustive, il n'existait
pas de pilote hors Linux pour le module wifi interne de la Xbox 360 S (USB
`045E:0765`). XenonOS en contient un, écrit d'après :

- le correctif Linux publié
  [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi),
  qui a montré que le module lance un micrologiciel rangé dans sa propre
  mémoire ;
- les formats de messages du pilote Linux `mwifiex`, sans en copier le code.

Ce qu'il fait, chaque étape ayant été observée sur le vrai matériel :

1. lecture des descripteurs USB du module ;
2. question au programme d'amorce, puis lancement du micrologiciel ;
3. recherche passive sur les canaux 1 à 13 (le module écoute seulement) ;
4. association, puis poignée de main WPA2 menée par le noyau
   (`kernel/wpa.c`, avec ses propres calculs dans `kernel/crypto.c`), et
   remise des clés au micrologiciel ;
5. DHCP, ARP et ping ; la liaison reste établie et est servie sans figer le
   noyau.

Détails, sources et limites : [docs/WIFI.md](docs/WIFI.md).

## Ce qu'il faut

- Une Xbox 360 sur laquelle **tu sais déjà lancer XeLL** (par exemple par une
  chaîne logicielle BadUpdate → FreeMyXe → XeLL sur le dashboard 17559, ou
  une console modifiée). XenonOS ne contient **aucun exploit** ni mise à
  jour système : faire tourner XeLL ne fait pas partie de ce projet.
- Essayé uniquement sur une Xbox 360 S « Trinity ».
- Une clé USB en FAT32 et une manette sans fil Xbox 360.
- Pour compiler : Windows x64 et Python 3.11 ou plus récent.

## Compiler

```powershell
python scripts/bootstrap.py   # une fois : télécharge Zig 0.14.1 (son Clang/LLD sert de compilateur) et vérifie son empreinte
python scripts/build.py       # produit build/xenon.elf, les programmes et les fichiers d'exemple
python -m unittest discover -s tests -v
```

## Installer et lancer

1. Vérifie que XeLL seul démarre et affiche son écran.
2. Copie à la **racine de la clé FAT32** : `xenon.elf`, et si tu veux les
   programmes `.XOA`, les images `.BMP` et les fichiers `.SAV` vides. Garde
   une copie d'un éventuel `xenon.elf` déjà présent.
3. Aucune image de flash (`updflash.bin`, `updxell.bin`) ni dossier
   `$SystemUpdate` ne doit se trouver sur un support que XeLL peut lire.
4. Branche la clé et lance ta chaîne jusqu'à XeLL : un écran bleu sombre
   apparaît, avec `XENONOS` en haut à gauche.
5. Allume la manette (bouton guide). Croix et **A** pour naviguer.
6. Pour quitter : « ETEINDRE LA CONSOLE », ou le bouton d'alimentation.

Guide d'essai de chaque jalon : [docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

### Se connecter au wifi

1. Menu **RESEAUX WIFI**, **A**, **A**.
2. Curseur sur ton réseau, **A** : le clavier s'ouvre. **Y** change de page
   (minuscules en blanc, majuscules en couleur, signes). **START** valide.
3. La page de résultat montre l'association, la poignée de main, les clés et
   l'adresse obtenue. **Y** retient le réseau pour le prochain démarrage.

Seuls les réseaux WPA2 personnels en AES (CCMP), à nom visible, sont gérés.

### Observer et piloter le noyau depuis un PC

```powershell
python scripts/netlog.py              # écouter le journal
python scripts/netlog.py INFO         # version, état, compteurs
python scripts/netlog.py TEXTE        # le texte affiché à l'écran
python scripts/netlog.py "MANETTE 1000"   # appuyer sur A
```

Voir [docs/RESEAU.md](docs/RESEAU.md).

## Sûreté et discrétion

- **Aucune écriture NAND, eFuse ou micrologiciel** : le noyau n'en contient
  pas le code.
- **Une seule sorte d'écriture sur la clé** : le contenu d'un fichier `.SAV`
  de 512 octets déjà présent.
- **La recherche de réseaux est passive.** Le module n'émet que pour
  rejoindre un réseau que tu as choisi ou retenu.
- **Le mot de passe se tape sur la console et n'est jamais gardé.** Les
  écrans qui le montrent, ou qui montrent les noms des réseaux voisins, ne
  sont jamais envoyés par le réseau.
- **Les réseaux retenus** sont rangés dans `WIFI.SAV` sous la forme nom +
  clé dérivée, **sans chiffrement** : quiconque lit la clé USB peut les
  rejoindre. Utilise « OUBLIER LES RESEAUX WIFI » avant de la prêter.
- **Rien ne sort du réseau local** : ni DNS, ni TCP.
- Les commandes à distance n'ont pas de mot de passe : toute machine du même
  réseau peut les envoyer.
- Le code cryptographique n'est **pas** durci contre les attaques par mesure
  de temps.

## Comment c'est testé

Les mêmes fichiers C sont compilés pour Windows et exécutés contre des
simulateurs écrits en Python (contrôleurs USB, clé FAT32, audio, Ethernet,
module wifi, et une box WPA2 écrite à part du noyau, un lecteur de disque et ses images
ISO 9660). 406 tests. Cela prouve
la logique, pas le matériel : [docs/VALIDATION.md](docs/VALIDATION.md) tient
donc deux comptes séparés, ce que couvrent les tests et ce qui a été observé
sur la console.

## Limites connues

- Le noyau lui-même tourne sur un seul fil ; les cinq autres ne font qu'un
  calcul d'essai ([docs/COEURS.md](docs/COEURS.md)). Pas de multitâche, pas
  de protection mémoire.
- La vitesse du ventilateur et les tensions ne sont ni lues ni commandées :
  le contrôleur de la console continue de gérer le ventilateur.
- Pas d'accélération graphique ; pas de TCP.
- Ni disque dur interne, ni clavier. Le lecteur ne lit que des disques de
  données (essayé avec un CD ; pas de jeux, pas de DVD au seul format UDF).
- Wifi : le renouvellement des clés de groupe et du bail d'adresse n'est pas
  géré ; quelques lignes du journal se perdent encore.
- Une seule manette, un seul modèle de console essayé.

## Remerciements et sources

[libxenon](https://github.com/Free60Project/libxenon) et
[XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60),
[linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi),
le pilote Linux `mwifiex`, et les spécifications publiques citées dans
[README.md](README.md). Notices : [THIRD_PARTY.md](THIRD_PARTY.md).

Ce projet a été développé avec l'aide d'un assistant de programmation par
IA, sous la direction de son auteur, qui a mené tous les essais sur la
console.

## Licence

GPL-2.0, voir [LICENSE](LICENSE). Xbox et Xbox 360 sont des marques de
Microsoft ; ce projet n'est ni affilié à Microsoft ni approuvé par lui.
