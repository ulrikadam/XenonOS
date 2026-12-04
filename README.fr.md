# XenonOS

**Un noyau de système d'exploitation indépendant pour Xbox 360, écrit de zéro
en C et en assembleur PowerPC : six fils du processeur, protection de la
mémoire, la 3D de la puce graphique, le lecteur de disque, le disque dur
interne (lu, et écrit dans un seul dossier), l'USB, le son, l'Ethernet et un
pilote fonctionnel pour le module wifi interne de la console.**

Ni Linux, ni code Microsoft, ni kit de développement, ni bibliothèque
libxenon liée. XenonOS est chargé par
[XeLL](https://github.com/Free60Project/xell-reloaded) sous le nom
`xenon.elf`, puis tourne seul sur la machine.

*English version: [README.md](README.md). La documentation détaillée est dans
[`docs/`](docs).*

> **État : projet de loisir, défi technique, jalon M97 (4 décembre 2026).**
> Il a tourné sur deux consoles (cartes de Xbox 360 S « Trinity » et
> « Corona »). Il ne remplace ni Linux ni le système d'origine, et ne fait
> pas tourner les jeux Xbox 360.

![Lanceur graphique (simulation sur PC)](docs/images/lanceur.png)

*Toutes les images de cette page sont produites par le vrai code du noyau,
compilé pour un PC et dessinant dans une mémoire d'écran simulée. Ce ne sont
**pas** des photos d'une console.*

## En bref

| | |
| --- | --- |
| Jalons | 97 (M1 à M97), chacun annoncé, essayé sur PC, puis sur la console |
| Tests sur PC | 1 101, contre du matériel simulé, plus des centaines de défauts volontaires qui doivent chacun être vus |
| Consoles | Xbox 360 S « Trinity » et « Corona », dashboard 17559, démarrées par XeLL |
| Taille du noyau | environ 730 Ko, dans une fenêtre de 3 Mo ; environ 1,8 Mo restent une réserve surveillée |
| Programmes d'exemple | `BONJOUR`, `COMETE` (un jeu), `GARDE`, `TACHES`, `CUBE3D`, `CHRONO` |

## Ce qu'il fait

Tout ce qui suit a été **vu fonctionner sur une console**, sauf mention
*PC seulement*. Jalon par jalon, avec ce qui a réellement été constaté :
[docs/JALONS.md](docs/JALONS.md) et [docs/VALIDATION.md](docs/VALIDATION.md).

### Processeur, mémoire et protection

| Domaine | Ce qui fonctionne |
| --- | --- |
| Démarrage | Chargé par XeLL, prise en main du processeur Xenon, écran d'erreur fatale avec les registres ([BOOT.md](docs/BOOT.md), [EXCEPTIONS.md](docs/EXCEPTIONS.md)) |
| Six fils | Les six fils matériels entrent dans le noyau ; un répartiteur donne du travail aux fils 1 à 5 ; calcul à virgule et vectoriel sur les six ; les fils inoccupés se reposent (températures plus basses mesurées) ; à la demande, le fil 0 dort entre deux tours de sa boucle ([COEURS.md](docs/COEURS.md)) |
| Minuterie | L'interruption de la minuterie du processeur sur le fil 0, 100 par seconde dès le démarrage (1 000 quand le fil 0 dort) |
| Mémoire | Une carte de toutes les zones, une distribution à la demande, un essai de 416 Mo sur les fils libres, des copies en 64 bits vérifiées à chaque démarrage ([MEMOIRE.md](docs/MEMOIRE.md)) |
| Traduction d'adresses | Allumée à chaque démarrage avec les lignes mêmes de libxenon, après un essai ; les appareils atteints par la table ([PROTECTION.md](docs/PROTECTION.md)) |
| Programmes protégés | Les programmes sans droits tournent en mode utilisateur sur un autre cœur, ne voient que leur propre mémoire et demandent chaque service au noyau par appel système ; une faute arrête ce programme seulement, et le noyau dit pourquoi |
| Deux programmes à la fois | Le bouton guide garde un programme ouvert derrière et en lance un second ; seul celui de devant a l'écran, la manette et le son ; celui de derrière garde son heure, ses fichiers, sa sauvegarde et sa mémoire |
| Tâches | Un programme sans droits peut lancer jusqu'à trois tâches sur d'autres fils (`TACHES.XOA`) |
| Interruptions | Le fil 0 qui s'envoie des signaux, les seize lignes du pont lues, l'horloge servie par interruption lors d'un essai, le gestionnaire d'alimentation servi par interruption dès le démarrage, le disque dur servi par interruption avec une garde qui le lâche s'il s'emballe ([EXCEPTIONS.md](docs/EXCEPTIONS.md)) |

### Écran et puce graphique

| Domaine | Ce qui fonctionne |
| --- | --- |
| Affichage | Console texte et dessin de pixels dans la mémoire d'écran laissée par XeLL, dessinés dans une image cachée puis montrés ; toutes les pages dans le style du lanceur ([VIDEO.md](docs/VIDEO.md), [LANCEUR.md](docs/LANCEUR.md)) |
| Lanceur | Une grille graphique avec icônes, version, wifi et température du processeur, et un volet sur le bouton guide |
| Puce graphique | Image affichée et retour d'image lus (59,9 images par seconde mesurées) ; la puce montre l'image cachée du noyau à la demande ([PUCE-GRAPHIQUE.md](docs/PUCE-GRAPHIQUE.md)) |
| 3D | Le code 3D de libxenon repris tel quel : file de commandes, mémoire interne, un triangle, puis le cube qui tourne de son exemple ; les programmes dessinent leurs propres triangles par cinq services 3D (`CUBE3D.XOA`) ([3D.md](docs/3D.md)) |

### Stockage et fichiers

| Domaine | Ce qui fonctionne |
| --- | --- |
| Clé USB | Stockage USB, FAT32, seize secteurs par requête ; haute vitesse (EHCI) à la demande, avec repli automatique ([USB.md](docs/USB.md)) |
| Explorateur | Dossiers, tailles, lecteur de texte page par page, images BMP/PNG/JPEG, sons WAV, programmes ([FICHIERS.md](docs/FICHIERS.md), [IMAGES.md](docs/IMAGES.md)) |
| Sauvegardes | Réécriture en place d'un fichier `.SAV` de 512 octets déjà présent, rien d'autre sur la clé ([SAUVEGARDE.md](docs/SAUVEGARDE.md)) |
| Lecteur de disque | Lecture seule : disques de données (ISO 9660, noms longs Joliet ; essayé avec des CD, DVD de données sur PC seulement) dans l'explorateur ; CD audio avec pause, sauts de dix secondes, volume et barre de progression. Pas de disques de jeux ([DISQUE.md](docs/DISQUE.md)) |
| Disque dur interne, lecture | La partition de données FATX trouvée et parcourue, ses fichiers ouverts comme ceux de la clé ([DISQUE-DUR.md](docs/DISQUE-DUR.md)) |
| **Disque dur interne, écriture** | **Seulement dans un dossier, `XENONOS`** : le dossier lui-même, `BONJOUR.TXT`, les dossiers `IMAGES`, `MUSIQUE`, `VIDEOS`, `TEXTES` ; la copie d'un fichier de la clé dans le dossier de son genre (113 extensions connues) ou dans un autre dossier choisi avec X, par morceaux, B pour arrêter et tout rendre, jusqu'à 32 secteurs par commande (467 Ko/s mesurés) ; déplacer un fichier et effacer un fichier ou un dossier vide avec START. Chaque écriture est d'abord confirmée à l'écran |

### Son, manettes et système

| Domaine | Ce qui fonctionne |
| --- | --- |
| Son | Notes, fichiers WAV et CD audio (44,1 kHz convertis en 48 kHz) par le contrôleur audio de la console ([SON.md](docs/SON.md)) |
| Manettes | Manette sans fil Xbox 360 par le récepteur interne, annoncée de nouveau au démarrage |
| Clavier USB | Sept dispositions, accents en deux touches, répétition (disposition française essayée avec un vrai clavier) |
| Gestionnaire d'alimentation | Lecture seule : températures, horloge, câble vidéo, bouton d'alimentation, télécommande (elle pilote le menu comme la manette) et tiroir ([ALIMENTATION.md](docs/ALIMENTATION.md)) |
| Inventaire du matériel | Processeur, carte, puce graphique, câble, disques et appareils internes identifiés ([MATERIEL.md](docs/MATERIEL.md)) |
| Programmes | Chargement et lancement de programmes `.XOA` depuis la clé, avec ou sans droits, par une interface fixe (`include/xo_app.h`) ([PROGRAMMES.md](docs/PROGRAMMES.md)) |

### Réseau

| Domaine | Ce qui fonctionne |
| --- | --- |
| Ethernet | Journal du noyau vers un PC et commandes à distance, en UDP ([RESEAU.md](docs/RESEAU.md)) |
| **Wifi** | **Module interne Marvell 88W8786U : lancement du micrologiciel, recherche passive, poignée de main WPA2 (CCMP), DHCP, ARP et ping, journal et commandes par le wifi, réseaux retenus avec reconnexion au démarrage, plusieurs bornes essayées tour à tour** ([WIFI.md](docs/WIFI.md)) |
| Essais à distance | Un script sur le PC joue des essais écrits d'avance, un bouton à la fois, en relisant l'écran avant chaque appui, sous des règles qu'il vérifie lui-même ([ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md)) |

| Réseaux entendus | Clavier à l'écran | Connexion |
| --- | --- | --- |
| ![Liste des réseaux](docs/images/reseaux-wifi.png) | ![Clavier](docs/images/clavier.png) | ![Résultat de la connexion](docs/images/connexion-wifi.png) |

| Fichiers de la clé | CD audio | Volet du bouton guide |
| --- | --- | --- |
| ![Fichiers](docs/images/page.png) | ![CD audio](docs/images/lecteur-cd.png) | ![Volet](docs/images/volet.png) |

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
5. DHCP, ARP et ping ; la liaison est servie sans figer le noyau, et un
   module qui ne prend plus les paquets est lâché après cinq envois ratés.

## Écrire sur le disque dur interne

L'écriture a été ajoutée pas à pas, à la demande de l'auteur, chaque étape
annoncée, essayée sur PC, puis sur la console (M87 à M97,
[DISQUE-DUR.md](docs/DISQUE-DUR.md)) :

- le pilote ne connaît que trois commandes : identifier, lire et écrire ;
  jamais une commande qui formate, verrouille ou règle le disque ; l'écriture
  a une porte, fermée au démarrage et ouverte seulement autour d'une
  opération confirmée, et chaque secteur doit être dans la partition de
  données ;
- le code d'écriture (`kernel/fatx_write.c`) ne travaille que dans le
  dossier `XENONOS`, jamais sur `XENONOS` lui-même pour un effacement,
  jamais ailleurs (`Content`, profils, sauvegardes et jeux ne sont jamais
  touchés) ; chaque secteur écrit passe par une clôture octet par octet et
  est relu ;
- il écrit dans un ordre qui résiste à une coupure de courant : le contenu,
  puis la table, puis la fiche ; un effacement marque d'abord la fiche, puis
  rend les grappes ; un déplacement écrit d'abord la nouvelle fiche, puis
  marque l'ancienne ;
- les tests sur PC coupent le courant à chaque écriture et retirent exprès
  chaque règle : chaque retrait doit être vu.

## Ce qu'il faut

- Une Xbox 360 sur laquelle **tu sais déjà lancer XeLL** (par exemple par une
  chaîne logicielle BadUpdate → FreeMyXe → XeLL sur le dashboard 17559, ou
  une console modifiée). XenonOS ne contient **aucun exploit** ni mise à
  jour système : faire tourner XeLL ne fait pas partie de ce projet.
- Essayé sur des cartes de Xbox 360 S « Trinity » et « Corona ». Les autres
  modèles ne sont pas essayés ; le pilote wifi vise le module interne de la
  Slim.
- Une clé USB en FAT32 et une manette sans fil Xbox 360.
- Pour compiler : Windows x64 et Python 3.11 ou plus récent (la compilation
  télécharge son propre compilateur ; rien n'est installé sur le système).

## Compiler

```powershell
python scripts/bootstrap.py   # une fois : télécharge Zig 0.14.1 (son Clang/LLD sert de compilateur) et vérifie son empreinte
python scripts/build.py       # produit build/xenon.elf, les programmes et les fichiers d'exemple
python -m unittest discover -s tests -v
```

La compilation produit :

- `build/xenon.elf` : le noyau ;
- `build/*.XOA` : les six programmes d'exemple ;
- des images et des sons d'exemple, et des fichiers de sauvegarde vides
  (512 octets à zéro) ;
- `build/xenon-crashtest.elf` : une version qui fait exprès une faute, pour
  essayer l'écran d'erreur. Ce n'est pas le noyau normal.

## Installer et lancer

1. Vérifie que XeLL seul démarre et affiche son écran.
2. Copie à la **racine de la clé FAT32** : `xenon.elf`, et si tu veux les
   programmes `.XOA`, les fichiers d'exemple et les fichiers `.SAV` vides.
   Garde une copie d'un éventuel `xenon.elf` déjà présent.
3. Aucune image de flash (`updflash.bin`, `updxell.bin`) ni dossier
   `$SystemUpdate` ne doit se trouver sur un support que XeLL peut lire.
4. Débranche le câble réseau **et** coupe le wifi avant de lancer la chaîne
   de l'exploit, comme ses auteurs le conseillent ; branche le câble une
   fois XenonOS à l'écran (XenonOS ne parle jamais au Xbox Live).
5. Branche la clé et lance ta chaîne jusqu'à XeLL : XeLL trouve
   `xenon.elf` et le lance.
6. Allume la manette (bouton guide). Croix, **A** et **B** pour naviguer.
7. Pour quitter : « ETEINDRE LA CONSOLE », ou le bouton d'alimentation.
   Après une écriture sur le disque dur, attends 30 secondes avant
   d'éteindre.

Guide d'essai de chaque jalon : [docs/ESSAI-ECRAN.md](docs/ESSAI-ECRAN.md).

### Se connecter au wifi

1. Menu **RESEAUX WIFI**, **A**, **A** : le noyau lance le micrologiciel du
   module et écoute les réseaux.
2. Curseur sur ton réseau, **A** : le clavier s'ouvre. **Y** change de page
   (minuscules, majuscules, signes). **START** valide.
3. La page de résultat montre l'association, la poignée de main, les clés et
   l'adresse obtenue. **Y** retient le réseau pour le prochain démarrage.

Seuls les réseaux WPA2 personnels en AES (CCMP), à nom visible, sont gérés.

### Se servir du disque dur

Dans « FICHIERS DU DISQUE DUR » : **Y** à la racine crée `XENONOS` ; dedans,
**X** crée les quatre dossiers. Dans « FICHIERS DE LA CLE USB », **Y** sur
un fichier le copie (et **X** sur la confirmation choisit un autre dossier).
Dans `XENONOS`, **START** sur un fichier ou un dossier vide l'efface ou le
déplace. Chaque écriture demande une confirmation (**A**), **B** annule.

### Observer et piloter le noyau depuis un PC

Le noyau envoie son journal en UDP (port 3600) et accepte quelques commandes
(port 3601) : lire l'écran texte, appuyer sur les boutons de la manette,
demander son état. Par un câble Ethernet il prend l'adresse fixe
`169.254.36.60` ; par le wifi, l'adresse donnée par ta box.

```powershell
python scripts/netlog.py              # écouter le journal
python scripts/netlog.py INFO         # version, état, compteurs
python scripts/netlog.py TEXTE        # le texte affiché à l'écran
python scripts/netlog.py "MANETTE 1000"   # appuyer sur A
python scripts/essai.py scripts/essais/sante.json --noyau M97   # jouer un essai écrit
```

Voir [docs/RESEAU.md](docs/RESEAU.md) et [docs/ESSAIS-A-DISTANCE.md](docs/ESSAIS-A-DISTANCE.md).

## Sûreté et discrétion

- **Aucune écriture NAND, eFuse ou micrologiciel** : le noyau n'en contient
  pas le code.
- **Le disque dur interne n'est écrit que dans `XENONOS`**, après une
  confirmation à l'écran, à travers une porte et une clôture (plus haut).
  Rien d'autre sur le disque ne peut changer.
- **Le lecteur de disque est en lecture seule** : cinq commandes, jamais
  une qui écrit, change un réglage ou porte une clé du lecteur.
- **Une seule sorte d'écriture sur la clé USB** : le contenu d'un fichier
  `.SAV` de 512 octets déjà présent. Aucun fichier n'y est créé, effacé ou
  agrandi ; un `.SAV` n'est jamais copié sur le disque dur.
- **Le gestionnaire d'alimentation ne reçoit que des questions en lecture**
  (et l'ordre d'éteindre) : jamais de réglage de ventilateur, de tension, de
  voyant ou d'horloge.
- **Registres du processeur et des appareils** : seulement ce que libxenon
  ou XeLL lisent ou écrivent eux-mêmes, avec les mêmes valeurs ; les
  quelques exceptions sont listées dans [AGENTS.md](AGENTS.md).
- **La recherche de réseaux est passive.** Le module n'émet que pour
  rejoindre un réseau que tu as choisi ou retenu.
- **Le mot de passe se tape sur la console et n'est jamais gardé.** Les
  écrans qui le montrent, ou qui montrent les noms des réseaux voisins, ne
  sont jamais envoyés par le réseau.
- **Les réseaux retenus** sont rangés dans `WIFI.SAV` sous la forme nom +
  clé dérivée, **sans chiffrement** : quiconque lit la clé USB peut les
  rejoindre. Utilise « OUBLIER LES RESEAUX WIFI » avant de la prêter.
- **Rien ne sort du réseau local** : ni DNS, ni TCP. Le journal ne nomme
  jamais tes fichiers.
- Les commandes à distance n'ont pas de mot de passe : toute machine du même
  réseau peut les envoyer. Elles peuvent faire ce que fait la manette, y
  compris éteindre.
- Le code cryptographique n'est **pas** durci contre les attaques par mesure
  de temps. Il sert à rejoindre ton propre réseau, pas à être réutilisé
  comme bibliothèque.

## Comment c'est testé

Les mêmes fichiers C sont compilés pour Windows x64 et exécutés contre des
simulateurs écrits en Python : contrôleurs USB OHCI et EHCI, clé FAT32,
contrôleurs audio et Ethernet, module wifi, une box WPA2 écrite à part du
noyau (`tests/wpa_ap.py`), un lecteur de disque et ses images ISO 9660
(`tests/dvd_sim.py`), un disque dur et sa partition FATX
(`tests/hdd_sim.py`), de vrais fils pour le code à plusieurs fils, et le
code 3D d'origine de libxenon exécuté sur le PC pour une comparaison mot à
mot. **1 101 tests.** Beaucoup de règles sont ensuite retirées une à une
(`--faults`, listes `FAULTS`) : chaque retrait doit être vu, et le code
d'écriture tourne aussi avec le courant coupé à chaque écriture.

Cela prouve la logique, pas le matériel : un test sur PC ne prouve pas
l'exécution sur PowerPC, et un appareil simulé ne se comporte que comme on
l'a supposé. [docs/VALIDATION.md](docs/VALIDATION.md) tient donc deux comptes
séparés pour chaque jalon : ce que couvrent les tests, et ce qui a été
observé sur la console.

## Organisation des sources

| Chemin | Contenu |
| --- | --- |
| `arch/powerpc/` | Code d'entrée, vecteurs d'exception, accès aux appareils, traduction d'adresses, aides 64 bits, script d'édition des liens |
| `kernel/` | Le noyau : console, lanceur, USB, FAT/ISO/FATX, disque dur et son écriture, lecteur de disque, programmes et protection, mémoire, interruptions, son, puce graphique et 3D, réseau, wifi, cryptographie |
| `include/` | En-têtes ; `xo_app.h` est l'interface offerte aux programmes |
| `apps/` | Programmes d'exemple (`bonjour`, `comete`, `garde`, `taches`, `cube3d`, `chrono`) |
| `scripts/` | Compilation, fichiers d'exemple, outils du PC (journal, essais), scripts qui reprennent le code de libxenon |
| `tests/` | Tests et simulateurs du matériel |
| `docs/` | Documentation (en français) |

## Limites connues

- Pas de disques de jeux, pas de DVD au seul format UDF ; pas de décodage
  MP3/M4A (ces fichiers se copient et se listent, ils ne se jouent pas).
- Le disque dur n'est écrit que dans `XENONOS` ; les dossiers n'y sont pas
  déplacés, et un dossier doit être vide pour être effacé.
- Pas de TCP/IP au-delà d'ARP, du ping, d'UDP et de DHCP : pas d'accès à
  Internet.
- La vitesse du ventilateur et les tensions ne sont ni lues ni commandées :
  le contrôleur de la console continue de gérer le ventilateur.
- Deux programmes au plus à la fois ; un programme avec tous les droits
  tourne seul.
- Wifi : le renouvellement de la clé de groupe et du bail d'adresse n'est
  pas géré ; la liaison peut se dégrader après quelques heures.
- Clavier USB : seule la disposition française essayée avec un vrai
  clavier. Une manette à la fois.

## Remerciements et sources

- [libxenon](https://github.com/Free60Project/libxenon) et
  [XeLL Reloaded](https://github.com/Free60Project/xell-reloaded) (Free60) :
  adresses du matériel et suites de registres vérifiées dans libxenon, ou
  reprises de lui ; son code 3D et ses lignes de traduction d'adresses sont
  repris tels quels par des scripts, sous sa licence BSD. Voir
  [THIRD_PARTY.md](THIRD_PARTY.md).
- [Free60Project/linux-xbox360-wifi](https://github.com/Free60Project/linux-xbox360-wifi) :
  la suite de démarrage du module wifi.
- Le pilote Linux `mwifiex` : formats des messages du micrologiciel.
- Spécifications publiques : OpenHCI 1.0a, EHCI 1.0, stockage USB
  « bulk-only », FAT, ISO 9660, ATA, IEEE 802.11, FIPS 180/197, RFC 2104,
  2131, 3394, 8018.

Ce projet a été développé avec l'aide d'un assistant de programmation par
IA, sous la direction de son auteur, qui a décidé chaque étape et mené tous
les essais sur la console.

## Licence

GPL-2.0, voir [LICENSE](LICENSE). Notices des tiers :
[THIRD_PARTY.md](THIRD_PARTY.md).

Xbox et Xbox 360 sont des marques de Microsoft ; ce projet n'est ni affilié à
Microsoft ni approuvé par lui.
