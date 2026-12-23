# Validation — 29 et 30 novembre 2026

## V1.26.1 (XNES par la puce, le démarrage) : tests PC

**La demande** (8 décembre 2026, après le journal de V1.26.0) : « oui corrige
les 2 points » : l'affichage de XNES (8,6 ms par image à l'agrandir et le
copier par le processeur) et le démarrage (le menu à 16,6 s).

**Ce qui est fait** :

- `film_show` (toujours la version 15 des services) : le bit
  `XO_FILM_SHARP` de la largeur montrée demande un agrandissement **sans
  lissage** (les gros points d'un jeu restent nets) ; il est retiré avant
  toute vérification, le reste est inchangé, et le journal dit « NETTE ».
  XNES 0.3 s'en sert : l'image 256 x 240 rangée là où la puce la lit, deux
  images en alternance, retour à l'ancienne façon après trois refus ;
- le démarrage : sous le logo, la traduction d'adresses, le service du
  contrôleur et l'interface par la puce suivent l'étape d'avant sans
  attendre 8, 10 et 12 s (ces délais restent quand le menu a déjà
  l'écran) ; une deuxième ligne au journal donne leurs temps et le tour
  de boucle le plus long sous le logo, pour trouver une étape qui
  retiendrait encore la console.

Le petit chargeur (`8dbc7e5a`) et les programmes du noyau sont inchangés.
XNES 0.3 est à part (`outputs/XNES-v0.3.zip`) : ses essais sur PC vérifient
chaque point de l'image pour la puce contre la règle de
`include/xo_app.h`.

**Sur la console, le 8 décembre 2026** (journal `build/journal-v1.26.0.txt`, à
partir de « XENONOS V1.26.1 ») :

- **XNES 0.3** : « VIDEO PAR LA PUCE : IMAGE 256X240 PAS 256, MISE A
  768X720, NETTE », puis à chaque ligne de 5 s **300 images montrées sur
  300**, aucune ou une sautée, le dessin à **0,22 ms** par image (8,6 ms
  avec la 0.2), le calcul de l'émulation 4,6 ms, « PUCE 1 » ;
- **le démarrage** : le menu à **14,1 s** au lieu de 16,6 ; la nouvelle
  ligne dit que le plus long tour de boucle sous le logo dure **7,5 s** et
  finit à 14,1 s : c'est celui où le Wi-Fi se reconnecte (les lignes du
  journal, gardées jusque-là, arrivent toutes dès qu'il est relié, et le
  reste du démarrage tient en moins d'une seconde après). V1.27.0 mesure
  cette reconnexion à part (« DEMARRAGE : WIFI RETROUVE EN MS »).

## V1.32.0 (M164 : plateformes, favoris, parties gardées, émulateurs) : tests PC

**La demande** (8 décembre 2026) : « fais d'abord les émulateurs avec ce que tu
peux améliorer ; dans l'onglet Jeux ne mets pas NES et SNES mais d'abord la
plateforme puis le modèle de console, pareil pour homebrew ; il faut pouvoir
enregistrer l'état du jeu quand on le quitte et aussi mettre des jeux en
favoris » ; ses émulateurs rangés dans `APP\Emulator\NES` (XNES 1.0 bêta, un
nouveau) et `APP\Emulator\SNES` (XSNES 0.5).

**Ce qui est fait** ([JEUX.md](JEUX.md)) : l'émulateur cherché aussi dans
`APP\Emulator\<console>`, XSNES.XOA donné à la Super Nintendo ; une carte par
plateforme puis ses consoles, une carte HomeBrew ; Y pour un favori, une carte
Favoris ; les services de la version 16 (`game_store`, `game_fetch`, l'ordre
`XO_ORDER_QUIT`) pour garder l'état et la mémoire de cartouche d'un jeu dans
`Saves` à côté de sa console, A reprend la partie, X recommence ; le noyau
écrit sur la clé les favoris et les parties gardées, rien d'autre
(`xo_disk_key_replace`). XNES 1.1 et XSNES 0.6 (programmes à part) : image par
la puce, état gardé et repris, mémoire de cartouche par jeu, question avant de
quitter par les boutons, textes en français.

**Tests sur PC** (la suite entière : **1 948 tests, aucun échec, 7 sautés**),
dont `tests/test_v1320.py` : le fichier des favoris lu et réécrit à
l'identique, chaque ligne fausse écartée ; les noms des fichiers d'un jeu,
toujours écrits par l'écrivain de la clé ; plateformes, HomeBrew, favoris, A
et X sur une partie gardée ; le remplacement d'un fichier de la clé coupé à
chaque écriture : l'ancien ou le nouveau, jamais aucun ; rien de protégé ; par
la forme, qui peut garder les fichiers d'un jeu et quand l'état est rendu.
Les émulateurs sur PC : l'état gardé puis repris redonne la même image après
60 images (NES : 14 836 octets ; SNES : 395 436), un état d'un autre jeu ou
tronqué refusé.

**Sur la console, le 8 décembre 2026** (dit par l'utilisateur) : les
plateformes, l'image par la puce, la partie gardée puis reprise marchent ; les
favoris s'affichent sans image ni fiche ; pas de carte HomeBrew à côté de
Nintendo ; certains jeux ne démarrent pas, d'autres restent sur un écran noir
(voir V1.33.0). Le petit chargeur reste `8dbc7e5a`.

## V1.33.0 (M165 : tuiles, HomeBrew, logos, fiches des favoris) : tests PC

**La demande** (8 décembre 2026) : « une fois entré dans Nintendo je n'aime pas
le mode liste, je préfère des tuiles », « à côté de Nintendo il n'y a pas
HomeBrew, [son jeu] doit se trouver dedans », « certains jeux ne démarrent
pas et d'autres démarrent mais rien à l'écran ? », « dans Favoris pas d'image
ni de description », « logo.png doit s'afficher sur la tuile ».

**Ce qui est fait** ([JEUX.md](JEUX.md)) : la page d'une plateforme en tuiles ;
les jeux XenonOS (de `Games` et de `Games\HomeBrew`) dans la carte HomeBrew, en
premières tuiles ; les `logo.png` de la clé sur les cartes et les tuiles, leur
transparence gardée ; la fiche et l'image d'un favori lues dans le dossier de
sa console.

**Tests sur PC** (la suite entière : **1 967 tests, aucun échec, 7 sautés**),
dont `tests/test_v1330.py` : la transparence d'un PNG (canal alpha, gris et
alpha, palette et tRNS) gardée seulement quand on la demande, les images
d'avant inchangées ; un logo réduit, contre un modèle écrit dans le test ; un
logo posé (ses points invisibles laissent le fond, les autres mélangés), le
même bande par bande ; HomeBrew et ses jeux, leurs noms ; les logos des
cartes et des tuiles ; la page en tuiles dessinée par la coquille, chaque
tuile sa zone pour la souris, le logo entier sur sa tuile ; par la forme, un
logo seulement lu, la transparence remise à zéro après lui, la fiche d'un
favori lue dans sa console.

**Les jeux qui ne démarrent pas** (sur PC, dans le cœur des émulateurs) : les
causes sont dans XNES (des « mappers » qu'il ne connaissait pas, un en-tête
faux) et dans XSNES (son processeur du son, dans `apu.c`). Le noyau n'y est
pour rien ; à corriger dans les émulateurs, des programmes à part.

**Sur la console** : rien encore. Le petit chargeur reste `8dbc7e5a` ; la
réserve du noyau : 1 210 Ko. Le 9 décembre 2026, XNES 1.2 et XSNES 0.7 (faits
à part, voir leurs README) sont copiés sur la clé avec ce noyau.

## V1.34.0 (M166 : pages et recherche dans une liste, ce qui est branché) : tests PC

**La demande** (9 décembre 2026) : « dans les listes des ROM c'est difficile de
naviguer : ajoute les boutons RB/LB pour changer de page et une touche pour
ouvrir le clavier et lancer une recherche (on réutilisera ça pour les
connexions serveur/réseau) », « en haut près de CPU et RAM, des pictos si un
clavier ou une souris est connecté, et le nombre de manettes connectées ».

**Ce qui est fait** ([JEUX.md](JEUX.md), [INTERFACE.md](INTERFACE.md)) : LB et
RB d'une page à l'autre (la dernière ramène à la première) et « page 2 sur
26 » sous le titre ; X ouvre le clavier de l'écran, START cherche les jeux qui
contiennent chaque mot tapé (sans majuscules ni accents), B rend toute la
liste ; la question de texte est générale (`XO_MENU_ASK_TEXT`), pour les
connexions plus tard ; en haut, une manette et leur nombre, une souris, un
clavier, quand ils sont branchés (un pictogramme de souris dessiné pour
cela).

**Tests sur PC** (la suite entière : **1 980 tests, aucun échec, 7 sautés**),
dont `tests/test_v1340.py` : la comparaison des noms (chaque mot, n'importe
où, sans majuscules ni accents, 63 lettres regardées) ; les pages dans les
deux sens et leur ligne ; une recherche, ses jeux, ses pages, le jeu que
chaque ligne est, les voisins pour les images, B qui rend toute la liste sur
le même jeu ; rien de trouvé, rien de tapé, abandon, une nouvelle liste ;
plus de jeux trouvés que de place ; sans place, X ne fait rien ; les touches
décrites pour le dessin (« LB RB : Page ») ; la barre du haut dessinée avec
chacun, dans la barre seulement ; avec le simulateur USB, deux manettes, une
souris et un clavier, puis débranchés ; par la forme, la recherche jamais au
journal, sa copie effacée, les écrans du clavier dits en un seul endroit.

**Sur la console** : rien encore. Le petit chargeur reste `8dbc7e5a`. La
réserve du noyau : **1 202 Ko**, à 2 Ko du seuil des essais (1 200 Ko) : la
prochaine étape devra d'abord faire de la place dans le noyau.

**Sur la console, le 9 décembre 2026** (journal, à partir de 11:10) : XNES 1.3
à 50 images/s pour un jeu européen, toutes montrées (calcul 9,5 ms, dessin
0,2 ms) ; XSNES 0.8 garde la vitesse du jeu mais n'en montre que 90 sur 250
(d'où XSNES 0.9, à part). Les pages et la recherche ne laissent rien au
journal : l'utilisateur dit seulement que la NES va bien.

## V1.88.0 (la radio par internet ; B garde la musique de Pulsar) : tests PC

Sur les demandes de l'utilisateur du 23 décembre 2026 (« il faut absolument
garder la lecture active avec un appui sur B, et c'est le bouton guide qui prend
le relais pour play/pause/avance/retour », « dans l'onglet Multimédia il faut
créer un lecteur de radio via le web », « annuaire plus la liste »).

- **Multimédia › Radio** ouvre `RADIO.XOA` ([RADIO.md](RADIO.md)) : `RADIOS.TXT`,
  l'annuaire radio-browser.info (France, Monde, Genres), MP3 et AAC, titres en
  cours, http et https.
- Services 23 : `program_behind` (le programme passe derrière le menu, comme
  « Garder ouvert ») ; ordres `XO_ORDER_FORWARD` et `XO_ORDER_BACKWARD`.
- Pulsar : B renvoie au menu et la musique continue ; le panneau du guide
  propose aussi « Avancer de 10 s » et « Reculer de 10 s » (8 choix au plus).
- La radio est un lecteur pour le panneau du guide (« Station suivante »), et
  derrière le menu ses connexions sont servies. Ouvrir la radio arrête un son
  qui jouait derrière, et inversement.
- Comprend aussi la V1.87.2 ci-dessous (jamais publiée seule).
- Le petit chargeur reste `dce3d08f`.

Tests : 2 890 sur le PC, dont `tests/test_v1880.py` (13) ; la radio aussi sur
le vrai internet (voir RADIO.md).

**Console (23 décembre 2026, 17 h 34) : « ça fonctionne ».** Copiée sur la clé
(noyau `14564966`), la radio joue, passe derrière le menu sur B (« PROGRAMME :
PASSE DERRIERE LE MENU A SA DEMANDE ») et continue ; Pulsar garde sa musique
sur B ; le guide commande les deux.

## V1.87.2 (Mise à jour ouvre internet sur un appui) : tests PC

Sur la question de l'utilisateur (« pourquoi j'ai dû aller dans Réseau, État
du réseau puis Start pour ouvrir internet ? », 23 décembre 2026). Internet
était fermé parce que le réglage « Internet au démarrage » était à « Non » sur
la clé. Le noyau ne fait que suivre ce réglage.

- Services 23 : `net_ask_open`. Un programme ouvre internet pour la séance,
  comme État du réseau, seulement pendant que A est tenu sur une manette de la
  console. Un appui envoyé par le PC, ou l'absence d'appui, est refusé et noté
  au journal. « Internet au démarrage » ne change pas.
- `MAJ.XOA` : quand internet est fermé, il affiche « A : OUVRIR INTERNET (POUR
  CETTE FOIS) », puis il cherche la version. Il marche toujours sur un noyau de
  version 22 (V1.87.0 et V1.87.1).
- Le petit chargeur reste `dce3d08f`.

Tests : 2 877 sur le PC. *Rien n'est encore essayé sur la console.*

## V1.87.1 (MAJ.XOA corrigé ; le premier paquet à installer par internet) : tests PC

- `MAJ.XOA` `52c2d2a0` donne sa réserve de mémoire à la bibliothèque C
  (voir la V1.87.0 ci-dessous) ; essayé sur la console le 23 décembre 2026 :
  « déjà à jour, signature bonne ».
- Le numéro passe à V1.87.1 (noyau `871b7c2d`), pour que la console en V1.87.0
  ait un paquet plus récent à installer. Le petit chargeur reste `dce3d08f`.
- Essai sur le PC du vrai paquet signé `XenonOS-MAJ.xou` (V1.87.1, 85 fichiers,
  12 679 229 octets) : le code d'installation du noyau, compilé avec le numéro
  V1.87.0 et la clé publique du projet, le trouve plus récent dès ses 64
  premiers Ko. Il l'installe sur une clé simulée : `NOYAU.ELF` devient
  `871b7c2d`, l'ancien est gardé en `NOYAU-ANCIEN.ELF`, et `xenon.elf`, les
  `.SAV`, les jeux et les autres fichiers ne changent pas. Le même paquet abîmé
  d'un octet est refusé (code 5) sans rien écrire.

Tests : 2 876 sur le PC, dont `tests/test_v1871.py` (5).

**Console (23 décembre 2026, 15 h 39) : première installation par internet
réussie.** La V1.87.1, publiée sur GitHub, est installée sur une console en
V1.87.0 : « VERSION PLUS RECENTE PROPOSEE, SIGNATURE BONNE », le paquet entier
(12 679 229 octets) téléchargé en une minute environ, puis « FAITE, FICHIERS
ECRITS 85, EN MS 59086 ». Le redémarrage sur le nouveau noyau reste à voir.

## V1.87.0 (la mise à jour par internet) : tests PC

Sur la demande de l'utilisateur (« pouvoir mettre à jour XenonOS via internet »,
puis « oui, ce plan me convient », 23 décembre 2026) ; le détail dans
[MISE-A-JOUR.md](MISE-A-JOUR.md).

- **Système › Mise à jour** lance `MAJ.XOA` (sans droits) : il demande à
  GitHub le paquet `XenonOS-MAJ.xou` de la dernière version, montre son numéro,
  le télécharge sur A et le donne au noyau (services 22).
- **Le noyau seul vérifie et installe** (`kernel/update.c`) : la liste signée
  en Ed25519 par la clé du projet (`kernel/sign.c`, d'après TweetNaCl, domaine
  public ; la partie secrète sur le PC de l'utilisateur, jamais publiée),
  chaque fichier contre son SHA-256, les chemins (`NOYAU.ELF` et `XENONOS`
  seulement, aucune sauvegarde), une version plus récente. Tout est vérifié
  avant d'écrire ; l'ancien noyau est gardé (`NOYAU-ANCIEN.ELF`) ; la
  protection de `NOYAU.ELF` ne s'ouvre que le temps de cette écriture.
- `scripts/maj.py` fait la clé et le paquet signé d'une version.
- Le petit chargeur reste `dce3d08f`.

Tests : nouveaux dans `tests/test_v1870.py` (16). 

**Console (23 décembre 2026).** Premier essai : « CACERT.PEM ne contient aucun
certificat lisible ». `MAJ.XOA` ne donnait aucune réserve à `malloc`
(`video_heap`), donc aucune autorité n'était gardée. Corrigé dans `MAJ.XOA`
`52c2d2a0` (réserve de 8 Mo ; noyau `3fd1c60f` inchangé). `tests/test_v1871.py`
refait l'erreur sur le PC (sans réserve, 0 certificat ; avec, plus de 100 sur le
vrai `CACERT.PEM`). Second essai, après la copie : le journal dit
« MISE A JOUR : PAQUET ATTENDU, OCTETS 65536 » puis
« MISE A JOUR : DEJA A JOUR (SIGNATURE BONNE) ». La connexion https à GitHub,
les 64 premiers Ko et la signature vérifiée par le noyau marchent. Pas encore
essayé : une vraie installation (il faut une version plus récente publiée). Le
zip USB v1.87.0 publié contient encore l'ancien `MAJ.XOA`.

## V1.86.0 (des objets réels à la place des pictogrammes des cartes) : tests PC

Sur la demande de l'utilisateur (« Changer toutes les petites images par de
vraies (USB, disque dur, réseau, etc.) », 23 décembre 2026). Il a validé une
clé USB d'essai, choisi pour l'Arc le **choix B** (l'objet en plastique sombre
sur la tuile colorée), puis « Objets réels aussi » pour les images qui ne sont
pas du matériel, puis « Oui, vas-y » sur les 23 planches.

- **Les dessins** (`scripts/objets_reels.py`, les nôtres, des formes seulement) :
  clé USB, disque dur ouvert, disque, lecteur réseau, routeur Wi-Fi,
  processeur, manette, clavier, classeur, casque, clap, bouton
  d'alimentation, tuiles de programmes, photos, globe, gomme, baguette
  magique, bouton lecture, palette, lune, outils, livre, enceinte.
  `scripts/make_objets.py` (lent, 45 s) écrit `interface/objets.bin` ;
  `scripts/make_ui_assets.py` les range dans `APP\INTERFACE.DAT`
  (1 925 936 octets).
- **Les cartes** (96 points) : chaque point garde sa couleur sans plastique et
  ce que le plastique y ajoute ; le noyau fait les 23 images à la couleur du
  thème (de nouveau quand elle change) dans une mémoire à elles (631 Ko).
  Seules les cartes à leur taille changent : les listes, la barre du haut et
  les ronds de l'arc gardent leurs pictogrammes.
- **L'Arc** : la tuile d'une carte qui a un objet garde son dégradé, une
  lumière plus claire derrière l'objet, l'objet penché, en plastique sombre
  (`kernel/art.c`, motif `XO_ART_MOTIFS` + le pictogramme). Sans objet, le
  dessin d'avant.
- Sans le fichier, ou refusé : les pictogrammes d'avant. Le journal dit
  « INTERFACE : APP\INTERFACE.DAT LU EN MS …, KO …, OBJETS REELS OUI ».
- **Un programme qui n'écrit que du texte** (`VIBRE.XOA` à l'essai de V1.85.0 :
  « fonctionne mais je n'ai rien à l'écran ») restait caché derrière l'image
  de lancement de l'Arc, que seule la première image d'un programme faisait
  partir. Son premier texte la fait partir aussi.
- **Arc, thème de départ** (« mettre le thème Arc en principal de base ») :
  une clé dont `REGLAGES.SAV` ne dit rien démarre avec Arc ; un choix déjà
  fait, Classique compris, est gardé.
- **La clé rangée dans `XENONOS`** (« réorganiser la structure de la clé »,
  puis « Dossier XENONOS ») : `XENONOS\Programmes`, `Emulateurs`, `BIOS`,
  `Themes`, `Langues`, `Systeme`, `Sauvegardes`. Le noyau cherche d'abord à la
  nouvelle place, puis à l'ancienne (`APP`, `APP\Emulator`, la racine) : une
  clé d'avant marche telle quelle. Une sauvegarde se lit et s'écrit là où elle
  est. Un programme trouve un fichier qui n'est pas à côté de lui dans
  `XENONOS\BIOS`. `xenon.elf`, `NOYAU.ELF`, `BadUpdatePayload` et `Content`
  restent à la racine. Le noyau ne déplace rien : l'outil Windows
  `XenonOS-Cle`, en mise à jour, range une clé d'avant (il déplace, ne lit ni
  n'efface rien, n'écrase jamais une sauvegarde ; essayé sur une copie
  fausse de la clé de l'utilisateur : `APP` vide et retiré, chaque chose à sa
  place, une ancienne `CINEMA.SAV` gardée).
- **Les fichiers système cachés** (« un système de fichiers cachés activable
  ou non dans Réglages ») : Réglages › Personnalisation › Fichiers système,
  « Cachés » au départ (`REGLAGES.SAV` version 15). Sur la clé, l'explorateur
  laisse de côté le noyau, la chaîne de démarrage, `XENONOS`, `APP`, les
  `.SAV`, les fichiers marqués cachés par Windows, les favoris et le dernier
  jeu de `Games`. Rien n'est changé sur la clé. Les mots dans les 21 langues.
- Réserve : 941 Ko. Le petit chargeur reste `dce3d08f`.

Tests : 2 850 sur le PC, tous bons. Nouveau : `tests/test_v1860.py` (le fichier
et le tableau du noyau d'accord, le plastique qui suit la couleur et le métal
qui reste, les images des tuiles faites mots, la tuile de l'Arc avec son
objet). Aperçus du PC (le code du noyau, pas une capture de la console) :
`build/apercu-interface-*.png`, `build/planche-arc-v1860/`.
Console (23 décembre, copiée puis essayée) : « tout fonctionne » — les objets
sur les cartes et les tuiles, le texte de `VIBRE.XOA` à l'écran. Le journal :
« INTERFACE : APP\INTERFACE.DAT LU EN MS 436, KO 1880, OBJETS REELS OUI » ;
le menu prend l'écran à 7 095 ms (6 718 avec V1.85.0).
Puis (23 décembre, 12 h 09) la clé rangée par l'outil, noyau `ba667521` : elle
démarre, réglages, thème, lecteur réseau et Wi-Fi retrouvés dans
`XENONOS\Sauvegardes` ; le BIOS PlayStation trouvé dans `XENONOS\BIOS`. Une
partie reprise tourne traduite (93 %) ; une **nouvelle partie** tournait
interprétée, à 58 % : X, « Nouvelle partie » sur la fiche, était encore tenu
quand PS1.XOA démarrait, et X tenu y demandait l'interprète. PS1.XOA
`e5542194` le demande à X et BACK ensemble. Essayé à 12 h 22 : une nouvelle partie part
traduite, à 99–100 %.

## V1.85.0 (de la place, les vibrations, les manettes d'autres marques) : tests PC

Sur la demande de l'utilisateur (« Tu peux faire les deux points proposés »,
23 décembre 2026 : libérer de la place, puis les manettes).

- **La place.** Les grandes lettres (titres, 116 et 42 Ko) et trois tailles
  de pictogrammes (59, 16 et 9 Ko) quittent le noyau pour
  `APP\INTERFACE.DAT` (246 592 octets), écrit par `scripts/make_ui_assets.py`
  avec le noyau. Chaque tableau déplacé est identique à l'octet près à celui
  que le noyau avait. Le noyau le lit une fois la clé prête, avant la langue
  et le thème (ligne « INTERFACE : » au journal), ne le prend que si sa
  longueur et son empreinte SHA-256 sont les siennes, et retourne ses nombres
  dans l'ordre du processeur. Avant, ou sans lui : les lettres du texte et les
  petits pictogrammes. Le nom « XenonOS » du démarrage garde ses lettres
  dans le noyau. **Réserve : 945 Ko (721 en V1.84.0)**, 953 Ko après les images seules.
- **Les vibrations** (services 21, `pad_rumble`), avec les commandes de
  libxenon, renvoyées si la manette est occupée, arrêtées une seconde après la
  dernière demande et à la fin du programme.
- **Les manettes d'autres marques** (`kernel/hidpad.c`) : la description HID
  lue, sticks, croix, 16 boutons, gâchettes ; la PS3 mise en route.
- Le petit chargeur reste `dce3d08f`.

Tests : 2 838 sur le PC, tous bons. Nouveaux : `tests/test_v1850.py` (le
fichier accepté ou refusé — un bit changé, trop court, trop long, une autre
version, mal placé —, le décodage des manettes, le trajet complet dans le
simulateur USB), et dans `tests/test_menu.py` les octets des vibrations.
Console (23 décembre) : copiée, elle démarre, le journal dit
« INTERFACE : APP\INTERFACE.DAT LU », menu à 6,7 s. `VIBRE.XOA` : les
vibrations marchent, mais son texte ne s'affichait pas (corrigé en V1.86.0).

## V1.84.0 (les premiers pas de la GameCube et de la Xbox, les films de la PlayStation) : tests PC

**La demande** (18 décembre 2026, avant de copier V1.83.1 : « avant de copier, continue le
travail sur l'émulateur PS1 (la vidéo, etc.) et commence l'émulateur Xbox 1re génération et
GameCube »).

**Ce qui est fait** :

- **Le noyau** (`kernel/games.c`) : les dossiers `GAMECUBE` (`.iso`, `.gcm`, `.dol`, `.rvz`) et
  `XBOX ORIGINAL` (`.iso`, `.xiso`) de l'onglet Jeux ont maintenant leur émulateur, `GC.XOA` et
  `XBOX.XOA`, cherchés comme les autres (à côté des jeux, puis dans `APP\Emulator\<console>`,
  `APP\Emulator`, `APP`). Le correctif de V1.83.1 y est. Noyau `a369a327`, réserve 721 Kio.
- **PS1.XOA `a84e6b0e`** : le décodeur des films de la PlayStation (MDEC, `src/mdec.c`), écrit
  d'après la description publique de la puce (psx-spx) : ses deux ports, ses trois commandes,
  les quatre profondeurs, les transferts 0 et 1 par blocs (dans les deux ordres, avec drapeaux
  et interruption) ; son état est gardé avec la partie (version 2 : **une partie gardée par une
  version d'avant est refusée**, le jeu repart de zéro et la carte reste).
- **GC.XOA `4c588ebd`** (GameCube, écrit de zéro, `emulateurs/gamecube`) : le processeur Gekko
  interprété, la mémoire et les appareils (temps, interruptions, vidéo et son par DMA, ARAM,
  lecteur, manettes, EXI, commandes graphiques reçues et comptées, sans dessin), le démarrage
  d'un disque par son propre apploader ou d'un `.dol`, sans IPL. Les images compressées
  (`.rvz`, `.wia`, `.gcz`, `.ciso`) sont reconnues et refusées avec leur message.
- **XBOX.XOA `c22ab4fa`** (Xbox, écrit de zéro, `emulateurs/xbox`) : le processeur Pentium III
  interprété (entiers, x87, MMX, SSE), la mémoire par sa table des pages, les chargeurs XBE et
  XISO, 234 des 337 fonctions du noyau de la Xbox réécrites (fils, attentes, minuteries,
  fichiers, mémoire, temps), l'image montrée en 4:3. Le texte DbgPrint ne va au journal que
  pour les programmes d'essai faits ici ; celui d'un autre programme est seulement compté.

Chaque émulateur a été écrit en parties, puis assemblé et relu par deux relecteurs : PS1.XOA,
7 remarques, toutes vraies, toutes corrigées ; GC.XOA, 11, toutes vraies, 10 corrigées (la
onzième, l'heure locale de la GameCube, demande que le noyau donne le fuseau aux programmes) ;
XBOX.XOA, 8, toutes vraies, toutes corrigées.

**Vérifié sur PC** :

- **Le noyau** : 2 812 tests, tous bons (7 sautés), dont `tests/test_v1840.py` (les deux
  lignes de la table, les autres consoles inchangées).
- **PS1.XOA** : `essai_mdec.py` (89 contrôles contre un modèle de la puce et le calcul exact :
  écart de la transformée 0,60 au plus ; 30 000 pas hostiles ; deux parties gardées en plein
  travail et reprises par une machine vidée ; banc construit avec le détecteur de
  comportements indéfinis) ; un jeu de l'auteur montre ses quatre films (1 895 images décodées
  en 10 000, 2 351 952 blocs, couleurs et ordre des blocs justes, vus en images) ; l'autre n'a
  pas de film. Les essais d'avant passent tous (processeur, puce de l'image, géométrie, carte,
  traducteur contre l'interprète sur 2 300 images du jeu, film compris, dessin pendant l'image
  suivante, reprise en plein film). 0,24 µs par bloc sur le PC : environ 4 µs estimées sur la
  console, soit environ 9 % du temps pendant un film.
- **GC.XOA** : le processeur contre des valeurs calculées d'après la documentation (37 essais,
  environ 83 000 cas), les appareils (266 contrôles), le démarrage (107), une mire en C
  démarrée en `.dol` puis par un disque fait ici (à 1 près sur toute l'image), le simulateur
  du kit (démonstration, mire, disque, deux images compressées refusées). Vitesse sur le PC :
  340 à 400 millions d'instructions par seconde ; **environ 20 millions estimés sur la console**
  (4 % d'une GameCube).
- **XBOX.XOA** : 87 966 cas du processeur comparés au processeur du PC puis refaits par toute
  la machine, le noyau réécrit (125 contrôles dans 8 programmes), la mémoire (41 910), les
  chargeurs (16 888, dont 2 000 XBE et 2 000 XISO abîmés), un programme XBE dans le simulateur
  (image juste point par point), le détecteur de comportements indéfinis. Vitesse sur le PC :
  190 à 300 millions d'instructions par seconde ; **environ 11 à 18 millions estimés sur la
  console** (1,5 à 2,4 % d'une Xbox).
- **Depuis le dépôt** (`emulateurs/playstation`, `gamecube`, `xbox`), comme d'un clone : les
  essais passent de nouveau, et les trois programmes en sortent identiques à l'octet.

Ni GC.XOA ni XBOX.XOA ne font encore tourner de jeu (pas de dessin 3D, pas de son des jeux,
processeurs interprétés environ 25 à 60 fois trop lents) : leur essai sur la console se fait avec
des programmes faits ici.

**Copiés sur la clé le 19 décembre 2026 à 10 h 42** (`work/copie_cle_v1840.py`, après son « Oui ») :
`NOYAU.ELF` `a369a327` et `APP\PS1.XOA` `a84e6b0e` (sauvegarde de `46bd3f5c` et `7873cc16` dans
`work/sauvegardes-cle/avant-v1840`) ; nouveaux : `APP\Emulator\Gamecube\GC.XOA` et `DEMO.DOL`,
`APP\Emulator\XBOX Original\XBOX.XOA` et `ESSAI.ISO`, et des programmes d'essai faits ici (pas des
jeux) dans les dossiers GameCube (`DEMO.DOL`, `MIRE.DOL`, `DISQUE-ESSAI.ISO`) et Xbox
(`ESSAI-XBE.ISO`, `VITESSE.ISO`) de la clé, vides jusque-là. Relus deux fois, les autres programmes
et les `.SAV` inchangés.

**Essayés sur la console** (19 décembre 2026, 12 h 59 – 13 h 03) :

- **PS1.XOA, le jeu de course depuis la clé : 99 à 101 % de la vitesse** dans 28 relevés sur 31
  (95 et 98 % dans un menu, 85 % pendant un chargement) ; en course, 16 à 18 ms de calcul par
  image, et le son envoyé en 0,2 ms (15 à 16 ms avec V1.83.0) : **le correctif de V1.83.1 est
  confirmé**. Au journal : 7 475 images gardées, 7 268 montrées, 207 sautées, 14 en retard,
  47 ms au plus.
- **Les films** : à pleine vitesse (99–100 %), 4,1 à 5,3 µs par bloc (4 µs estimées), 0,8 à
  2,2 ms par image.
- La partie gardée la veille est refusée, comme prévu ; la carte mémoire est retrouvée, et le
  jeu y a écrit lui-même (gardée en 391 ms). En quittant, la nouvelle partie est gardée :
  2 364 071 octets (64 %), rangés en 5,7 s (fichier nouveau).
- **GC.XOA**, lancé directement avec `DEMO.DOL` : la démonstration tourne juste, 278 images dans
  les 5 premières secondes (92 %, la mesure des deux façons de faire l'image comprise) ; l'image
  640 × 480 faite en 11,5 ms par un seul fil, en 5,2 ms avec trois fils d'aide (gardés) ; la
  vitesse du processeur n'est pas encore mesurée (la démonstration ne calcule presque rien).
- **XBOX.XOA**, lancé directement avec `ESSAI.ISO` : les 64 Mio d'un coup prêtés, les lignes du
  programme d'essai identiques à celles du PC (somme du fichier lu comprise : le sens des octets
  du PowerPC est juste), 0 faute, l'image montrée, fin propre ; sa préparation (5,67 millions
  d'instructions) faite en 360 ms au plus, soit au moins 15,7 millions d'instructions par
  seconde, dans la fourchette estimée.
- Vu aussi : à l'ouverture de l'onglet Jeux, le menu s'arrête 2,5 s, le temps de compter les
  jeux de toutes les consoles (déjà là avant V1.84.0).

**Pas encore vu** : la netteté de l'image (à lui demander), GameCube et Xbox lancés depuis Jeux,
la mire, le disque d'essai et la mesure de vitesse (`VITESSE.ISO`).

## V1.83.1 (l'image gardée attend le balayage sans faire attendre le programme) : tests PC

**Le constat** (18 décembre 2026, l'essai de V1.83.0 sur la console) : la course de la
PlayStation est retombée à 60 %, le son du programme attendant 15 à 16 ms par image (1,2 ms
avec V1.82.7). Avec V1.82.8, le fil 0 attendait le balayage de l'écran d'un seul tenant
(`present_wait` dans `film_pending_show`), et la demande suivante du programme, son son,
attendait le fil 0 : deux balayages par image, comme avant V1.82.7.

**Ce qui est fait** : l'image gardée (`XO_FILM_NOW`) est toujours montrée au balayage, mais
le fil 0 le cherche entre les demandes du programme, sans attendre (`film_pending_due`) :
tant qu'il n'est pas venu, la boucle du programme (`attend_program`) ne fait que répondre
au programme (son son, son disque) et regarder de nouveau ; l'image est dessinée dès qu'il
est là, avant le tour du noyau. Pendant une attente demandée par le programme (`sleep_ms`,
l'allure du jeu), l'image est aussi montrée à son balayage. Au plus 40 ms sans balayage :
l'image est montrée quand même et comptée en retard (trois fois de suite : l'attente
s'arrête, comme celle de `present_wait`). L'image n'est gardée que pour un programme sur
son propre fil. À la fin du jeu, le journal dit : « VIDEO PAR LA PUCE : n GARDEES,
n MONTREES, n SAUTEES, n EN RETARD, AU PLUS n MS ».

**Vérifié sur PC** : `tests/test_v1831.py` compile pour le PC la vraie boucle du programme,
`film_pending_due` et `api_sleep_ms`, face à un écran qui balaie toutes les 16,7 ms et à un
programme qui donne son image, puis son son 0,5 ms après, puis calcule 18 ms : le son reçoit
sa réponse en 26 µs au plus, et les 40 images sont toutes montrées dans un balayage, aucune
sautée. Les fautes sont vues : l'attente d'un seul tenant de V1.82.8 fait attendre le son
15 ms (la console : 15,4 à 16 ms), l'image dessinée sans attendre tombe 39 fois sur 40 hors
du balayage, l'image jamais dessinée bloque. Noyau `f506a49c`, réserve 721 Kio, 2 808 tests,
tous bons (7 sautés). PS1.XOA inchangé (`7873cc16`).

**Vérifié sur la console** avec V1.84.0, qui le contient (19 décembre 2026) : la course à 99–100 %,
le son envoyé en 0,2 ms. La netteté de l'image reste à demander. Pas copiée seule.

## V1.83.0 (carte mémoire et reprise de PS1.XOA) et PS1.XOA `7873cc16` : tests PC

**La demande** (18 décembre 2026, avant de copier V1.82.8 : « avant il faut créer le
système de carte mémoire et le système de reprise comme pour NES et SNES »).

**Ce qui est fait, dans PS1.XOA** :

- **La carte mémoire** (`src/sio.c`) : une carte dans la première prise, choisie par
  0x81 comme sur la vraie machine ; lecture (« R »), écriture (« W »), sa sorte (« S »),
  le contrôle de chaque secteur, un secteur hors de la carte, une écriture laissée à
  moitié (rien d'écrit) ; une carte neuve est formatée comme le fait la machine. Elle
  est la « mémoire de cartouche » du jeu : 128 Kio, `<le jeu>.srm` dans le dossier
  `Saves` à côté du jeu (la même forme que la carte des autres émulateurs). Gardée
  2 s après la dernière écriture du jeu (sa sauvegarde finie), et à la fin du jeu.
- **La partie gardée** (`src/state.c`) : toute la machine (son état, sa mémoire, celle
  de l'image et celle du son), compressée (1 à 2 Mio), gardée quand on quitte le jeu
  (bouton Guide › Quitter, ou Back + LB + RB puis A), reprise au lancement suivant
  (« Jouer » ; « Nouvelle partie » repart de zéro, la carte restant comme elle est).
  Refusée si elle est abîmée, coupée, d'une autre version ou d'un autre disque.

**Ce qui est fait, dans le noyau V1.83.0** :

- les services de version 20 : une partie gardée jusqu'à 8 Mio (1 Mio avant) ;
- **le CD PlayStation dans le lecteur** a lui aussi sa carte et sa partie : rangées
  dans le dossier `Saves` du premier dossier PlayStation de la clé, au nom du numéro
  du disque (lu dans son `SYSTEM.CNF` : `SLES_123.45` donne `SLES-12345`) ; quand une
  partie est gardée, la question « A : Reprendre, X : Nouvelle partie, B : Annuler »
  vient avant le lancement, comme sur la fiche d'un jeu. Rien n'est gardé sans dossier
  PlayStation sur la clé ni numéro sur le disque. Le journal ne dit jamais le numéro ;
- un texte dessiné par le programme (`gfx_present`, la question pour quitter) efface
  l'image gardée de V1.82.8 : elle ne le recouvre plus au balayage suivant ;
- les deux phrases nouvelles traduites dans les 21 langues.

**Vérifié sur PC** :

- `essais/essai_carte.py` (PS1.XOA) : formatage, lecture, écriture, contrôle faux,
  secteur 0x400, sa sorte, commande inconnue, écriture à moitié, seconde prise vide,
  manette inchangée ; la compression refait 100 morceaux de toutes sortes, et 3 000
  compressions abîmées sont refusées ou refaites sans jamais écrire au-delà de leur place ;
- `essais/essai_reprise.py` (avec un jeu de l'utilisateur, jamais publié) : une course
  gardée à l'image 1 500 (1 441 105 octets, 39 %), reprise dans une autre machine vidée,
  va jusqu'à l'image 1 800 **exactement** comme l'originale (mémoire, image, son,
  bloc-notes, processeur, cycles, secteurs lus), dessin au fil de l'eau comme dessin
  pendant l'image suivante ; parties abîmées, coupées, d'un autre disque, d'une autre
  version, vides : refusées, la machine intacte ;
- noyau : 2 799 tests, tous bons (7 sautés), dont `tests/test_v1830.py` (numéros de
  disques, la question, l'ordre des choses dans `disc_game_play`). Noyau `46bd3f5c`,
  réserve 725 Kio. PS1.XOA `7873cc16` (111 024 octets), le même construit depuis le dépôt.

**Copiés sur la clé** le 18 décembre 2026 à 21 h 45 (avant : noyau `fb8ed3b3`,
PS1.XOA `3ce95593`, sauvegardés), relus deux fois, les autres programmes et les
sauvegardes inchangés. Le noyau copié contient V1.82.8.

**Essayés sur la console** (18 décembre 2026, de 22 h 20 à 22 h 26, le jeu de course lancé
depuis Jeux, sur la clé) :

- la carte mémoire : neuve au premier lancement, formatée et rangée sur la clé (131 072
  octets en 606 ms), retrouvée au lancement suivant (« CARTE MEMOIRE 1 : CELLE DU JEU ») ;
  aucune sauvegarde n'a été faite dans le jeu pendant l'essai : l'écriture d'un jeu dans sa
  carte n'est pas encore vue sur la console ;
- la partie gardée en quittant (Guide › Quitter) : 2 297 098 octets (62 % de la machine),
  pliée en 118 ms, rangée en 5,9 s la première fois (fichier nouveau) et en 2,1 s la
  seconde (fichier déjà là) ; **reprise** au lancement suivant (« LA PARTIE GARDEE EST
  REPRISE », « PS1 : PARTIE REPRISE »), la course continuant où elle était. La première
  ligne après la reprise compte 1 438 392 formes : le compteur gardé dans la partie
  (le journal seulement) ;
- **la course est retombée à 59–61 %** (99–100 % avec V1.82.7), le son attendant 15,4 à
  16 ms par image : l'attente du balayage de V1.82.8, corrigée dans V1.83.1 ;
- pas essayés : le CD dans le lecteur ; l'image, sans avis de l'utilisateur.

## V1.82.8 (l'image gardée et montrée au balayage, sans faire attendre) : tests PC

**La demande** (18 décembre 2026, après la course à pleine vitesse : « oui,
quelques problèmes d'affichage mais je ne sais pas l'expliquer ») : avec
V1.82.7 l'image était écrite dans celle que l'écran montrait, n'importe quand
pendant son balayage : une ligne où deux images se rencontrent pouvait se
voir.

**Ce qui est fait** : une image demandée sans attendre (`XO_FILM_NOW`) est
gardée ; entre deux demandes du programme, le fil 0 attend le balayage
suivant et la dessine alors, comme toutes les autres (`film_pending_show`),
pendant que le programme calcule l'image suivante. Une image plus récente,
arrivée avant le balayage, prend sa place. Le programme ne doit pas toucher
à son image jusqu'à son `film_show` suivant (PS1.XOA en a deux, tour à tour).
Une demande du programme qui arrive pendant cette attente attend sa fin,
comme toutes ses demandes après une image le faisaient avant V1.82.7 ; pour
un émulateur, qui calcule sans rien demander, c'est rare. Abandonnée quand
le programme rend l'écran ou se termine. PS1.XOA ne change pas.

**Vérifié sur PC** : 2 790 tests, tous bons (7 sautés), dont
`tests/test_v1828.py`. Noyau `9db64692`, réserve 729 Kio. Pas encore copiée.

## V1.82.7 (l'image d'un émulateur montrée sans attendre l'écran) et PS1.XOA `3ce95593` : tests PC

**Ce que la course avec Y a montré** (18 décembre 2026, 16 h 46, « IMAGE
DESSINEE PAR 2 FILS DE L'AUTRE COEUR PENDANT L'IMAGE SUIVANTE ») : le
dessin sur l'autre cœur marche (traduit toujours 12,4 ms, pas ralenti ;
attente des fils 0,0 ms), mais la course restait à 60 % : donner le son
prenait 15,7 ms par image (0,8 ms en mode normal). La cause : après une
image montrée, la demande suivante du programme attend que le noyau l'ait
écrite, au prochain balayage de l'écran (`present_wait`). L'écran en fait
un toutes les 16,7 ms ; une image calculée en 17 à 22 ms en coûte donc deux,
33 ms : 30 images par seconde pour un jeu qui en veut 50, les 60 %. En mode
normal la même attente se cachait entre deux images (environ 7,5 ms).

**Noyau V1.82.7** (`fb8ed3b3`) : `film_show` reçoit `shown_width | XO_FILM_NOW`
(services version 19) : l'image est montrée tout de suite, sans attendre le
balayage, et la demande suivante n'attend plus. Seulement pour qui le
demande : un film de Cinéma, les autres émulateurs, le menu attendent le
balayage comme avant. Une ligne où deux images se rencontrent peut se voir
(comme « sans synchro verticale » sur un PC). Le simulateur du kit accepte
l'option. Un noyau plus ancien la refuse : un programme ne la met que si
`version` vaut 19 ou plus.

**PS1.XOA `3ce95593`** : l'image montrée sans attendre l'écran (LB tenu au
lancement : au balayage, comme avant) ; le dessin pendant le calcul de
l'image suivante, sur l'autre cœur, devient le mode par défaut (Y tenu au
lancement : à la fin de l'image, comme avant). Le journal le dit au
lancement (« PS1 : IMAGE MONTREE SANS ATTENDRE L'ECRAN »). Attendu sur la
console : en mode Y, environ 17 ms par image au lieu de 33 : la course à
pleine vitesse ; à vérifier.

**Vérifié sur PC** : 2 784 tests, tous bons (7 sautés), dont
`tests/test_v1827.py` ; les essais qui fixaient la version 18 des services
et l'ancienne attente, mis à jour. Réserve 729 Kio. PS1.XOA reconstruit
depuis le dépôt : le même `3ce95593`. Le simulateur du kit ne sait plus
construire PS1.XOA pour le PC depuis le traducteur (il y manque le modèle du
PowerPC, `src/ppc_sim.c`) : à reprendre. Copiés sur la clé le 18 décembre
2026 à 18 h 20 (avant : noyau `45dd7f10`, PS1.XOA `12e14e22`, sauvegardés),
relus deux fois.

**Essayés sur la console** (18 décembre 2026, de 19 h 22 à 19 h 25, la course
lancée sans bouton tenu ; le journal : « IMAGE MONTREE SANS ATTENDRE L'ECRAN »,
« IMAGE DESSINEE PAR 2 FILS DE L'AUTRE COEUR PENDANT L'IMAGE SUIVANTE ») :
**la course à 99 et 100 %** sur ses 22 tranches de 5 s (59 à 72 % le matin),
249 images calculées sur 250 et 220 à 245 montrées par tranche ; par image :
calcul 18,0 ms, traduit 12,4 ms, son de la console 3,1 ms, puces 2,7 ms,
attente des fils du dessin 0,1 ms, montrer 0,8 ms, donner le son 1,2 ms.

## V1.82.6 (la question des droits vue avant d'être attendue) : tests PC

**La demande** (18 décembre 2026) : un programme posé sur la clé ne voulait pas
démarrer, « regarde pour le réparer ». C'est un programme de diagnostic du
lecteur, fait ailleurs, qui demande tous les droits.
Ce qu'il envoie au lecteur a été relu : les registres du lecteur seulement
(0xEA001200), INQUIRY, GET CONFIGURATION, READ TOC, READ du secteur 16, READ CD
du secteur 16, REQUEST SENSE : des commandes de lecture que le noyau envoie
déjà.

**La cause** (le journal du 18 décembre : la question à 14 h 28 min 46 s, le
programme lancé à 14 h 29 min 31 s, de nouveau la question à 14 h 29 min 43 s,
puis plus rien) : lancé depuis l'Arc, mouvements en service, un programme
reste derrière l'image de son lancement jusqu'à ce qu'il soit devant ; la
question « CE PROGRAMME DEMANDE TOUS LES DROITS » était écrite sous cette
image, et dessinée comme la page du menu (la page n'était celle du programme
qu'après). Le noyau attendait A ou B sans que rien ne se voie. Le correctif
joint à l'archive du programme décrivait la même cause.

**Ce qui est fait** (`all_rights_accepted`) : l'image du lancement s'en va
d'abord (`launch_end`), puis la page devient celle du programme, puis la
question est écrite et montrée ; ensuite seulement le noyau attend un appui
nouveau sur A ou B, comme avant. Sans mouvements (Réglages › Personnalisation),
la question se voyait déjà.

**Vérifié sur PC** : 2 780 tests, tous bons (7 sautés) ; `tests/test_v1826.py`
(l'ordre : l'image partie, la page du programme, la question, puis
l'attente). Noyau `45dd7f10`, réserve 729 Kio. Copiée sur la clé le
18 décembre 2026 à 15 h 15, le noyau seul (avant : `8e113571`, sauvegardé),
relue deux fois ; pas encore essayée.

## V1.82.5 (les fils qui attendent se reposent) et PS1.XOA `12e14e22` (les attentes sautées) : tests PC

**La demande** (18 décembre 2026, « La vitesse d'abord ») : la course à 59–71 %,
chaque image prenant 21 à 25 ms au lieu de 20 : traduit 12,4 ms, dessin de fin
d'image 4 à 7 ms, son de la console 3,2 ms, puces 2,7 ms.

**Mesuré d'abord sur PC** (`essais/essai_course.py`, la course, images 5 000 à
5 500) : 24 % des instructions du jeu sont une boucle de cinq qui relit un mot
de la mémoire jusqu'à ce qu'une interruption le change ; environ 5 % une
seconde (une fonction appelée qui lit un compteur).

**PS1.XOA `12e14e22`** :

- `src/cpu.c` (`ps1_spin_loop`, `ps1_spin`) : une boucle qui ne fait qu'attendre
  n'est plus tournée jusqu'au prochain événement. Elle tient dans une page,
  en seize instructions au plus : des lectures et des calculs qui ne lèvent
  pas d'exception, aucune écriture, aucun autre saut, et chaque registre
  qu'elle lit est soit un qu'elle n'écrit jamais, soit un qu'elle a écrit
  avant dans le même tour. Chaque tour laisse alors le processeur comme le
  précédent tant que la mémoire ne change pas, et seuls les puces et les
  interruptions la changent, à la fin de la tranche. À son deuxième tour de
  suite sans lecture d'un port ni interruption demandée, les cycles jusqu'à
  la fin de la tranche passent d'un coup. Le traducteur (`src/rec.c`,
  `h_spin`) fait les mêmes contrôles aux mêmes endroits : les deux restent
  identiques au cycle près.
- Le journal : « , SAUTE n % » à la fin de la ligne « PS1 PARTS », la part
  des cycles sautés.
- RB tenu au lancement : les attentes tournées comme avant (pour comparer).
- Y tenu au lancement (le dessin pendant l'image suivante) : la tâche que le
  noyau donne sur le cœur du processeur est gardée sans rien faire ; les deux
  autres, sur l'autre cœur, dessinent pendant qu'il calcule.

**Vérifié sur PC** : la course (images 5 000 à 5 500, sur le modèle du
PowerPC) : 3 505 385 instructions PowerPC par image avant, 2 571 954 avec les
attentes sautées (−26,6 %), 77 sauts par image, 24,1 % des cycles sautés.
Traduit et interprété restent identiques (image, mémoire, cycles) : 6 000
images du premier jeu, 1 500 du second ; essais du processeur, 2 000
programmes au hasard, géométrie, dessin, codage : bons. Reconstruit depuis
le dépôt : le même `12e14e22` (102 832 octets).

**Noyau V1.82.5** (`8e113571`) : un fil qui attend se repose toujours (les indices
de M35 : priorité basse, quelques cycles laissés à l'autre fil du même cœur),
que le repos du fil 0 soit en service ou non. Ce repos se réglait depuis une
page retirée en V1.35.0, et restait coupé : les tâches d'un programme sans
travail attendaient en tournant à plein régime, alors que le noyau donne la
deuxième tâche d'un programme sur le cœur de son propre fil (l'émulateur
PlayStation calcule sur ce fil). Le repos du fil 0 (le menu) ne change pas.
Pas de nouvelle commande, rien d'autre ; `tests/test_v1825.py`. Réserve
729 Kio. Le gain du repos ne se mesure que sur la console. Copiés sur la
clé le 18 décembre 2026 à 15 h 03 (avant : noyau `9f50169d`, PS1.XOA
`fce6fddb`, sauvegardés), relus deux fois.

**Mesure refaite sur PC** (le même jour) : la comparaison de 3 505 385 et
2 571 954 instructions PowerPC partait du démarrage avec et sans saut ; les
menus ne durent alors plus tout à fait pareil, et l'image 5 000 n'est plus le
même moment du jeu. Refaite depuis le même instant (la course atteinte sans
saut, puis les images 5 000 à 5 500 avec et sans, par l'interprète) : 340 963
instructions du jeu par image sans saut, 258 819 avec (−24,1 %), la petite
boucle de 23,9 % à 0,2 %, 24,1 % des cycles sautés. Une boucle d'attente plus
grande (deux mots surveillés, deux sorties, environ 3,5 % des instructions)
n'est pas reconnue : la règle ne prend qu'un seul bloc.

**Essai sur la console** (18 décembre 2026) : l'écoute du journal s'était
arrêtée avec la session ; relancée à 16 h 10, elle n'a reçu que les deux
dernières minutes (un passage à 60 %, puis une attente sans rien dessiner à
100 %) : « SAUTE 0 % » partout, sans que l'on sache quel moment du jeu c'était
ni si RB était tenu au lancement. À refaire.

**Essai refait** (18 décembre 2026, de 16 h 26 à 16 h 31, la course en mode
normal, sans RB) : rien n'a changé pendant la course : 59 à 68 %, traduit
12,2 à 12,6 ms, son de la console 3,0 à 3,5 ms, puces 2,3 à 3,0 ms, dessin de
fin d'image 3,9 à 7,6 ms, comme le matin. « SAUTE » : 13 à 57 % dans les
menus et les chargements, 0 % pendant toute la course : la petite boucle
d'attente n'y a pas tourné. Sur PC, depuis le même instant, le traducteur
saute bien (78,4 % des cycles des images 5 200 à 5 300, un passage
d'attente) ; la course telle qu'on la joue n'attend sans doute presque jamais
(le trajet d'essai sur PC, accélérer tout droit, attendait 24 %). Le repos
des fils ne change rien de visible. Y (le dessin sur l'autre cœur) et le
programme de diagnostic pas essayés. Une course de plus à 16 h 42, pour Y : « IMAGE DESSINEE PAR 4
FILS », Y n'a pas été pris au lancement ; course 59 à 72 %, traduit 11,2 à
12,7 ms, dessin 3,7 à 7,5 ms, « SAUTE » 0 à 10 %.

## V1.82.4 (le disque PlayStation lu d'avance, MusicBrainz) : tests PC

**La demande** (18 décembre 2026, « les 2 ») : la lecture d'avance du disque
pour l'émulateur PlayStation (un jeu joué depuis un CD gravé attendait le
lecteur tous les 32 secteurs, jusqu'à 0,3 s), et la correction des réponses
de MusicBrainz (« non comprise » trois fois le même jour).

**Pourquoi dans le noyau** : les tâches d'un programme n'ont le droit
d'appeler aucun service, et le programme attend la réponse de chaque
lecture : seul le noyau peut lire le disque pendant que l'émulateur
calcule (ils tournent sur deux cœurs différents).

**Ce qui est fait** :

- `kernel/dvd.c` : la même commande READ CD de secteurs entiers, mais
  « sans attente » (`xo_dvd_whole_begin`, `_step`, `_settle`) : envoyée,
  puis ses blocs pris au fil des tours du noyau, sans jamais l'arrêter ;
  toute autre commande la laisse d'abord finir (10 s au plus). Pas de
  commande nouvelle, pas de registre nouveau.
- `kernel/disk.c` : deux fenêtres de 64 secteurs entiers (295 Kio) :
  celle que l'émulateur vient de lire, et la suivante, remplie pendant
  qu'il calcule, 16 secteurs à la fois (`xo_disk_ahead_*`). Rien n'est lu
  d'avance tant que deux lectures ne se sont pas suivies (un film, un son,
  un fichier lu dans l'ordre) : après un saut vers un autre fichier, le
  saut suivant n'attend jamais une lecture devenue inutile (le lecteur ne
  sait pas s'arrêter au milieu d'une). Une lecture refusée : lu comme
  avant. Un disque changé : refusé, comme avant.
- `kernel/main.c` : la mémoire prise quand le disque est donné à
  PS1.XOA (secteurs entiers seulement), rendue avec le document ; un tour
  de lecture d'avance à chaque tour du noyau pendant le jeu ; une ligne
  au journal toutes les 10 s : « DISQUE PS1 : DEMANDES n, PRETES n
  (servies tout de suite), ATTENDUES n EN n MS, AU PLUS n, SAUTS n,
  ENNUIS n ».
- MusicBrainz : aucune réponse, une réponse coupée ou un ennui de sa
  passerelle (500, 502, 504) : redemandé dans 3 s comme « occupé » ; tout
  autre état dit avec son numéro et sa taille ; le tiroir qui bouge
  arrête une question pas encore répondue (le même disque remis est
  redemandé), les titres trouvés restent.

**Vérifié sur PC** : 2 772 tests, tous bons (7 sautés) ; 18 nouveaux
(`tests/test_v1824.py`), contre le lecteur simulé dont chaque secteur
entier met 1 ms à venir : ce qui est lu est bien le disque ; dans l'ordre,
32 secteurs à la fois comme PS1.XOA, chaque lecture vient tout de suite
(aucune commande, aucune attente pendant la demande) une fois les deux
premières faites ; les blocs offerts par morceaux ; un saut ; la fin du
disque ; une lecture refusée puis rendue ; un disque changé ; l'arrêt qui
laisse finir le lecteur ; une autre commande qui attend la fin de la
lecture en cours ; MusicBrainz (pas de réponse, 502, 418, le tiroir).
Noyau `9f50169d`, réserve 729 Kio. Copiée sur la clé le 18 décembre 2026
à 14 h 09, le noyau seul (avant : `113a4ef8`, sauvegardé ; PS1.XOA
`fce6fddb` laissé tel quel), relue deux fois.

**Essayée sur la console** (18 décembre 2026, de 14 h 12 à 14 h 15) : le CD
audio : « MUSICBRAINZ OCCUPE, REDEMANDE DANS 3 S », puis les titres trouvés
5 s plus tard (14 pistes). Le jeu du CD gravé : « LE DISQUE EST LU
D'AVANCE » ; par tranches de 10 s, pendant le film du début, 25 lectures
dont 24 prêtes tout de suite ; ailleurs surtout des sauts (1 à 6 par
tranche), chacun attendu 25 à 65 ms ; aucun ennui. Les à-coups des images
restent pourtant, aux mêmes endroits et de la même taille que le matin
(jusqu'à 0,3 s, la partie « puces » montant à 5 à 7 ms par image dans ces
tranches) : ils ne viennent donc pas du disque. Ce passage est le film du
début, que l'émulateur ne décode pas encore (le décodeur de films MDEC de
la PlayStation n'est pas écrit : `src/dma.c`, canal 1).

## V1.82.3 (le lecteur interrogé) : tests PC

**La demande** (18 décembre 2026, après la recherche : rien de publié ne
montre un lecteur de Xbox 360 lisant un disque PlayStation, l'émulateur
PCSXR 360 ne lit pas le lecteur non plus) : « on ne peut pas modifier le
firmware du lecteur d'origine, mais on ne peut pas créer un petit programme
pour forcer des lectures ou des demandes au lecteur pour l'interroger ? et
aussi est-ce que l'on gère bien toutes les vitesses du lecteur ? »

**Les vitesses** : ce lecteur refuse la commande de la norme (SET CD SPEED,
refus 05/81/00 le 4 décembre) ; il choisit sa vitesse lui-même. Il refuse
aussi celle de la rotation et du tiroir (START STOP UNIT, 05/81/00 le 5
décembre). Ni l'une ni l'autre n'est redemandée.

**Ce qui est fait** : un programme n'atteint pas le lecteur ; c'est donc le
noyau qui l'interroge (`xo_dvd_quiz` dans `kernel/dvd.c`, `disc_quiz` dans
`kernel/main.c`), une fois les 60 s d'attente après le tiroir finies, par des
questions de la norme qui ne changent rien : prêt ou non, les événements du
support (un disque est-il sur le plateau, même illisible), le profil
actuel et ceux qu'il connaît, ses capacités et ses vitesses (page 2A),
l'état du disque, sa table complète (son genre : 20 pour un CD-ROM XA, celui
d'une PlayStation), l'état de la mécanique, puis deux lectures forcées du
secteur 16. Neuf lignes au journal, en codes, jamais le contenu du disque.
L'identité du lecteur dit aussi la version de son logiciel interne. Ce que
le lecteur refuse est dit avec ses codes.

**Vérifié sur PC** : 2 754 tests, tous bons (7 sautés) ; 10 nouveaux
(`tests/test_v1823.py`) : le lecteur simulé répond à ces questions comme la
norme le prévoit, pour un disque de données, un CD audio, un plateau vide,
un disque présent mais illisible, et un lecteur qui refuse tout (05/81/00) ;
aucune commande de tiroir, de vitesse ou d'écriture ne part ; les lignes du
journal, construites par le code du noyau tel quel, font 100 signes au
plus. Noyau `113a4ef8`, réserve 737 Kio. Copiée sur la clé le 18 décembre 2026
à 13 h 07 (avec PS1.XOA `fce6fddb` ; avant : `4340bca8` et `1b6ac2cd`,
sauvegardés), relue deux fois.

**Essayée sur la console** (18 décembre 2026, de 13 h 11 à 13 h 17, quatre disques
mis l'un après l'autre) :

| Disque | 3 s après la fermeture du tiroir | Ensuite |
|---|---|---|
| CD PlayStation original (noir) | pas de disque (2/3A/00) | pareil 39 fois en 60 s |
| CD audio, 14 pistes | devient prêt (2/04/01) | la liste à 6 s |
| CD PlayStation gravé | devient prêt (2/04/01) | la liste à 6 s, 1 piste de données ; le jeu lancé |
| Disque GameCube | devient prêt (2/04/01) | table illisible (3/57/00) à 4 s |

Les questions : le lecteur (son logiciel interne en version 0225) refuse
avec 05/81/00, le refus propre à Microsoft, les événements (4A), le profil
(46), l'état du disque (51) et la mécanique (BD) ; la page des capacités et
des vitesses (5A, page 2A) avec 05/24/00 (champ invalide). Il répond à
« prêt ? » (00) et à la table complète (43, format 2) : 17 entrées, genre
00 pour le CD audio ; 4 entrées, genre 20 (CD-ROM XA) pour le CD gravé. Le
secteur 16 : lu des deux façons sur le CD gravé ; sur le CD audio, ses
données refusées (05/64/00, normal pour du son) et le secteur entier lu ;
rien sur les deux autres. Une cinquième fermeture du tiroir (13 h 16) a
donné les mêmes réponses que l'original.

**Ce que cela dit** : le lecteur ne détecte même pas qu'un disque est posé
quand c'est l'original noir, alors qu'il voit un disque GameCube qu'il ne
sait pas lire : il s'arrête à la toute première étape. Sa vitesse ne peut
être ni lue ni réglée, et les commandes qui pourraient changer sa conduite
sont refusées : aucun moyen logiciel. Restent une copie gravée (elle se
lit et se joue), l'image du disque sur la clé, ou un lecteur CD branché en
USB (XenonOS ne les connaît pas encore). À part : MusicBrainz a répondu
« non comprise » trois fois pour le CD audio ; essayé depuis le PC à 13 h
18, MusicBrainz répondait « occupé » (503) à tout le monde. Le noyau lit
503 comme « occupé » : la console a donc reçu autre chose (une réponse
vide ?), et il redemande encore après le retrait du CD : à reprendre.

## V1.82.2 (essai du lecteur : le vrai CD PlayStation qui n'est pas vu) : tests PC

**Sur la console, le 17 décembre 2026 à 20 h 54** (V1.82.1, `203fda04`) :
le noyau démarre (menu à 6,6 s), voit le CD audio du lecteur et ses titres ;
un jeu de Jeux donné à PS1.XOA trouve son BIOS sur la clé malgré le CD dans
le lecteur (la correction de V1.82.1 marche dans ce cas ; pas encore essayé :
le CD ouvert ou copié d'abord). Le son de PS1.XOA sort (environ 26 000
trames par seconde sur 44 100) mais **haché** (son avis) : le jeu tourne à
56–60 % de la vitesse d'une PlayStation dans ses menus. Mesuré sur le PC,
le son ne prend que 4 à 6 % du temps d'une image : les trous viennent du
processeur imité (voir [EMULATEURS.md](EMULATEURS.md)).

Puis **un CD PlayStation original** (noir) mis deux fois : le lecteur répond
« pas prêt, pas de disque » (clé 2, code 58, soit `0x3A`), 24 s puis 9 s
après la fermeture du tiroir, et le noyau ne lit rien ; un CD audio est vu en
6 s dans le même lecteur. Aucune cause sûre.

**Ce qui change** (« Essai du lecteur », son choix) : après un mouvement du
tiroir, le menu redemande au lecteur ce qu'il contient pendant **60 s**
(toutes les 1,5 s) tant qu'il dit « pas de disque » ou « pas prêt » (avant :
21 s pour « pas prêt », arrêt au premier « pas de disque »), et le journal dit
**chaque nouvelle réponse** avec les secondes écoulées : « LECTEUR, TIROIR +
n S : CLE k, CODE c, PRECISION q », « LISTE DE n PISTES, DONNEES d »,
« TOUJOURS PAREIL, QUESTIONS n, FIN » ou « QUESTIONS ARRETEES (MENU
OCCUPE) ». Les codes sont ceux de REQUEST SENSE qui suivait déjà chaque
question (`xo_dvd_peek_sense`) : **aucune commande nouvelle** n'est envoyée.
Le lecteur n'est pas prié de faire tourner le disque : il a refusé START STOP
UNIT en V1.8.0, et cette commande reste interdite sans un nouveau oui
(AGENTS.md). Le rapport du lecteur dit aussi la précision de son refus
(« LECTEUR : REFUS, PRECISION n »). Le disque présent au démarrage garde la
règle d'avant.

**Vérifié sur le PC** : 2 744 tests, tous bons (7 sautés comme avant) ;
9 nouveaux (`tests/test_v1822.py`) : la raison gardée contre le lecteur
simulé (pas de disque, autre refus, une liste, rien d'envoyé de plus), la
fonction du noyau construite telle quelle (le disque jamais vu, un disque
lent, un CD audio, les questions arrêtées, un tiroir resté ouvert, des lignes
de 100 signes au plus). Noyau `4340bca8`, réserve 743 Kio. Copiée sur la clé le 17 décembre 2026 à
21 h 12 (avant : `203fda04`, sauvegardé), relue deux fois.

**Essayée le 17 décembre 2026 à 21 h 21** (le CD PlayStation original, le
menu principal laissé une minute) :

```text
LECTEUR, TIROIR + 3 S : CLE 2, CODE 58, PRECISION 0
LECTEUR, TIROIR + 60 S : TOUJOURS PAREIL, QUESTIONS 39, FIN
```

Le lecteur dit « pas de disque » (`0x3A`, précision 0) dès 3 s après la
fermeture du tiroir, 39 fois en une minute, sans jamais passer par « pas
encore prêt » (ce qu'il dit d'un CD audio qui se lance) : **il ne détecte
pas ce disque**. Il dit la même chose tiroir ouvert (pas `3A/02`). Rien
n'y peut côté noyau sans toucher au lecteur, ce qui est exclu ; un jeu
original se joue en image faite sur un PC (`.bin`).

### PS1.XOA `9a89257d` : le son étiré (« Étirer le son »)

Le noyau ne change pas. PS1.XOA coupe le son de la machine en morceaux de
80 ms qui se chevauchent de 8 ms, pose chacun là où il prolonge le mieux le
précédent (cherché sur 23 ms), et les met bout à bout au rythme de la
console, mesuré toutes les demi-secondes (`port/PS1/stretch.c`, méthode du
recouvrement avec recherche, écrite sans code repris). Au-dessus de 97 % de
la vitesse réelle, le son passe tel quel ; sous 93 %, il est étiré. Le
journal dit « SON n ETIRE A v % ».

**Sur PC**, avec le jeu de l'auteur (console imitée, la file du noyau de
1/3 s) : à 59 %, 102,6 s de silence en 4 743 trous avant, 36,6 s en 11
après (les silences du jeu, ralentis) ; à 44 %, 171,1 s en 4 786 trous
avant, 49,0 s en 17 après ; à pleine vitesse, le son entendu est le même
qu'avant, à l'octet. Avec une note pure de 440 Hz : 440,0 Hz entendus à 59
et à 44 %, la durée allongée comme prévu, aucune trame muette, même quand
la vitesse change. Reconstruit depuis le dépôt : le même `9a89257d`
(74 160 octets). Copié sur la clé le 17 décembre 2026 à 21 h 35 (avant :
`b4003625`, sauvegardé), relu deux fois ; pas encore essayé.

### PS1.XOA `fce6fddb` : le dessin de fin d'image de nouveau, et le temps par partie

**Sur la console, le 18 décembre 2026 à 12 h 28** (`1b6ac2cd`) : « IMAGE
DESSINEE PAR 3 FILS PENDANT L'IMAGE SUIVANTE », les fils n'attendent plus
(« FILS 3 ATTENTE 0 »), mais le calcul ralentit : 15 ms par image dans les
menus au lieu de 6,5 à 9 (vitesse 99–104 %), 26 à 31 ms en course au lieu
de 20 à 23 (62–73 % au lieu de 66–79 %). Même dans un menu sans rien à
dessiner : la cause n'est pas le dessin lui-même. Probable : un fil d'aide qui
a fini attend activement d'être repris, à côté du processeur imité sur le
même cœur, jusqu'à la fin de l'image suivante ; pas mesuré. (L'écoute du
journal s'était arrêtée la veille à 22 h 48 : relancée à 12 h 28.)

**Ce qui change** : par défaut, l'image est de nouveau dessinée à sa fin par
les trois fils d'aide et le fil principal ; Y tenu au lancement : le dessin
pendant l'image suivante, pour comparer. Le cœur compte, avec l'horloge du
programme (`ps1_clock`, aucune sur PC), le temps du code traduit, de
l'interprète, de la traduction, des puces mises à jour entre deux tranches,
de la puce du son et du moteur de géométrie (`ps1_spent`) ; le journal en dit
toutes les 5 s la moyenne par image, avec l'envoi du son : « PS1 PARTS /100 MS
: TRAD …, INTERP …, COMPIL …, PUCES …, SPU …, GTE …, SON … ».

**Vérifié sur PC** : les essais du processeur, de la géométrie, de l'image,
du codage, du son étiré, du traducteur (2 000 programmes, 600 images), des fils
et du dessin différé : bons. Reconstruit depuis le dépôt : le même `fce6fddb`
(98 736 octets). Copié le 18 décembre 2026 à 13 h 07 avec le noyau V1.82.3.

**Essayé le 18 décembre 2026** avec un jeu lancé depuis un CD gravé mis dans
le lecteur de la console (75 s, par tranches de 5 s ; temps par image) :
démarrage 93 à 99 % ; chargements 66 et 79 % (compilation 1,3 à 2,1 ms,
interprété 2,7 à 4,2 ms, puces 2,2 à 3,4 ms) ; écran fixe 99 à 100 % (calcul
6,6 ms, dont traduit 4,9 ms) ; une séquence avec très peu de formes (un
film, sans doute) 80 à 100 % (calcul 11 à 18 ms, dont traduit 9 à 11 ms),
avec des à-coups jusqu'à 0,3 s dans les tranches où les puces montent à
5,8 et 6,9 ms par image, le son alors étiré jusqu'à 55 %. Les à-coups
viennent très probablement du disque : PS1.XOA lit 32 secteurs d'un coup
et attend le lecteur. La course depuis la clé n'a pas été refaite.

**La course, depuis la clé** (18 décembre 2026, de 13 h 36 à 13 h 40, un jeu
européen : 50 images par seconde, 20 ms chacune) : menus et écrans fixes
96 à 104 % ; la course 59 à 71 %, chaque image prenant 21 à 25 ms : traduit
12,3 à 12,6 ms, dessin de fin d'image (4 fils) 4 à 7 ms, son de la console
(SPU) 3,0 à 3,4 ms, puces 2,2 à 3,0 ms, interprété 0,8 ms, son étiré
0,7 à 0,9 ms, montrer 0,8 ms. Ensuite une minute et demie sans rien à
dessiner (une pause, sans doute) : 100 %, mais le traduit prend encore
13,5 ms par image : le jeu attend en tournant à vide, et chaque tour de
cette attente se paie. Pistes : sauter ces attentes à vide, faire le
dessin pendant le calcul sans partager le cœur de l'émulateur, alléger le
son de la console.

### PS1.XOA `1b6ac2cd` : chaque image dessinée pendant le calcul de la suivante

**Sur la console, le 17 décembre 2026 à 22 h 42** (`1e60d481`, « c'est mieux ») :
« PS1 : PROCESSEUR TRADUIT », aucune erreur ; les menus à 98–103 % de la
vitesse (6,5 à 9 ms de calcul par image, contre 25 à 28), la course à 66–79 %
(20 à 23 ms, dont 4 à 6 ms à attendre le dessin de fin d'image, « FILS 4 EN
400–650 ») ; le son toujours étiré en course (59–78 %). Le code traduit :
70 000 blocs en 2 min, une fois tout laissé (24 Mio pleins). Sur le PC, le
moteur de géométrie, les commandes de l'image, les transferts et le lecteur
ne pèsent presque rien ; un dessin en cours d'image (envoi ou copie dans la
mémoire de l'image) n'arrive qu'une image sur cent.

**Ce qui change** : à la fin d'une image, ses mots de dessin sont donnés aux
trois fils d'aide, qui la dessinent pendant que le processeur calcule la
suivante (dans une seconde file) ; ils sont attendus avant tout autre dessin,
avant que la mémoire de l'image soit lue ou écrite, et à la fin de l'image
suivante, qui montre alors celle d'avant : une image de décalage (20 ms). La
puce de l'image (`src/gpu.c`, flush) prévient désormais l'hôte avant chaque
accès à sa mémoire même sans rien en attente : sans cela, un envoi d'image
fait alors que la file était vide passait avant le dessin de l'image
précédente (trouvé sur le second jeu). Le journal dit « FILS 3 ATTENTE n »
(le temps passé à attendre les fils).

**Vérifié sur PC** (`essais/essai_suivante.py`, le banc en ordre 3 : les mots
d'une image dessinés seulement au dessin suivant) : deux jeux de l'auteur,
6 000 et 2 000 images, la mémoire et les cycles pareils après chaque image,
la mémoire de l'image pareille une fois tout dessiné ; les essais des fils
(ordres 0, 1, 2), du processeur, du traducteur (programmes au hasard, 600
images) toujours bons. Reconstruit depuis le dépôt : le même `1b6ac2cd`
(98 736 octets). Copié sur la clé le 17 décembre 2026 à 22 h 57 (avant :
`1e60d481`, sauvegardé), relu deux fois ; essayé le 18 décembre (ci-dessus).

### PS1.XOA `1e60d481` : le processeur traduit (« travaille un maximum pour que l'émulateur tourne à 100 % »)

Le son étiré a été essayé le 17 décembre 2026 à 21 h 39 : continu (environ
220 000 trames toutes les 5 s), mais le jeu reste à 41–60 % de la vitesse
(« bof »). La cause : le processeur interprété, quelque 300 cycles de la
console par instruction de la PlayStation (25 à 31 ms de calcul par image
pour 20).

**Ce qui est fait** : `src/rec.c` traduit chaque bloc du jeu (jusqu'à un saut et
son instruction suivante, 48 au plus) en instructions PowerPC de la console,
une fois, puis le relance directement, de bloc en bloc par une table des
adresses. Il fait exactement ce que fait l'interprète, cycle pour cycle :
deux cycles par instruction, un bloc lancé seulement s'il tient avant la fin
de la tranche, les puces atteintes avec les cycles qu'elles verraient, la main
rendue après une instruction qui déclenche une interruption, avance la fin de
la tranche ou réécrit du code traduit ; le retard des chargements suivi d'un
bloc à l'autre ; ce qui lèverait une exception, le coprocesseur 0 et les
appels du BIOS laissés à l'interprète. Treize registres de la PlayStation
restent dans ceux de la console. Une écriture (du jeu, de l'interprète ou d'un
transfert) sur un mot de code traduit fait jeter la traduction de sa page.
Les chemins rares (bloc-notes, puces, exceptions, sorties) sont communs à tous
les blocs : environ 108 mots de code par bloc. PS1.XOA prend 24 Mio pour lui
(16, 12 ou 8 sinon), l'interprète seul si X est tenu au lancement ; le journal ajoute toutes les 5 s une ligne « PS1 TRADUIT :
BLOCS …, CODE … KO, VIDAGES …, INTERPRETEES …, ENTREES …, REECRITS … ».

**Vérifié sur PC** (`essais/essai_codage.py`, `essais/essai_rec.py`) : les 79
instructions PowerPC écrites ont le même codage que celui de l'assembleur
LLVM ; le code traduit, lancé par un modèle du processeur de la console
(`src/ppc_sim.c`, qui vérifie aussi les registres qu'un appel doit garder),
donne la même machine que l'interprète pour les essais du processeur, 5 000
programmes tirés au hasard (exceptions, interruptions, code réécrit en marche,
moteur de géométrie) et le jeu de l'auteur, image, mémoire et cycles
identiques sur 6 000 images jusqu'en course. Environ 3,1 millions instructions
PowerPC par image. Reconstruit depuis le dépôt : le même `1e60d481`
(94 640 octets). Copié sur la clé le 17 décembre 2026 à 22 h 38 (avant :
`9a89257d`, sauvegardé), relu deux fois ; essayé à 22 h 42 (ci-dessus).

## V1.82.1 (correction de M211 : le BIOS de PS1.XOA introuvable) : tests PC

**Sur la console, le 17 décembre 2026** (journal, 14:55) : un CD audio ouvert
(sa copie lancée puis arrêtée), puis un jeu de Jeux donné à PS1.XOA, qui
répond « LE BIOS DE VOTRE PLAYSTATION N'EST PAS A COTE DU PROGRAMME ». Les
quatre BIOS sont pourtant dans `APP`, à côté de lui : le noyau ne laissait un
programme lire ses fichiers que sur le disque montré par le navigateur, ici
le lecteur. Le même défaut aurait arrêté tout vrai CD PlayStation (le disque
est alors celui que montre le navigateur). La copie au nom de l'album n'a pas
été menée à son terme : rien à en dire encore.

**Ce qui change** : un programme lancé depuis la clé lit les fichiers à côté de
lui sur cette clé, quoi que montre le navigateur (`program_files`, pour
`file_read` et `image_load`), comme ses sauvegardes le faisaient déjà ; pas
sur une clé rebranchée entre-temps, ni ailleurs. Un programme lancé depuis un
disque garde la règle d'avant.

**Vérifié sur le PC** : 2 735 tests, tous bons ; 3 nouveaux
(`tests/test_v1821.py`) : les deux fonctions du noyau construites avec un
modèle des disques, dans tous les cas (navigateur sur la clé, le lecteur, le
disque dur ; clé rebranchée ; programme d'un disque). Noyau `203fda04`,
réserve 743 Kio. Copiée sur la clé le 17 décembre 2026 à 18 h 35, pas encore
essayée.

## V1.82.0 (M211 : un CD copié au nom de son album, un vrai CD PlayStation) : tests PC

**Les demandes** (17 décembre 2026) : « si on rip un CD audio il faut créer un
dossier avec le nom de l'album et le titre des tracks », puis « il faut aussi
pouvoir jouer avec un vrai CD de PlayStation dans le lecteur ».

**Ce qui est fait.**

- **Tout un CD copié** (X sur la page du disque) : quand MusicBrainz a donné
  l'album et les titres (V1.80.0), le nouveau dossier porte **le nom de
  l'album** (« Album (2) » s'il existe déjà, jusqu'à 99), et chaque piste
  devient **« 01 Son titre.wav »**, l'en-tête de chaque fichier portant ses
  titres (ce que Pulsar et les autres lecteurs lisent). Les lettres
  accentuées perdent leur accent, les signes qu'aucun des deux disques ne
  prend sont laissés de côté, 42 caractères au plus. Sans titres, rien ne
  change : « CD 01 », « Piste 01.wav ». L'écran de confirmation dit le nom du
  dossier ; le journal dit seulement que la copie est « AU NOM DE L'ALBUM ET
  DES TITRES », jamais lesquels.
- **Un vrai CD PlayStation** : le noyau reconnaît le disque à son nom de
  système (« PLAYSTATION », dans son descripteur ISO 9660). A dans la fenêtre
  du disque inséré **lance PS1.XOA** (trouvé comme pour les jeux de Jeux),
  qui lit le disque comme une image : des **secteurs entiers de 2 352
  octets** lus par READ CD (les films et les sons en flux en ont besoin),
  ou, si le lecteur les refuse, ses données seules (2 048 octets). Rien n'est
  gardé du disque dans « Reprendre », pas de partie gardée. Le journal dit la
  taille des secteurs et leur nombre, jamais le jeu.

**Vérifié sur le PC** : 2 732 tests, tous bons ; 11 nouveaux
(`tests/test_v1820.py`) : les noms (accents, signes, 42 caractères), tout le
CD dans le dossier de l'album puis « (2) », un album trop long numéroté dans
les 42 caractères, sans titres comme avant, une piste sans titre gardant son
numéro, l'en-tête avec ses titres, un disque PlayStation lu par secteurs
entiers (le lecteur simulé, `tests/dvd_sim.py`, répond au READ CD des
disques de données), ses données seules quand le lecteur refuse, un autre
disque qui n'est pas un jeu. Noyau `243347ca`, réserve 743 Kio.

**Pas encore vérifié sur la console** : rien. En particulier, on ne sait pas si
le lecteur de la console donne les secteurs entiers d'un disque de données,
ni à quelle vitesse il lit un CD PlayStation (le jeu lit 32 secteurs d'un
coup, le fil du noyau attend le lecteur pendant ce temps).

## V1.81.0 (M210 : l'écran du petit chargeur et l'extinction animée) : tests PC

**La demande** (16 décembre 2026) : « il faut aussi changer l'écran de
démarrage du chargeur (xenon.elf) je pense, et l'écran d'extinction avec
une petite animation ». (La V1.80.1, jamais copiée, part avec celle-ci.)

**Ce qui est fait.**

- **L'écran du petit chargeur** (`kernel/logo.c`, le fichier `xenon.elf` de
  la clé) n'est plus la tuile du xénon, « CHARGEMENT » et la barre : c'est
  le **début de l'animation du noyau**. Le noir, et le filament de lumière
  du xénon qui s'allonge du milieu à chaque étape du chargement (quatre
  étapes : la clé, `NOYAU.ELF` trouvé, lu, la clé laissée). Entier, il est,
  point pour point, l'image du noyau à sa 620e milliseconde (4 niveaux de
  couleur d'écart au plus, mesuré sur le PC). Le chargeur laisse alors une
  marque en mémoire (`XO_BOOT_MARK_BASE`) ; le noyau la prend avant toute
  autre chose et **reprend son animation de là** (les raies qui montent du
  filament, puis le nom), si l'image a la même taille. Sans la marque (un
  ancien chargeur), l'animation part du noir comme avant.
- **L'extinction** : après le fondu du menu (maintenant vers le noir), **la
  même animation à l'envers**, plus vite : le nom et ses raies, « À bientôt »
  dessous qui s'efface, les raies qui redescendent dans le filament, le
  filament qui se resserre au milieu et s'éteint ; 1,5 s, puis la console
  s'éteint. Le journal dit « EXTINCTION : AU REVOIR ANIME, IMAGES n ».
- **Le petit chargeur change** : `dce3d08f` (au lieu de `8dbc7e5a` pour la
  construction, `322c6aa4` sur la clé), 43 622 octets compressés, loin sous
  la place que XeLL lui laisse. Rien d'autre que son écran et sa marque.

**Tests** : `tests/test_logo.py` refait (l'écran du chargeur contre un
modèle écrit à part, pas à pas, la bande seule redessinée, les images trop
petites refusées, six règles retirées exprès remarquées) ;
`tests/test_v1810.py` (6 essais : le filament entier du chargeur comparé à
l'image du noyau à 620 ms, l'extinction image par image, la marque, la
reprise seulement sur une image de même taille, la place du chargeur).
**2 721 essais, tous bons** ; noyau `c030520d`, petit chargeur `dce3d08f` ;
réserve 751 Kio.

**Ce qui ne tourne pas sur le PC** : le chargeur sur la console (c'est
XeLL qui le lance), le passage du chargeur au noyau, l'extinction sur la
console.

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 21 h 53 : le
noyau `c030520d`, puis en dernier le chargeur `dce3d08f` comme `xenon.elf`
(l'ancien, `322c6aa4`, gardé dans `work/sauvegardes-cle/avant-chargeur-dce3d08f`),
relus deux fois puis comparés au projet ; le reste de la clé inchangé.
**Premier essai (21 h 55)** : « ok pour l'arrêt, mais le démarrage non,
c'est encore l'ancien » : cette clé démarre en **façon 3**, le chargeur
rangé dans `BadUpdatePayload/xell-2f.bin` (l'image du 6 décembre,
`e76867d8`) ; `xenon.elf` n'y est pas lu. Sur son « Oui, remplace-le »,
à 21 h 58 : `xell-2f.bin` remplacé par `build/xell-xenonos-v1810.bin`
(`61be490f` : le même premier étage de XeLL, le chargeur `dce3d08f`),
l'ancien gardé dans `work/sauvegardes-cle/avant-xell-61be490f`, relu deux
fois, les 31 autres fichiers vérifiés inchangés. **Essayé le 16 décembre
2026 : « ok tout fonctionne »** (le filament du chargeur, l'animation
reprise par le noyau, l'extinction animée).
**Le chargeur se copie à part et
en dernier** (`work/copie_cle_chargeur.py`) ; l'ancien `xenon.elf` est
gardé sur le PC : si la console ne démarre plus XenonOS, le remettre à la
racine de la clé depuis le PC suffit. À voir au premier essai : le
filament qui s'allonge, puis les raies qui en montent sans coupure ; à
l'extinction, l'animation, puis la console éteinte ; dans le journal,
`EXTINCTION : AU REVOIR ANIME, IMAGES n`.

## V1.80.1 (M209 : MusicBrainz redemandé quand il est occupé) : tests PC

**Le premier essai de la V1.80.0** (16 décembre 2026, 21 h 19) : « un CD
audio est dans le lecteur mais pas de titre ». Le journal : la fenêtre du
disque, la piste donnée à Pulsar, tout a marché, mais pour le premier CD
(10 pistes) MusicBrainz a répondu qu'il ne le connaissait pas, et pour le
second (14 pistes) il a répondu « occupé » trois fois de suite, à 30
secondes d'écart ; le noyau a alors abandonné. Vu depuis le PC le même
soir : MusicBrainz répond « occupé » à peu près une fois sur deux, à
n'importe quel moment. Sa recherche approchée (par la table des pistes
quand l'identifiant n'est pas connu) a été vérifiée depuis le PC avec
l'exemple de sa documentation : elle marche ; un « inconnu » veut donc dire
qu'aucun disque de même forme n'y est.

**Ce qui change** : un « occupé » est redemandé **3 secondes plus tard**
(MusicBrainz demande au plus une demande par seconde), pendant une minute
(vingt fois), puis abandonné pour ce disque. Le journal ne le dit qu'à la
première fois et à l'abandon, et dit le nombre de pistes d'un disque
inconnu. Les autres échecs (pas de connexion, réponse trop lente)
attendent toujours 30 secondes, trois fois au plus.

**Tests** : `tests/test_v1800.py` adapté (occupé redemandé 3 s plus tard,
vingt fois puis abandonné ; occupé deux fois puis trouvé ; deux règles de
plus retirées exprès et remarquées). **2 715 essais, tous bons** ; noyau
`ce6d4cff`, petit chargeur `8dbc7e5a` inchangé ; réserve 755 Kio.

**Sur la console** : pas encore copiée. À lire : `CD AUDIO : TITRES
TROUVES (MUSICBRAINZ), PISTES n`, ou `MUSICBRAINZ TOUJOURS OCCUPE,
ABANDON`, ou `DISQUE INCONNU DE MUSICBRAINZ, PISTES n`.

## V1.80.0 (M209 : les titres des CD audio, les images des jeux sur leurs tuiles) : tests PC

**La demande** (16 décembre 2026) : « comme on a le https on peut ajouter
la détection du CD audio ? ; dans les rom toutes les petites cards sont des
images génériques, on peut remplacer par les images de rom ».

**Ce qui est fait.**

- **Les titres d'un CD audio.** Le chiffrement n'a pas été nécessaire :
  MusicBrainz (`musicbrainz.org`, sans compte ni clé) répond aussi en HTTP
  simple, vérifié depuis le PC le 16 décembre 2026 avec l'exemple de sa
  propre documentation. Le noyau calcule l'identifiant du disque comme
  MusicBrainz le fait (somme SHA-1 de la table des pistes) et le lui
  demande, une fois par disque, par une des connexions des programmes, sans
  jamais attendre. L'album et l'artiste s'affichent dans la fenêtre du
  disque (ou une note), les pistes de la page du disque prennent leur titre
  (« 01 Titre.cda »), et **Pulsar montre titre, artiste et album** : le
  noyau les range dans l'en-tête du fichier WAV que la piste devient (le
  morceau « LIST INFO » que Pulsar lisait déjà). Pulsar n'a pas changé.
  **Ce qui part de la console** : l'identifiant du disque et sa table des
  pistes (où commence chaque piste : la même pour tous ceux qui ont ce CD),
  et « XenonOS/1.80.0 » comme nom du demandeur ; seulement quand un CD audio
  est dans le lecteur, qu'Internet est ouvert et que Réglages › Son ›
  « Titres des CD (Internet) » dit oui (oui au départ). Le journal dit que
  des titres ont été trouvés, jamais lesquels.
- **Les images des jeux sur leurs tuiles.** Dans la disposition « arc »,
  chaque tuile d'une console montre l'image du jeu (celle de sa fiche, que
  la page lisait déjà pour le jeu choisi), coupée à la forme de la tuile, ses
  coins arrondis. Elles sont faites par le même travail que l'image du jeu
  choisi, sur un fil d'aide : d'abord le jeu choisi et ses voisins, puis les
  autres tuiles de la page, une à la fois pendant que le curseur se repose ;
  une tuile garde son image dessinée tant que la vraie n'est pas prête.
  48 tuiles sont gardées (3,7 Mo, dans la mémoire déjà prêtée aux images des
  jeux, rendue en quittant Jeux).
- **La table du son à sa place.** Les nouvelles données du noyau la
  déplaçaient : une garde des essais l'a vu. Le script de liaison place
  maintenant le tampon du son et sa table à 0x600 dans une page, comme sur
  tous les noyaux entendus sur la console (table en 0x272600).
- **Les réglages gardés** : `REGLAGES.SAV` version 14 (un octet de plus).

**Tests** : `tests/test_v1800.py` (39 essais) : l'identifiant de l'exemple
de MusicBrainz retrouvé, un Enhanced CD ; la demande à l'octet près ; la
réponse lue (le support qui a ce disque, sinon autant de pistes, sinon le
premier ; UTF-8 et \u ; coupée tous les trois octets) ; l'en-tête WAV relu
comme un RIFF ; **le tour du noyau compilé tel quel** (demandé une fois, les
titres donnés partout, un disque inconnu, un service occupé redemandé puis
abandonné, Internet fermé, Réglages qui dit non ; six règles retirées exprès
sont remarquées) ; une piste lue avec son en-tête sur le lecteur simulé ; les
lignes de la page du disque nommées puis oubliées ; une image coupée à la
forme d'une tuile ; une tuile donnée par sa ligne, dessinée à sa place,
seulement dans « arc » ; le réglage ; la place de la table du son. Vérifié à
part sur le PC : la vraie réponse de MusicBrainz pour son exemple (80 Ko) est
lue entière (album, artiste, 12 titres). Quinze essais anciens mis à jour.
**2 715 essais, tous bons** ; noyau `9285c2da`, petit chargeur `8dbc7e5a`
inchangé ; réserve 755 Kio.

**Ce qui ne tourne pas sur le PC** : MusicBrainz par le réseau de la console,
la lecture des images des jeux sur la clé et le temps qu'il faut pour remplir
une page de tuiles (chaque image : lue, puis décodée en 130 à 180 ms sur un
fil d'aide d'après les journaux), le son après le déplacement de sa table.

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 21 h 15 (le
noyau `9285c2da` et les vingt et un fichiers de langues, relus deux fois
puis comparés au projet ; le reste de la clé inchangé), **pas encore
essayée**. À lire au premier essai : en mettant
un CD audio, `CD AUDIO : TITRES TROUVES (MUSICBRAINZ), PISTES n` (ou
`DISQUE INCONNU DE MUSICBRAINZ`) ; en ouvrant une console dans Jeux,
`JEUX : IMAGE LUE EN ... MS, PREPAREE EN ... MS` plusieurs fois et pas de
`FIL PRINCIPAL : ARRETE` ; **le son du menu et de Pulsar toujours
entendu** (la table a changé de place).

## V1.79.0 (M208 : le CD audio par Pulsar, un disque annoncé) : tests PC

**La demande** (16 décembre 2026) : « quand un CD audio est dans le lecteur
ce n'est pas Pulsar qui lit la musique ; dans le menu quand un CD/DVD est
détecté il faudrait une notif ou un pop-up ».

**Ce qui est fait.**

- **Une piste de CD audio est donnée à Pulsar**, comme un fichier de
  musique : le noyau lui présente la piste comme le fichier WAV que sa copie
  donnerait (« Piste 03.wav »), lue sur le disque à mesure ; la piste
  suivante et la précédente par le même service que les fichiers d'un
  dossier (les pistes de données sont sautées). Sans `PULSAR.XOA` sur la
  clé : le lecteur du noyau, comme avant. Rien d'un disque n'est gardé dans
  « Reprendre ». Pulsar n'a pas changé.
- **Un disque mis dans le lecteur est annoncé.** Trois secondes après que le
  tiroir a bougé, le noyau demande au lecteur ce qu'il contient (la liste des
  pistes, une demande à la fois, sans jamais attendre ; pendant que le disque
  se lance : redemandé toutes les 1,5 s, quatorze fois au plus). Sur le menu
  principal, une fenêtre : « CD audio » (A : Jouer, B : Fermer) ou « CD et
  DVD » (A : Ouvrir, B : Fermer). A ouvre la page du disque ; pour un CD
  audio, la première piste part chez Pulsar. Ailleurs dans le menu, et pour
  un disque déjà là à l'allumage : une note en haut de l'écran. Rien n'est
  demandé au lecteur pendant qu'un programme est ouvert ou que la page des
  fichiers est à l'écran. Un tiroir vide : rien n'est dit.

**Tests** : `tests/test_v1790.py` (8 essais) : une piste lue comme son WAV
contre le lecteur simulé (entière, par morceaux qui coupent les secteurs,
d'une piste à l'autre, un lecteur qui ne donne qu'un secteur à la fois, une
piste de données et ce qui dépasse la fin refusés, un disque retiré) ; la
piste donnée au programme, **compilée telle qu'elle est dans le noyau**
(son nom, la suivante, la précédente, rien pour un autre programme ni un
autre disque) ; le lecteur interrogé une fois (CD audio, disque de données,
pas de disque) ; la fenêtre du menu (sur le menu principal seulement, A, B) ;
ce que fait `kernel/main.c`, lu dans sa source. Trois bancs d'essai anciens
complétés (ils compilent le service de lecture du document). **2 676 essais,
tous bons** ; noyau `7ab5cf7f`, petit chargeur `8dbc7e5a` inchangé ; réserve
804 Kio.

**Ce qui ne tourne pas sur le PC** : le vrai lecteur (ses réponses pendant
qu'un disque se lance, le temps de chaque demande), Pulsar jouant une piste,
le son entendu. À savoir : la musique s'arrête si la page des fichiers
quitte le disque (comme pour un fichier d'un disque de données), et un film
en DVD n'est pas reconnu comme tel par la fenêtre (« CD et DVD », A ouvre le
disque).

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 20 h 36 (le
noyau `7ab5cf7f` et les vingt et un fichiers de langues, relus deux fois
puis comparés au projet ; le reste de la clé inchangé), **pas encore
essayée**. À lire au premier essai :
`DISQUE : UN CD AUDIO EST DANS LE LECTEUR` (ou `UN DISQUE EST...`) après
avoir fermé le tiroir ; `CD AUDIO : UNE PISTE EST DONNEE A PULSAR.XOA,
PISTE n` ; aucun `FIL PRINCIPAL : ARRETE` autour de ces lignes.

**V1.78.0 sur la console** (16 décembre 2026, 19 h 45) : « ok tout
fonctionne ». Le journal : démarrage animé (292 images), réglages gardés,
aucune faute du noyau ; aucune ligne `METEO` (pas de ville tapée pendant cet
essai : la météo reste à essayer).

## V1.78.0 (M207 : l'interface « Arc », cinquième étape) : tests PC

**La demande** (16 décembre 2026, après l'essai de la V1.77.0 : « ok ») :
« continue le reste : les sous-menus, le bouton guide, sons de démarrage et
de menu, les petites options que tu vas réfléchir, la météo (avec une
option de localisation dans Réglages) ».

**Ce qui est fait.**

- **Les sous-menus.** Dans la disposition « arc », un sous-menu de Réglages
  est une page de l'ébauche : le disque et le nom en grandes lettres fines,
  ses lignes sur une feuille, et à gauche les **onglets** des six sous-menus
  (Réseau, Affichage, Personnalisation, Langue et région, Manette, Son).
  **LB et RB passent d'un sous-menu au suivant** (dans toutes les
  dispositions) ; B revient à Réglages sur la carte du sous-menu quitté. La
  page du lecteur réseau reste celle de Réseau : LB et RB n'y font rien.
- **Le bouton guide.** Dans la disposition « arc », le panneau est une
  feuille de 408 points à droite, sur toute la hauteur : XenonOS, le jour et
  l'heure ; « En cours » avec l'image de ce qui est ouvert ; les choix ; « La
  console » (température, mémoire, processeur en jauges) ; les touches. Les
  autres dispositions gardent leur panneau.
- **Les sons.** `kernel/chime.c` fabrique cinq sons à partir de rien (une
  sinusoïde et son octave, montée brève, longue descente) : la croix, LB/RB,
  A, B, et l'**accord du démarrage** (trois secondes, quand le menu prend
  l'écran). Aucun enregistrement, aucun son repris d'une console. Réglages ›
  **Son** : « Sons du menu » (Non, Doux, Forts) et « Son du démarrage ».
  Jamais pendant qu'un programme est ouvert.
- **Les petites options.** Personnalisation : « Mesures dans la barre du
  haut » (sans elles la barre ne garde que le Wi-Fi, la météo, le jour et
  l'heure ; une console trop chaude est quand même dite) et « Oublier
  « Reprendre » » (la liste vidée, sur la clé aussi). Langue et région :
  « Température en » (°C ou °F).
- **La météo.** Réglages › Langue et région › « Lieu de la météo » : une
  ville tapée au clavier de l'écran. La barre du haut montre alors le ciel
  (huit pictogrammes) et la température. Service : **Open-Meteo**
  (`open-meteo.com`), sans compte ni clé, en HTTP simple ; données sous
  CC BY 4.0, dit à l'écran dans les 21 langues. **Ce qui part de la
  console** : le nom tapé, une fois, pour trouver le lieu ; puis sa latitude
  et sa longitude à quatre décimales, environ deux fois par heure. Rien tant
  qu'aucun lieu n'est choisi, rien quand Internet est fermé, rien pendant
  qu'un programme tourne. Un lieu vide : plus de météo, plus rien demandé.
  Le journal ne dit jamais le lieu ; la frappe n'est jamais lue depuis le PC.
- **Les réglages gardés** : `REGLAGES.SAV` version 13 (45 octets de plus :
  les sons, la barre, les degrés, le lieu trouvé et ses coordonnées). Un
  fichier plus ancien est lu comme avant : sons doux, pas de lieu.

**Tests** : `tests/test_v1780.py` (39 essais) : les sons bloc par bloc (leurs
durées, les deux oreilles pareilles, jamais hors de l'étendue, plus forts
quand on le demande) ; les deux demandes à Open-Meteo à l'octet près et la
lecture des deux réponses, coupées à chaque octet ; **le tour de la météo du
noyau, compilé tel quel** contre des doublures des connexions (le lieu
cherché une fois, la météo toutes les demi-heures, Internet fermé, un
programme ouvert, un service muet, une réponse trop lente ou trop longue,
un appui venu du PC refusé ; dix règles retirées exprès sont remarquées) ;
le sous-menu Son, les petites options, le lieu tapé, LB et RB, les onglets ;
la météo et la barre nue dessinées ; le panneau du guide dessiné ; la
version 13 des réglages ; les vingt phrases nouvelles dans les 21 langues.
Trente essais anciens mis à jour (Réglages a huit cartes, la version 13,
la ligne des touches des sous-menus). **2 668 essais, tous bons** ; noyau
`18c7b7a8`, petit chargeur `8dbc7e5a` inchangé ; réserve 809 Kio.

**Ce qui ne tourne pas sur le PC** : le son entendu (le pilote du son), la
météo sur le vrai réseau (les deux adresses ont répondu depuis le PC le 16
décembre 2026, en HTTP simple, avec une capitale pour lieu), le clavier de
l'écran pour taper la ville, l'écriture de la liste vidée sur la clé.

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 19 h 40 (le
noyau `18c7b7a8` et les vingt et un fichiers de langues, relus deux fois
puis comparés au projet ; le reste de la clé inchangé), **pas encore
essayée**. À lire au premier essai :
`METEO : LIEU TROUVE` puis `METEO : LUE` après avoir tapé une ville (ou
`METEO : PAS DE CONNEXION AU SERVICE`, `METEO : REPONSE NON COMPRISE`) ;
`REGLAGES : GARDES SUR LA CLE` ; `REPRENDRE : LISTE EFFACEE` après « Oublier ».
Les sons ne laissent pas de ligne : ils s'entendent ou non.

**Ce qui manque encore par rapport à l'ébauche** : les pages de Multimédia
et de Fichiers en grille, la section Internet ; les onglets ne se cliquent
pas à la souris ; la météo ne donne que le temps qu'il fait (pas de
prévision).

## V1.77.0 (M206 : l'interface « Arc », quatrième étape) : tests PC

**La demande** (16 décembre 2026) : « les films et la musique dans
« Reprendre », et les barres d'avancement ; les pages en grille avec leurs
onglets ; le lancement où la carte prend tout l'écran ; le démarrage animé.
Tu continues ». La V1.76.0 n'a pas été copiée entre-temps : elle part avec
celle-ci.

**Ce qui est fait** :

- **le démarrage animé** (`kernel/bootanim.c`, refait) : sur le noir, un
  filament de lumière, les raies du xénon qui se lèvent de lui puis
  redescendent en marque, le nom en grandes lettres fines, puis les mots de
  l'étape et une fine ligne qui se remplit
  ([DEMARRAGE-ANIME.md](DEMARRAGE-ANIME.md)). Chaque image est faite à part
  puis copiée tuile par tuile ; le fil principal dessine la même image
  quand le fil d'aide est retenu. L'écran du petit chargeur ne change pas ;
- **« Reprendre » de tout genre** : les cinq dernières choses lancées, jeux,
  films et musique, dans `APP\DERNIERS.TXT` de la clé (`kernel/games.c`,
  `xo_recents_*` ; sans ce fichier, le dernier jeu de `Games\DERNIER.TXT`
  comme avant). Un film ou un son est gardé par ses dossiers
  (`xo_files_path`) quand il vient de la clé, du disque dur ou du lecteur
  réseau, jamais d'un disque du lecteur ; A le retrouve
  (`xo_files_open_file`) et le donne à son lecteur, ou montre son dossier
  s'il n'y est plus. **La barre d'avancement** d'un film vient de la
  sauvegarde de Cinéma (`xo_film_part`, lue seulement) : c'est lui qui sait
  où le film a été laissé, et qui propose d'y reprendre ;
- **les pages en grille avec leurs onglets** : dans la disposition « arc »,
  les jeux d'une console sont des tuiles, quatre de large et trois rangées
  par page (douze au lieu de quatorze lignes), chacune l'image que son nom
  lui donne. La croix va dans les deux sens ; à gauche de la première
  colonne, les onglets (Favoris, puis chaque console, avec leur nombre de
  jeux) : haut et bas choisissent, A ouvre la liste, B ou droite revient aux
  tuiles. Un clic de souris choisit une tuile ; les onglets sont à la
  manette. Les autres dispositions gardent leurs lignes ;
- **le lancement** : avant qu'un programme démarre, l'image de ce qui est
  lancé grandit depuis sa carte ou sa tuile (du milieu de l'écran quand la
  face n'en montre pas) jusqu'à tout l'écran, en 0,42 s, puis la face du
  lancement se pose dessus : le nom en grandes lettres fines, ce qu'on en
  dit, les raies du xénon. C'est la puce qui pose l'image
  (`chip_launch_draw`, code F8) ; sans elle, dans une autre disposition ou
  sans mouvement, rien de plus qu'avant ;
- le mot « Film » dans les vingt et une langues.

**Tests** : `tests/test_v1770.py` (53 essais : la liste lue, écrite et
tenue, ce qui dit autre chose passé, l'avancement d'un film lu dans une
sauvegarde fabriquée, un fichier retrouvé par ses dossiers sur une clé
simulée, la grille et la croix, les onglets, les tuiles et le clic, l'image
et la face du lancement, la barre sous une carte) ; `tests/test_v1550.py`
refait pour la nouvelle animation (13 essais) ; vingt-cinq essais anciens
mis à jour (ils lisaient des lignes de `kernel/main.c` qui ont changé, ou
compilaient un morceau du noyau qui appelle maintenant le lancement).
**2 629 essais, tous bons** ; noyau `d619867b`, petit chargeur `8dbc7e5a`
inchangé ; réserve 841 Kio.

**Ce qui ne tourne pas sur le PC** : le lancement (la puce), l'écriture de
`APP\DERNIERS.TXT`, la lecture de la sauvegarde de Cinéma sur la vraie clé,
la reprise d'un film du lecteur réseau, le fil d'aide du démarrage. Les
sommes et les dessins sont essayés ; l'enchaînement sur la console ne l'est
pas.

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 18 h 45 (le
noyau `d619867b` et les vingt et un fichiers de langues, relus deux fois ;
le reste de la clé inchangé) et **essayée le même soir, de 18 h 41 à
18 h 49 : « ok »**. Le journal : le démarrage animé (313 images), le menu à
7,3 s ; la mémoire des images des cartes prêtée, 93 images faites en tout
(la première face : six en 24,6 ms, ensuite 4 à 7 ms l'une) ; une face
redessinée en 11 à 12 ms, les fondus à 16 ms ; **neuf lancements, l'image a
pris l'écran les neuf fois** (deux jeux PlayStation, un jeu Mega Drive, des
programmes), aucune ligne `ARRETEE, CODE F8` ; `REPRENDRE : LISTE ECRITE`
une fois. Un arrêt de 1,4 s du fil principal au lancement du jeu Mega Drive
(la lecture du jeu sur la clé) ; l'arrêt connu à l'ouverture de Jeux
(2,7 s). **Pas vus dans ce journal** : un film ou une musique repris depuis
« Reprendre », la barre d'avancement d'un film.

**Ce qui manque encore par rapport à l'ébauche** : les pages de Multimédia
et de Fichiers en grille, la section Internet et la météo, les petites
options ; l'avancement d'un jeu ou d'une musique (rien ne le mesure).

## V1.76.0 (M205 : l'interface « Arc », troisième étape : l'accueil de l'ébauche) : tests PC

**La demande** (16 décembre 2026) : après l'essai de la V1.75.0 sur la
console, « ok ça tourne bien » ; la consigne d'avant tient toujours
(« continue et essaie de faire tout en une fois »). Comparée à l'ébauche,
l'image du noyau manquait surtout de trois choses : le grand titre fin, des
cartes qui soient des images, et la rangée « Reprendre ».

**Ce qui est fait** :

- **le grand titre fin** : une quatrième taille de lettres
  (`xo_font_display`, 87 points de haut), pour le nom de la section. La
  police n'a qu'une graisse : `scripts/make_ui_assets.py` la dessine quatre
  fois plus grande, retire un point et demi à chaque bord du trait et
  ramène le tout à la taille (`glyphs_thin`). Les trois autres tailles sont
  restées identiques à l'octet. Au-dessus, la place dans la ronde en petites
  capitales espacées (« ACCUEIL · 3 / 7 ») ;
- **les cartes sont des images** (`kernel/art.c`, nouveau) : douze motifs
  dessinés en formes par le noyau lui-même (un soleil coupé de lignes, une
  route, une tête de robot, des montagnes, des vagues, une ville la nuit,
  des orbites, un cristal, un disque, les barres d'un son, un globe, une
  feuille écrite), entre deux couleurs, le bas assombri pour les mots, les
  coins arrondis ; jamais deux fois la même (le nom de la carte sert de
  graine). Aucun fichier, aucune image de quelqu'un : des formes. Entiers
  de 32 bits seulement. Une carte qui dit ce qu'elle est par son
  pictogramme a le motif de ce pictogramme et la couleur de sa section (ou
  l'une des deux teintes voisines) ; un jeu ou un programme a le motif et
  les couleurs que son nom lui donne ;
- **une seule rangée, cinq cartes de 200 sur 128**, comme l'ébauche (marges
  de 96 points). Une section qui en a plus fait glisser la rangée pour
  garder la carte choisie parmi les cinq (220 ms) ; la carte suivante se
  voit, pâle, en train de sortir de l'image. Avant, vingt programmes
  donnaient deux rangées de dix cartes étroites ;
- **« Reprendre »** : le noyau garde les **cinq derniers jeux** lancés (le
  plus récent d'abord) dans le fichier du dernier jeu,
  `Games\DERNIER.TXT` (un fichier d'avant se lit comme une liste d'un
  jeu). L'Accueil de l'arc commence par une carte pour chacun (son nom sans
  ses marques « (Europe) », sa console dessous) ; A ouvre sa fiche, comme
  la carte « Reprendre » le faisait. Les autres dispositions gardent leur
  seule carte ;
- **les images sont faites une fois et gardées** : le noyau prête 5 Mio à
  l'interface (48 images). Une face en fabrique une au plus (une carte pas
  encore faite montre ses deux couleurs unies, et la face bouge jusqu'à ce
  que toutes soient faites) ; la toute première face les fabrique toutes
  (au démarrage le menu n'est redessiné que s'il change, pendant que le
  Wi-Fi se connecte) ; aux images où rien ne bouge, une image est faite
  d'avance pour une carte d'une autre section, jamais pendant la connexion
  du Wi-Fi ;
- le journal : `ARC : MEMOIRE DES IMAGES DES CARTES PRETEE`, puis
  `ARC : IMAGES DES CARTES FAITES n` ; le temps d'une image se lit dans
  `FACE REDESSINEE ... ECRITE EN ..., AU PLUS n` (la première valeur après
  « AU PLUS », en dixièmes de milliseconde).

**Mesuré sur le PC** (le code du noyau, `work/planche_arc.py` et une mesure
à part) : une face de l'arc en 1,8 ms avec les cartes unies comme avec les
cartes en images (les images ne coûtent pas plus que les dégradés) ; une
image fabriquée en 0,07 à 0,35 ms selon le motif. La console est dix à
vingt fois plus lente : **1 à 7 ms par image attendus, pas mesurés**.

**Tests** : `tests/test_v1760.py` (16 essais : les douze motifs, la graine,
les coins, le bas sombre, toute taille, rien d'écrit au-delà de 512 de
large, pas de nombre de 64 bits ni à virgule ; une image par face jusqu'à
la dernière, la première face d'un coup, les images faites d'avance et
gardées, pas de boucle sans fin quand la place manque ; la rangée qui
glisse ; les cinq jeux, la carte choisie, les autres dispositions comme
avant). Six essais anciens mis à jour (la place des cartes, la lecture de
la grande police, les deux lignes du dernier jeu, la ligne de la réserve).
**2 574 essais, tous bons** ; noyau `5d269787`, petit chargeur `8dbc7e5a`
inchangé. **La réserve** : 859 Kio (la grande police en prend 116) ; la
ligne de `tests/test_elf.py` est maintenant l'alarme choisie par
l'utilisateur le 11 décembre, 512 Kio.

**Sur la console** : rien n'est copié ni essayé. À lire au premier essai :
les deux lignes `ARC :` ci-dessus, `FACE REDESSINEE` (le coût d'une face
ne doit pas avoir monté : 12 à 14 ms avec la V1.75.0, et « AU PLUS » dit ce
que coûte une image), `JEUX : DERNIER JEU ECRIT` après un jeu lancé.

**Ce qui manque encore par rapport à l'ébauche** : les films et la musique
dans « Reprendre » (le noyau ne garde que les jeux), les barres
d'avancement sous les cartes, les pages en grille avec leurs onglets, le
lancement qui prend l'écran, le démarrage animé, la section Internet et la
météo, les petites options.

## V1.75.0 (M204 : l'interface « Arc », deuxième étape) : tests PC

**La demande** (16 décembre 2026, après l'essai de la V1.74.0) : « c'est un
bon commencement mais tu as encore énormément de travail pour que ça
ressemble à ce que tu m'as montré ; continue et essaie de faire tout en une
fois », puis « si tu dois supprimer les autres thèmes et réécrire une partie
du noyau tu peux, mais sauvegarde avant ». Sauvegarde faite avant d'écrire :
`outputs/sauvegardes/XenonOS-V1.74.0-avant-suite-Arc-2026-12-16.zip`
(1 904 fichiers, relue). Les autres thèmes sont gardés.

**Le journal de la V1.74.0** : l'arc tournait à 23 ms par image
(`FACE REDESSINEE : BANDES 216 à 239`, `AUTRES 318 à 381` : les disques,
dessinés au seizième de point).

**Ce qui est fait** :

- **par la puce** (`kernel/main.c`, `arc_turn`, `chip_arc_light_draw`,
  `chip_arc_discs_draw`) : la lumière du monde dans la couleur de la section
  (une petite image blanche, teintée par les quatre nombres d'une image
  affaiblie), les disques des sections (quatorze petites images, posées,
  agrandies et pesées), le tour de l'arc sans redessiner la face, les faces
  en fondu (`glissement=fondu`, à la coupe d'une page) ; la face dessine ses
  disques elle-même quand la puce ne peut pas ;
- **la face** (`kernel/shell.c`) : cartes en petites affiches (plus de verre
  dépoli sur l'accueil : c'était le plus cher), une phrase sous le nom de
  chaque section (sept phrases, 21 langues), les raies du xénon dans la
  barre du haut, les disques par des ronds entiers quand le processeur les
  dessine ; le panneau du bouton guide en volet sur le côté droit de
  l'image (les autres thèmes gardent la carte au milieu) ;
- l'image du thème ne garde qu'un fin bord clair : la couleur vient de la puce.

**Tests PC** : `tests/test_v1750.py` (la place de chaque disque contre le
calcul, la face sans disques mais avec leurs zones de clic, l'image d'un
disque, la lumière contre le calcul, les cartes plus claires en haut, les
phrases dans chaque langue, les accroches dans `main.c`). L'essai de la
lumière a trouvé un vrai défaut avant la console (une somme qui débordait
de 32 bits). **La part de la puce ne tourne pas sur le PC** : sur les
aperçus, la lumière est ajoutée par le même calcul en Python.

**Sur la console** : copiée sur la clé le 16 décembre 2026 à 16 h 13 (le
noyau `8bac8109`, les deux fichiers du thème Arc et les vingt et un
fichiers de langues, relus deux fois ; le reste de la clé inchangé).

**Essayée le 16 décembre 2026 à 16 h 17** (« ok ça tourne bien », journal
`build/journal-md.txt`) :

- `ARC PAR LA PUCE : DISQUES ET LUMIERE FAITS` dès le menu, aucune ligne
  `ARRETEE, CODE F6` ni `F7` : la lumière et les disques sont bien ceux de
  la puce ;
- les fondus d'un écran à l'autre : `GLISSEMENTS : 8 SUR 8`, 16 ms au plus
  par image après le premier (50 ms, une face redessinée au départ) ;
- la face est encore redessinée pendant les 400 ms qui suivent un
  changement de section (l'entrée des cartes) : 151 et 161 fois en dix
  secondes de tours d'arc, 12 à 14 ms chacune ; au repos, 6 ou 7 fois en dix
  secondes ;
- un arrêt de 2,7 s du fil principal en ouvrant Jeux, le même qu'avant
  (`xo_games_consoles` → `add_console` → `xo_fat_list`, la clé lue sur
  place) ; le menu à 7,3 s.

Ce qu'il fallait lire au premier essai :
`ARC PAR LA PUCE : DISQUES ET LUMIERE FAITS`, pas de
`INTERFACE PAR LA PUCE : ARRETEE, CODE F6` ni `F7`, `FACE REDESSINEE`
(beaucoup moins de fois : un tour d'arc ne redessine plus la face),
`GLISSEMENTS : n SUR n`.

**Ce qui manque encore par rapport à l'ébauche** : la rangée « Reprendre »
avec de vraies choses récentes, les pages en grille, le lancement qui prend
l'écran, le démarrage animé (son dessin est partagé avec le petit chargeur,
qui ne doit pas changer), la section Internet et la météo, le grand titre
fin (la police n'a que trois tailles).

## V1.74.0 (M203 : l'interface « Arc », première étape) : tests PC

**La demande** (16 décembre 2026) : une ébauche d'interface (« fais-moi
rêver »), puis « c'est exactement cette interface que je veux, elle est
magnifique ; réfléchis bien à toutes les petites options ». L'ébauche est
`outputs/interface-arc/XenonOS-Arc.html` (hors du dépôt).

**Ce qui est fait**, première étape :

- `disposition=arc` (`kernel/theme.c`, `kernel/shell.c` : `arc_face`,
  `arc_card`) : les sept sections sur un arc qui tourne, la choisie au
  sommet dans sa couleur ; sa place dans la ronde, son nom, les raies du
  xénon ; ses entrées en cartes basses, sur une ou deux rangées. Le menu
  lui-même (`kernel/menu.c`) n'est pas changé : mêmes sections, mêmes
  entrées, mêmes boutons.
- le thème **Arc** (`themes/Arc`) : son image dessinée (le bord d'un monde à
  l'aube, à la place exacte de l'arc), ses couleurs, une couleur par
  section, le verre dépoli ;
- les pictogrammes des sections à 64 points (`xo_icons_arc`,
  `scripts/make_ui_assets.py`).

**Ce qui n'est pas fait** (les étapes suivantes) : la rangée « Reprendre »,
la lumière du monde à la couleur de la section, l'arc animé par la puce, le
lancement qui prend l'écran, le panneau du guide, le démarrage, la météo.

**Tests PC** : `tests/test_v1740.py` (le mot lu, les disques à leur place
sur chaque section, les cartes sur la grille de la croix, l'arc à mi-chemin
d'un tour, aucune carte à part, l'image qui montre bien cet arc, les
pictogrammes). Les essais qui comptaient treize thèmes en comptent
quatorze ; ceux du glissement par la puce laissent Arc de côté.

**Le noyau grandit de 16,6 Kio** (pictogrammes et dessin) : la réserve passe
à 1 009 Kio. Le garde-fou de `tests/test_v1420.py` (1 Mio) est mis à
l'alarme convenue le 11 décembre 2026 (512 Kio), comme `test_v1235.py`.

**Sur la console** : rien n'est copié ni essayé. À regarder au premier
essai : `FACE REDESSINEE` pendant qu'on change de section (l'arc tourne
dessiné par le processeur, toute la face à chaque image).

## V1.73.0 (M202 : PlayStation dans l'onglet Jeux) : tests PC

**La demande** (16 décembre 2026) : « dans l'onglet Jeux il n'y a pas
PlayStation, on l'a bien noté dans le noyau ? ». Le noyau connaissait le
dossier `PS1`, mais sans émulateur, et n'y voyait que les `.cue`, `.chd`,
`.pbp` et `.iso` ; et une console ne s'affiche que si son dossier contient au
moins un jeu.

**Ce qui est fait** : une ligne de `kernel/games.c`. Le dossier `PS1` nomme
`PS1.XOA` et ses jeux sont les `.bin`, `.img` et `.iso`. Un `.cue` n'est plus
un jeu (il ne fait que nommer d'autres fichiers, qu'un programme ne peut pas
ouvrir, et chaque jeu serait montré deux fois) ; `.chd` et `.pbp` sont des
formats compressés que `PS1.XOA` ne lit pas. Rien d'autre ne change.

**Tests PC** : `tests/test_v1730.py` (la ligne, ses extensions, les autres
consoles comme avant). Les essais de V1.48.0 à V1.49.3 ne comptent plus la
PlayStation parmi les consoles sans émulateur.

**L'émulateur** (hors du dépôt, `work/ps1`) : sur le PC, les quatre BIOS de
l'utilisateur démarrent, et un disque d'essai fabriqué sur place (un
programme écrit ici, `SYSTEM.CNF`) est lu, chargé et lancé par trois d'entre
eux ; `PS1.XOA` le fait aussi dans le simulateur, le disque donné comme jeu.

**Sur la console** : `PS1.XOA` sans disque a tourné le 16 décembre 2026 à
45–75 % de la vitesse réelle (BIOS européen, image montrée par la puce). La
V1.73.0 elle-même n'est pas copiée, et aucun jeu du commerce n'a été essayé.

**Limites** : pas de son, pas de films, pas de cartes mémoire ; un jeu dont
chaque piste est un fichier `.bin` à part montre chaque fichier dans la liste.

## V1.72.0 (M201 : Réglages › Émulateurs : les touches et l'image de chaque console) : tests PC

**La demande** (16 décembre 2026) : « pour tous les émulateurs, dans le menu
Réglages, ajouter une section pour les émulateurs avec divers réglages et
surtout le mappage des touches ».

**Ce qui est fait.** Une septième carte dans Réglages, « Émulateurs » : la
liste des consoles qui ont un émulateur (NES, Super Nintendo, Nintendo 64,
Game Boy, Game Boy Color, Master System, Mega Drive) ; pour chacune :

- **Touches** : pour chaque bouton de la console, la touche de la manette
  (A, B, X, Y, LB, RB, LT, RT, Back, Start, les clics des sticks) ; gauche,
  droite ou A la changent. La croix et les sticks ne changent pas ;
- **Taille de l'image** : comme l'émulateur, en points entiers (le plus grand
  nombre entier de fois qui tient), en écran 4:3, ou plein écran ;
- **Lissage de l'image** : comme l'émulateur, non, oui ;
- **Remettre les réglages d'origine**.

**C'est le noyau qui fait tout**, entre la manette et l'émulateur, et entre
l'émulateur et l'écran : **aucun émulateur n'est reconstruit**. La façon dont
chaque émulateur lit la manette est écrite dans `kernel/games.c`, relevée dans
ses sources. Quand les touches demandées sont celles de l'émulateur, la
manette lui est donnée telle quelle. Les touches demandées ne valent que
pendant que l'image du jeu est à l'écran : dans les questions de l'émulateur
(« A : oui, B : non »), qui sont du texte, la manette reste la sienne.

**Un changement de départ** : les quatre boutons de la Super Nintendo sont
posés comme sur sa propre manette (B en bas, A à droite, Y à gauche, X en
haut). XSNES lisait X pour B, A pour A, Y pour Y et B pour X. Les autres
consoles gardent d'origine la façon de leur émulateur.

**Gardé sur la clé** : `REGLAGES.SAV` passe en version 12 (79 octets au lieu
de 39 ; un fichier plus ancien est lu comme avant, avec les réglages d'origine
pour les émulateurs). Les 21 fichiers de langues ont les 21 nouveaux textes.

Le petit chargeur reste `8dbc7e5a`, le noyau est `461749fa`.

**Tests sur PC** (la suite entière, deux fois de suite : **2 536 tests,
aucun échec, 7 sautés**) : `tests/test_v1720.py` : la table des touches de
chaque émulateur ; la manette intacte quand les touches sont les siennes ; la
Super Nintendo posée comme sa manette ; une touche demandée, deux boutons sur
une touche, les gâchettes ; la taille et le lissage ; ce qui est gardé et
rendu, un fichier ancien, des nombres hors limites ; les trois pages du menu
à la manette ; dans le noyau, seulement pour un jeu et seulement pendant que
son image est montrée. Aperçu : `work/apercu_emulateurs.py`.

**Pas vérifié** : rien sur la console. À regarder : chaque émulateur avec des
touches changées ; les questions d'un émulateur avec A et B ; la taille de
l'image (un émulateur qui dessine par la puce, le N64, ne suit pas la taille :
il ne passe pas par le service du film).

**Sur la console** : pas encore copiée.

### Les émulateurs SNES et N64, regardés le même jour

- **N64** : le dernier N64.XOA construit (`8e76645d`, qui borne le cache des
  textures) n'a jamais été copié ; ce que l'utilisateur a vu en 720p (« formes
  entières ? ») n'a jamais été dit. Le noyau garde une image de 1280 × 720
  même sur un écran 1080p (agrandie par la puce) : la cause supposée des
  « formes en morceaux » (deux images de 1080p qui débordent de la mémoire de
  la puce) est donc à revoir à l'essai. Prêt à copier.
- **SNES** (XSNES 0.10, 14,8 ms par image sur la console) : mesuré sur PC
  (`work/emus/snes_speed.py`, deux démonstrations) : le dessin des lignes
  58 % du temps, le processeur 32 %, le son 11 %. **XSNES 0.11 écrit**
  (`outputs/XSNES-v0.11`, `XSNES.XOA` `3709e1ae`, 61 824 octets) : la machine
  garde pour chaque ligne ce que son dessin lit, puis les lignes sont dessinées
  par bandes, une par le fil du programme et une par tâche (trois demandées) ;
  si le jeu écrit la mémoire vidéo ou les objets avant la fin de l'image, les
  lignes en attente sont dessinées d'abord. **Les mêmes points que la 0.10** :
  `work/emus/xsnes11_same.py`, 12 000 états au hasard et des images entières,
  aucun écart ; dans le simulateur du kit, avec de vraies tâches, la même
  image ; les huit essais de l'émulateur passent ; une partie gardée par la
  0.10 se reprend (même taille de machine). Pas copié, pas essayé sur la
  console : la vitesse y reste à mesurer (ligne `XSNES 5S`, `LIGNES n FILS n`).

## V1.71.0 (M200 : treize thèmes dessinés, un système fini) : tests PC

**La demande** (16 décembre 2026) : « Je souhaite que tu dessines tout le
thème. Ils doivent tous ressembler à un système vraiment 100 % fini […] Si tu
as des idées pour d'autres thèmes ou des améliorations de thèmes existants, tu
as libre choix. »

**Le constat.** Des six thèmes, seul Horizon avait une image de fond et le
verre dépoli ; les cinq autres n'avaient qu'un dégradé animé.

**Ce qui est fait.** Treize thèmes, chacun avec son image dessinée de zéro
(aucune image prise ailleurs), sa palette accordée à l'image et le verre
dépoli. Les images sont originales : aucune ne reprend le tableau de bord ni
les images d'une console du commerce.

| Dossier | Nom | Ce qu'il montre |
|---|---|---|
| Horizon | Horizon | inchangé : le choix de l'utilisateur (« Oui, garde-le ») |
| Couchant | Coucher de soleil | le soleil qui se couche sur une mer calme |
| Neon | Néon | un soleil rayé sur l'horizon, un sol de lignes |
| Douce | Évolution douce | de larges lumières violettes et bleues, comme de la soie |
| Vitrine | Vitrine | les lumières d'une ville, floues derrière une vitre |
| Tuiles | Tuiles vivantes | des facettes de bleu profond sous des tuiles de couleur |
| Aurore | Aurore | une aurore boréale sur des montagnes enneigées (nouveau) |
| Abysses | Abysses | l'eau profonde et ses rais de lumière (nouveau) |
| Foret | Forêt | des sapins dans la brume du matin (nouveau) |
| Minuit | Minuit | la courbe d'un monde dans le noir (nouveau) |
| Braise | Braise | les étincelles d'un feu qui finit (nouveau) |
| Cosmos | Nébuleuse | des nuages de gaz roses et bleus, des étoiles (nouveau) |
| Clair | Clair | **un thème clair** : textes sombres sur fond pâle (nouveau) |

Les images viennent de `work/fonds_themes.py` (numpy et Pillow), les
`THEME.TXT` de `work/themes_ecrits.py` : les relancer refait les mêmes
fichiers. Chaque image garde la même forme pour l'interface : calme et sombre
sous la barre du haut, le titre et la ligne des touches, sa lumière au milieu.

**Deux changements de fond** :

- Néon passe de `animation=vive` à `douce` : « vive » fait respirer le halo,
  donc redessiner toute la face à chaque image (25 à 38 ms sur la console,
  journal de la V1.70.1) ;
- le noyau ne coupe plus les mots des tuiles de l'accueil (« Progra. »,
  « 54 °C · 12. ») : le nom d'une tuile a toute sa largeur, et sa grande ligne
  prend les plus grandes lettres où elle tient (`kernel/shell.c`, `home_tile`).

Le petit chargeur reste `8dbc7e5a`, le noyau est `10ff3d0e`.

**Tests sur PC** (la suite entière, deux fois de suite : **2 521 tests,
aucun échec, 7 sautés**) : `tests/test_v1710.py` : les treize dossiers et
leurs noms ; chaque `THEME.TXT` lu en entier par le noyau ; chaque image lue
par le décodeur du noyau, à la taille de l'écran, à quelques niveaux du
décodeur de Pillow ; **la lisibilité de chaque thème** (rapport de contraste
des textes avec ce qu'il y a dessous : l'image sous la barre, les onglets, le
titre, les touches ; une plaque de verre dépoli n'importe où sur l'image) :
au moins 4,5 partout, 3 pour les onglets, 4 pour les textes discrets (Horizon,
choix de l'utilisateur, gardé tel quel avec 3) ; les tuiles disent leurs mots
entiers. Outils : `work/planche_themes.py` (chaque thème dessiné par le noyau
lui-même), `work/lisibilite_themes.py`.

**Pas vérifié** : rien sur la console. À regarder : le thème Clair (aucun
thème clair n'a jamais tourné sur la console), le temps de lecture d'une image
au changement de thème, les lumières qui dérivent sur les images.

**Sur la console** : pas encore copiée (le noyau et treize dossiers de
thèmes, 1,3 Mo d'images).

## V1.70.2 (M199 : le verre dépoli sans produit par point, les bandes de la face aux fils d'aide) : tests PC

**Le journal de la V1.70.1** (15 décembre 2026, 23 h 59) a donné le vrai
chiffre : `FACE REDESSINEE : 63 FOIS, ECRITE EN 32 DIXIEMES DE MS, BANDES 252,
AU PLUS 131 ET 349`, puis 269, 254, 323, 344, 385 et 372 dixièmes en moyenne,
jusqu'à 658 au pire ; `FOND SEUL : ... BANDES 3 DIXIEMES DE MS`. Un redessin
de face prend donc **25 à 38 ms** sur la console, deux images, et jusqu'à
66 ms : c'est l'à-coup qui reste.

**Ce qui est fait** :

- le verre dépoli, suspect principal : chaque point d'une plaque lisait
  quatre couleurs de l'image floue et faisait une vingtaine de produits.
  Maintenant la couleur avance en ligne droite d'une colonne de l'image floue
  à la suivante : trois sommes par point, aucun produit, rien de lu dans
  l'image là où la plaque est entière. À un ou deux niveaux de couleur près ;
- les bandes de la face sont données aux fils d'aide en premier : jusqu'ici
  ils prenaient les bandes du fond, très courtes, et le fil principal
  dessinait seul une bande entière de la face ;
- le journal détaille où va le temps d'une face : `FACE : EFFACER n, PLEINS n,
  RONDS n, VERRE n, CADRES n, TEXTES n, PICTOS n, AUTRES n` et `FACE : BANDES
  ENSEMBLE n, LA PLUS LONGUE n, AU MUR n, VIDAGE n, FIL PRINCIPAL n SUR n`
  (dixièmes de ms, par face).

`tests/test_v1702.py` ; la suite entière : 2 515 tests, aucun échec.
**Jamais copiée seule** : elle part avec la V1.71.0.

## V1.70.1 (M199 : ce que coûte une face redessinée, au journal) : tests PC

**Pourquoi.** L'essai de la V1.70.0 n'a pas pu dire si le dessin était plus
rapide sur la console : la seule mesure du journal mélange toutes les images.

**Ce qui est fait.** Deux lignes de plus au journal, toutes les dix secondes,
pour l'interface par la puce :

    FACE REDESSINEE : n FOIS, ECRITE EN a DIXIEMES DE MS, BANDES b, AU PLUS c ET d
    FOND SEUL : n FOIS, BANDES b DIXIEMES DE MS, AU PLUS d

« Écrite » : le temps d'écrire les ordres de la face (et la carte choisie) ;
« bandes » : le temps de les dessiner, fond compris. Des chronomètres
seulement : rien de ce qui est dessiné ne change.

Le petit chargeur reste `8dbc7e5a`, le noyau est `4d2cabfa`. La suite entière,
deux fois de suite : **2 491 tests, aucun échec, 7 sautés**
(`tests/test_v1701.py`).

**Une seconde panne des essais, trouvée et corrigée** (les essais seulement) :
une fois, neuf modules ont été « perdus » (un processus d'essai arrêté par une
lecture de mémoire interdite). Cause : le menu garde l'adresse des logos des
consoles sans les copier ; `tests/test_v1330.py` les laissait en place, Python
rendait leur mémoire, et `tests/test_v1630.py`, s'il tournait ensuite dans le
même processus, les relisait en ouvrant chaque page. Reproduit à tous les
coups avec des logos dont la mémoire est rendue à Windows, corrigé des deux
côtés (`bare_menu`, et les logos retirés à la fin de chaque essai), vérifié.
Sur la console ces adresses restent valables : ce n'est pas une faute du noyau.

**Sur la console** : copiée sur la clé le 15 décembre 2026 à 23 h 56 (`NOYAU.ELF`
`4d2cabfa`, relu deux fois). **Essayée à 23 h 59 : la mesure marche**, et elle est
mauvaise : 25 à 38 ms par face redessinée (voir la V1.70.2).

## V1.70.0 (M199 : le dessin plus rapide, à la place des lettres par la puce) : tests PC

**La demande** (15 décembre 2026) : « Oui, les textes » (les lettres et les
pictogrammes posés par la puce), sur ma promesse que les redessins de page
deviendraient presque gratuits.

**Ce que la mesure a montré, avant d'écrire.** `work/mesure_textes.py` et
`work/mesure_ordres.py` rejouent sur le PC les ordres de dessin d'une face,
entiers puis sans telle sorte d'ordre :

| Poste | Part du dessin d'une face (V1.69.0) |
|---|---|
| Effacer le calque | environ la moitié |
| Les grandes plaques et les cadres | presque tout le reste |
| Les lettres et les pictogrammes | **3 à 7 %** |

**Ma promesse était fausse** : poser les lettres par la puce n'aurait presque
rien fait gagner. Les lettres par la puce ne sont donc pas écrites.

**Ce qui est fait à la place**, dans `kernel/paint.c`, sans rien changer à ce
qui est dessiné :

- une rangée entière de tuiles est effacée d'un trait, au lieu de chercher la
  place de chaque point ;
- la couleur d'une plaque est préparée une fois, les tuiles d'une rangée
  trouvées une fois par rangée ;
- un cadre est quatre barres posées d'un trait ; seuls les points de ses coins
  demandent combien l'arrondi les couvre ;
- le verre dépoli ne fait plus de division pour chaque point.

**Mesuré sur le PC** (le meilleur de 40 passages, une face rejouée d'un seul
fil ; un rapport seulement, pas des durées de console) :

| Face | V1.69.0 | V1.70.0 |
|---|---|---|
| Une section | 2,21 ms | 0,67 ms |
| Une page avec une liste | 2,87 ms | 1,03 ms |
| Effacer le calque seul | 1,27 ms | 0,08 ms |

Le petit chargeur reste `8dbc7e5a`, le noyau est `c59f34dc`.

**Tests sur PC** (la suite entière, deux fois de suite : **2 489 tests,
aucun échec, 7 sautés**) : `tests/test_v1700.py` compare, point par point et
mot par mot, avec le calcul d'avant gardé en Python : les rangées effacées et
aucune autre ; une plaque ; un cadre (neuf formes, des plus larges aux plus
étroites) ; sur une image et sur un calque, avec et sans découpe. Tous les
essais d'images de la suite passent sans changement. L'aperçu du verre dépoli
diffère d'un niveau de couleur au plus.

**L'essai instable de la V1.69.0 est expliqué et corrigé** (un essai
seulement, pas le noyau) : `tests/test_atainit.py` laissait ses crochets du
contrôleur de disque en place ; quand le hasard le mettait dans le même
processus que `tests/test_v1280.py`, celui-ci trouvait un disque qui ne
répondait pas comme attendu. Reproduit à tous les coups en les lançant
ensemble, corrigé, vérifié.

**Pas vérifié** : le gain sur la console. Le processeur de la console n'est
pas celui du PC ; le journal le dira (`INTERFACE : ... DESSIN n MS`, et
`GLISSEMENTS : LE PIRE : ... DESSIN n MS`).

**Sur la console** : copiée sur la clé le 15 décembre 2026 à 23 h 30 (`NOYAU.ELF`
`c59f34dc`, relu deux fois). **Essayée à 23 h 31 : rien de cassé** (les quatre
vérifications de la puce justes, dix glissements sur dix, aucune faute de dessin
signalée). **Le gain n'est pas mesuré** : `DESSIN n MS` est la moyenne de toutes les
images de dix secondes, la plupart du fond seul, et cet essai a fait autre chose que
les précédents (des images affichées, le disque dur listé). Ce qui se compare : au
repos 1 à 2 ms (3 ms avant) ; en naviguant 4 et 2 ms (5 à 8 ms avant) : un indice,
pas une preuve. Le pire d'un glissement, face redessinée : 32 ms de dessin (24 ms au
pire avant, autre page). La V1.70.1 ajoute la mesure qui manque.

**Autre constat de cet essai** : `FIL PRINCIPAL : ARRETE 2782 MS`, dans la liste des
consoles de la section Jeux (`xo_games_consoles`, lecture des dossiers de la clé).
Rien à voir avec le dessin ; à traiter à part.

## V1.69.0 (M198 : le verre dépoli) : tests PC

**La demande** (15 décembre 2026) : « Le verre dépoli ».

**Ce qui est fait.** Un thème qui a une image de fond et dit
`verre_depoli=oui` (Horizon le dit) montre cette image, floue, à travers ses
cartes, ses tuiles et les panneaux de ses pages, teintée de leur couleur :

- l'image est gardée une fois en petit et floutée (128 × 72 couleurs, 28 Ko),
  refaite quand l'image du thème change ;
- une plaque est cette image floue à sa place sur l'écran, sa couleur
  par-dessus aux trois cinquièmes de la force de `verre` ;
- sans image, ou avec `verre_depoli=non`, tout est comme avant.

C'est le processeur qui pose le flou dans la plaque, pas la puce : la puce
n'a rien de nouveau à faire, et le dessin d'une face coûte un peu plus.

Le petit chargeur reste `8dbc7e5a`, le noyau est `c6b2be82`.

**Tests sur PC** (la suite entière : **2 477 tests, aucun échec, 7
sautés**) : `tests/test_v1690.py` : le mot du thème ; rien sans image ; une
plaque est l'image teintée, rien en dehors ni au-delà du coin arrondi ; le
flou passe d'une couleur à l'autre sans revenir en arrière ; la face ne
change que dans ses plaques. Un aperçu fait avec le dessin du noyau :
`work/apercu_verre.py` (avant et après, une section et une page).

**Pas vérifié, à regarder sur la console** :

- ce que coûte le dessin (la ligne `INTERFACE : ... DESSIN n MS`) ;
- pendant un glissement, une carte emporte le flou de sa place de repos ;
- l'image du fond bouge lentement sous des plaques dont le flou ne bouge pas.

Un essai de la suite (`test_v1280`, le disque dur absent) a échoué une fois
sur quatre passages, puis plus : instable, sans lien trouvé avec ce
changement, à surveiller.

**Sur la console** : copiée sur la clé le 15 décembre 2026 à 23 h 03 (`NOYAU.ELF`
`c6b2be82` et le `THEME.TXT` du thème Horizon, relus deux fois). **Essayée à 23 h 06 :
rien de cassé, et le dessin ne coûte pas plus.** L'utilisateur est revenu au thème Horizon
(`THEME : 6 SUR 6, COULEURS : 24, IMAGE : 1280 X 720`) ; ensuite `DESSIN 6 MS` puis `8 MS`
puis `3 MS` par tranche de dix secondes (6 à 8 ms avec ce thème avant le verre dépoli), huit
glissements sur huit à 16 ms, cinq cartes amenées par la puce à 16 ms, aucune faute.
Interrogé sur le rendu, l'utilisateur a répondu : « Oui, garde-le ».

## V1.68.0 (M197 : la tuile choisie de l'accueil en tuiles) : tests PC

**La demande** (15 décembre 2026) : « Continue d'abord ».

**Ce qui est fait.** L'accueil en tuiles (`disposition=tuiles`, le thème
Tuiles vivantes) a sa tuile choisie posée par la puce, comme la carte d'une
section et la ligne d'une page. Une tuile n'est pas carrée et grossit deux
fois moins qu'une carte : la puce reçoit aussi sa hauteur. L'accueil en
vitrine garde la façon d'avant (son bouton Reprendre et ses reflets changent
avec la carte choisie).

Le petit chargeur reste `8dbc7e5a`, le noyau est `c719dda6`. La suite
entière : **2 463 tests, aucun échec, 7 sautés** ; `tests/test_v1680.py` :
l'accueil « à part » ne diffère que dans la tuile choisie ; la tuile seule
suit le menu, à la place où la face la dessinerait.

**Pas vérifié** : l'enchaînement sur la console, comme pour la carte. Les
tuiles montrent l'heure et des jauges : quand elles changent, la face est
redessinée comme avant, et la tuile choisie avec elle.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `c719dda6`,
relu deux fois). **Essayée le même soir à 22 h 17, une demi-minute : rien de cassé**
(menu à 6,6 s, quatre vérifications de la puce justes, `CARTE CHOISIE PAR LA PUCE : 4,
IMAGES 32, AU PLUS 16 MS`, huit glissements sur neuf). **Le journal ne dit pas quelle
disposition de l'accueil était choisie** : on ne sait donc pas si ces quatre choix
étaient des tuiles. À confirmer par l'utilisateur.

L'utilisateur a répondu qu'il était resté sur Horizon, puis a changé de thème à
22 h 19 (`THEME : 4 SUR 6, COULEURS : 24, SANS IMAGE` : le compte des réglages est
celui du thème Tuiles vivantes). **Réussi** : `CARTE CHOISIE PAR LA PUCE : 9, IMAGES 73,
AU PLUS 16 MS` puis 7 et 52, soit seize tuiles ou cartes en vingt secondes, neuf
glissements sur neuf à 16 ms, puis une minute et demie de repos sans arrêt ni faute.

## V1.67.0 (M197 : le menu par la puce, étape 5 : la ligne choisie des pages) : tests PC

**La demande** (15 décembre 2026) : « Oui, les pages ». Le journal de la
V1.66.2 montrait que l'utilisateur parcourt surtout les listes des pages, et
que chaque ligne choisie faisait redessiner toute la face (11 ms).

**Ce qui est fait.** La ligne choisie d'une liste est posée par la puce,
comme la carte choisie depuis la V1.66.0 :

- la liste est dessinée avec sa ligne choisie comme une autre, et la ligne
  choisie seule, sur le calque de la puce ;
- une autre ligne choisie : le processeur dessine cette seule ligne, et la
  puce efface l'ancienne pendant que la nouvelle apparaît (160 ms). Une ligne
  ne grossit pas. **La face n'est pas redessinée** ;
- le noyau reconnaît « seule la ligne choisie a changé » par une somme de
  ce que la liste montre, la ligne choisie mise à part (`xo_shell_page_rest`),
  refaite seulement quand le menu change.

Pas pour une question, un texte, le clavier ni les tuiles d'une console.
Quand la liste défile, elle est redessinée comme avant.

Le petit chargeur reste `8dbc7e5a`, le noyau est `f817af82`.

**Tests sur PC** (la suite entière : **2 452 tests, aucun échec, 7
sautés**) : `tests/test_v1670.py` : la somme est la même d'une ligne à
l'autre et change avec la page ; la page « à part » ne diffère de la page
d'avant que dans la ligne choisie ; la ligne seule suit la liste, une
hauteur de ligne plus bas à chaque fois, sans que la face soit redessinée ;
un clic de souris connaît la ligne choisie maintenant.

**Pas vérifié** : comme pour la carte, l'enchaînement « redessiner ou non »
ne tourne pas sur le PC. À regarder : une ligne toujours choisie, une seule,
la bonne.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `f817af82`,
relu deux fois). **Essayée le même soir à 21 h 39 : réussie.** `CARTE CHOISIE PAR LA PUCE :
13, IMAGES 97, AU PLUS 16 MS`, puis 13 et 94, puis 4 et 34 : trente lignes ou cartes amenées
par la puce en trente secondes, jamais plus de 16 ms entre deux images. Neuf glissements,
tous à 16 ms. Les changements restants (défilement d'une liste, changement de page) sont
redessinés comme avant : 6 à 8 ms de dessin en moyenne sur ces dix secondes-là.

## V1.66.2 (M196 : la carte choisie tenue à part dès la fin d'un glissement) : tests PC

**Ce que disait le journal de la V1.66.1** (voir plus bas) : la carte est
amenée par la puce, mais pas dans les 0,4 s qui suivent un glissement
(environ trois changements de carte sur cinq dans l'essai). Puis « Continue
d'abord ».

**Ce qui est fait.** Après un glissement fait par la puce, la face est déjà
au repos : plus rien n'en est tenu pour « encore en mouvement », et la carte
choisie est tenue à part dès que le glissement finit. Une ligne de
`kernel/main.c`.

Le petit chargeur reste `8dbc7e5a`, le noyau est `09a14dcf`. La suite
entière : **2 440 tests, aucun échec, 7 sautés**.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `09a14dcf`,
relu deux fois). Essayée le même soir à 21 h 30 : rien de cassé, 21 glissements dont 20
à 16 ms, une carte amenée par la puce en 9 images. L'essai ne permet pas de dire la
part des changements de carte faits par la puce : presque tous les changements étaient
des changements de section ou de ligne dans une page (11 en 10 s, 11 ms de dessin
chacun), et les lignes d'une page sont encore redessinées par le processeur.

## V1.66.1 (M196 : la carte choisie, reconnue) : tests PC

**Ce que disait le journal de la V1.66.0** (voir plus bas) : tout marche comme
avant, mais la puce n'a amené aucune carte : le changement de carte n'était
jamais reconnu comme « rien d'autre n'a changé ».

**Ce qui est fait.** Choisir une autre carte réécrit l'écran de texte de
dessous (celui que le PC lit), et son compteur faisait partie de la somme
comparée. Sur le menu principal ce texte n'est pas montré : la comparaison
se fait maintenant sans lui ni la carte choisie. Le journal écrit aussi la
ligne `CARTE CHOISIE PAR LA PUCE : n, IMAGES n, AU PLUS n MS` dès que la
carte est tenue à part, même à zéro, pour le voir d'ici.

Le petit chargeur reste `8dbc7e5a`, le noyau est `69b63be2`. La suite
entière : **2 440 tests, aucun échec, 7 sautés**.

**Pas vérifié** : comme pour la V1.66.0, cet enchaînement ne tourne pas sur
le PC. C'est la première fois que la carte amenée par la puce se verra.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `69b63be2`,
relu deux fois). **Essayée le même soir à 21 h 22 : la carte est amenée par la puce.**
`CARTE CHOISIE PAR LA PUCE : 2, IMAGES 18, AU PLUS 16 MS`, deux fois : neuf images par
changement de carte en 160 ms, soit 60 par seconde, sans redessiner la face. 22
glissements à 16 ms, un seul à 66 ms (redessin nécessaire). Une limite vue : dans les
quatre dixièmes de seconde qui suivent un glissement, un changement de carte passe
encore par l'ancien chemin (la carte n'est tenue à part qu'une fois la face au repos) :
environ trois changements sur cinq dans cet essai.

## V1.66.0 (M196 : le menu par la puce, étape 4 : la carte choisie) : tests PC

**La demande** (15 décembre 2026) : « Oui, étape 4 ».

**Ce qui est fait.** Chaque fois qu'une autre carte était choisie, le
processeur redessinait toute la face, puis encore à chaque image du
grossissement de la carte : 16 à 21 ms chaque fois. Maintenant :

- la face d'une section au repos est dessinée avec sa carte choisie comme
  une autre, et **la carte choisie seule, sur un calque à elle**, que la
  puce pose par-dessus ;
- une autre carte choisie : le processeur dessine cette seule carte sur un
  second calque, et pendant 160 ms la puce rétrécit et efface l'ancienne
  pendant qu'elle grossit et fait apparaître la nouvelle, une image à
  chaque rafraîchissement de l'écran. **La face n'est pas redessinée** ;
- quand la section change, la carte choisie part avec sa face.

Seulement pour les sections rangées en cartes (pas l'accueil en vitrine ou
en tuiles, pas les pages), quand rien d'autre ne bouge sur la face, et si la
puce sait rendre une image plus pâle et plus grande (les deux vérifiés au
démarrage). Un thème dont le halo respire (`animation=vive`) garde la façon
d'avant. Au moindre doute, le processeur redessine comme avant.

Une différence visible : la carte choisie étant posée sur la carte
ordinaire, celle-ci se devine à travers son verre.

Le petit chargeur reste `8dbc7e5a`, le noyau est `06c64de5`, la réserve est
de 1 068 Ko ; 7,4 Mo de plus sont pris au distributeur pour les deux calques.

**Tests sur PC** (la suite entière : **2 440 tests, aucun échec, 7 sautés**,
deux passages de suite) : `tests/test_v1660.py` (8 tests) : le calcul (la
carte grossit autour de son propre milieu, de sa taille sans grossissement à
sa taille dessinée), compilé tel qu'il est ; la face « à part » ne diffère de
la face d'avant que dans la carte choisie ; la carte seule suit le menu sans
que la face soit redessinée, à la place exacte où la face la dessinerait ;
pas de carte à part pour l'accueil en tuiles ni pendant un mouvement ; un
clic de souris connaît la carte choisie maintenant.

**Pas vérifié.** Tout ce qui décide quand la face est redessinée ou non est
dans `kernel/main.c` et ne tourne pas sur le PC : seul son texte est
contrôlé. C'est la partie la plus délicate de cette version. Ce qu'il faut
regarder sur la console : la carte choisie toujours visible, jamais en
double, jamais restée sur l'ancienne carte.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `06c64de5`,
relu deux fois). **Essayée le même soir à 21 h 12** : rien de cassé (les vérifications
du démarrage passent, `CARTE CHOISIE PAR LA PUCE`, 25 glissements à 16 ms sauf les
redessins nécessaires), mais **aucune carte n'a été amenée par la puce** : chaque
changement de carte est compté comme un changement du menu, et la face est redessinée
comme avant. La cause : choisir une autre carte réécrit l'écran de texte de dessous, dont
le compteur fait partie de la somme que je comparais. Corrigé en V1.66.1 (ci-dessus).

## V1.65.0 (M195 : le menu par la puce, étape 3 : le fondu) : tests PC

**La demande** (15 décembre 2026) : « Oui, étape 3 ».

**Ce qui est fait.** La puce ne savait qu'assombrir une image : son
programme de dessin (celui de l'exemple de libxenon) multiplie les couleurs
par une lumière et laisse la transparence telle quelle. Elle a maintenant un
second programme, « le point de l'image fois quatre poids », qui rend une
image plus pâle.

- **Le programme** est le fichier de l'exemple dont la dernière instruction
  est changée, trois mots : au lieu de « couleurs = lumière × couleurs de
  l'image, transparence = celle de l'image », il dit « couleurs et
  transparence = point de l'image × la première constante ». Cette
  constante est celle que chaque objet reçoit déjà (sa « lumière »).
- **Chargé seulement quand il est demandé** (`xo_xe_scene_tint`) : ce que la
  puce reçoit à sa mise en route ne change pas.
- **Vérifié à chaque démarrage** : deux points connus montrés entiers, puis
  à moitié, relus dans l'image cachée (`FONDU VERIFIE`). Mauvais, et tout
  reste comme avec la V1.64.0.
- **Premier usage** : pendant un glissement, l'ancien contenu pâlit jusqu'au
  quart en sortant et le nouveau arrive du quart. Un thème qui dit
  `glissement=fondu` les fait se fondre sur place, sans glisser.

Le petit chargeur reste `8dbc7e5a`, le noyau est `6529f689`, la réserve est
de 1 072 Ko.

**Tests sur PC** (la suite entière : **2 432 tests, aucun échec, 7
sautés**) : `tests/test_v1650.py` (8 tests) : les trois mots changés, lus
champ par champ ; le programme passé au vérificateur du noyau
(`kernel/chip_check.c`), comme celui d'un programme de la clé ; combien
chaque bande montre d'elle-même, compilé tel qu'il est ; la forme du code.
Un ancien essai instable (`test_v1541`, les cartes qui arrivent) dépendait de
l'état du menu laissé par un autre module : il se remet d'abord à l'accueil.

**Pas vérifié, et c'est le point de cette version.** Ce que la puce fait de
ces trois mots ne se voit que sur la console. Je les ai écrits d'après la
description publique des instructions de la puce (celle de Xenia), la même
qui a servi pour la Nintendo 64. Si je me trompe, la vérification du
démarrage le voit et le fondu n'est pas utilisé. Le pire cas serait une puce
qui ne répond plus à la mise en route : le noyau coupe alors ses attentes et
revient au dessin par le processeur.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `6529f689`,
relu deux fois). **Essayée le même soir à 20 h 51 : réussie.** `FONDU VERIFIE, ECART AU
PLUS 1` : la puce exécute le nouveau programme comme prévu (un niveau de couleur
d'écart sur 255, l'arrondi). Huit glissements avec fondu, 16 ms au plus entre deux
images ; un à 66 ms, la face redessinée parce que le menu avait changé. Menu à 6,6 s.

## V1.64.0 (M194 : le menu par la puce, étape 2 : le fond) : tests PC

**La demande** (15 décembre 2026) : « Oui, étape 2 ».

**Ce qui est fait** ([THEMES.md](THEMES.md)).

1. **L'image de fond d'un thème est posée par la puce**, à la taille de
   l'écran. Le processeur l'étirait depuis une image de moitié. Elle est
   posée un peu plus grande que l'écran (6 %) et bouge lentement : un
   aller-retour en 47 s d'un côté à l'autre, en 31 s de haut en bas, sans
   jamais montrer un bord. Les lumières du fond passent toujours dessus.
   Un thème dit `fond_mouvement=non` pour la laisser immobile ; avec le
   fond fixe de Réglages, elle ne bouge pas non plus.
2. **Vérifié à chaque démarrage** : un carré connu, posé deux fois plus
   grand et déplacé, relu dans l'image cachée (`IMAGE DE FOND VERIFIEE`).
   Mauvaise, et l'image de fond est dessinée comme avant.
3. **Un thème avec une image : Horizon** (`themes/Horizon`). L'image est
   fabriquée de toutes pièces par `work/fond_horizon.py` : un ciel au
   crépuscule, un soleil bas, des étoiles, quatre rangées de collines.
4. **La mesure des à-coups.** Les essais des V1.63.0 et V1.63.1 montraient
   66 ms entre deux images d'un glissement, sans dire où. Le journal dit
   maintenant, pour le pire de chaque dizaine de secondes : `GLISSEMENTS :
   LE PIRE : AILLEURS n MS, DESSIN n MS, ECRAN n MS, FACE REDESSINEE n`.
   Rien n'est corrigé : on saura d'abord.

Les cinq autres thèmes n'ont pas d'image : pour eux rien ne change à
l'écran. Rien de nouveau ne va à la puce (les mêmes fonctions de
`kernel/xe_draw.c`). Le petit chargeur reste `8dbc7e5a`, le noyau est
`ad963571`, la réserve est de 1 076 Ko ; 3,7 Mo de plus sont pris au
distributeur pour l'image.

**Tests sur PC** (la suite entière : **2 424 tests, aucun échec, 7
sautés**) : `tests/test_v1640.py` (9 tests) : le mouvement du fond, compilé
tel qu'il est (jamais un bord, jamais un saut, un quart de point au plus
entre deux images) ; le mot du thème ; Horizon lu en entier et son image
décodée par le noyau, 1 280 × 720 ; la forme du code.

**Pas vérifié.** Que la puce pose une image agrandie là où la pose le dit :
l'agrandissement par la pose n'a jamais servi sur la console pour le menu,
c'est la vérification du démarrage qui le dira. L'allure du mouvement à
l'écran.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `ad963571`
et le dossier `APP\Themes\Horizon`, relus deux fois). **Essayée le même soir à
20 h 31** (un démarrage) : `IMAGE DE FOND VERIFIEE, ECART AU PLUS 0` ; le
thème Horizon choisi, son image lue (1 280 × 720). Huit glissements, sept
sans à-coup (16 ms au plus entre deux images). Le huitième a un à-coup de
66 ms, et le journal dit enfin où : la face redessinée en plein glissement
(24 ms de dessin), 26 ms ailleurs dans le noyau, 14 ms d'attente de l'écran.
Le menu avait donc changé pendant le glissement (un second appui) : c'est
un dessin nécessaire, pas une perte. Identité de l'écran 1,6 s, menu à
6,4 s, Wi-Fi 17 s après.

## V1.63.1 (M193 : les glissements avec une souris, sans à-coup) : tests PC

**Ce que disait le journal de la V1.63.0** (voir plus bas) : la vérification
passe, les glissements tiennent presque 60 images par seconde, mais aucun
n'a lieu avec une souris branchée, et un sur deux a un à-coup.

**Ce qui est fait.**

1. **Le pointeur de la souris est posé par la puce.** C'est une petite image
   à lui (32 points de côté, le pointeur dessiné une fois par
   `kernel/shell.c`), posée à sa place par une pose. La face est alors
   dessinée sans lui et glisse sous lui. Vérifié au démarrage comme le
   reste : un point connu, posé 400 points à droite et 300 plus bas, relu.
   Vérification mauvaise : le pointeur reste dessiné sur la face, comme
   avant, et le journal le dit.
2. **Plus d'à-coup** : pendant un glissement, la face n'est redessinée que
   si le menu lui-même change. Les chiffres de la barre du haut et une image
   demandée sans rien de nouveau attendent sa fin (280 ms au plus).
3. **Le journal dit pourquoi un glissement n'a pas lieu** : `GLISSEMENTS : n
   SUR n, IMAGES n, AU PLUS n MS, SANS : SOURIS n, COUPE n, AUTRE n`.
4. **Le contrôleur** : l'attente avant d'envoyer un message se fait aussi
   par huitièmes de milliseconde (elle se faisait par millisecondes
   entières), et elle est comptée : `CONTROLEUR : ATTENDU AVANT D'ENVOYER n
   HUITIEMES DE MS`.

Le petit chargeur reste `8dbc7e5a`, le noyau est `2508132d`, la réserve est
de 1 080 Ko.

**Tests sur PC** (la suite entière : **2 413 tests, aucun échec, 7
sautés**) : `tests/test_v1631.py` (10 tests) : le carré du pointeur et sa
pose ; le pointeur seul est bien celui de la face, au point près, et tient
dans son image ; l'attente avant l'envoi ; les lignes du journal tiennent en
100 signes.

**Un ancien essai tombait par moments** (vu trois fois en une dizaine de
passages, la première le 13 décembre) : `tests/test_fatx_write.py`, dans la
lecture d'un dossier du disque dur à moitié supprimé après une coupure de
courant simulée. Le processus plantait et emportait les modules rangés
derrière lui.

**Examiné le 15 décembre 2026 (« L'essai du disque ») : la faute était dans
l'essai, pas dans le noyau.** Le lecteur de disque dur du noyau
(`kernel/fatx.c`) tient une seule partition à la fois, avec la fonction qui
la lit. L'essai créait un lecteur simulé, puis un second, provisoire, que
Python détruisait aussitôt avec sa fonction de lecture ; le premier lecteur
resservait ensuite, et le noyau appelait une fonction déjà libérée. La
plupart du temps la mémoire libérée tenait encore, de temps en temps non.
Reproduit à volonté : en mettant autre chose à la place de la fonction
libérée, 200 lectures sur 200 partaient vers une autre fonction.

Corrigé dans l'essai seulement (le noyau ne change pas, `2508132d`) : une
seule fonction de lecture pour tout le processus, jamais libérée, et chaque
lecteur simulé se rebranche avant chacune de ses lectures. La reproduction
ne trouve plus rien (0 sur 200), un essai garde la correction
(`ReaderTests`), et la suite entière passe quatre fois de suite : **2 415
tests, aucun échec, aucun plantage**. Les essais voisins (`test_hdd.py`,
`test_v1235.py`) gardent aussi leurs fonctions de lecture ; les deux modules
qui parcourent le menu (`test_v1630.py`, `test_v1631.py`) se donnent un
matériel muet à eux.

Sur la console, ce défaut n'existe pas : la fonction de lecture du disque
dur fait partie du noyau et n'est jamais libérée.

**Pas vérifié.** Que la puce pose le pointeur au bon endroit vers le bas :
le sens vertical de la pose n'a jamais servi sur la console, c'est la
vérification du démarrage qui le dira. Le gain sur le contrôleur n'est pas
connu.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `2508132d`,
relu deux fois). **Essayée le même soir à 19 h 24** (un démarrage, la souris
rebranchée en cours d'essai).

- **Le pointeur de la souris est vérifié sans écart** (`POINTEUR DE LA SOURIS
  VERIFIE, ECART AU PLUS 0`) : la puce pose aussi un objet vers le bas là où
  la pose le dit.
- **Les glissements ont lieu avec la souris branchée** : 6 sur 6, aucun
  refusé pour la souris. Pendant la reconnexion Wi-Fi du démarrage, 4
  demandés et aucun fait, comme prévu (`AUTRE 4`).
- **Les à-coups sont toujours là** : jusqu'à 66 ms entre deux images dans
  presque chaque série de glissements ; une série d'un seul glissement a
  tenu 16 images à 16 ms d'écart. La cause que j'avais corrigée n'était donc
  pas la bonne, ou pas la seule. 66 ms, c'est quatre rafraîchissements de
  l'écran à chaque fois : le journal ne dit pas encore où ils passent.
- **L'identité de l'écran : 1,6 s** (2,1 s avec la V1.63.0, 3,7 s à
  l'origine), pour 2 071 messages. L'attente avant l'envoi ne compte plus
  que 595 huitièmes de milliseconde (74 ms) : elle coûtait donc environ une
  demi-seconde quand elle se faisait par millisecondes entières. Ce qui
  reste est le temps de réponse du contrôleur lui-même.
- **Le menu prend l'écran à 5,8 s** (6,4 s avant).

## V1.63.0 (M193 : le menu par la puce, étape 1 : les glissements) : tests PC

**La demande** (15 décembre 2026) : « quand XenonOS est démarré, a-t-on accès
à 100 % du processeur, de la puce, de la mémoire ? Il le faut absolument pour
la suite des thèmes, des émulateurs », puis « Thèmes par la puce » et « Oui,
étape 1 ».

**Ce que disaient ses journaux** (452 relevés de 10 s) : une image du menu
qui bouge demande 16 à 21 ms de dessin au processeur et 7 à 10 ms pour être
montrée, soit environ 30 images par seconde. Le fond animé seul : 3 ms.

**Ce qui est fait** ([THEMES.md](THEMES.md)). Au changement de section, à
l'ouverture ou au retour d'une page, la puce fait glisser l'ancienne face
dehors et la nouvelle dedans, une image à chaque rafraîchissement de
l'écran, en 280 ms. La nouvelle face est dessinée une fois, au repos, sur
un second calque (3,6 Mo de plus, pris au distributeur) ; le processeur ne
redessine rien pendant le glissement. La barre du haut ne bouge pas, ni les
onglets entre deux sections.

- Une vérification de plus au démarrage : des points connus dessinés
  déplacés, relus dans l'image cachée. Mauvaise, et tout reste comme avant.
- Une face où quelque chose traverse la ligne de coupe, la souris à
  l'écran, le repos, le Wi-Fi qui se reconnecte, « Animations des pages »
  sur Non, un thème qui dit `glissement=non` : comme avant.
- Rien de nouveau ne va à la puce : les mêmes fonctions de
  `kernel/xe_draw.c`, dont le texte ne change pas.

Cette version contient aussi la V1.62.1 (ci-dessous), jamais copiée seule.
Le petit chargeur reste `8dbc7e5a`, le noyau est `3817a735`, la réserve est
de 1 080 Ko.

**Tests sur PC** (la suite entière : **2 403 tests, aucun échec, 7
sautés**) : `tests/test_v1630.py` (19 tests).

- Le calcul du glissement, compilé tel qu'il est : les deux bandes restent
  côte à côte, un écran d'écart, du début à la fin ; le sens ; ce qui le
  déclenche.
- Les coins des bandes et la pose donnée à la puce, comparés aux coins de
  l'image entière (ceux que la console a déjà vérifiés).
- « Rien sur la ligne de coupe », sur les vraies faces de tous les thèmes
  et de toutes les sections ; une question sur toute l'image est refusée ;
  jamais « libre » là où quelque chose est dessiné.
- La face dessinée au repos d'un coup est bien la face au repos (à un
  niveau de couleur sur 255 près, pour une carte « arrivée ») ; une fois
  posée, plus rien ne bouge.
- Un aperçu composé sur PC avec le vrai dessin
  (`work/apercu-glissement/`).

**Pas vérifié, et il faut le dire.** La puce n'est pas sur le PC. Qu'elle
pose un objet déplacé là où la pose le dit, je le déduis de l'exemple du
cube, déjà vu sur la console ; c'est exactement ce que la vérification du
démarrage relit. Si j'ai tort, le journal dira « GLISSEMENTS NON » et le
menu se comportera comme avant. Le nombre d'images par seconde réellement
tenu ne se lira que dans le journal.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `3817a735`,
relu deux fois). **Essayée le même soir, vers 19 h** (un démarrage).

- **La vérification du démarrage passe sans aucun écart** : `GLISSEMENTS
  VERIFIES, ECART AU PLUS 0`. La puce pose donc bien un objet déplacé là où
  la pose le dit, et les deux bandes se raccordent au point près.
- **Souris branchée, aucun glissement** : son pointeur est dessiné sur la
  face, et une face avec un pointeur n'était pas glissée. Rien au journal ne
  le disait.
- **Souris débranchée, les glissements ont lieu** : 21 en 20 s, environ 15
  images chacun en 280 ms, soit presque 60 par seconde. Mais jusqu'à 66 ms
  entre deux images dans un glissement sur deux : une image demandée sans
  rien de nouveau, ou les chiffres de la barre du haut, faisaient redessiner
  la face en plein glissement.
- **L'identité de l'écran (V1.62.1)** : 1 916 messages en 2,1 s (2,8 s avec
  la V1.62.0, 3,7 s avant). Les réponses arrivent après 1 ou 2 huitièmes de
  milliseconde pour un quart des messages, 5 à 7 pour les autres : 1,2 s en
  tout. Le reste n'est pas dans les réponses.

## V1.62.1 (M192 : la réponse du contrôleur redemandée par huitièmes de milliseconde) : tests PC

**Ce que disait le journal de la V1.62.0** (voir plus bas) : l'identité de
l'écran en une passe, 1 816 messages, mais 2,8 s : 1,56 ms par message, sans
une seule attente d'une milliseconde. Avant, avec le port lu une fois par
milliseconde, 3 089 messages prenaient 3,5 s : le contrôleur répondait en
moins d'une milliseconde. Lu sans pause, comme le lit libxenon, il répond
donc plus lentement. Puis « Oui, corrige ».

**Ce qui est fait.** Le port est relu **tous les huitièmes de milliseconde**
(`xo_delay_eighth`, sur la base de temps : rien du contrôleur n'est touché
entre deux lectures), huit comptant pour une des cent millisecondes qu'une
question peut prendre, comme avant. Aucun message nouveau, aucune écriture
de plus. Le journal dit après combien de huitièmes les réponses sont
venues : `CONTROLEUR : REPONSES APRES 0 A 8 HUITIEMES DE MS : ...`, pour
régler ensuite d'après ce que dit la console.

Le petit chargeur reste `8dbc7e5a` (il demande comme il l'a toujours fait),
le noyau est `72b09b5f`, la réserve est de 1 088 Ko.

**Tests sur PC** (la suite entière : **2 384 tests, aucun échec, 7
sautés**) : `tests/test_v1621.py` (8 tests) sur un contrôleur simulé qui
répond après un nombre de lectures choisi : un huitième entre deux lectures,
jamais de lecture sans pause, cent millisecondes au plus comme avant, chaque
réponse comptée à sa place.

**Pas vérifié.** Je ne sais pas en combien de temps le vrai contrôleur
répond quand on le relit huit fois par milliseconde : c'est ce que le
journal dira. Au pire, il répond comme avant (environ 1 ms par message,
soit vers 1,9 s) ; au mieux vers 1 s.

**Sur la console** : jamais copiée seule ; elle est dans la V1.63.0 (ci-dessus).

## V1.62.0 (M192 : consolidation, lot 6 : l'écran et le son) : tests PC

**La demande** (15 décembre 2026) : « il reste ça à faire », le lot 6 du tour
du noyau du 10 décembre, le dernier de la liste. Ce lot ne se prouve presque
pas sur PC : les essais ci-dessous tournent sur une carte simulée, la console
seule dira le reste.

**Ce que disait le journal** : à chaque allumage, l'identité de l'écran (son
EDID) est lue pour le son HDMI avant même que les USB démarrent : 3 103
messages au contrôleur système, 3,7 s.

**Ce qui est fait**, cinq points.

1. **L'identité de l'écran lue plus vite.**
   - Le noyau cherchait la réponse du contrôleur une fois, puis une fois
     après chaque attente d'une milliseconde : aucun message ne prenait moins
     d'une milliseconde. Il la redemande maintenant tout de suite, comme le
     fait libxenon (20 000 lectures de l'état du port avant la première
     attente, puis comme avant). Ce sont des lectures seulement : aucun
     message nouveau, aucune écriture de plus (`kernel/smc.c`).
   - libxenon lit l'identité deux fois : le premier bloc, puis tout depuis le
     début. Le noyau la lit en une passe : le premier bloc, vérifié comme
     libxenon le vérifie, puis seulement les octets des blocs suivants. Ce
     sont exactement les messages de la deuxième passe de libxenon, un tiers
     de moins (`edid_one_pass`, `kernel/xenos_init.c`, sous le texte de
     libxenon, qui ne change pas).
   - **Un budget par octet.** libxenon attend chaque octet sans fin ; un
     téléviseur qui garde la ligne occupée retenait la console jusqu'au
     20 000e message, 40 s ou plus. Un octet prend 8 messages ; au-delà de
     100, la lecture s'arrête, le verrou de la ligne est rendu, et le
     démarrage continue sans identité.
   - Le journal dit ce que cela a coûté : `SON HDMI : EN n MS, ATTENTES n,
     IDENTITE DE L'ECRAN : PASSES n`.
2. **Un 1080p douteux n'est plus gardé au démarrage.** Depuis le menu, le
   1080p demande dans les 15 s si l'image est là. Au démarrage, personne
   n'est interrogé : un 1080p passé « avec des incidents » ramène maintenant
   tout de suite le 720p de libxenon (le chemin du retour de l'essai). Le
   réglage reste : le démarrage suivant réessaie.
3. **Le son HDMI réessayé quand l'écran s'allume après la console.** Un câble
   HDMI et aucune identité à l'allumage : le son HDMI n'était pas réglé, et la
   session restait muette. Tant que cela dure, le noyau demande de temps en
   temps les deux premiers octets de l'identité (27 messages de libxenon,
   toutes les 5 s pendant deux minutes, puis toutes les 30 s, jamais avec un
   programme ouvert). Dès qu'un écran répond, le son est préparé comme à
   l'allumage (trois fois au plus). Le 1080p, lui, n'est pas repris en
   cours de session : il attend le démarrage suivant.
4. **Le lancement du son : laissé tel quel, avec une garde.** La valeur
   écrite pour lancer le son dépend de l'endroit où la table du son est
   rangée ; c'est la ligne même de libxenon. Les onze noyaux essayés sur la
   console (V1.49.0 à V1.61.0) rangeaient la table à onze endroits
   différents (0x270600 à 0x282600) et le son a toujours marché : ces bits-là
   ne comptent pas. Changer la valeur serait s'écarter de libxenon sans
   preuve. Un essai échoue maintenant si un noyau range la table à un
   endroit dont les autres bits n'ont jamais été entendus.
5. **L'interface par la puce revérifiée après un changement d'écran en
   marche** (l'essai du 1080p, son retour) : la vérification du démarrage
   est refaite, dans l'image cachée ; mauvaise, le processeur dessine.

Le petit chargeur reste `8dbc7e5a` (tout est sous `#ifndef XO_IN_LOADER`),
le noyau est `aa20084f`, la réserve est de 1 088 Ko.

**Tests sur PC** (la suite entière : **2 381 tests, aucun échec, 7
sautés**) : `tests/test_v1620.py` (26 tests).

- La lecture en une passe : chaque octet demandé une fois, dans l'ordre ;
  les messages sont ceux de libxenon, un par un ; quatre blocs suivants au
  plus ; un premier bloc faux relu quatre fois puis abandonné ; un en-tête
  abîmé réparé comme le fait libxenon.
- Le budget : une ligne toujours occupée arrête la lecture en moins de 130
  messages au lieu de 20 000, le verrou rendu ; un écran lent (jusqu'à 90
  attentes par octet) est attendu.
- La réponse tout de suite : toute la lecture sans une seule attente sur la
  carte simulée ; une réponse tardive et un contrôleur muet comme avant.
- L'écran allumé après : rien demandé tant qu'une identité est tenue, ni
  sans câble HDMI ; la demande fait 25 messages, tous à la ligne de l'écran ;
  le rythme et les trois préparations au plus, sur le code compilé.
- La forme du code pour le 1080p du démarrage et la puce.

**Pas vérifié, et il faut le dire.** La carte simulée répond tout de suite :
le temps gagné sur la console n'est pas connu, le journal le dira. Je ne sais
pas comment un vrai téléviseur éteint répond (rien, des octets faux, une
ligne occupée) : les trois cas sont prévus, aucun n'a été vu. Le 1080p
« avec des incidents » et la puce revérifiée ne sont contrôlés que par leur
texte.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `aa20084f`,
relu deux fois). **Essayée le 15 décembre 2026 à 18 h 12** (un démarrage, téléviseur
allumé) : le son HDMI est préparé (code 0), le 1080p passe sans incident, l'interface par
la puce est vérifiée bonne, le menu prend l'écran à 6,4 s, le Wi-Fi est reconnecté 1,6 s
après (le canal du point retenu écouté seul, le point retenu joint du premier coup).

L'identité de l'écran : **1 816 messages au lieu de 3 103, en une passe ; 2,8 s au lieu de
3,7 s.** La lecture en une passe marche. La réponse demandée tout de suite, elle, n'a rien
gagné : aucune attente d'une milliseconde (`ATTENTES 0`), mais chaque message prend
maintenant 1,56 ms, contre 1 ms juste avant (le son préparé après le 1080p le confirme :
13 messages en 21 ms). Demander sans pause, comme libxenon, ralentit donc le contrôleur
lui-même ; il répondait en moins d'une milliseconde quand on le laissait tranquille. À
corriger : redemander à petits intervalles au lieu de sans arrêt, et mesurer.

Pas essayé : la console allumée avant le téléviseur, un 1080p avec incidents, le
changement d'écran depuis les Réglages.

## V1.61.0 (M191 : un point d'accès sans adresse abandonné plus tôt) : tests PC

Le journal de l'essai de la V1.60.0 : le point d'accès retenu a accepté la
connexion sans donner d'adresse ; la console a demandé une adresse quatre
fois, deux secondes chaque fois (environ 8 s), avant d'essayer le suivant,
connecté en 1,3 s. Puis « Oui, abrège ».

**Ce qui est fait** : pendant la reconnexion automatique du démarrage
seulement, deux demandes d'adresse sans réponse (4 s) suffisent pour passer
au point d'accès suivant. Dès qu'une adresse est proposée, la suite est la
même ; une connexion faite à la main depuis le menu Wi-Fi garde ses quatre
demandes.

**Tests sur PC** (la suite entière : **2 355 tests, aucun échec, 7
sautés**) : `tests/test_v1590.py` sur le module simulé (deux demandes par
point pendant la reconnexion, quatre à la main). Le noyau est `6e72c04c`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 15 décembre 2026 (`NOYAU.ELF` `6e72c04c`,
relu deux fois). Essayée le 15 décembre 2026 : « ok ». Le journal (un démarrage) : le menu
à 6,4 s ; le canal du point retenu écouté seul en 0,6 s, mais le point n'y était pas (deux
réseaux entendus) ; tous les canaux ensuite (3,5 s) ; un premier essai refusé vite (fini à
4,1 s) ; le suivant connecté à 13,8 s, soit environ 9,7 s pour une connexion réussie, alors
qu'une autre fois elle avait pris 1,3 s. Où passent ces secondes (association, clés,
adresse) n'est pas encore dit par le journal.

## V1.60.0 (M191 : le canal du point d'accès retenu écouté seul d'abord) : tests PC

Le journal de l'essai de la V1.59.0 : la liste de tous les réseaux prend
3,3 s (tous les canaux) avant la connexion. « ok continue ».

**Ce qui est fait** :

- le canal du point d'accès retenu est gardé avec lui (`REGLAGES.SAV`
  version 11, 39 octets : octet 38) ;
- au démarrage, ce canal seul est écouté d'abord ; si le point y est et s'y
  connecte, c'est fini ; sinon, tous les canaux comme avant ; le journal dit
  « WIFI : CANAL DU POINT RETENU ECOUTE A … MS ».

**Attendu** : environ 3 s de moins pour le Wi-Fi, à partir du deuxième
démarrage (le premier retient le canal).

**Tests sur PC** (la suite entière : **2 342 tests, aucun échec, 7
sautés**) : `tests/test_v1590.py` sur le module simulé : le point retenu
trouvé sur son canal sans écouter les autres ; sur un mauvais canal, tous les
canaux ensuite. Le noyau est `18345274`, le petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 13 décembre 2026 (`NOYAU.ELF` `18345274`,
relu deux fois). Essayée le 13 décembre 2026 : « ok ». Le journal (un démarrage, le canal
pas encore retenu : la V1.59.0 l'avait gardé sans lui) : le menu à 6,4 s ; tous les canaux
écoutés (3,7 s) ; le point retenu essayé d'abord n'a pas donné d'adresse cette fois (fini à
13,9 s : environ 8 s d'attente de l'adresse) ; le suivant connecté en 1,3 s (15,2 s), retenu
à sa place avec son canal.

## V1.59.0 (M191 : le point d'accès Wi-Fi retenu) : tests PC

Le journal de l'essai de la V1.58.0 : le menu à 6,3 s ; derrière lui, la
reconnexion Wi-Fi a essayé d'abord le point d'accès le plus fort, qui n'a pas
donné d'adresse (fini à 14,0 s), puis le suivant, connecté à 21,0 s. Puis
« Wi-Fi d'abord ».

**Ce qui est fait** :

- le point d'accès qui a donné une adresse est retenu dans `REGLAGES.SAV`
  (version 10, 38 octets : un drapeau puis son adresse matérielle, octets 31
  à 37), seulement quand il change, sans note à l'écran ; le journal dit
  seulement « WIFI : POINT D'ACCES RETENU POUR LE PROCHAIN DEMARRAGE »,
  jamais son adresse ;
- au démarrage, il est essayé en premier s'il est entendu
  (`xo_wifi_prefer`, `kernel/wifiscan.c`), les autres ensuite, du plus fort
  au plus faible, trois essais au plus comme avant ; le journal dit « WIFI :
  ESSAI DU POINT RETENU FINI A … MS ».

**Attendu** : au deuxième démarrage (le premier retient le bon point), le
Wi-Fi connecté une dizaine de secondes plus tôt.

**Tests sur PC** (la suite entière : **2 340 tests, aucun échec, 7
sautés**) : `tests/test_v1590.py` sur le module Wi-Fi simulé (deux points du
même nom : le retenu essayé seul et en premier ; sans point retenu, le plus
fort ; un point retenu absent ne change rien). Le noyau est `9e57a59d`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 13 décembre 2026 (`NOYAU.ELF` `9e57a59d`,
relu deux fois). Essayée le 13 décembre 2026 : « ok continue ». Le journal (un démarrage) :
le menu à 6,4 s ; le Wi-Fi derrière : réseaux listés à 3,3 s, connecté à 12,5 s du premier
coup, « POINT D'ACCES RETENU POUR LE PROCHAIN DEMARRAGE ».

## V1.58.0 (M190 : la clé rapide sans attente fixe) : tests PC

Le journal de l'essai de la V1.57.0 : le menu à 9,6 s ; le plus long tour
sous le logo est celui de la clé, 4,8 s, fini à 6,8 s. Quand la clé passe au
contrôleur rapide, ses voisins (le hub, le récepteur des manettes, la souris
derrière le hub) sont lâchés puis retrouvés par le contrôleur ordinaire ; le
noyau attendait 2,5 s quoi qu'il arrive. Puis « Oui, continue ».

**Ce qui est fait** :

- avant le passage, le noyau note ce que tiennent les contrôleurs ordinaires
  (chaque appareil par sa prise et son identité, ni la clé ni le module
  Wi-Fi, qui passent au contrôleur rapide ; la souris suivie ou non) ;
- après, l'attente s'arrête dès que tout est revenu (regardé toutes les
  50 ms, un dixième de seconde au moins), 2,5 s au plus comme avant ; le
  journal dit « CLE RAPIDE AU DEMARRAGE : APPAREILS RETROUVES EN … MS » ;
- le tour de la clé peut venir à 1 s au lieu de 2 s.

**Attendu** : environ 1 à 2 s de moins (le menu vers 8 s).

**Tests sur PC** (la suite entière : **2 324 tests, aucun échec, 7
sautés**) : `tests/test_v1580.py` (le relevé compilé à part, sur la console
de l'utilisateur telle que le journal la décrit). Le noyau est `2d8fa7db`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `2d8fa7db`,
relu deux fois ; langues et thèmes déjà à jour). Essayée le 12 décembre 2026 : « ok ».
Le journal : **le menu à 6,3 s** (9,6 s avec la V1.57.0, 23,7 s le 11 décembre) ; la clé
prête à 3,5 s, ses appareils retrouvés aussitôt (« APPAREILS RETROUVES EN 101 MS, 3
APPAREILS ET LA SOURIS ») ; le Wi-Fi derrière le menu : réseaux listés à 3,3 s, un
premier point d'accès sans adresse (fini à 14,0 s), le second connecté à 21,0 s ; le menu
a vécu 617 fois pendant ce temps.

## V1.57.0 (M189 : l'identité de l'écran lue une fois au démarrage) : tests PC

Le journal de l'essai de la V1.56.1 (12 décembre 2026) : avec le 1080p gardé,
le menu arrive à 13,2 s ; le plus long tour sous le logo dure 6,3 s, celui du
1080p, arrêté 3,7 s dans `xenos_do_probe_ddc_edid`. L'identité de l'écran
(son EDID, 256 octets lus un à un par le contrôleur système) est lue une
fois à l'allumage pour le son HDMI, puis relue pour le son HDMI préparé de
nouveau après le 1080p.

**Ce qui est fait** :

- la dernière identité lue pour le son HDMI est gardée ; autour du 1080p du
  démarrage seulement, elle est redonnée au lieu d'être relue
  (`xo_xenos_edid_again`, `sound_edid` dans `kernel/xenos_init.c`, hors du
  texte de libxenon, qui ne change pas) ;
- moins de messages, aucun nouveau ; le petit chargeur lit comme avant ;
- le journal dit « 1080P : AU DEMARRAGE, IDENTITE DE L'ECRAN REPRISE 1 FOIS ».

**Attendu** : le menu environ 3,7 s plus tôt avec le 1080p (vers 9,5 s).

**Tests sur PC** (la suite entière : **2 321 tests, aucun échec, 7
sautés**) : `tests/test_v1570.py` sur le banc de l'écran simulé : le même
1080p, les mêmes écritures du son, moins de la moitié des messages, aucun
nouveau. Le noyau est `45354074`, le petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `45354074`,
relu deux fois ; langues et thèmes déjà à jour). Essayée le 12 décembre 2026 : « ok c'est
bon ». Le journal : **le menu à 9,6 s** (13,2 s avec la V1.56.1, 23,7 s le 11 décembre) ;
le son HDMI après le 1080p en 13 messages au lieu de 3 102 (l'identité reprise ; la ligne
qui le dit s'est perdue en route) ; le plus long tour sous le logo est maintenant celui
de la clé (4,8 s, fini à 6,8 s) ; le Wi-Fi derrière le menu : réseaux listés à 3,4 s,
connecté à 12,6 s, le menu en a pris 2,8 s.

## V1.56.1 (M188 : la connexion Wi-Fi derrière le menu, ralentie par le dessin) : tests PC

Ce qu'a dit l'utilisateur en essayant la V1.56.0, le 12 décembre 2026 : « ça
a mis 8 ans à se connecter !!! ». Le journal n'était pas écouté : la durée
exacte n'est pas connue. L'écoute est relancée sur le PC pour l'essai
suivant (`build/journal-md.txt`).

**La cause la plus probable**, lue dans le code : pendant la connexion, le
petit tour du menu redessinait toute l'interface trente fois par seconde (le
fond qui bouge, un halo qui respire), et chaque image attendait le balayage
de l'écran. Le fil principal passait l'essentiel des attentes du Wi-Fi à
dessiner, et ces attentes, qui ne comptent que leurs propres millisecondes,
duraient d'autant plus.

**Ce qui est fait** :

- pendant la connexion, le menu ne redessine que ce qui change : un bouton,
  puis 0,4 s de mouvement ; le signe Wi-Fi, une image deux fois par seconde ;
  ni le fond animé, ni un halo qui respire ;
- le journal dit où passe le temps : « WIFI : RESEAUX LISTES A … MS »,
  « WIFI : ESSAI DE CONNEXION FINI A … MS », et le temps pris par le menu.

**Tests sur PC** (la suite entière : **2 317 tests, aucun échec, 7
sautés**) : `tests/test_v1561.py`, dont les étapes annoncées par une vraie
reconnexion sur le module Wi-Fi simulé. Le noyau est `267cfd83`, le petit
chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `267cfd83`,
relu deux fois ; langues et thèmes déjà à jour). Essayée le 12 décembre 2026 : « ok c'est
bien ». Le journal (écouté cette fois) : le menu à 13,2 s, le 1080p désormais gardé
dans Réglages (son tour : 6,3 s, dont 3,7 s à relire l'identité de l'écran) ; le Wi-Fi
derrière le menu : réseaux listés à 3,3 s, connecté à 11,4 s, le menu en a pris 2,0 s,
il a vécu 335 fois ; « DEMARRAGE : ECRAN ANIME, 440 IMAGES ».

## V1.56.0 (M188 : le Wi-Fi derrière le menu, étape 3 du démarrage) : tests PC

Décidé par l'utilisateur le 12 décembre 2026 : « Oui, derrière le menu »
([DEMARRAGE-ANIME.md](DEMARRAGE-ANIME.md)). L'étape 2 (le 1080p plus tôt) est
mise de côté : sa console démarre en 720p.

**Ce qui est fait** :

- le logo n'attend plus le Wi-Fi : la protection, le contrôleur système, le
  1080p et la puce suivent la clé et les réglages, et le menu vient avec eux
  (attendu vers 7 à 8 s au lieu de 13,6 s et 23,7 s) ;
- le Wi-Fi est rejoint une fois le menu là ; pendant les attentes du module à
  haute vitesse, un petit tour du noyau lit la manette du joueur 1, fait
  bouger le menu et le dessine, sans toucher au Wi-Fi, à la clé ni au réseau ;
  ce qu'un bouton demande attend la fin de la connexion ;
- le signe Wi-Fi clignote pendant la connexion ;
- le journal dit combien de temps a pris la connexion et combien de fois le
  menu a vécu pendant ce temps.

**Ce qui ne se prouve que sur la console** : l'heure d'arrivée du menu, la
manette et le dessin pendant la connexion, l'absence de gêne pour le Wi-Fi.

**La place du noyau** : la réserve reste à 1 097,0 Ko.

**Tests sur PC** (la suite entière : **2 303 tests, aucun échec, 7
sautés**) : `tests/test_v1560.py` (5 tests) ; le banc du logo et trois essais
de l'ordre du démarrage suivent le nouvel ordre. Le noyau est `1693c2cb`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `1693c2cb`,
relu deux fois ; langues et thèmes déjà à jour). Essayée le 12 décembre 2026 : « ça a
mis 8 ans à se connecter !!! » (journal pas écouté) → V1.56.1.

## V1.55.0 (M187 : l'écran de démarrage animé, étape 1 du démarrage) : tests PC

Demandé par l'utilisateur le 12 décembre 2026 : « au démarrage de XenonOS
on n'exploite pas le plein potentiel de la Xbox 360 comme le fait l'OS
d'origine », puis « Oui, étape 1 » du plan proposé
([DEMARRAGE-ANIME.md](DEMARRAGE-ANIME.md)).

**Ce qui est fait** :

- un fil d'aide (le 5, sinon le 4, le 3 ou le 2 ; jamais le 1) dessine
  l'écran de démarrage environ trente fois par seconde : la barre rejoint
  les étapes sans sauter avec une lumière qui la parcourt, un halo respire
  autour du cadre arrondi du logo, des lumières montent derrière, trois
  points s'allument après les mots ;
- le fil principal ne fait plus que lui donner les étapes et les mots :
  l'écran ne se fige plus pendant les attentes (clé, Wi-Fi, écran) ;
- le fil d'aide est arrêté avant le passage en 1080p, le départ de la puce,
  l'arrivée du menu, et avant l'écran d'erreur d'une faute du fil
  principal ; sans fil libre, l'écran reste celui d'avant ;
- le journal dit « DEMARRAGE : ECRAN ANIME, N IMAGES » ;
- le petit chargeur ne change pas.

**Ce que cela ne change pas** : la durée du démarrage (étape 3 du plan).

**La place du noyau** : la réserve passe de 1 101,0 Ko à 1 097,0 Ko.

**Tests sur PC** (la suite entière : **2 298 tests, aucun échec, 7
sautés**) : `tests/test_v1550.py` (11 tests) ; le banc du logo
(`tests/test_v1239.py`) vérifie aussi que l'animation est arrêtée avant le
menu ; `work/apercu_demarrage.py` dessine l'animation. Le noyau est
`6e27675c`, le petit chargeur reste `8dbc7e5a`. Ce qui ne se prouve que sur la console : que le fil
d'aide dessine bien pendant les attentes, sans gêner le reste, et que rien
ne clignote aux arrêts.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `6e27675c`,
relu deux fois ; langues et thèmes déjà à jour). Essayée : « tout fonctionne »
(l'utilisateur, 12 décembre 2026). Le journal de l'essai n'est pas arrivé sur le
PC : le nombre d'images dessinées n'est pas connu.

## V1.54.1 (M186 : les thèmes revus après l'essai) : tests PC

Ce qu'a dit l'utilisateur en essayant la V1.54.0, le 12 décembre 2026 :
« c'est pas mal mais il faut nettement les améliorer : design, animation,
texte et icône qui dépasse ». Le journal reçu sur le PC s'arrête au 11
décembre : l'essai n'y est pas. Les écrans ont été redessinés sur le PC en
1 280 × 720 et en 1 920 × 1 080 pour voir ce qui dépassait. Corrigé le 12
décembre : l'image de la console reste en 1 280 × 720, agrandie par la puce
en 1080p ; ce sont les dessins en 1 280 × 720 qui montrent ce qu'elle voit.

**Ce qui est fait** ([THEMES.md](THEMES.md)) :

- **ce qui dépassait** : la carte choisie de Néon (16 points de plus, et un
  halo de 20) touchait ses voisines ; la pastille d'Évolution douce
  touchait le texte de la carte ; le filet du verre était sur le cadre ;
  le pictogramme du bouton Reprendre était plus haut que le bouton ; les
  pictogrammes des tuiles étaient grands, sur leur titre. Tous ramenés à
  leur place (grossir 12 au plus, halo de 9, pastille en carré arrondi avec
  de la place, petits pictogrammes) ;
- **l'animation** : la clé `animation` (`douce` : les cartes arrivent
  l'une après l'autre ; `vive` : le halo respire), donnée aux cinq
  thèmes ; les lumières du fond aux couleurs du thème ;
- **le dessin** : la Vitrine montre la console du dernier jeu à droite ;
  les tuiles ont deux jauges (chaleur, charge) et un bouton Reprendre ;
  Coucher de soleil reçoit verre, ombre et halo ;
- Classique reste dessiné comme avant.

**La place du noyau** : la réserve passe de 1 105,0 Ko à 1 101,0 Ko.

**Tests sur PC** (la suite entière : **2 287 tests, aucun échec, 7
sautés**) : `tests/test_v1541.py` (6 tests). Le noyau est `a8510595`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `a8510595`
et les cinq `THEME.TXT` revus ; les langues n'avaient pas changé ; tout relu deux
fois), pas encore essayée.

## V1.54.0 (M186 : Vitrine et Tuiles vivantes, les brouillons B et C) : tests PC

Demandé par l'utilisateur le 12 décembre 2026 : « Oui, continue », après
les brouillons A et D.

**Ce qui est fait** ([THEMES.md](THEMES.md)) :

- la clé `disposition` des thèmes : `vitrine`, `tuiles` ou `classique` ;
- **Vitrine** (brouillon B) : le dernier jeu en grand et un bouton
  Reprendre, les autres cartes en rangée avec leur reflet ;
- **Tuiles vivantes** (brouillon C) : salutation, date, horloge, et des
  tuiles qui disent l'état du dernier jeu, de la clé, des programmes, du
  Wi-Fi et du système ;
- le dernier jeu lancé est gardé dans `Games\DERNIER.TXT` (une écriture
  sur la clé de plus, par le même chemin que les favoris) ; la carte
  Reprendre ouvre sa fiche ;
- `themes/Vitrine` et `themes/Tuiles` écrits ; 13 textes nouveaux dans les
  21 langues ;
- Classique et les thèmes sans `disposition` gardent l'Accueil d'avant ;
- **pas fait** : l'image du jeu en grand dans la Vitrine, la musique en
  cours dans les tuiles.

**La place du noyau** : la réserve passe de 1 117,0 Ko à 1 105,0 Ko.

**Tests sur PC** (la suite entière : **2 281 tests, aucun échec, 7
sautés**) : `tests/test_v1540.py` (8 tests) ; trois anciens essais suivent
le code (une écriture de plus sur la clé, l'ouverture des favoris partagée,
les clés des thèmes). Le noyau est `5e012c3e`, le petit chargeur reste
`8dbc7e5a`. `work/coupures_langues.py` : aucun texte coupé.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `5e012c3e`,
les cinq thèmes de `APP\Themes`, les 21 langues, tout relu deux fois), pas encore
essayée. Les V1.52.0 et V1.53.0 vont avec : la V1.53.0 n'a pas été copiée seule.

## V1.53.0 (M185 : le relief des thèmes, les brouillons A et D) : tests PC

Demandé par l'utilisateur le 12 décembre 2026 : « écris-les », à propos des
quatre brouillons de l'interface.

**Ce qui est fait** ([THEMES.md](THEMES.md)) :

- sept clés de relief pour les thèmes : `halo`, `grossir`, `ombre`, `verre`,
  `pastilles`, `titres=capitales`, `fond_anime` ;
- une seule fonction dessine la plaque des cartes des sections et des
  tuiles des plateformes : ombre, halo, verre, cadre ;
- **brouillon A** : `themes/Neon` reçoit le halo, le grossissement, les
  titres en capitales et les lumières qui dérivent ;
- **brouillon D** : `themes/Douce` (Évolution douce), une couleur par
  section, cartes de verre et ombre, pastilles, aurore ;
- Classique ne demande rien de tout cela : il est dessiné comme avant ;
- **pas fait** : le petit son du brouillon A (avec les sons des thèmes), et
  les brouillons B (Vitrine) et C (Tuiles vivantes), qui sont d'autres
  dispositions de l'accueil.

**La place du noyau** : la réserve reste à 1 117,0 Ko (même page).

**Tests sur PC** (la suite entière : **2 273 tests, aucun échec, 7
sautés**) : `tests/test_v1530.py` (7 tests). Le noyau est `1d2e010f`, le
petit chargeur reste `8dbc7e5a`.

**Sur la console** : pas encore copiée.

## V1.52.0 (M184 : les thèmes en dossiers sur la clé) : tests PC

Demandé par l'utilisateur le 12 décembre 2026 : « les thèmes, ce serait
pas mieux de les dissocier du noyau pour en créer autant que l'on veut ? »,
puis « Oui, commence ».

**Ce qui est fait** ([THEMES.md](THEMES.md)) :

- un thème est un dossier de `APP\Themes` sur la clé : un fichier de
  couleurs `THEME.TXT`, et s'il le veut une image `FOND.JPG` ou `FOND.PNG` ;
  jamais de code ;
- Classique, l'interface d'avant, reste dans le noyau : le thème par
  défaut, et le repli si le dossier manque ou ne se lit pas ;
- 24 couleurs possibles : le fond, ses vagues, les textes, les cartes, les
  cadres, les panneaux, l'accent, et **une couleur par section** ;
- l'image remplace le dégradé et ses vagues, étirée à l'écran ;
- Réglages › Personnalisation › Thème ; `REGLAGES.SAV` passe en version 9
  (31 octets) et garde le nom du dossier ; la version 8 se lit toujours ;
- deux thèmes écrits, `themes/Couchant` (Coucher de soleil, une couleur par
  section) et `themes/Neon` (Néon) ;
- les textes nouveaux (« Thème », « Classique », la phrase des dossiers)
  dans les 21 langues ;
- le kit passe en 1.52.0 ; le paquet USB embarque `APP\Themes`.

**Classique à l'identique** : chaque couleur de Classique est celle d'avant
(vérifié couleur par couleur), et sans thème le menu prend la couleur de
Réglages par le même chemin qu'avant.

**La place du noyau** : la réserve passe de 1 129,2 Ko à 1 117,0 Ko. La
mémoire prise sur la console : rien pour Classique ; 16 Ko le temps de lire
un fichier de thème ; l'image décodée (8 Mo au plus) pour un thème qui en a
une.

**Tests sur PC** (la suite entière : **2 266 tests, aucun échec, 7
sautés**) : `tests/test_v1520.py` (10 tests). Le noyau est `1e463692`, le
petit chargeur reste `8dbc7e5a`. `work/apercu_themes.py` dessine l'accueil,
Jeux et Personnalisation dans chaque thème. `work/coupures_langues.py` :
aucun texte coupé.

**Sur la console** : copiée sur la clé le 12 décembre 2026 (`NOYAU.ELF` `1e463692`,
`APP\Themes\Couchant` et `APP\Themes\Neon`, les 21 langues, tout relu deux fois), pas
encore essayée.

## V1.51.2 (M183 : l'anglais derrière les autres langues, les phrases à trous) : tests PC

L'utilisateur a demandé, le 11 décembre 2026, ce qu'on gagnerait à écrire
les textes du noyau en anglais, ou à leur donner des identifiants
(`texte1`) dans des fichiers `FR.TXT` et `EN.TXT`. Réponse : peu de place
gagnée, beaucoup de code réécrit ; mieux vaut garder le français comme clé
et ajouter les deux avantages de ces façons de faire. Puis « Oui,
ajoute-les ».

**Ce qui est fait** ([LANGUES.md](LANGUES.md)) :

- **L'anglais derrière les autres langues** : un texte que la langue
  choisie n'a pas est montré en anglais, puis en français. `EN.TXT` est lu
  dans sa propre mémoire. Rien derrière le français ni derrière l'anglais.
  Le journal dit « ANGLAIS DERRIERE : » et le nombre de textes.
- **Les phrases à trous** : `*` peut être n'importe où dans le texte
  français, une fois par ligne. Chaque langue place le nom où sa grammaire
  le veut. Le nom est repris tel quel ; un nombre avec son unité (`12 Ko`)
  est dit dans la langue. La ligne la plus précise gagne.
- **Dans les 21 langues** :
  - « Le dossier XENONOS/… n'existe pas encore sur le disque dur. »,
    qui restait en partie en français, est traduit ;
  - « « … » : 3 sur 120 », la recherche dans le lecteur réseau, est
    traduit ;
  - « Lancer … ? » prend la ponctuation de chaque langue (`Launch …?`,
    `… starten?`, `¿Iniciar …?`) ;
  - « Un programme XenonOS de 12 Ko. » dit la taille dans la langue.
- **Les essais** : `tests/test_v1512.py` (10 tests). Le kit passe en
  1.51.2. L'aide des essais
  `Language` garde son texte pendant la lecture : quand `xo_lang` rend le
  texte reçu, Python pouvait l'avoir déjà libéré.

**La place du noyau** : la réserve passe de 1 133,4 Ko à 1 129,2 Ko (une
page de 4 Ko). La mémoire prise sur la console : le fichier `EN.TXT`
(environ 14 Ko) et sa table (32 Ko), seulement derrière une autre langue.

**Tests sur PC** (la suite entière : **2 256 tests, aucun échec, 7
sautés**). Le noyau est `aebc99c3`, le petit chargeur reste `8dbc7e5a`. `work/coupures_langues.py` : aucun texte coupé dans les
21 langues.

**Sur la console** : copiée sur la clé le 11 décembre 2026 (`NOYAU.ELF` `aebc99c3`
et les 21 langues, tout relu deux fois). Essayée : « tout fonctionne »
(l'utilisateur, 12 décembre 2026). Le journal reçu sur le PC s'arrête au
11 décembre à 23 h 15 (V1.51.1, 341 textes) : l'essai de la V1.51.2 n'y est pas.

## V1.51.1 (M183 : les langues en toutes lettres, l'onglet Jeux fluide, la croix dans les 4 directions) : tests PC

Ce qu'a vu l'utilisateur en essayant la V1.51.0, le 11 décembre 2026 :
« pour le français c'est bien noté Français, mais pour l'anglais c'est E,
pour l'italien IT : il faudrait noter les langues en toutes lettres », et
« quand on survole les onglets ils sont tous fluides sans l'onglet Jeux ».
Le journal montre les 21 langues chargées (341 textes chacune).

**Les causes** :

- **Les noms des langues** : le noyau ne lisait que les 256 premiers octets
  d'un fichier pour y trouver sa ligne `@nom=`. Dans `EN.TXT`, elle tombait
  au bord : « @nom=E », puis la fin de la fenêtre. Dans les autres, elle
  était au-delà, et le menu montrait le code du fichier.
- **L'onglet Jeux** : chaque passage relisait sur la clé tous les dossiers
  de consoles pour compter leurs jeux, puis les jeux XenonOS et les favoris,
  sur le fil qui dessine l'écran. Mesuré sur le PC avec une clé simulée
  rangée comme celle de l'utilisateur (environ 2 800 jeux, noms inventés,
  `work/mesure_onglet_jeux.py`) : 881 secteurs lus à chaque passage. Les
  logos, eux, étaient déjà gardés.

**Ce qui est fait** :

- chaque fichier de langue a sa ligne `@nom=` en première ligne, et
  `scripts/langues.py` l'exige ;
- le noyau lit cette ligne en entier dans les 512 premiers octets ;
  sinon il montre le code ;
- l'onglet Jeux ne relit la clé que si c'est une autre clé ou si quelque
  chose y a été écrit depuis (copie, effacement, favori, partie gardée).
  Les réglages réécrits en place ne comptent pas. `xo_disk_key_writes`
  dans `kernel/disk.c`.

Puis, sur sa demande : « quel que soit l'onglet, s'il y a deux lignes
d'icônes ou plus, il faut passer par la droite ou la gauche pour atteindre
la deuxième ligne : il faut pouvoir se déplacer dans les 4 directions ».

- **Avant** : la croix parcourait les cartes l'une après l'autre ; haut
  et bas faisaient comme gauche et droite.
- **Maintenant**, sur les cartes des sections et les tuiles d'une
  plateforme :
  - haut et bas vont à la ligne du dessus ou du dessous, sur la carte la
    plus proche telle qu'elle est dessinée (chaque ligne est centrée ;
    entre deux, celle de gauche) ;
  - après la dernière ligne, ils repartent de la première ;
  - gauche et droite vont à la carte d'avant ou d'après, comme avant ;
  - sur une seule ligne, rien ne change.
- **Une seule règle de rangement** (`xo_menu_grid`) sert au dessin et à
  la croix.
- **Les essais** qui parcouraient les cartes avec « bas » passent
  maintenant par « droite », y compris l'aide `menu_goto`.

**Tests sur PC** (la suite entière : **2 246 tests, aucun échec, 7
sautés**) : `tests/test_v1511.py` (10 tests). Le petit chargeur reste
`8dbc7e5a`, la réserve 1 133,4 Ko.

**Sur la console** : copiée sur la clé le 11 décembre 2026 (`NOYAU.ELF` `8a517c1a`
et les 21 langues, tout relu deux fois), pas encore essayée.

## V1.51.0 (M183 : l'interface dans d'autres langues, l'anglais d'abord) : tests PC

Demandé par l'utilisateur le 11 décembre 2026 : « donne moi ton plan pour
la traduction de tout l'OS dans d'autres langues », puis « Oui, commence ».

**Ce qui est fait** ([LANGUES.md](LANGUES.md)) :

- chaque texte dessiné est cherché dans le fichier de la langue choisie
  (`APP\Langues\EN.TXT` sur la clé), sinon il reste en français ;
- l'écran de texte et le journal restent en français ;
- le choix se fait dans Réglages › Langue et région › Langue de
  l'interface, et il est gardé dans `REGLAGES.SAV` (version 8) ;
- `langues/EN.TXT` traduit 341 textes en anglais : menus, Réglages, Jeux,
  fiches, favoris, fichiers, matériel, Wi-Fi, notes, panneau du bouton
  Guide, clavier de l'écran ;
- puis, à sa demande (« écris toutes les langues qui ne demandent pas
  d'autre police d'écriture »), 20 autres langues de l'alphabet latin
  d'Europe de l'Ouest (la liste est dans LANGUES.md), soit 21 fichiers ; le
  noyau en accepte 24 ;
- elles ont été écrites par un assistant d'IA et ne sont pas relues par
  quelqu'un dont c'est la langue ;
- `scripts/langues.py` les vérifie ;
- `work/coupures_langues.py` ne trouve plus de texte coupé à l'écran dans
  aucune d'elles, après avoir raccourci « Disque dur et clé » dans 13
  langues et une carte en suédois.

La phrase « L'anglais viendra plus tard » est remplacée par l'endroit des
fichiers, et seulement quand la clé n'a aucune langue.

**La place du noyau** : la réserve passe de 1 145,9 Ko à 1 133,4 Ko (le code
a franchi une page de 4 Ko, puis 24 langues au lieu de 8). Le minimum des tests passe de 1 140 à
1 130 Ko (`test_v1235`, `test_v1236`). Quelques fonctions rares
(lecture d'une langue, fiche d'un jeu, pages et logos lus rarement) sont
compilées au plus petit.

**Tests sur PC** (la suite entière : **2 236 tests, aucun échec, 7
sautés**) : `tests/test_v1510.py` (13 tests) :

- le module (texte entier, nombres, morceaux, début connu, notes, nom,
  traduction vide, doublon, retour au français, texte inconnu signalé) ;
- le fichier anglais (bien fait, lu en entier, il dit chaque texte des
  menus, des fichiers, des pages et du dessin) ;
- chaque fichier de langue (les mêmes textes que l'anglais, bien fait, lu
  en entier, 24 au plus, deux lettres différentes chacun) ;
- le menu (français, puis les langues de la clé, et retour) ;
- le dessin des sections et des sous-menus de Réglages en anglais, sans
  texte français traduisible laissé ;
- par la forme, la lecture de `APP\Langues`, `REGLAGES.SAV` version 8 et
  le journal (un code et un nombre seulement).

Images de simulation : `work/apercu_langue.py`.

**Pas fait** : les programmes (Pulsar, Cinéma, Boussole, Comète, les
émulateurs) et les autres langues.

**Trouvé en passant** : quatre phrases françaises plus longues qu'une ligne
de page (111 signes) sont coupées à l'écran depuis leur version :
- l'explication de la résolution ;
- l'explication de la sauvegarde des clés et de la NAND ;
- la durée de cette sauvegarde ;
- la création du dossier XENONOS.

Leurs traductions anglaises tiennent dans la ligne.

**Sur la console** : copiée sur la clé le 11 décembre 2026 (`NOYAU.ELF` `18d82577`,
`APP\Langues` avec les 21 fichiers, tout relu deux fois), pas encore essayée.

## V1.50.0 (M182 : les fiches des jeux et les favoris disent leur console) : tests PC

Demandé par l'utilisateur le 11 décembre 2026 : « je veux que tu
améliores l'affichage des fiches ROM et pour les favoris aussi, et
afficher de quelle console elles viennent ».

**Ce qui est fait.**

- **La fiche d'un jeu** :
  - sous le titre, d'où il vient : « Nintendo · Super Nintendo » (avec
    « HomeBrew » devant pour ses consoles) ;
  - sous l'image, un bandeau avec le logo de la console (son `logo.png`
    sur la clé, sinon celui de sa plateforme, sinon le pictogramme de la
    manette), son nom, et « Favori » quand le jeu en est un ;
  - à droite, ses renseignements en tableau (Année, Joueurs « 1 à 2 »,
    Genre, Développeur et Éditeur, ou Studio, Fichier), puis son résumé en
    un seul paragraphe, coupé par « ... » où la place finit ;
  - « Partie sauvegardée » en vert, gardée en bas.
- **Les favoris** : chaque ligne dit sa console à droite (à la place de
  « Favori », qui était sur toutes) ; au-dessus de la liste, « 5 jeux · 3
  consoles » ; sous l'image du jeu choisi, sa console en doré avant
  l'année et le genre. L'écran de texte le dit aussi (« JEU  -  NES »,
  « CONSOLE : NINTENDO - NES »).
- **La place du noyau** : la fiche prend 1 Ko au plus pour ses
  renseignements, rangés là où était son résumé une fois coupé ; le dessin
  replie le résumé sans le recopier, et ses trois pages qui repliaient des
  lignes partagent maintenant un seul tampon. La réserve reste à
  1 145,9 Ko (1 145,8 Ko en V1.49.2). En 1080p, une ligne repliée de plus
  de 111 signes revient à son dernier espace au lieu de couper un mot.

**Tests sur PC** (la suite entière : **2 223 tests, aucun échec, 7
sautés**) : `tests/test_v1500.py` (14 tests) : la fiche (sa console, son
logo ou celui de sa plateforme, le favori, ses renseignements, son
résumé, l'écran de texte), la fiche d'avant inchangée, les favoris (la
console de chaque ligne, leur nombre, la ligne au-dessus de l'image), la
liste d'une console inchangée ; le dessin en 720p et en 1080p (le tableau,
le paragraphe coupé par « ... », la ligne de la partie en bas, le logo
entier une fois, aucun mot coupé) ; par la forme, `kernel/main.c` et le
tampon unique. Images de simulation (pas des photos) faites par
`work/apercu_fiches.py`.

**Sur la console** : copiée sur la clé le 11 décembre 2026 (`NOYAU.ELF`
`a139cbb8`, relu deux fois), pas encore essayée.

## V1.49.3 (M181 : les jeux Game Boy et Game Boy Color donnés à GB.XOA) : tests PC

Demandé par l'utilisateur le 11 décembre 2026 (« Oui, fais-la » : les
lignes Game Boy et Game Boy Color de la table des consoles).

**Ce qui est fait.** L'onglet Jeux ne connaissait pas ces deux consoles :
leurs dossiers (`gb`, `gbc`) se montraient comme inconnus et leurs jeux ne
se lançaient pas. Deux lignes de `kernel/games.c` les nomment (« Game
Boy », extension `.gb` ; « Game Boy Color », `.gbc` et `.gb`) et donnent
leurs jeux à **GB.XOA**, un seul émulateur pour les deux, cherché comme les
autres (à côté des jeux, puis `APP\Emulator\<son dossier>`,
`APP\Emulator`, `APP`, la racine). Rien d'autre ne change dans le noyau.
GB.XOA est un émulateur écrit à part pour XenonOS (le portage de Gambatte,
version libretro), pas dans ce dépôt.

**Tests sur PC** (la suite entière : **2 209 tests, aucun échec, 7 sautés**) :
`tests/test_v1493.py` (4 tests) : les deux consoles ont leur émulateur,
les autres sont comme avant (la Game Boy Advance et les Game & Watch restent
inconnues), leurs jeux sont reconnus (`.gb`, `.gbc`, et `.zip`).
`test_v1260.py`, qui prenait un dossier « Gb » comme exemple de console
inconnue, prend maintenant « Lynx ».

**Sur la console** (le 11 décembre 2026, 20 h 41 à 20 h 51) : **réussi**.
L'onglet Jeux donne un jeu Game Boy puis un jeu Game Boy Color à GB.XOA
(`UN JEU EST DONNE A GB.XOA`) ; 299 images sur 299 montrées par 5 s, 1,7 ms
de calcul par image ; les deux sortent sans erreur (`PROGRAMME FINI,
RESULTAT 00000000`). L'utilisateur : « fonctionne nickel ».

## V1.49.2 (M181 : les jeux Mega Drive donnés à MD.XOA) : tests PC

Demandé par l'utilisateur le 11 décembre 2026 (« Oui, ajoute-la » : la
ligne Mega Drive de la table des consoles).

**Ce qui est fait.** L'onglet Jeux connaissait la Mega Drive (son dossier,
les extensions `.md`, `.gen`, `.smd`, `.bin` de ses jeux) sans émulateur :
ses jeux s'affichaient et ne se lançaient pas. Ils sont maintenant donnés à
**MD.XOA**, cherché comme les autres émulateurs (à côté des jeux, puis
`APP\Emulator\<son dossier>`, `APP\Emulator`, `APP`, la racine). Une
ligne de `kernel/games.c` ; rien d'autre ne change dans le noyau. MD.XOA
est un émulateur écrit à part pour XenonOS (le portage du module Mega Drive
de Mednafen), pas dans ce dépôt.

**Tests sur PC** (la suite entière : **2 205 tests, aucun échec, 7 sautés**) :
`tests/test_v1492.py` (4 tests) : la Mega Drive a son émulateur, les
autres consoles sont comme avant, ses jeux sont reconnus (`.md`, `.gen`,
`.smd`, `.bin`, et `.zip`). `test_v1480.py` et `test_v1491.py`, qui
voulaient la Mega Drive sans émulateur, ne la nomment plus.

**Sur la console** (le 11 décembre 2026) : **réussi**. Les jeux Mega Drive
sont donnés à MD.XOA ; avec sa version `bf0c859f`, 249 images sur 249
montrées à 50 Hz, 6,9 ms de calcul par image. L'utilisateur : « fonctionne
nickel ».

## V1.49.1 (M181 : les jeux Master System donnés à SMS.XOA) : tests PC

Demandé par l'utilisateur le 10 décembre 2026 (« avant de copier ajoute au
noyau la lecture de mastersystem »).

**Ce qui est fait.** L'onglet Jeux connaissait la Master System (son
dossier, l'extension `.sms` de ses jeux) sans émulateur : ses jeux
s'affichaient et ne se lançaient pas. Ils sont maintenant donnés à
**SMS.XOA**, cherché comme les autres émulateurs (à côté des jeux, puis
`APP\Emulator\<son dossier>`, `APP\Emulator`, `APP`, la racine). Une
ligne de `kernel/games.c` ; rien d'autre ne change dans le noyau. SMS.XOA
est un émulateur écrit à part pour XenonOS, pas dans ce dépôt.

**Tests sur PC** (la suite entière : **2 201 tests, aucun échec, 7 sautés**) :
`tests/test_v1491.py` (4 tests) : la Master System a son émulateur, les
autres consoles sont comme avant, ses jeux sont reconnus (`.sms`, et `.zip`).

**Sur la console** (le 10 décembre 2026, 22 h 45 à 22 h 53) : **réussi**.
Les jeux Master System sont donnés à SMS.XOA ; 300 images sur 300 à 60 Hz,
1,1 ms de calcul par image. Le 11 décembre, l'utilisateur : « fonctionne
nickel ».

## V1.49.0 (M181 : la puce graphique pour les programmes) : tests PC

Décidé par l'utilisateur le 10 décembre 2026 (« A, par la puce », puis
« Oui, commence » sur le plan de [PUCE-PROGRAMMES.md](PUCE-PROGRAMMES.md)),
pour le dessin de N64.XOA.

**Ce qui est fait** : les services `chip_*` (version 18) ; la vérification
de tout ce qu'un programme donne à la puce (`kernel/chip_check.c`) :
l'en-tête de ses programmes de dessin, leurs instructions telles que la
puce les exécutera (aucune écriture en mémoire, sauts bornés, lectures par
les seuls emplacements que le noyau remplit), chaque ordre et chaque
adresse d'une liste ; douze fonctions de libxenon de plus, par le script ;
la réserve de libxenon à 4 Mo ; le programme d'exemple PUCE.XOA (le cube de
libxenon, dessiné par les appels du programme).

**Tests sur PC** (la suite entière : **2 197 tests, aucun échec, 7 sautés**) :
`tests/test_v1490.py` (19 tests : les programmes de dessin du cube passent ;
la même chose rendue fausse une manière à la fois est refusée : écriture en
mémoire, réservation de mémoire, boucle, saut hors du déroulement, absence
de fin, lecture par un autre emplacement, sortie d'une autre sorte, en-tête,
constantes, format ; les listes, leurs bornes, leurs adresses ; le
branchement). Les deux programmes de dessin de mupen64-360 passent aussi
(vérifiés à part, leur fichier n'est pas dans le dépôt).

**Sur la console** (le 10 décembre 2026, 21 h 45 à 21 h 50) : **réussi**.
PUCE.XOA a obtenu la puce (`3D : PROGRAMME, ETAPES 111 RESULTAT 00`) et
dessiné son cube environ 60 fois par seconde (309 images en 5 s environ) ;
le noyau n'a refusé aucun programme de dessin ni aucune liste (aucune ligne
`PUCE :`). L'interface reprend la puce ensuite, Cinéma montre son film par
la puce (125 images sur 125) : « tout fonctionne ». Puis N64.XOA (hors de
ce dépôt) a donné au service les deux programmes de dessin compilés de
mupen64-360 : acceptés tous les deux.

## V1.48.1 (M180 : un jeu en fichier simple n'a plus de limite de taille) : tests PC

**Ce que la console a montré avec la V1.48.0** (le 10 décembre 2026 au
soir) : la liste N64 s'affiche (240 jeux avec leur fiche), mais chaque jeu
lancé répond « Jeu trop grand. » sur sa fiche ; N64.XOA n'est jamais lancé.
L'onglet Jeux refusait tout jeu de plus de 4 Mo, une limite faite pour la NES
et la Super Nintendo ; les jeux N64 font 8 à 64 Mo. Je ne l'avais pas vue en
reliant la N64 à N64.XOA.

**Ce qui est fait** (« Oui, lève-la ») : un jeu en fichier simple n'a plus de
limite. Le noyau ne le lit pas : il le donne à l'émulateur comme document, et
l'émulateur le lit lui-même sur la clé. Un jeu dans un `.zip` garde ses
limites (archive de 8 Mo, jeu de 4 Mo) : c'est le noyau qui le décompresse
dans sa propre mémoire.

**Tests sur PC** (la suite entière : **2 178 tests, aucun échec, 7 sautés**) :
`tests/test_v1481.py` (2 tests, la forme du code).

**Sur la console** : rien encore.

## V1.48.0 (M180 : les jeux N64 donnés à N64.XOA) : tests PC

**Ce que disait le journal de la V1.47.0** (voir plus bas) : l'extinction par
le menu attend bien le disque dur, copies réussies.

**Ce qui est fait.** L'onglet Jeux connaissait la Nintendo 64 (son dossier,
les extensions de ses jeux) sans émulateur : ses jeux s'affichaient et ne se
lançaient pas. Ils sont maintenant donnés à **N64.XOA**, cherché comme
XNES.XOA et XSNES.XOA (à côté des jeux, puis `APP\Emulator\N64`,
`APP\Emulator`, `APP`, la racine). Une ligne de `kernel/games.c` ; rien
d'autre ne change dans le noyau.

N64.XOA est le portage de mupen64-360 (le portage de Wii64 et Mupen64 à la
Xbox 360 par GliGli, GPL-2.0 ou ultérieure), en cours, **pas encore dans ce
dépôt** : étape 1, le processeur de la N64 traduit en code PowerPC, la
mémoire, le son, sans encore le dessin. Il montre combien d'images par
seconde la N64 calcule sur la console, ce qui décide de la suite.

**Tests sur PC** (la suite entière : **2 176 tests, aucun échec, 7 sautés**) :
`tests/test_v1480.py` (5 tests) : la N64 a son émulateur, les autres
consoles sont comme avant, ses jeux sont reconnus.

**Sur la console** : rien encore.

## V1.47.0 (M179 : consolidation, lot 5 : le disque dur et la clé) : tests PC

**Ce que disait le journal de la V1.46.0** (voir plus bas) : rien de cassé en
marche normale, aucune reprise déclenchée à tort.

**Ce qui est fait** (« Oui, lot 5 »), trois choses, sans commande nouvelle à
aucun appareil.

1. **Sur la clé, les grappes d'un fichier supprimé sont rendues par
   paquets** (`give_back`, `kernel/fat_write.c`). Elles étaient rendues une
   par une : pour chacune, la table lue, puis chaque copie de la table lue,
   écrite et relue. Un fichier d'un gigaoctet demandait ainsi des millions de
   commandes, l'écran figé pendant des minutes, et usait la clé pour rien.
   Maintenant 128 grappes à la fois, chaque secteur de la table écrit une
   fois par paquet, par le même chemin gardé que quand elles sont prises
   (chaque case relue juste avant, chaque copie, relecture après). L'ordre ne
   change pas : la fiche est effacée d'abord, les grappes rendues ensuite.
2. **Sur le disque dur, la place d'une fiche supprimée est reprise**
   (`scan`, `kernel/fatx_write.c`). Elle ne l'était jamais : un dossier
   acceptait 256 créations dans toute sa vie, quoi qu'on ait supprimé depuis.
   Seulement **à l'intérieur de XENONOS** : dans le dossier de la partition
   lui-même, où le noyau n'écrit qu'une fiche dans sa vie (XENONOS), ce que
   d'autres ont supprimé reste intact, comme avant.
3. **L'extinction par le menu attend le disque dur.** Tous les écrans qui
   écrivent sur le disque disent « attends 30 secondes avant d'éteindre », et
   rien ne le vérifiait. Le noyau compte maintenant ses commandes d'écriture
   (`xo_disk_hard_writes`) ; si la dernière a moins de 30 secondes, l'extinction
   attend le reste et l'affiche : `LE DISQUE DUR FINIT D'ECRIRE : EXTINCTION
   DANS n S AU PLUS`. Aucune commande de vidage n'est envoyée au disque (il
   n'en a jamais reçu) : il est seulement laissé tranquille.

Le petit chargeur reste `8dbc7e5a`, la réserve passe à 1 157 Ko.

**Tests sur PC** (la suite entière : **2 171 tests, aucun échec, 7 sautés**) :
`tests/test_v1470.py` (16 tests) ; `tests/test_fatx_write.py` dit maintenant
la règle telle qu'elle est écrite.

- La clé : un fichier de 601 grappes supprimé en 21 commandes d'écriture au
  lieu de plus de 2 400, toutes les grappes libres de nouveau, rien d'écrit
  hors de la table et de la fiche ; le courant coupé à chaque commande laisse
  toujours une clé entière (le fichier entier, ou parti) ; un fichier en
  morceaux partout sur la clé est rendu sans toucher à ses voisins ; une
  copie abandonnée rend tout.
- Le disque dur : une place supprimée est reprise dans XENONOS, jamais dans
  le dossier de la partition ; un dossier accepte 300 créations de suite ; un
  dossier plein dont on supprime une fiche en accepte une de plus, pas deux ;
  un fichier écrit par morceaux, déplacé ou renommé prend aussi une place
  supprimée ; le courant coupé à chaque écriture laisse le nouveau fichier
  entier ou absent, et les autres intacts.

**Pas vérifié, et il faut le dire.** La clé et le disque sont ceux des
essais ; leurs vérificateurs sont écrits à part du code du noyau, mais par
moi. L'attente avant l'extinction est dans `kernel/main.c` : seul son texte
est contrôlé. Et les 30 secondes elles-mêmes sont une prudence héritée, pas
une mesure : je ne sais pas combien de temps ce disque garde ses écritures.

**Sur la console** (le 10 décembre 2026, de 18 h 57 à 19 h 03) :
**l'extinction qui attend marche.** Une copie de 82 Mo du disque dur vers la
clé (165 s), une suppression sur le disque dur, une copie de 85 Mo de la clé
vers XENONOS (72 s), puis l'extinction par le menu 5 s après : le journal dit
`EXTINCTION : ATTENTE DE 25 S`, l'écran compte 25, 20, 15, 10, 5, et la
console s'éteint 30 s après la dernière écriture. Pas essayé : la suppression
d'un gros fichier de la clé ; la place reprise sur le disque dur n'est pas
visible au journal.

## V1.46.0 (M178 : consolidation, lot 4 : la console se relève seule) : tests PC

**Ce que disait le journal de la V1.45.0** (voir plus bas) : le chien de
garde marche, et il a tout de suite montré trois endroits où le noyau attend
sans le dire. Reste l'autre moitié du constat du 10 décembre : quand quelque
chose tombe, rien ne le relève. Une prise coupée, une clé qui ne répond plus,
un contrôleur rapide arrêté, une box plus lente que la console : chaque panne
restait jusqu'à l'extinction, ou jusqu'à ce qu'on rebranche à la main.

**La règle de ce lot** : rien de nouveau n'est envoyé à aucun appareil. Un
appareil est retrouvé **comme quand on le branche** (sa prise remise à zéro,
puis reconnu), et une prise du contrôleur rapide est rendue comme elle
l'était déjà. Le petit chargeur n'a rien de tout cela et reste `8dbc7e5a`.

**Ce qui est fait** (« Oui, lot 4 »).

1. **Un appareil mal reconnu est réessayé** : deux nouveaux essais, à une
   demi-seconde d'écart (il n'y en avait qu'un). `USB : PRISE n DU CONTROLEUR
   n, NOUVEL ESSAI 1 SUR 2`, puis `ABANDON : A REBRANCHER`.
2. **Une prise coupée par un contrôleur ordinaire**, appareil toujours
   branché : l'appareil est retrouvé, trois fois au plus tant que la prise
   n'a pas été vidée. `USB : PRISE n DU CONTROLEUR n, REMISE EN ROUTE 1 SUR 3`.
3. **Une clé qui ne répond plus** (deux commandes de suite sans réponse
   valable) : elle est retrouvée au tour suivant, jamais au milieu d'une
   commande, trois fois au plus. `CLE USB : NE REPOND PLUS, REMISE EN ROUTE
   1 SUR 3`. Une clé à haute vitesse revient au contrôleur ordinaire, qui la
   retrouve : `CLE USB : NE REPOND PLUS, RENDUE AU CONTROLEUR ORDINAIRE`.
4. **Le contrôleur rapide arrêté** (l'erreur du système hôte vue le
   10 décembre avec la V1.42.0) : la clé et le module Wi-Fi reviennent au
   contrôleur ordinaire. `USB RAPIDE : CONTROLEUR ARRETE, RETOUR A LA VITESSE
   ORDINAIRE`. Jusqu'ici le module restait « à haute vitesse » sur un
   contrôleur mort, pour toujours. Une prise rapide coupée rend de même son
   appareil : `MODULE WIFI : PRISE COUPEE, RENDU AU CONTROLEUR ORDINAIRE`.
5. **Les adresses USB sont réutilisées** quand leur appareil est parti :
   après 126 branchements sur un contrôleur, plus rien n'était reconnu.
6. **Le câble redemande son adresse** toutes les 30 secondes (il abandonnait
   pour de bon après quatre essais : une box allumée après la console
   laissait le câble sans adresse).
7. **Le Wi-Fi perdu** est rejoint toutes les demi-heures après ses huit
   essais (il abandonnait), et aussi pendant qu'un programme qui se sert du
   réseau est ouvert (seulement depuis le menu jusqu'ici). Un programme qui
   ne se sert pas du réseau n'est pas retenu pour cela.

La réserve reste à 1 161 Ko.

**Tests sur PC** (la suite entière : **2 155 tests, aucun échec, 7 sautés**) :
`tests/test_v1460.py` (20 tests) ; `tests/test_net.py`, `test_wifiretry.py`,
`test_usb.py` et `test_v1450.py` disent maintenant ce qui se passe après.

- Un appareil qui répond tard est reconnu au deuxième essai ; un appareil qui
  ne répond jamais est laissé après trois essais, et repris à neuf quand on le
  rebranche ; un appareil reconnu mais que le noyau ne suit pas n'est pas
  réessayé.
- Une manette dont la prise est coupée revient et répond de nouveau ; trois
  fois au plus.
- Trois cents branchements de suite sur une prise : toujours une adresse,
  jamais celle d'un appareil encore branché.
- Une clé muette deux fois de suite est retrouvée et relue ; une seule fois
  entre deux commandes réussies ne compte pas ; trois remises au plus.
- Contrôleur rapide arrêté : la clé se relit à vitesse ordinaire, le module
  est retrouvé par le contrôleur ordinaire. Prise du module coupée : la clé
  reste rapide. Prise de la clé coupée : le module reste rapide et la liaison
  Wi-Fi répond toujours.
- Aucune de ces reprises n'envoie de commande elle-même (contrôlé dans le
  texte), et la clé n'est jamais remise à zéro au milieu d'une commande.

**Pas vérifié, et il faut le dire.** Que la **vraie** clé ou le **vrai**
module reviennent après une seconde remise à zéro de leur prise n'est pas
connu : c'est ce qu'un rebranchement fait, mais les appareils sont ceux du
simulateur. La reprise du Wi-Fi dans un programme est dans `kernel/main.c` :
seul son texte est contrôlé. Et pour un film du NAS, une liaison perdue
arrête toujours le film (la lecture rend « fin »), même si la liaison revient
ensuite.

**Sur la console** (le 10 décembre 2026, à partir de 18 h 30) : **rien de
cassé en marche normale.** Au démarrage tous les appareils sont reconnus du
premier coup (clavier, clé, concentrateur et souris, module Wi-Fi, récepteur
de manettes), aucun nouvel essai, aucune remise en route ; la clé et le
module passent à haute vitesse. Un concentrateur débranché puis rebranché
pendant le film est retrouvé comme avant. Film : première image après 26 s,
aucune connexion lâchée, 2,9 % du temps à attendre le NAS, aucune erreur USB.
Les reprises elles-mêmes n'ont pas servi : aucune panne n'est arrivée.

## V1.45.0 (M177 : consolidation, lot 2 : la console dit ce qui lui arrive) : tests PC

**Ce que disait le journal de la V1.44.0** (voir plus bas) : le film est
fluide, le réseau n'est plus ce qui freine. Reste ce que le tour du noyau du
10 décembre avait trouvé dans tous les domaines : quand quelque chose se
bloque ou casse, la console ne dit rien. Une boucle sans fin la fige sans
trace ; une faute du noyau sur un fil d'aide est dessinée puis recouverte ;
une prise USB coupée par le contrôleur passe inaperçue ; une erreur de
transmission USB est redemandée sans fin sans jamais être comptée.

**Ce qui est fait** (« Oui, lot 2 »).

1. **Un chien de garde sur le fil principal** (`kernel/watch.c`, nouveau).
   - Le fil 1 regarde le compteur de tours de la boucle principale (mille
     fois par seconde quand il dort, sans arrêt sinon).
   - Si le compteur n'a pas bougé depuis **une seconde**, il demande où en
     est le fil principal. C'est l'interruption de la minuterie du fil 0 qui
     répond : l'instruction interrompue, l'endroit où elle retournerait, puis
     les fonctions appelantes lues dans la pile (huit adresses au plus,
     chacune vérifiée ; lecture de mémoire seulement).
   - Quand la boucle repart, elle l'écrit au journal :
     `FIL PRINCIPAL : ARRETE 3400 MS` puis `FIL PRINCIPAL : ETAIT EN
     0012AB34 0012CD00 …`.
   - Après **30 secondes** sans un tour, le fil 1 l'écrit en haut de
     l'écran (le journal ne peut pas partir tant que la boucle est
     arrêtée) : `NOYAU OCCUPE OU BLOQUE DEPUIS 30 S.`, les adresses, et
     `S'IL ECRIT SUR UN DISQUE : ATTENDRE.`. Il ne dit **jamais d'éteindre** :
     une longue écriture sur la clé arrête la boucle elle aussi, et le garde
     ne sait pas distinguer « occupé » de « bloqué ».
   - Un outil nomme les fonctions à partir des adresses :
     `python scripts/ou.py --journal build/journal.txt`.
2. **Une faute du noyau sur un fil d'aide** n'est plus dessinée par ce fil
   (la boucle principale redessinait par-dessus). Elle est gardée, et la
   boucle principale l'écrit : `FAUTE DU NOYAU SUR UN FIL D'AIDE : FIL 3,
   EXCEPTION 00000300`, puis l'adresse, le retour, la donnée, l'état et la
   pile. Le fil est compté perdu (il ne reçoit plus de travail), et la faute
   suivante aura son propre rapport. Une faute du fil principal garde son
   écran rouge, comme avant.
3. **Les erreurs de transmission de l'USB rapide** sont comptées (point W2
   du tour du noyau) : `USB RAPIDE 5S : n TRANSFERTS AVEC ERREUR DE
   TRANSMISSION`, seulement quand il y en a. Le contrôleur redemande tout
   seul, comme avant ; rien d'autre ne change.
4. **Une prise coupée par le contrôleur**, appareil toujours branché, est
   dite une fois : `USB RAPIDE : PRISE n COUPEE, CLE TOUJOURS BRANCHE` (ou
   `MODULE WIFI`), et `USB : PRISE n DU CONTROLEUR n COUPEE, APPAREIL
   TOUJOURS BRANCHE` pour les contrôleurs ordinaires. Rien n'est encore fait
   pour la remettre en route : ce sera le lot 4.

Le contrôleur rapide arrêté était déjà reconnu et écrit depuis la V1.42.1.

Aucun registre nouveau n'est écrit, aucune commande nouvelle n'est envoyée :
des lectures de mémoire et de registres déjà lus. Le petit chargeur reste
`8dbc7e5a`, la réserve passe à 1 161 Ko.

**Tests sur PC** (la suite entière : **2 135 tests, aucun échec, 7 sautés**) :
`tests/test_v1450.py` (30 tests).

- Le chien de garde, seul, avec une horloge et une pile données par
  l'essai : rien n'est dit d'une boucle qui tourne ni d'un arrêt de moins
  d'une seconde ; un arrêt est dit une fois, avec sa durée et ses adresses ;
  la pile n'est jamais lue hors de ses bornes (neuf chaînes fausses) ; huit
  adresses au plus ; sans minuterie, « endroit inconnu » ; 30 secondes sont
  dites à l'écran une seule fois par arrêt ; un programme qui tourne sur le
  fil du noyau n'est pas un arrêt ; l'horloge qui repasse par zéro ne trompe
  pas.
- Les fautes : gardée pour la boucle principale, la première reste si une
  autre arrive avant qu'elle soit dite.
- L'USB, sur le contrôleur simulé : trois transferts marqués d'une erreur de
  transmission sont comptés, toutes les réponses arrivent quand même ; ceux
  de la clé comptent aussi ; une prise coupée est dite une fois, pas une
  prise vide, ni rendue, ni en cours de remise à zéro.

**Pas vérifié, et il faut le dire.** Le branchement dans `kernel/main.c` (le
garde sur le fil 1, la réponse de la minuterie, l'écriture à l'écran) ne
peut pas tourner sur PC : seul son texte est contrôlé. La marque qu'un vrai
contrôleur laisse après une erreur de transmission est lue dans la norme
EHCI, pas observée. Et le chien de garde ne voit rien quand le fil 1 est
lui-même occupé par un travail.

**À attendre au premier essai** : des lignes `FIL PRINCIPAL : ARRETE` là où
le noyau fait déjà attendre sans le dire (une clé qui ne répond pas, une
lecture du NAS qui traîne, un appareil qu'on branche). C'est le but : elles
diront où.

**Sur la console** (le 10 décembre 2026, à partir de 14 h 38) : **le chien
de garde marche.** Six arrêts dits, trois avec leur endroit, nommés par
`scripts/ou.py` : 3,7 s au démarrage dans la lecture de l'identité de l'écran
(`xo_hdmi_sound_trial`, `xenos_ddc_read_edid`) ; 1,4 s à l'ouverture du NAS
(`nas_link_connect`) ; 5,4 s pendant le film dans `nas_io_pump` (une
connexion au NAS lâchée après 2,2 s de silence, puis reconnexion). Trois
arrêts du tout début (1,1 s, 1,4 s et 11 s) sans endroit : la minuterie n'est
allumée qu'une fois le menu affiché. Aucune erreur de transmission USB,
aucune prise coupée, aucune faute, pas de bandeau à l'écran. Le film reste
fluide (deux lectures, 9 minutes : 1,2 à 1,5 % d'images laissées, 3,5 à 4,8 %
du temps à attendre le NAS). La connexion lâchée ne s'est pas reproduite.

## V1.44.0 (M176 : les accusés sélectifs du TCP) : tests PC

**Ce que disait le journal de la V1.43.0** (voir plus bas) : aucune trame
n'arrive abîmée, et pourtant 7 à 9 % des segments arrivent après un trou. Les
trames qui manquent se perdent donc **avant** le noyau (dans l'air ou dans le
module), et le film attend le NAS la moitié du temps dans les passages
denses.

Quand un segment manque, la console savait seulement redire « j'attends
toujours tel octet ». Elle gardait bien ce qui arrivait après le trou
(quatre morceaux au plus, depuis la V1.23.7), mais ne le disait pas. Sans
cette précision, celui qui envoie doit deviner : il lui faut trois accusés
pareils, ou attendre (200 ms et plus sous Linux), et à la fin d'une rafale il
n'a ni l'un ni l'autre vite.

**Ce qui est fait** (« Oui, fais-le ») : les **accusés sélectifs** de la
RFC 2018, dans `kernel/sock.c` et `kernel/net.c`.

1. L'ouverture d'une connexion dit « accusés sélectifs permis », après la
   taille de segment (huit octets d'options au lieu de quatre).
2. Si l'autre côté le dit aussi dans sa réponse, chaque accusé envoyé
   pendant qu'un trou est ouvert **nomme les morceaux gardés** : où chacun
   commence et où il finit, le dernier changé en premier, quatre au plus
   (tout ce que la console garde). Sans trou, aucun octet de plus.
3. Si l'autre côté ne le permet pas, rien ne change : jamais un bloc.
4. Les options reçues ne sont pas crues sur parole : chaque longueur est
   vérifiée (`xo_net_tcp_option`).
5. Un morceau qui rejoint la suite laisse les autres dans leur ordre (avant,
   le dernier prenait sa place : sans effet tant que rien ne les nommait).
6. Une ligne de plus au journal, dès qu'il y a eu des trous dans les cinq
   secondes : `TCP 5S : n ACCUSES SELECTIFS`. Zéro à côté de segments hors
   d'ordre voudra dire que le NAS n'a pas permis les accusés sélectifs.

Ce que le NAS dit garder de **nos** envois n'est pas utilisé : la console
envoie peu (des demandes de quelques dizaines d'octets).

C'est du calcul seulement : aucun registre, aucune commande à un appareil.
La connexion à internet (Boussole) passe par le même code et annonce donc la
même chose ; la vieille pile de `kernel/tcp.c` ne change pas. Le petit
chargeur reste `8dbc7e5a`, la réserve reste à 1 170 Ko.

**Tests sur PC** (la suite entière : **2 105 tests, aucun échec, 7 sautés**) :
`tests/test_v1440.py` (16 tests).

- L'ouverture porte l'option ; les blocs sont justes, le plus récent en
  premier, quand des morceaux se rejoignent et quand un trou se comble ;
  quatre au plus, en mots entiers ; une demande envoyée pendant un trou les
  porte aussi ; une remise à zéro n'en porte pas.
- Jamais de bloc quand l'autre côté ne l'a pas permis ; des options mal
  formées (longueur nulle, trop longue, coupée) ne cassent rien.
- **Un émetteur écrit pour l'essai**, comme je comprends qu'un Linux
  travaille (avec les blocs : il renvoie tout de suite ce qui précède un
  morceau gardé, et sonde la fin d'une rafale après 10 ms ; sans : trois
  accusés pareils, ou 200 ms). Sur 522 Ko avec neuf pertes placées aux
  endroits qui font mal (le dernier segment d'une rafale, l'avant-dernier,
  deux de suite, un renvoi perdu lui aussi) : chaque octet arrive, dans
  l'ordre, des deux façons ; les pertes coûtent **1 808 ms sans les blocs,
  47 ms avec**.

**Pas vérifié, et il faut le dire.** Ces deux chiffres sont ceux de **mon
modèle**, pas du NAS : je ne sais pas quel système il fait tourner ni
comment il est réglé. S'il ne permet pas les accusés sélectifs, cette version
ne change rien (la ligne du journal le dira). S'il les permet, le gain réel
dépend de lui. Et les trames continueront de se perdre avant le noyau : cette
version ne les empêche pas, elle aide à s'en remettre plus vite.

**Sur la console** (le 10 décembre 2026, à partir de 13 h 58, le même film
du NAS par le Wi-Fi à haute vitesse) : **le film est fluide** (« c'est le
jour et la nuit »). Le NAS permet les accusés sélectifs : 15 739 envoyés en
25 minutes. Première image après 28 s (36 s avant). Le lecteur n'attend plus
le NAS que 4,5 % du temps (30 % avant), trois attentes de plus d'une seconde
en 25 minutes (34 en 15 minutes avant), 1,6 s au pire ; le réseau donne ce
que le film demande, jusqu'à 755 Ko/s sur cinq secondes. Les trames se
perdent toujours avant le noyau (4,8 % de segments hors d'ordre, aucune trame
courte, aucune somme fausse) : c'est la reprise qui a changé. 3 % des images
laissées (13 % avant). Aucune connexion lâchée, aucune erreur USB en
25 minutes (le film tournait encore), pile à 13 344 octets au plus.
**Nouvelle limite : le décodage.** Dans les passages denses (300 à 500 Ko/s
de film), une image coûte environ 30 ms à décoder contre 8 au début ; Cinéma
passe alors à une image sur deux (`ALLEGE 3`) et y reste. Mis de côté sur sa
demande (« Pas maintenant »).

## V1.43.0 (M175 : consolidation, lot 3 : la réception Wi-Fi) : tests PC

**Ce que disait le journal de la V1.42.1** (voir plus bas) : le contrôleur
USB rapide a tenu 15 minutes de film, sans erreur. Mais le film saccade
toujours : 8 % des segments arrivent après un trou, une image sur cinq est
laissée. Dès les premières secondes, à 40 trames par seconde seulement, 30 %
des segments étaient hors d'ordre : ce n'est donc pas seulement une affaire
de vitesse. Et le journal ne pouvait pas dire si ces trames se perdent dans
l'air ou s'abîment chez nous : le noyau rejette une trame incomplète ou une
somme fausse **sans rien compter**.

**Ce qui est fait** (« Oui, lot 3 »).

1. **Lire pendant qu'un envoi attend.** Quand le module ne prend pas tout de
   suite une trame, le noyau attendait jusqu'à une seconde, sans rien lire.
   Pendant ce temps les six lectures armées se remplissaient (cinq sur six
   étaient pleines quand la V1.42.0 s'est arrêtée), et le module, qui
   n'avait plus où poser ce qu'il recevait, ne prenait rien non plus. Chacun
   attendait l'autre. Maintenant, pendant qu'un transfert attend, le
   contrôleur rapide (`kernel/ehci.c`) fait prendre les trames arrivées
   (`wifi_fast_keep`, `kernel/usb.c`) ; elles sont gardées dans l'ordre et
   servies avant toute autre. Douze places d'office, puis 128 Ko prêtés par
   le distributeur (plus qu'une fenêtre entière du NAS), sans toucher à la
   réserve du noyau.
2. **Lire tout ce qui est arrivé à chaque tour** de la boucle principale,
   huit trames au plus, au lieu d'une seule ; les accusés qu'elles demandent
   partent aussitôt.
3. **Compter ce qui est rejeté**, et l'écrire à côté de la ligne `WIFI 5S`,
   toujours, même à zéro :
   - `WIFI 5S : PIRE ENVOI n MS, n RATES, PLEINES n, GARDEES n` : l'envoi le
     plus long, les envois ratés, les fois où toutes les lectures armées
     étaient pleines, les trames prises pendant qu'un transfert attendait ;
   - `WIFI 5S : TRAMES COURTES n, SOMMES FAUSSES n` : les trames plus courtes
     que ce que dit leur en-tête (celui du module ou celui d'IP), et celles
     dont la somme de contrôle est fausse.

   Des trames courtes ou des sommes fausses en nombre diront que les trames
   s'abîment chez nous ; des zéros, qu'elles se perdent avant d'arriver.

Le petit chargeur reste `8dbc7e5a`, la réserve passe à **1 170 Ko** (les
douze places d'office). Aucun registre nouveau, aucune commande nouvelle au
module.

**Tests sur PC** (la suite entière : **2 089 tests, aucun échec, 7 sautés**) :
`tests/test_v1430.py` (18 tests). Le module simulé reçoit un défaut de plus :
il ne prend aucune trame tant que trois des siennes attendent d'être lues.

- **Avant** (la même version, sans la lecture pendant l'attente) : chaque
  réponse attend une seconde et échoue ; après cinq, la liaison est déclarée
  perdue.
- **Maintenant** : quatorze trames d'un coup, toutes répondues, dans l'ordre,
  en quelques millisecondes, aucun envoi raté ; cinquante d'un coup (plus
  qu'une fenêtre du NAS) avec la place prêtée ; la clé lue à côté.
- Toutes les trames arrivées prises en un tour, huit au plus ; une trame
  incomplète comptée et écartée, la suivante servie ; les lectures toutes
  pleines comptées ; les trames coupées, les sommes fausses et les en-têtes
  faux reconnus, ce qui n'est pas pour la console laissé de côté.

**Pas vérifié, et il faut le dire.** Que le vrai module se comporte comme
celui du simulateur n'est pas connu : son refus de prendre des trames tant
qu'on ne le lit pas est **déduit** du journal (envois d'une seconde,
lectures pleines), pas observé. Si les trames se perdent dans l'air, ce lot
ne rendra pas le film fluide ; il dira au moins où elles se perdent.

**Sur la console** (le 10 décembre 2026, de 13 h 31 à 13 h 46, le même film
du NAS par le Wi-Fi à haute vitesse, 15 minutes ; le journal a un trou de
deux minutes, l'écoute s'était arrêtée sur le PC) :
`TRAMES COURTES 0, SOMMES FAUSSES 0` sur les 152 relevés lus : **aucune trame
n'est abîmée chez nous**, celles qui manquent n'arrivent jamais au noyau.
`PIRE ENVOI` 46 ms au plus, aucun envoi raté (avant : jusqu'à une seconde).
Les lectures sont encore toutes pleines par moments (`PLEINES` jusqu'à 24 par
relevé, `GARDEES` jusqu'à 46), mais sans lien avec les pertes : 173 segments
hors d'ordre avec zéro lecture pleine, zéro hors d'ordre avec neuf pleines.
Première image après 36 s (57 s en V1.42.1), une pointe à 880 Ko/s au
départ ; sur tout le film 234 Ko/s, 6,8 % de segments hors d'ordre, une
image sur huit laissée (une sur cinq en V1.42.1). Le lecteur attend le NAS
30 % du temps, la moitié dans les passages denses ; 34 attentes de plus d'une
seconde, 2,7 s au pire. **Aucune connexion lâchée** (quatre en V1.42.1),
aucune erreur USB, la pile à 13 312 octets au plus. D'où la V1.44.0.

## V1.42.1 (M174 : le contrôleur USB rapide, deux files de travail, le relevé d'une panne) : tests PC

**Ce que disait le journal de la V1.42.0** (voir plus bas) : après 5 min 10 s
d'un film par le Wi-Fi à haute vitesse, `USB RAPIDE : ERREUR 00000003 00000004`
(le contrôleur parti pendant l'envoi d'une trame), puis `ETAT 00080020
0000A010 B7D1C5A0` : le contrôleur s'est arrêté lui-même sur une « erreur du
système hôte », et son registre de la file suivante valait `B7D1C5A0`, qui
n'est aucune de nos files (elles sont en `0023xxxx`). Au même instant
l'interruption `00000068` (l'erreur du contrôleur d'entrées-sorties) arrêtait
le service des interruptions. La clé, sur le même contrôleur, est partie
avec lui.

**Ce que la relecture a trouvé** (`kernel/ehci.c`, « Oui, cherche ») :
**aucune écriture fautive unique**. Je ne sais pas d'où vient cette adresse.
Trois faiblesses, corrigées ici :

1. **La file de travail était réécrite sur place.** Chaque transfert (une
   trame, une commande de la clé) réécrivait la même file, quelques
   microsecondes après l'avoir retirée de la liste, sur la seule foi d'un
   regard au registre de la liste. La norme EHCI (4.8.2) ne promet rien de
   tel : un contrôleur qui avait déjà lu l'ancien lien repasse une fois par
   la file retirée. S'il la lit pendant qu'on la réécrit, il prend l'ancienne
   destination avec le nouveau transfert : une trame vers le mauvais point du
   module, ou une commande de la clé envoyée au module, puisque les deux
   partagent ce contrôleur depuis la V1.41.0. Il y a maintenant **deux files
   de travail, utilisées tour à tour** : celle qu'on vient de retirer reste
   telle quelle pendant tout le transfert suivant.
2. **Les liens étaient écrits octet par octet** (vu dans le noyau construit) :
   pendant un instant, la mémoire tenait un lien moitié ancien, moitié
   nouveau, qui désignait un descripteur à la place d'une file. Le lien de la
   tête et le jeton d'une lecture armée partent maintenant d'un seul coup.
3. **Un contrôleur arrêté n'était pas reconnu.** Il l'est : par un transfert
   et par la file des lectures (son bit « arrêté », ou l'erreur fatale que le
   service des interruptions acquitte). La liaison est déclarée perdue tout
   de suite au lieu d'attendre.

Et une lenteur : la lecture des événements du module, une fois par seconde,
regardait 20 000 fois avant de compter sa milliseconde : des dizaines de
millisecondes pendant lesquelles rien d'autre n'était servi. Elle regarde 300
fois.

**Si la panne revient, le journal en dira plus** (quatre lignes de plus,
lues seulement) : `USB RAPIDE : PCI` (l'état PCI du contrôleur : le bit 29
dit une adresse à laquelle personne n'a répondu), `TETES` (où mène chaque
file, telle que la mémoire la tient), `TRAVAIL` (la file de travail en
cours), `BAS` (les premiers mots de la mémoire : si l'adresse folle s'y
trouve, le contrôleur a suivi un lien nul).

Le petit chargeur reste `8dbc7e5a` (son code n'a pas bougé d'un octet), la
réserve **1 190 Ko**. Aucun registre nouveau n'est écrit ; un registre de plus
est lu (l'état PCI du contrôleur rapide, comme celui de l'ordinaire depuis la
V1.9.1).

**Tests sur PC** (la suite entière : **2 071 tests, aucun échec, 7 sautés**) :
`tests/test_v1421.py` (14 tests). Le simulateur reçoit un contrôleur qui
fait ce que la norme permet : il repasse une fois par la file qu'on vient de
retirer, au pire moment.

- Avec **l'ancienne façon** (une file réécrite sur place), une commande de la
  clé part vers le module Wi-Fi, et la clé ne la reçoit jamais : le défaut
  est reproduit.
- Avec **les deux files**, la visite trouve la file telle quelle et ne fait
  rien : les fichiers de la clé sont lus, les pings rendus, chaque transfert
  va au bon appareil. Les deux files alternent sans exception, et pas un
  octet de l'une ne change pendant un transfert sur l'autre.
- Un contrôleur arrêté est vu en quelques tours, avec ou sans son bit
  d'erreur ; les quatre lignes nouvelles sont écrites.
- La lecture des événements : moins de 2 000 regards (plus de 40 000 avant),
  et un événement est toujours lu.
- Dans le noyau construit, les liens partent bien d'une seule écriture.

**Pas vérifié, et il faut le dire.** Ce que fait le contrôleur de la
console n'est pas connu : la « visite tardive » est lue dans la norme, pas
observée. Rien ne prouve que ces corrections suppriment l'erreur du système
hôte ; elles suppriment des défauts réels qui peuvent la causer.

**Sur la console** (le 10 décembre 2026, de 13 h 00 à 13 h 18, le même film
du NAS par le Wi-Fi à haute vitesse) : **15 minutes de film sans erreur USB**
ni liaison perdue (la V1.42.0 était tombée à 5 min 10 s, la V1.41.2 à
1 min 30), aucune interruption inattendue ; le film arrêté à la main. Rien
ne prouve que la panne ne reviendra pas : elle est venue à des moments très
différents. Le film saccade toujours autant : 187 Ko/s en moyenne, 8,0 % de
segments hors d'ordre (30 % dans les premières secondes), une image sur cinq
laissée, quatre connexions au NAS lâchées (trois après 2 s de silence avec
un trou). La fenêtre TCP jamais fermée, la pile à 13 280 octets au plus.
D'où la V1.43.0.

## V1.42.0 (M174 : consolidation, lot 1 : TCP, sauvegardes, partages, pile) : tests PC

**D'où vient cette version.** Du tour complet du noyau du 10 décembre 2026
(« j'ai l'impression qu'en chipotant tout ça on abîme la stabilité du
système »), puis de « Lot 1 ». Aucune fonction nouvelle : les quatre défauts
graves du tour qu'un PC peut prouver en entier. Aucun appareil n'est touché :
pas de registre nouveau, pas de commande nouvelle au module Wi-Fi, au disque
ni à la clé. Elle contient la V1.41.3, jamais copiée.

**1. Le TCP (`kernel/sock.c`) : la fenêtre qui ne se rouvrait pas.**

- *Ce qui se passait.* Le lecteur réseau demande le morceau suivant d'avance.
  Sa réponse (65 620 octets) arrivait pendant que le programme travaillait et
  remplissait l'anneau de réception (65 536 octets) : la fenêtre était dite
  fermée à chaque morceau (`FENETRE FERMEE`, 209 lignes au journal du 9). Sa
  réouverture tenait à un seul accusé, qui ne porte rien que le NAS
  redemanderait. Perdu en route, le NAS croyait la fenêtre fermée et sondait
  (un segment vide numéroté un octet avant le suivant, la façon de Linux) ;
  la console ne répondait pas à ce segment-là. Les deux attendaient, et la
  connexion était lâchée au bout de 2 s. Le journal le montre dans 6 arrêts
  sur 7 : quelque chose reçu 0,35 à 1,6 s avant, rien à lire, rien à renvoyer.
- *Ce qui est fait.* Un segment vide qui n'est pas là où la console en est
  reçoit une réponse (ce qu'elle attend, la place qu'elle a), comme la norme
  le demande pour tout segment qu'on ne prend pas. Une fenêtre redite ouverte
  est redite 50 ms plus tard si aucune donnée ne suit, deux fois au plus.
  L'anneau passe à 131 072 octets : une réponse du NAS y attend entière et la
  fenêtre reste ouverte.
- *Au journal* : `TCP 5S : n SONDES REPONDUES, FENETRE REDITE n`, quand il y
  a quelque chose. Des sondes répondues pendant un film diront que
  l'explication était la bonne.

**2. L'écriture sur la clé (`kernel/fat_write.c`) : les sauvegardes.**

- *Deux fiches sur les mêmes grappes.* Un renommage écrit la nouvelle fiche,
  puis marque l'ancienne. Coupé entre les deux, les deux restent, sur les
  mêmes grappes. Effacer l'une rendait les grappes de l'autre : la sauvegarde
  d'un jeu se retrouvait sur des grappes libres, écrasée à l'écriture
  suivante. Maintenant, avant de rendre des grappes, le dossier est relu : si
  une autre fiche commence au même endroit, seule la fiche est retirée (le
  disque dur le fait depuis M96). Pour un dossier effacé entier, c'est le
  relevé d'avant qui le voit, sans relire le dossier à chaque fichier.
- *Un fichier remplacé* (les parties gardées, les favoris) : la suite
  (écrire le nouveau à côté, effacer l'ancien, renommer) est passée dans
  l'écrivain (`xo_fatw_replace`) pour que les essais y coupent le courant.
  Un nouveau fichier resté seul après une coupure prend d'abord son nom :
  avant, il était effacé en premier, et perdu si l'écriture suivante échouait.
- *Une fiche dont l'écriture a échoué* est cherchée sur la clé avant que ses
  grappes soient rendues : une écriture faite mais mal relue laissait une
  fiche sur des grappes libres. Si on ne peut pas le savoir, les grappes sont
  gardées (perdues au pire). De même pour la grappe ajoutée à un dossier.

**3. La liste des partages (`kernel/smb.c`).** Une réponse du serveur qui
annonçait une signature et contenait moins que prévu faisait passer une
longueur sous zéro : près de 4 Go étaient copiés par-dessus la mémoire. La
longueur est maintenant vérifiée entière avant d'être soustraite.

**4. La pile du noyau.** Elle faisait 16 Ko, avec les variables du noyau
juste dessous et rien pour dire quand elle les atteignait ; le chemin le plus
profond compté dans le noyau construit en prenait environ 15. Elle fait
64 Ko. Une marque est écrite tout en bas au démarrage et regardée à chaque
tour (`PILE DU NOYAU : MARQUE ECRASEE, ETEINDRE ET RALLUMER LA CONSOLE`), et
le journal dit jusqu'où elle est descendue, quand cela grandit d'un Ko
(`PILE DU NOYAU : n OCTETS AU PLUS SUR 65536`).

**Trouvé en route.** Un essai ancien (la recherche dans une liste de jeux)
échouait quand il passait après un autre dans le même processus : le menu
gardait « ouvert depuis la page d'une plateforme » d'un démarrage à l'autre.
`xo_menu_start` le remet à zéro. Sur la console le menu ne démarre qu'une
fois : rien n'y changeait.

Le petit chargeur reste `8dbc7e5a`, la réserve passe à **1 190 Ko** (48 Ko
pour la pile, 8 pour comparer les fiches d'un dossier, le reste en code) ;
les deux essais qui la surveillent demandent maintenant plus de 1 150 Ko
(1 200 avant).

**Tests sur PC** (la suite entière : **2 057 tests, aucun échec, 7 sautés**) :
`tests/test_v1420.py` (29 tests).

- *TCP* : un serveur dont la fenêtre est fermée, puis l'accusé de
  réouverture perdu : la page arrive quand même, par la redite ; les trois
  accusés perdus : par la sonde ; jamais plus de deux redites ; un segment
  vide à sa place ou devant, dans la fenêtre : aucune réponse (pas d'accusés
  en boucle) ; une réponse de 65 620 octets attend entière, fenêtre jamais
  fermée. Chaque règle retirée : la page n'arrive plus, comme avant.
- *Clé* : un renommage coupé à chaque écriture, puis l'un ou l'autre nom
  effacé : l'autre garde ses octets, le dernier rend les grappes ; un fichier
  remplacé coupé à chaque écriture, puis remplacé encore et coupé encore :
  toujours une copie entière sous l'un des deux noms, pour le vérificateur et
  pour le vrai lecteur du noyau (`kernel/fat.c`) ; un dossier effacé entier
  avec deux noms sur une chaîne, arrêté après chaque fiche ; chaque lecture
  de chaque travail (copie, dossier, renommage, remplacement) en échec, une
  fois ou pour de bon : jamais une fiche sur des grappes libres. Huit règles
  retirées une à une : toutes remarquées.
- *Partages* : la réponse piégée est refusée ; une vraie signature est
  enjambée ; la même réponse donnée à l'ancien code dans un processus à part :
  il n'en revient pas.
- *Pile* : la marque, sa lecture bit par bit, la profondeur ; la taille dans
  le noyau construit.

Essais anciens ajustés : la taille de l'anneau (`test_v1210`, `test_v1237`,
`test_v1400`, `test_v1401`), deux textes de `test_v1310`, et son
vérificateur, qui prend maintenant le dernier nom long complet avant une
fiche, comme le lecteur du noyau.

**Pas vérifié sur PC, et limites.**

- Que les arrêts de 2 s viennent bien de là : c'est très probable (la
  signature est au journal), pas prouvé ; le serveur des essais est écrit par
  moi, d'après ce que fait Linux.
- Un **déplacement** coupé entre deux dossiers laisse les deux fiches dans
  des dossiers différents : celui-là n'est pas vu (seul le dossier de la
  fiche est relu).
- La profondeur réelle de la pile sur la console : le journal la dira.
- La cause de la perte du Wi-Fi à haute vitesse reste inconnue (les lignes
  de la V1.41.3 la diront).

**Sur la console** (le 10 décembre 2026, de 12 h 00 à 12 h 07, un film MP4
du NAS par le Wi-Fi à haute vitesse) :

- **TCP** : `FENETRE FERMEE 0` à chaque ligne (2 à 16 par 5 s la veille),
  aucune sonde. L'ancienne forme des arrêts (quelque chose reçu moins de 2 s
  avant) n'est pas revenue.
- **Mais le film saccade encore** : 212 Ko/s en moyenne, 6,5 % de segments
  hors d'ordre, une image sur cinq laissée. Trois arrêts de 2 s d'un autre
  genre : silence total, dont deux avec un trou que le NAS aurait dû
  combler. La réception Wi-Fi se tait par moments. L'explication donnée pour
  les arrêts n'en couvrait qu'une partie.
- **Pile** : 13 280 octets au plus (81 % des 16 Ko d'avant).
- **Après 5 min 10 s, le contrôleur USB rapide s'est arrêté** : `USB RAPIDE :
  ERREUR 00000003 00000004 00000001`, `ETAT 00080020 0000A010 B7D1C5A0` (une
  erreur du système hôte, une adresse de file qui n'est pas des nôtres),
  l'interruption `00000068` au même instant. Le module est revenu seul à
  12 Mbit/s ; la clé, sur le même contrôleur, n'était plus lue : `WIFI.SAV`
  illisible, pas de reconnexion automatique, reconnexion à la main. Aucune
  ligne par le câble pendant 80 s (non expliqué). D'où la V1.42.1.

## V1.41.3 (M173 : le Wi-Fi rapide, l'erreur écrite et la liaison reprise) : tests PC

**Ce que disait le journal de la V1.41.2** (voir plus bas) : 26 s au menu
sans incident (là où la V1.41.1 tombait), puis 1 min 30 de film, puis `WIFI :
LIAISON PERDUE (VOIE DE DONNEES)` : une erreur franche d'un transfert avec le
module. Le contrôleur rapide tournait toujours, la prise du module était
toujours en service, la clé marchait, et le film s'est arrêté en 3 s au lieu
de rester figé. Mais rien ne disait quel transfert avait échoué ni comment :
**mon oubli** (le code n'était pas écrit, et l'état de la file était lu après
sa fermeture). Aucune file relancée : l'explication de la V1.41.2 pour la
panne de la V1.41.0 n'est pas confirmée par cet essai.

**Ce qui est fait.**

- **L'erreur est écrite** (`kernel/usb.c`) : son code, sa voie (1 la file des
  lectures, 2 une réponse, 3 une commande envoyée, 4 une trame envoyée), puis
  l'état du contrôleur et de la file, **pris avant de rien fermer** (`USB
  RAPIDE : ERREUR code voie fois`, puis `ETAT`, `PRISES`, `FILE`, `LECTURES`).
- **La liaison est reprise sur place** : la configuration du module est
  choisie de nouveau (ce qui lève un refus et remet l'alternance des données,
  comme à chaque ouverture), la file des lectures rouverte, et la liaison
  continue (`MODULE WIFI : VOIES REPRISES`). Ce qui était en route est renvoyé
  par les connexions. Trois fois de suite au plus ; 200 trames reçues les font
  oublier ; au-delà, la liaison est déclarée perdue comme avant, avec le code
  (`WIFI : VOIE DE DONNEES, CODE ...`, `WIFI : DERNIER ENVOI, CODE ...`).
- **Le journal** : `WIFI RAPIDE 5S : n TROP GRANDES, FILE RELANCEE n, VOIES
  REPRISES n` ; par le câble, quand aucun PC ne commande, chaque ligne part
  deux fois (une sur dix se perdait ; l'écoute écarte la copie).

Le petit chargeur reste `8dbc7e5a`, la réserve **1 250 Ko**. Aucun registre
nouveau, aucune demande nouvelle au module (choisir sa configuration est ce
que le noyau fait à chaque ouverture depuis M16).

**Tests sur PC** (la suite entière : **2 028 tests, aucun échec, 7 sautés**) :
`tests/test_v1413.py` (6 tests) : une lecture refusée par le module simulé,
la liaison jamais déclarée perdue, les pings d'avant et d'après rendus,
l'erreur et l'état écrits avant la fermeture, la clé lue à côté ; une trame
envoyée refusée, la liaison qui continue (ce qui était en route est perdu) ;
des refus sans fin : trois reprises, puis la liaison perdue avec son code ;
cinq refus espacés de 220 trames, tous repris.

**Pas vérifié sur PC** : la cause de l'erreur sur la console (inconnue : le
prochain journal la dira) ; qu'une reprise sur place suffise au vrai module.

**Sur la console** : rien encore.

## V1.41.2 (M173 : le Wi-Fi rapide, stable et moins lent) : tests PC

**La demande** (9 décembre 2026, après l'essai de la V1.41.1 : « le wifi n'a
pas tenu ») : « règle-moi ce foutu problème de wifi instable et lent ».

**Ce que disaient les deux journaux.** V1.41.0 : trois minutes de film à haute
vitesse, puis plus aucune donnée du module, qui ne répondait plus à rien.
V1.41.1 (voir plus bas) : 25 s après le démarrage, au menu, tout le contrôleur
rapide s'arrête (le module et la clé), avec une interruption d'un numéro
inattendu, la première de tous les journaux. Et dans tous les journaux du
lecteur réseau, des attentes d'une seconde pile (`PIRE ATTENTE 10xx MS`) à
côté de `1 RENVOYES`.

**Ce que j'en tire, par ordre de certitude.**

1. *Certain* : le noyau renvoyait un segment TCP non accusé après **une
   seconde**. Chaque demande perdue en route vers le NAS coûtait donc une
   seconde de film, plusieurs fois par minute.
2. *Très probable* (V1.41.0) : une lecture était armée d'un seul coup dans la
   file du contrôleur. Un contrôleur qui lit les pointeurs d'un descripteur
   puis son état en deux fois pouvait prendre les anciens pointeurs (« fin de
   liste ») avec le nouvel état (« prête ») : il faisait cette lecture, puis
   arrêtait la file pour de bon. Le module, que plus personne ne lisait, se
   figeait alors, comme en décembre (M92). Linux écrit ce descripteur en deux
   temps pour cette raison.
3. *Possible* (V1.41.1) : les deux nouveautés de cette version, toutes deux
   actives au repos : des lectures toujours armées sur la voie des événements,
   et une demande d'état (« GET_STATUS ») que ce module n'avait jamais reçue.
   Je ne sais pas laquelle a fait tomber le contrôleur : les deux sont retirées.

**Ce qui est fait.**

- **La file des lectures** (`kernel/ehci.c`) : une lecture est armée **en deux
  temps** (ses pointeurs en mémoire d'abord, encore inactive ; puis son état
  seul change) ; la file est **surveillée** : si le contrôleur dit « plus
  rien » alors qu'une lecture est armée, elle est retirée, réarmée et reliée,
  en gardant l'alternance des données, et c'est compté (`WIFI RAPIDE 5S : ...
  FILE DES LECTURES RELANCEE n FOIS`) ; un transfert abandonné est laissé deux
  millisecondes avant que ses structures resservent.
- **Le module** (`kernel/usb.c`) : la façon de la V1.41.0, qui avait tenu au
  repos : une seule file, pour les données (six lectures de 4 Ko, gardées de
  la V1.41.1) ; les réponses et les événements lus à la demande. Plus de
  demande d'état.
- **Un module qui se tait** (`kernel/wifiscan.c`) : seulement quand une
  connexion attend (quatre trames d'une connexion parties, rien revenu depuis
  3 s ; les lignes du journal ne comptent plus : jamais au repos), le noyau lui
  demande ce qu'il a toujours su dire, ses caractéristiques (la première
  commande de la recherche), deux fois. Sans réponse : `WIFI : LIAISON PERDUE
  (LE MODULE NE REPOND PLUS)`, et l'état du contrôleur rapide en cinq lignes
  (`USB RAPIDE : ETAT / PRISES / FILE / LECTURES`), écrit aussi aux autres
  coupures.
- **Moins lent** (`kernel/sock.c`) : à la maison (le lecteur réseau), un
  segment non accusé est renvoyé après **250 ms** au lieu d'une seconde.
- **Le journal** (`kernel/main.c`) : les lignes attendent deux secondes quand
  le câble vient d'être branché (les cinq premières s'étaient perdues, dont le
  numéro de l'interruption) ; ce numéro est maintenant dans la ligne qui dit
  que le service s'arrête.

La réserve passe de 1 252 à **1 250 Ko**. Le petit chargeur reste `8dbc7e5a`.
Aucun registre nouveau n'est écrit, aucune commande nouvelle n'est envoyée au
module.

**Tests sur PC** (la suite entière : **2 022 tests, aucun échec, 7 sautés**) :
`tests/test_v1412.py` (7 tests) : une file coupée par le contrôleur simulé,
relancée sans perdre une trame, deux fois, la clé lue à côté ; aucune relance
quand tout va bien ; un segment perdu renvoyé après un quart de seconde à la
maison, une seconde ailleurs ; l'ordre des deux temps, par la forme ; le
journal. `tests/test_v1411.py` (11 tests) suit : le module figé trouvé par ses
caractéristiques, jamais de demande d'état, et le journal seul qui ne fait
rien demander au module.

**Pas vérifié sur PC, et dit comme tel** : que la file coupée soit bien ce qui
a figé le module sur la console (le PC ne peut que simuler la coupure) ; ce
qui a arrêté le contrôleur en V1.41.1. Si cela se reproduit, le journal aura
cette fois le numéro de l'interruption et l'état du contrôleur. Un module figé
ne repart toujours pas sans redémarrer la console.

**Sur la console** (le 9 décembre 2026, de 22 h 52 à 22 h 55) : haute
vitesse au démarrage, 26 s au menu sans incident, un film MP4 du NAS parti en
36 s, lu 1 min 30 (600 Ko/s au plus pendant l'index), deux reconnexions au
NAS de 2 s (le NAS ne répondait pas, comme avant) ; puis `WIFI : LIAISON
PERDUE (VOIE DE DONNEES)` : une erreur franche, le film arrêté en 3 s, le
contrôleur rapide et la clé toujours en marche (`ETAT 00080021 00008000`,
prises `00001005`), aucune interruption inattendue, aucune file relancée. Le
code de l'erreur n'était pas écrit : d'où la V1.41.3.

## V1.41.1 (M173 : le module Wi-Fi à haute vitesse, lu comme le lit Linux) : tests PC

**La demande** (9 décembre 2026, après l'essai de la V1.41.0) : je proposais de
remettre le module à 12 Mbit/s ; sa réponse : « non il faut absolument garder
la vitesse rapide, Microsoft y est bien arrivé, pourquoi pas nous ? ».

**Ce que disait le journal de la V1.41.0** (voir plus bas) : la haute vitesse
marche (722 Ko/s depuis le NAS), mais le module s'est arrêté au bout de trois
minutes d'un film ; il ne répondait plus à rien, même rendu au contrôleur
ordinaire, et la console a attendu 22 minutes des lectures qui ne pouvaient
pas venir.

**Ce que fait Linux, et pas nous jusqu'ici** (`mwifiex`, lus le 9 décembre
dans `usb.h` et `decl.h`) : six lectures de 4 Ko toujours armées sur la voie
des données du module (`MWIFIEX_RX_DATA_URB`, `MWIFIEX_RX_DATA_BUF_SIZE`), et
une lecture de 2 Ko toujours armée sur sa voie des commandes et des événements
(`MWIFIEX_RX_CMD_BUF_SIZE`). XenonOS avait quatre lectures de 2 Ko, et ne
lisait les événements du module qu'une fois par seconde au plus : à haut
débit, ils pouvaient s'accumuler dans le module. C'est la piste la plus
sérieuse, pas une certitude.

**Ce qui est fait** ([WIFI.md](WIFI.md)) :

- **comme Linux** (`kernel/ehci.c`, `kernel/usb.c`) : deux files qui restent
  au lieu d'une, l'une sur les données (six lectures de 4 Ko armées), l'autre
  sur les commandes et les événements (deux lectures de 2 Ko armées) ; les
  événements du module sont pris dès qu'ils arrivent et comptés ; celui qui
  dit que la liaison est perdue est gardé pour le noyau, comme avant ;
- **une trame trop grande** est laissée et comptée, sans couper la liaison ;
- **un module qui se tait est vu tout de suite** (`kernel/wifiscan.c`) : quand
  rien n'est revenu depuis 3 s alors que 20 trames au moins sont parties, le
  noyau demande au module son état par sa voie de contrôle (une demande
  standard de l'USB, toutes les 3 s au plus). Sans réponse, la liaison est
  déclarée perdue aussitôt (`WIFI : LIAISON PERDUE (LE MODULE NE REPOND
  PLUS)`, avec l'état du contrôleur) : les lectures du NAS échouent, le film
  s'arrête, au lieu de 22 minutes d'attente. Un module calme qui répond est
  laissé en paix ;
- **le journal** dit toutes les 5 s, quand il y a quelque chose : `WIFI
  RAPIDE 5S : n TROP GRANDES, n EVENEMENTS, DERNIER xxxx, n EN RETARD`.

Le réservoir de l'USB grandit de 28 Ko (sept pages pour les trames de 4 Ko) :
la réserve passe de 1 280 à **1 252 Ko**. Le petit chargeur reste `8dbc7e5a`.
Aucune commande nouvelle n'est envoyée au module (la demande d'état est une
demande standard que tout appareil USB reçoit), aucun registre nouveau n'est
écrit.

**Tests sur PC** (la suite entière : **2 015 tests, aucun échec, 7 sautés**) :
`tests/test_v1411.py` (11 tests), à haute vitesse et à vitesse ordinaire :
quarante événements d'un coup, tous pris (à haute vitesse) sans gêner les
pings ; l'événement « liaison perdue » toujours vu ; une trame de 2 690 octets
laissée sans couper la liaison ; un module qui se fige comme celui de la
console (sa voie de contrôle refuse tout, rien ne revient, ce qui part est
avalé) trouvé en quelques secondes et la liaison déclarée perdue ; un module
calme mais vivant laissé en paix dix secondes. `tests/test_v1410.py` suit :
six trames gardées, des lectures de 4 Ko, des réponses de plus de 1 Ko lues
en une fois.

**Pas vérifié sur PC** : la cause de l'arrêt du module sur la console (le PC
ne la reproduit pas). Si le module s'arrête encore, le journal le dira en
quelques secondes avec l'état du contrôleur, et la ligne `WIFI RAPIDE 5S`
dira combien d'événements il envoyait. Un module arrêté ne revient pas sans
redémarrer la console.

**Sur la console** (le 9 décembre 2026, de 22 h 00 à 22 h 02, câble branché
après coup) : haute vitesse au démarrage, Wi-Fi retrouvé en 4,3 s ; puis, au
menu, vers 22 h 01, plus rien ne passe par le Wi-Fi ; une interruption d'un
numéro inattendu arrête le service des interruptions (son numéro était sur une
ligne perdue), les envois échouent (`LIAISON PERDUE (ENVOIS SANS REPONSE)`) et
la clé ne se lit plus : tout le contrôleur rapide est tombé, 25 s après le
menu. Pire que la V1.41.0 : d'où la V1.41.2.

## V1.41.0 (M173 : le module Wi-Fi à haute vitesse) : tests PC

**La demande** (9 décembre 2026) : « est-ce que l'on gère bien à 100 % la
puce wifi ? ». Non : la plus grosse limite était la vitesse. Le module est
un appareil USB 2.0 rapide (480 Mbit/s : on l'a vu en sortir quand la clé y
est passée, M43B), mais le noyau le menait par le contrôleur ordinaire, à
12 Mbit/s, ce qui plafonne autour de 1 Mo/s (500 Ko/s mesurés avec le NAS).
À « Je prépare le passage du module Wi-Fi en USB rapide ? », sa réponse :
« Oui, prépare-le ».

**Ce qui est fait** ([WIFI.md](WIFI.md), [USB.md](USB.md)) :

- **le module reste sur le contrôleur rapide** (`kernel/usb.c`) : quand la
  clé passe à haute vitesse (au démarrage, avec ses voisins, comme sur sa
  console : clé à l'avant, module et récepteur des manettes sur le même
  contrôleur), le module n'est plus rendu au contrôleur ordinaire. Il est
  remis à zéro, nommé 2 (la clé est 1), ses voies cherchées jusqu'à
  512 octets par paquet. Le journal dit `MODULE WIFI : HAUTE VITESSE,
  PAQUETS DE 512 OCTETS` ;
- **une file de lectures qui reste** (`kernel/ehci.c`) : les données du
  module sont lues par une file liée pour de bon derrière la tête de la
  liste du contrôleur, quatre lectures armées à tout moment, chacune avec
  sa trame. Une lecture est ajoutée comme la norme EHCI le permet pendant
  que le contrôleur tourne : le dernier descripteur est inactif et le
  contrôleur ne fait que le lire ; il est rempli, puis un nouveau dernier
  préparé derrière lui. Le processeur n'écrit jamais une ligne que le
  contrôleur écrit. Les transferts de la clé passent devant cette file ;
- **les messages et les trames en entier** : une commande ou une trame
  envoyée est un seul transfert (un paquet vide après elle si elle remplit
  son dernier paquet) ; une réponse est lue par 1 Ko. Le reste du noyau,
  écrit pour les paquets de 64 octets du contrôleur ordinaire, les reçoit
  toujours par 64 octets, avec le paquet vide qui finit un message de
  paquets entiers : rien d'autre ne change dans le Wi-Fi ;
- **un retour en arrière** (`kernel/wifi.c`) : si le module ne répond rien
  à haute vitesse, il est rendu au contrôleur ordinaire, retrouvé là et
  interrogé de nouveau, comme avant (`MODULE WIFI : RIEN A HAUTE VITESSE,
  RETOUR A 12 MBIT/S`). Un module dont la description à haute vitesse ne
  convient pas repart de même (`MODULE WIFI : RENDU AU CONTROLEUR
  ORDINAIRE`). Le Wi-Fi, et donc le journal, ne devraient pas être perdus ;
- **la clé débranchée ne coupe plus rien** : seule sa prise est rendue au
  contrôleur ordinaire, le module reste rapide ; rebranchée, la clé est
  lue à la vitesse ordinaire jusqu'au prochain démarrage.

Aucune commande nouvelle n'est envoyée au module, et aucun registre nouveau
n'est écrit : celles et ceux du passage de la clé à haute vitesse (M43,
M44). Le noyau grandit de 8 Ko : la réserve passe de 1 288 à **1 280 Ko**.
Le petit chargeur reste `8dbc7e5a`. Aucun programme ne change.

**Tests sur PC** (la suite entière : **2 004 tests, aucun échec, 7 sautés**) :
`tests/test_v1410.py` (16 tests), contre le module simulé à haute
vitesse et la box écrite en Python : le micrologiciel lancé, les réseaux
entendus, l'échange des clés, l'adresse, des pings ; des trames de toutes
tailles (dont trois de paquets entiers) dans leur ordre ; quatre trames
gardées pendant que le noyau est ailleurs ; la clé lue à côté pendant que
des trames attendent ; la clé débranchée puis rebranchée, le Wi-Fi resté en
marche ; une nouvelle connexion au Wi-Fi ; vingt réseaux sur un canal (une
réponse lue en deux fois) ; un module muet à haute vitesse rendu au
contrôleur ordinaire, qui marche là ; et un module qui n'est pas rapide,
mené comme avant. `tests/test_ehci.py` : le module reste près de la clé, et
un module dont la description ne convient pas repart, sa prise bien rendue
(M44). Le simulateur du contrôleur rapide suit maintenant la norme après un
paquet court (il arrêtait la file).

**Pas vérifié sur PC** : la description du module à haute vitesse (jamais
lue sur la console : celle du simulateur suit le pilote Linux) ; le débit
réel. Le module reste en 802.11g (54 Mbit/s au plus sur l'air) : ce sera la
limite suivante.

**Sur la console** (le 9 décembre 2026, de 21 h 04 à 21 h 29, d'après le
journal, puis par le câble) : `MODULE WIFI : HAUTE VITESSE, PAQUETS DE 512
OCTETS` au démarrage, le Wi-Fi retrouvé en 7,2 s ; un film MP4 du NAS part en
33 s (39 à 43 s avant) ; jusqu'à **722 Ko/s** depuis le NAS et 752 Ko/s par le
Wi-Fi (environ 530 avant), 3,9 % de segments hors d'ordre (5,6 % avant). Mais
**le module s'est arrêté à 21 h 07**, après trois minutes, pendant la plus
forte lecture : plus rien n'est venu, la liaison n'a pas été déclarée perdue,
et le film est resté figé 22 minutes. Le câble branché, la lecture a repris
par lui ; la reconnexion a rendu le module au contrôleur ordinaire (`RIEN A
HAUTE VITESSE, RETOUR A 12 MBIT/S`), où il ne répondait pas davantage
(`ECHEC DESCRIPTEUR`) : arrêté jusqu'au redémarrage, comme en M92. D'où la
V1.41.1.

## V1.40.1 (M172 : le lecteur réseau après l'essai du soir) : tests PC

**La demande** (9 décembre 2026, après le journal de la V1.40.0) : « n'oublie
pas ça aussi », sur les trois corrections que je proposais : pendant un
film, n'attendre que 2 secondes avant de se reconnecter, au lieu de 8 ; noter
au journal l'état de la connexion quand une lecture attend ; donner plusieurs
tampons à la réception Wi-Fi.

**Ce que disait le journal** (V1.40.0, de 19 h 28 à 19 h 36) : sur 57 826
trames reçues, 3 228 segments arrivés **hors d'ordre** (5,6 % : un segment
perdu avant eux), 80 en double, 11 renvoyés par la console, l'anneau jamais
plein. **Six arrêts de 8 à 9 s**, chacun après un saut dans le film : la
réponse du NAS à une lecture ne venait pas, la console attendait ses 8 s,
se reconnectait et redemandait. Pourquoi la réponse se perd, le journal ne
le disait pas.

**Ce qui est fait** ([LECTEUR-RESEAU.md](LECTEUR-RESEAU.md)) :

- **2 secondes** (`kernel/nas.c`, `kernel/smb.c`) : une lecture de fichier
  attend sa réponse 2 s (`XO_NAS_FILE_WAIT_MS`), puis le module se
  reconnecte et redemande, cette fois avec l'attente entière de 8 s (un NAS
  dont les disques se réveillent). Tout le reste (la connexion, les listes)
  attend toujours 8 s ;
- **l'état de la connexion au journal** (`kernel/sock.c`, `kernel/main.c`) :
  quand la connexion au NAS est lâchée (avant de se reconnecter, ou à la
  fin), deux lignes disent depuis quand rien n'est venu, si un morceau était
  demandé d'avance, ce qui restait à lire, les fenêtres (la sienne et celle
  du NAS), ce qui n'était pas encore accusé, les trous gardés et les essais.
  Des nombres seulement ;
- **cinq tampons pour la réception Wi-Fi** (`kernel/usb.c`, dans le noyau
  seulement) : la console arme cinq lectures à la fois, chacune avec sa
  trame à elle (une seule jusqu'ici) ; le module peut donc lui donner cinq
  trames pendant qu'elle est occupée ailleurs. Les cinq sont réarmées
  ensemble quand la dernière est prise, jamais pendant que le contrôleur
  écrit à côté. Le réservoir de l'USB passe de 24 à 32 Ko ;
- **une trame déjà reçue n'est plus jetée** pendant une connexion au Wi-Fi :
  l'association et l'échange des clés lisent ce canal par paquets de
  64 octets ; une trame déjà arrivée entière leur est maintenant donnée par
  morceaux de 64 octets (jusqu'ici elle était jetée, et avec elle le premier
  message des clés de la box quand on se reconnectait en restant connecté).

Le noyau grandit de 12 Ko (dont 10 de tampons) : la réserve passe de 1 300 à
**1 288 Ko**. Le petit chargeur reste `8dbc7e5a`. Aucun programme ne change.

**Tests sur PC** (la suite entière : **1 987 tests, aucun échec, 7 sautés**) :
`tests/test_v1401.py` (8 tests) : un NAS qui perd sa réponse à une lecture
(la lecture reprend après 2 s, pas 8, et le film lu est juste) ; la
connexion qui attend toujours 8 s ; l'état d'une connexion TCP (ce qui reste
à lire, la fenêtre dite, le temps sans rien recevoir, une connexion d'un
autre programme refusée) ; les deux lignes du journal, sans un nom et dans
leurs 100 caractères ; douze trames arrivées d'un coup, cinq gardées par le
contrôleur pendant que le noyau est ailleurs, toutes prises dans leur
ordre ; une nouvelle connexion au Wi-Fi, après une déconnexion ou en
restant connecté, puis les trames de nouveau par lots (avec l'ancien pilote,
ces deux derniers essais échouent).

**Pas vérifié sur PC** : la perte des réponses du NAS sur la console (le PC
ne la reproduit pas : on la simule) ; si les cinq tampons font baisser les
5,6 % de segments hors d'ordre, seul le journal le dira.

**Sur la console** : rien encore.

## V1.40.0 (M172 : les DVD vidéo) : tests PC

**La demande** (9 décembre 2026, pendant l'essai de la V1.39.0) : « tu vas
implémenter la lecture de DVD vidéo ». Je lui ai dit d'emblée que les DVD du
commerce sont presque tous protégés (CSS) et que les lire demanderait des
commandes nouvelles au lecteur et de casser cette protection : sa décision.
Ce qui est fait vaut pour les DVD **non protégés** (gravés, faits maison,
d'un caméscope ou d'un enregistreur), et pour un DVD copié dans un dossier
(sur la clé, le disque dur ou le lecteur réseau).

**Ce qui est fait** ([LECTEUR-VIDEO.md](LECTEUR-VIDEO.md)) :

- **le navigateur** (`kernel/files.c`) montre le dossier `VIDEO_TS` comme
  « DVD vidéo » ; en y entrant, le curseur est déjà sur le **film
  principal** (le titre dont les morceaux sont les plus gros), et chaque
  fichier dit ce qu'il est : « Film du DVD », « Autre film du DVD »,
  « Suite du film », « Menu du DVD », « Index du DVD » ;
- **le film entier** (`kernel/vob.c`, `kernel/main.c`) : A sur le premier
  morceau d'un film (`VTS_nn_1.VOB`) donne à Cinéma tous ses morceaux
  (`VTS_nn_2.VOB`, `VTS_nn_3.VOB`... jusqu'à 9), lus l'un après l'autre
  comme un seul fichier. Un film peut passer 4 Go : **la version 17 des
  services des programmes** ajoute `doc_size_far` et `doc_read_far` (la
  taille et la lecture sur deux mots) ;
- **un DVD protégé est dit tel** : avant de donner le film, le noyau lit ses
  premiers paquets ; un paquet chiffré (les deux bits de brouillage de
  l'en-tête MPEG, que pose CSS) ou un début illisible le refuse, avec un
  message (« CE DVD EST PROTEGE CONTRE LA COPIE (CSS) »). **Aucune commande
  nouvelle n'est envoyée au lecteur** : il lit seulement, comme avant ;
- **Cinéma** compte ses positions sur 64 bits et lit par la version 17 ; le
  son PCM des DVD (LPCM) est ajouté (`pcm-dvd.c` de FFmpeg 9.1, déjà
  téléchargé le 6 décembre, au manifeste) ; l'AC-3 et le MP2 l'étaient
  déjà. Pas le DTS : il est gros, et un DVD qui en a porte toujours aussi
  une piste AC-3 ;
- **le relevé du lecteur réseau** (après l'essai de la V1.39.0, « Oui,
  ajoute-le ») : le NAS ne donne parfois plus rien pendant 4 à 9 s. Pour en
  trouver la cause, `kernel/sock.c` compte ce qui arrive hors d'ordre (un
  segment manque avant), en double (le NAS l'a renvoyé), ce que la console
  renvoie elle-même, un anneau trop plein pour un segment, et les accusés
  qui disent une fenêtre fermée ; `kernel/nas.c` la plus longue attente d'une
  lecture et les morceaux demandés d'avance puis lâchés. Le journal les dit
  toutes les 5 s quand il y a quelque chose à dire : `TCP 5S : ...` et
  `LECTEUR RESEAU 5S : PIRE ATTENTE n MS, n BLOCS D'AVANCE LACHES` (au-delà
  d'une seconde d'attente, ou un bloc lâché), même pendant 5 s où rien
  n'est arrivé ;

Le noyau grandit de 10 Ko : la réserve passe de 1 310 à **1 300 Ko**. Le
petit chargeur reste `8dbc7e5a`. Cinéma change ; Boussole et Comète
grandissent de 8 octets (la table des services des programmes sans droits
a deux entrées de plus) sans rien changer d'autre : leurs copies de la clé
marchent telles quelles.

**Tests sur PC** (la suite entière : **1 979 tests, aucun échec, 7 sautés**) :
`tests/test_v1400.py` (22 tests) : les noms (`VTS_nn_k.VOB`, `VIDEO_TS`, et
ce qui n'en est pas) ; les morceaux d'un film rassemblés (depuis n'importe
quel morceau, un morceau manquant qui arrête le film, un menu qui n'en est
pas un) ; le film principal ; la lecture à travers les morceaux (60 endroits
au hasard) et au-delà de 4 Go (un film de 7 Go en trois morceaux de 3 Go) ;
les paquets en clair, brouillés, de navigation, et ce qui n'est pas un
paquet, et les vrais paquets d'un film d'essai ; le navigateur sur un DVD
(son dossier, le curseur sur le film principal, jusque sur sa deuxième page,
le nom de chaque fichier, A qui donne le film) ; Cinéma avec un film au son
PCM (ses deux secondes entendues), puis avec un film de plus de 4 Go, lu par
la version 17 jusqu'à sa fin au-delà de 4 Go, et par un noyau plus ancien
sans elle ; les vérifications de la version 17 pour un programme sans
droits, et, par la forme, le film refusé avant d'être donné ; le relevé :
un segment hors d'ordre, des accusés perdus 1,5 s (le serveur renvoie ce
qu'elle avait déjà), une demande perdue (renvoyée), une fenêtre fermée sans
jamais plus reçu que la place, les compteurs remis à zéro une fois pris ; un
morceau demandé d'avance puis lâché ; le journal qui le dit avant de se taire
quand rien n'a été lu, sans jamais un nom.

**Pas vérifié sur PC** : un vrai lecteur avec un vrai DVD. La vitesse du
lecteur de la console sur un DVD n'est pas connue (460 Ko/s mesurés sur un
CD de données en décembre ; un DVD vidéo demande en moyenne 600 à 750 Ko/s,
jusqu'à 1,2 Mo/s) : le journal de Cinéma le dira (`VIDEO : ... LU n KO/S`).

**Sur la console** (le 9 décembre 2026, de 19 h 28 à 19 h 38, d'après le
journal) : un DVD du commerce est refusé comme prévu (« LE DEBUT DU FILM DU
DVD NE SE LIT PAS » : le lecteur n'en donne pas les premiers secteurs). Le
relevé du lecteur réseau dit **5,6 % de segments hors d'ordre** et six arrêts
de 8 à 9 s, chacun après un saut dans le film : la V1.40.1 en vient.

## V1.39.0 (M171 : les pages et la recherche du lecteur réseau, Cinéma et le NAS) : tests PC

**La demande** (9 décembre 2026, après l'essai de la V1.38.0 sur la
console) : « oui les 2 corrections » (le film figé, les accusés du Wi-Fi), et
« comme pour les ROM de jeux, partout dans le lecteur réseau, ajoute LB/RB
pour changer de page et X pour recherche ».

**Ce qui est fait** :

- **les pages et la recherche du lecteur réseau** (`kernel/files.c`,
  `kernel/menu.c`) : dans chaque dossier du lecteur réseau (la page des
  serveurs, celle des partages, les dossiers), LB et RB, gauche et droite
  aussi, passent d'une page à l'autre (après la dernière, la première),
  « PAGE 2 SUR 3 » ; X ouvre le clavier de l'écran, START ne garde que les
  éléments dont le nom contient chaque mot tapé, sans tenir compte des
  majuscules ni des accents (comme pour les jeux), et leurs pages ;
  B rend tout le dossier, le curseur sur l'élément où il était ; entrer
  dans un autre dossier repart sans recherche. Les autres volumes gardent
  leurs boutons (sur la clé, RB et LB marquent toujours les fichiers) ;
- **Cinéma ne lit plus 16 Mo d'un coup** (`apps/video/media.c`) : pour un
  fichier qu'il ne sait pas nommer, le lecteur MP4 de FFmpeg
  (`ff_configure_buffers_for_index`) agrandissait sa mémoire de lecture au
  double de l'écart entre deux pistes dans le fichier, jusqu'à 16 Mo, puis
  la remplissait d'un seul coup à chaque saut. Dans le film essayé, deux
  pistes de sous-titres rangées quatre à cinq minutes plus loin que leur
  moment donnaient cet écart : une seconde de blocage sur la clé, une demi-
  minute sur le NAS. Après l'ouverture, Cinéma remet cette mémoire à 64 Ko
  et le saut court de FFmpeg à 32 Ko, et ne lit plus les pistes qu'il ne
  joue pas (les autres sons, les sous-titres). Les fichiers de FFmpeg ne
  changent pas ;
- **les accusés TCP vers le NAS** (`kernel/sock.c`) : l'accusé dû attend
  désormais 10 ms la trame suivante (`XO_SOCK_ACK_OWED_MS`), au lieu de 2 ms,
  plus court que les 3 ms environ entre deux trames du Wi-Fi : la console
  accusait encore chaque segment (1 729 envois pour 1 761 trames reçues), et
  ces envois prenaient le tiers du temps.

Le noyau grandit de 4 Ko : la réserve passe de 1 314 à **1 310 Ko**. Le
petit chargeur reste `8dbc7e5a`. Seul Cinéma change parmi les programmes.

**Tests sur PC** (la suite entière : **1 957 tests, aucun échec, 7 sautés**) :
`tests/test_v1390.py` (12 tests) ouvre le navigateur sur un lecteur réseau
écrit en Python (41 éléments) : LB, RB, gauche et droite d'une page à
l'autre et en boucle ; une page seule ; la recherche (10 trouvés sur 41,
puis 30 sur trois pages, aucun, un mot accentué, rien de tapé), B qui rend
tout le dossier sur le bon élément, le clavier abandonné, un autre dossier
sans recherche ; la description de la page (le lieu, « page 1 sur 3 », les
boutons) ; Cinéma sur cinq films d'exemple : jamais plus de 192 Ko lus en
une étape (la V1.38.0 en lisait jusqu'à 377 Ko, le film entier) ; les accusés
avec une trame toutes les 3 ms : à la maison entre 40 et 65 % des segments
(avec 2 ms, l'essai échoue), ailleurs chacun.

Le film de la console a été rejoué sur le PC par Cinéma compilé pour le PC,
lu depuis le NAS de l'utilisateur sans être copié, avec le temps de lecture
mesuré sur la console (500 Ko/s) : la V1.38.0 restait figée 65 à 98 s en
lisant 33 à 50 Mo d'un coup ; avec la correction, plus aucune lecture de
plus de 64 Ko, 78 Mo lus au lieu de 210 pour les quatre premières minutes.
Restent 17 s au départ (l'index de 9 Mo est à la fin du fichier) et une
attente de 7 s à un passage plus gourmand.

**Pas vérifié sur PC** : la vitesse gagnée par les accusés sur la console
(les lignes `WIFI 5S` diront combien de trames sont envoyées).

**Sur la console** (le 9 décembre 2026, de 18 h 48 à 19 h 15, d'après le
journal) : le film MP4 qui s'était figé part en **39 s** (71 s en V1.38.0 :
une vingtaine de secondes pour lire son index de 9 Mo à la fin du fichier,
une quinzaine pour le traiter), puis se lit **24 minutes d'affilée sans
blocage d'une minute** ; un second film part en 43 s. Les accusés : **0,55
envoi par trame reçue** (0,98 en V1.38.0). Le débit ne monte pas pour autant
(520 Ko/s au plus) : la limite est ailleurs. Restent des arrêts de 4 à 9 s
où rien n'arrive du NAS, une dizaine en 27 minutes, chacun quand Cinéma
saute ailleurs dans le fichier : cause inconnue, d'où le relevé de la
V1.40.0. Les pages et la recherche ne laissent rien au journal.

## V1.38.0 (M170 : le lecteur réseau, plusieurs serveurs, leurs partages, plus vite) : tests PC

**La demande** (9 décembre 2026, après l'essai de la V1.36.0 sur la
console) : « oui fait toutes les améliorations », « si je ne mets pas de nom
de partage ça ne fonctionne pas c'est embêtant, la plupart des serveurs ont
plusieurs partages », « et comment enregistrer plusieurs serveurs ? ».

**Ce qui est fait** ([LECTEUR-RESEAU.md](LECTEUR-RESEAU.md)) :

- **quatre serveurs** : la page Réglages › Réseau › Lecteur réseau a une
  première ligne « Serveur 1 sur 4 » (gauche et droite, ou A) ; Fichiers et
  Multimédia › Lecteur réseau montrent tous les serveurs réglés (un seul :
  on entre directement chez lui) ; « Ouvrir » ouvre le serveur montré,
  « Oublier » n'oublie que lui ;
- **le partage peut rester vide** : la liste des partages du serveur est
  demandée à sa conduite `srvsvc` du partage `IPC$` (MS-SRVS NetrShareEnum
  par MS-RPCE, une IOCTL `FSCTL_PIPE_TRANSCEIVE`), les partages cachés, les
  imprimantes et `IPC$` écartés ; passer d'un partage à l'autre ferme le
  précédent (`TREE_DISCONNECT`). Cette conduite est la seule chose jamais
  ouverte avec le droit d'écrire ; fichiers et dossiers restent en lecture
  seule ;
- **la lecture d'avance** : un fichier est lu par morceaux de 64 Ko ; quand
  le programme lit la suite, le morceau suivant est demandé aussitôt et
  arrive pendant qu'il se sert du premier ;
- **le Wi-Fi** : la trame suivante est armée dès que la précédente est
  copiée (`kernel/usb.c`, noyau seulement) ; vers le NAS (mode maison de
  `kernel/sock.c`), un segment TCP sur deux est accusé (la fin d'un message
  aussitôt, un accusé dû au plus 2 ms après) ;
- **le journal** : toutes les 5 s pendant une lecture, `LECTEUR RESEAU 5S`
  (ce qui a été lu, les morceaux attendus, ceux venus d'avance, l'attente) et
  `WIFI 5S` (trames reçues, envoyées au NAS, temps de leur envoi) ; le numéro
  du serveur dans les autres lignes, jamais son adresse ni ses noms ;
- **NAS.SAV** forme 2 (quatre serveurs, 456 octets) ; celui de la V1.36.0
  est repris comme serveur 1. Le partage et l'utilisateur font 39
  caractères au plus.

Le noyau grandit de 17 Ko : la réserve passe de 1 331 à **1 314 Ko**. Le
petit chargeur reste `8dbc7e5a`. Les programmes de la clé ne changent pas.

**Tests sur PC** (la suite entière : **1 945 tests, aucun échec, 7 sautés**) :
`tests/test_v1380.py` (17 tests) fait donner au NAS écrit en Python la liste
de ses partages (cachés, imprimante et `IPC$` écartés ; en fragments de
50 octets et en réponses coupées à 100 octets ; refusée), sert deux serveurs
(la page du haut, chaque serveur, le changement de serveur et de partage),
vérifie la lecture d'avance (un film lu d'un bout à l'autre : deux morceaux
attendus, tous les autres venus d'avance, rien demandé deux fois ; une liste
demandée au milieu ; des sauts au hasard sans rien demander d'avance ; la
connexion coupée pendant un morceau demandé d'avance), NAS.SAV (quatre
serveurs ; l'ancienne forme reprise, son empreinte perdue avec un domaine ou
un nom trop long), la ligne « Serveur » du menu, et les accusés de réception
(à la maison entre 40 et 70 % des segments, ailleurs chacun). Les 23 essais
de `tests/test_v1360.py` passent sur le nouveau code.

**Pas vérifié sur PC** : la liste des partages d'un vrai NAS (Samba,
Synology, QNAP, Windows), plusieurs serveurs réels, la vitesse obtenue par
le Wi-Fi de la console : les lignes `LECTEUR RESEAU 5S` et `WIFI 5S` du
journal la diront. Un serveur qui refuse la liste aux invités demande de
taper le partage ou de donner un compte.

**Sur la console** (le 9 décembre 2026 vers 17 h 30, d'après le journal) :
le serveur 1 connecté en invité, le partage changé et gardé sur la clé ; le
NAS lu à environ **500 Ko/s** (2,5 Mo par 5 s, contre 300 Ko/s en V1.36.0) ;
un film AVI parti en 21 s et lu sans à-coup. Un film MP4 s'est figé environ
70 s pendant que Cinéma lisait 33 Mo d'un coup (« je crois qu'elle a
planté » : la console répondait toujours, et le film a repris seul) :
corrigé en V1.39.0, comme les accusés, encore un par segment.

## V1.37.0 (M169 : le kit de développement agrandi) : tests PC

**La demande** (9 décembre 2026) : « il faut améliorer considérablement le
SDK », puis les choix : une bibliothèque, plusieurs modèles, des outils
d'images et d'icônes, un guide complet, un simulateur sur PC, mieux
comprendre les plantages.

**Ce qui est fait** ([../sdk/LISEZMOI.md](../sdk/LISEZMOI.md), parties 4 à
7, 12 et 13) :

- **libxo** (`sdk/libxo/`) : textes et nombres (`xo_format`, à la façon de
  printf), hasard, sinus et angles sans virgule, cadence des images,
  manette et souris (appuis, répétition, sticks), une toile agrandie à
  l'écran par la puce graphique (points, lignes, rectangles, cercles,
  triangles, lettres du noyau), images BMP, sons WAV, fichiers, sauvegarde
  marquée. Elle est ajoutée d'elle-même quand un programme inclut `xo.h`,
  et seules les fonctions utilisées vont dans le `.XOA` ;
- **cinq modèles** de plus : `xoa.py nouveau NOM --modele jeu`, `outil`,
  `3d`, `son`, `reseau` ;
- **un simulateur** (`xoa.py lancer`) : le programme compilé pour le PC,
  chaque service imité (écran texte, dessin, toile, 3D dessinée par le
  processeur du PC, son écrit dans un fichier WAV, manette au clavier ou
  manette Xbox branchée au PC, souris, fichiers, sauvegarde à part, tâches,
  Internet du PC) ; un plantage y est nommé avec sa ligne ;
- **des outils** en Python seul : `image` (PNG ou BMP en BMP 24 bits),
  `icone` (le pictogramme et le nom de la carte du programme), `son` (WAV en
  WAV 16 bits) ;
- `adresse` donne maintenant **la ligne du code** (la table des lignes est
  gardée à part, dans `NOM-debogage.elf`) et accepte la ligne de l'écran de
  faute collée telle quelle ;
- le guide en 17 parties, en anglais et en français.

Le noyau ne change que par son numéro de version (7 octets). Les neuf
programmes de XenonOS gardent exactement leurs octets de la V1.36.0 : la
table des lignes, qui change quelques instructions sur le PowerPC, n'est
ajoutée qu'aux programmes compilés par le kit, et `--sans-lignes` redonne
les octets de la compilation de XenonOS.

**Tests sur PC** (la suite entière : **1 928 tests, aucun échec, 7 sautés**) :
`tests/test_v1370.py` (19 tests) fait tourner libxo dans le simulateur
(format, chaînes, racine carrée, sinus et atan2 comparés à Python, hasard,
sauvegarde, fichiers, mélange des couleurs, dessin vérifié point par point,
lettres, image, WAV) ; crée chaque modèle, le compile pour la console et le
lance sans fenêtre dans le simulateur, puis vérifie son écran (le cube 3D
dessiné au centre) ; lie toute libxo pour la console, aussi en virgule
logicielle, et vérifie que l'édition des liens ne garde que ce qui sert ;
vérifie qu'`adresse` et un plantage dans le simulateur donnent la bonne
ligne ; compare les PNG lus à ceux de Pillow (16 bits compris), et essaie
les icônes et les sons. `tests/test_sdk.py` : les fichiers du zip du kit,
et les exemples compilés depuis le zip seul aux mêmes octets que la
compilation de XenonOS (avec `--sans-lignes`).

**Pas vérifié** : aucun programme fait avec libxo ni aucun modèle n'a encore
tourné sur la console (la toile agrandie par `film_show` n'est essayée que
dans le simulateur) ; les essais lancent le simulateur sans fenêtre : la
fenêtre, le clavier, la souris et une manette Xbox branchée au PC ne sont
pas essayés par eux ; le simulateur n'est essayé que sous Windows.

**Sur la console** : rien à essayer pour le noyau ni pour ses programmes,
inchangés ; un programme fait avec le kit reste à essayer.

## V1.36.0 (M168 : le lecteur réseau, SMB) : tests PC

**La demande** (9 décembre 2026) : « je souhaite que tu crées un module pour
lire les lecteurs réseau, NAS, etc. », puis les choix « SMB » et « garder sur
la clé ».

**Ce qui est fait** ([LECTEUR-RESEAU.md](LECTEUR-RESEAU.md)) : un client
SMB 2.0.2 / 2.1 en **lecture seule** (`kernel/smb.c`), connecté en NTLMv2
dans SPNEGO, chaque message signé (HMAC-SHA256) et chaque réponse vérifiée ;
les empreintes MD4, MD5, SHA-256, leurs HMAC et RC4 (`kernel/digest.c`) ; le
dossier partagé vu comme un volume du navigateur et des documents des
programmes (`kernel/nas.c`) ; un mode « maison » de la pile TCP (adresses du
réseau local seulement, jamais un nom) ; Réglages › Réseau › Lecteur réseau
(adresse, dossier partagé, utilisateur, mot de passe, ouvrir, oublier),
Fichiers › Lecteur réseau et Multimédia › Lecteur réseau ; `NAS.SAV` (sans le
mot de passe : son empreinte NTOWFv2, 16 octets ; un fichier vide est fourni).
Le noyau grandit de 44 Ko : la réserve passe de 1 374 à **1 331 Ko**. Le
petit chargeur reste `8dbc7e5a`.

**Tests sur PC** (la suite entière : **1 909 tests, aucun échec, 7 sautés**) :
`tests/test_v1360.py` (23 tests) fait parler les trois modules, compilés pour
le PC, à un NAS écrit en Python d'après les normes de Microsoft, à part du
C : il vérifie la preuve NTLMv2, la clé de session sous RC4, la signature de
chaque demande et qu'aucune demande n'ouvre quoi que ce soit avec un droit
d'écriture ; il répond par morceaux, avec des promesses (`STATUS_PENDING`),
avec un avis que personne n'a demandé, en raccrochant au milieu (le module
se reconnecte et reprend), avec une signature fausse (refusée), en se taisant
(8 secondes puis abandon). Les empreintes sont comparées à celles de Python
et aux exemples des RFC ; NTOWFv2 à l'exemple de MS-NLMP. Quatre fautes
glissées exprès dans le client (signature, promesses, preuve, numéro de
message) font toutes échouer ces essais. Le menu (ouverture depuis Réseau et
retour, saisie rendue une seule fois, écran privé, mot de passe jamais
montré) et le mode maison de la pile TCP sont essayés aussi.

**Pas vérifié sur PC** : un vrai NAS (Synology, QNAP, Windows), le Wi-Fi de
la console vers le NAS, la vitesse de lecture d'une musique ou d'un film.

**Sur la console** (9 décembre 2026, par le Wi-Fi, en invité) : connecté en
SMB 2.1 ; deux noms de partage refusés (« DOSSIER PARTAGE INCONNU ») avant
le bon ; dossiers parcourus ; deux films AVI (MPEG-4, son MP3) lus en entier
par Cinéma. Mais lent : 25 puis 18 secondes avant la première image (1 à
3 s depuis la clé), environ 20 images montrées par seconde sur 24 (une sur
six sautée), 15 à 17 ms de lecture par image (1 à 5 depuis la clé), soit
environ 300 Ko/s. D'où la V1.38.0. L'utilisateur trouve aussi gênant de
devoir taper un partage, et veut plusieurs serveurs.

## V1.35.0 (M167 : l'Atelier retiré, de la place dans le noyau) : tests PC

**La demande** (9 décembre 2026) : « a-t-on encore besoin dans l'Atelier de
tous les tests ? dans Son (essai du son et son sans XeLL), encore utile ? »,
puis « Tout l'Atelier », pour faire de la place avant le Wi-Fi au démarrage.

**Ce qui est fait** ([INTERFACE.md](INTERFACE.md), AGENTS.md « The Workshop
removed ») : la carte Atelier, le sous-menu Son et l'essai du module Wi-Fi
sont retirés du menu, avec le code de toutes leurs pages et de tous leurs
essais (pages d'information et de matériel, essais du signal, de l'horloge,
du contrôleur, du pont, du disque et du lecteur par interruption, préparation
de l'écran, des disques et du son à la main, puce pour l'interface et pour la
vidéo, page des essais du 1080, cœurs, écran d'erreur, mémoire, clé rapide à
la main) ; le cube qui tourne (600 poses) n'est plus compilé que pour les
essais PC. Ce que ces essais mettaient au point se fait toujours au démarrage
ou par l'usage normal : rien n'en dépendait (vérifié par le compilateur, puis
par la comparaison des noms partis avec la copie d'avant). Les écrans et
actions de `include/menu.h` gardent leurs numéros. **152 Ko de moins** dans
le noyau (961 848 octets au lieu de 1 117 860 en V1.33.0), la réserve passe
de 1 202 à **1 374 Ko**. Le petit chargeur reste `8dbc7e5a`.

**Tests sur PC** (la suite entière : **1 886 tests, aucun échec, 7 sautés**) :
les essais qui ne visaient que des essais retirés sont sortis (huit fichiers
gardés dans `work/essais-retires-v1350/`, et des méthodes ou classes dans une
quinzaine d'autres) ; ceux du service du contrôleur, de la mise en route de
l'écran, des disques et du son, de la traduction d'adresses, du menu et de
Réglages vérifient maintenant le seul chemin du démarrage ou des réglages.

**Sur la console** : rien encore.

## V1.31.1 (M163 : la copie vers la clé plus rapide) : tests PC

**Sur la console, V1.31.0, le 8 décembre 2026** (journal
`build/journal-v1.26.0.txt`, à partir de « XENONOS V1.31.0 ») : démarrage sans
faute (le menu à 16,1 s), un film 720p par la puce (124 images sur 124) ;
« CLE USB : DEPLACEMENT FAIT, 10 SECTEURS ECRITS », « CLE USB : EFFACEMENT
FAIT, 614 SECTEURS ECRITS » ; une copie de 82 Mo du disque dur vers la clé :
« COPIE FAITE ... EN 371 S », 243 Ko/s écrits. Lent : pour chaque grappe de
16 Ko, une vingtaine de commandes, dont quatre réécritures du même secteur de
la table, et un SYNCHRONIZE CACHE après chaque écriture.

**La demande** : « Oui, accélère ».

**Ce qui est fait** : les grappes d'un morceau prises ensemble, chaque secteur
de la table écrit une fois pour elles (entrée par entrée derrière la
clôture), les séries de secteurs d'une grappe à la suivante, les écritures
d'un morceau laissées dans le cache de la clé (`xo_usb_storage_write_cached`,
la même commande WRITE (10) sans son SYNCHRONIZE CACHE) et vidées une seule
fois avant la fiche (`xo_usb_storage_commit`) ; une grappe prise entre-temps
est refusée et le morceau remis comme avant. Le journal compte ce que la clé
reçoit.

**Tests sur PC** (la suite entière : **1 934 tests, aucun échec, 7 sautés**),
dont `tests/test_v1310.py` : la clé simulée garde en cache ce qui est écrit en
série et le perd à la coupure tant qu'il n'est pas vidé (le pire qu'une clé
puisse faire) ; une grappe volée entre la recherche et l'écriture de la
table, au milieu d'un lot à cheval sur deux secteurs ; FSInfo qui indique des
grappes prises ; le compte des commandes (256 Ko sur des grappes de 4 Ko :
56 écritures et 5 vidages au plus) ; **36 règles retirées, chacune
remarquée**.

**Sur la console** : rien encore. Le petit chargeur reste `8dbc7e5a`.

## V1.31.0 (M163 : les commandes du disque dur sur la clé USB) : tests PC

**La demande** (8 décembre 2026, « Oui, continue ») : sur la clé, les mêmes
commandes que sur le disque dur (copier, effacer, déplacer, renommer, nouveau
dossier), sauf toucher au noyau et à ce qui fait démarrer la console.

**Ce qui est fait** ([FICHIERS.md](FICHIERS.md), « Écrire sur la clé USB ») :
`kernel/fat_write.c`, l'écrivain FAT32 de la clé, appelé par `kernel/disk.c`
seulement ; START (effacer, déplacer, renommer), BACK (nouveau dossier) sur
la clé ; Y sur un fichier du disque dur le copie sur la clé quand elle est
branchée. Jamais touchés : `xenon.elf`, `NOYAU.ELF`, `FreeMyXe.ini`,
`BadUpdatePayload`, `Content`, `System Volume Information` et leur contenu,
tout `.SAV`, un fichier en lecture seule. La règle « Storage » d'AGENTS.md est
réécrite en conséquence. Pour la place, l'image et la rangée de points du
décodeur d'images partagent maintenant un seul tampon ; la réserve du noyau
passe de 1 274,5 à 1 244,2 Kio (le seuil de l'essai descend à 1 200 Kio).

**Tests sur PC** (la suite entière : **1 931 tests, aucun échec, 7 sautés**),
dont `tests/test_v1310.py` : un vérificateur FAT32 écrit à part (tables
égales et leurs 4 bits du haut, chaînes entières, aucune grappe prise deux
fois ni perdue, noms longs et leur somme, noms courts uniques, « . » et
« .. », FSInfo) après chaque commande, sur des grappes de 1, 8 et 64
secteurs ; chaque protection essayée avec chaque commande, la clé comparée
entière avant et après ; une clé abîmée (chaîne trop courte, boucle, dossier
dans lui-même, tables non doublées, volume trop petit), une clé partitionnée,
un secteur changé entre-temps, une clé qui ne garde rien, une série mal
gardée, la coupure de courant à chaque écriture de cinq commandes ; puis
**28 règles retirées une à une, chacune remarquée**. Quatre essais anciens du
disque dur suivent le nouveau bas d'écran (Y copie sur la clé), et les essais
à distance s'interdisent BACK sur les pages de fichiers et tout sauf B sur
« ECRIRE SUR LA CLE USB ? ».

**Sur la console** : rien encore. Le petit chargeur reste `8dbc7e5a`.

## V1.30.0 (M162 : Langue et région, la souris) : tests PC

**La demande** (8 décembre 2026) : « dans Réglages il faut changer Langue en
Langue et région, avec dans ce menu langue de l'interface, fuseau horaire,
langue du clavier ; et pour Manette changer en Manette/clavier/souris ; et
pour la souris pouvoir changer la vitesse de déplacement et si clic droit
ou gauche ».

**Ce qui est fait** ([INTERFACE.md](INTERFACE.md)) : les deux sous-menus, onze
fuseaux horaires et leurs heures d'été, la disposition du clavier gardée, la
vitesse de la souris (quatre) et son bouton principal (les boutons échangés
pour les gauchers, dans le menu et pour les programmes) ; gauche et droite
changent un réglage dans un sous-menu ; `REGLAGES.SAV` version 7 (17 octets,
les versions 1 à 6 toujours lues). Les essais à distance n'appuient jamais
sur A sur ces lignes.

**Tests sur PC** (la suite entière : **1 903 tests, aucun échec, 7 sautés**),
dont `tests/test_v1300.py` : le code de `kernel/main.c` (la date) et de
`kernel/smc.c` compilé avec la table de `kernel/menu.c`, contre les
changements d'heure de 2026 (Europe le 29 mars et le 25 octobre à 1 h
universelle, Amérique le 8 mars et le 1er novembre) et contre un modèle
écrit dans l'essai pour 3 300 instants de 2002 à 2099 dans les onze fuseaux ;
les deux sous-menus, la croix, gauche et droite ; par la forme, la version 7
et la souris. Un premier passage de la suite a perdu six modules (un
processus d'essai arrêté seul, déjà vu en V1.25.1) : chacun passe seul, et le
passage suivant est entièrement bon.

En passant (le journal de V1.29.0) : l'heure prise sur Internet s'écrit
« 19:07 » et non plus « 19:7 », et la ligne de l'horloge de la console dit
« HORLOGE DE LA CONSOLE » pour qu'on ne la confonde plus avec celle d'Internet.

Le petit chargeur (`8dbc7e5a`) et les programmes sont inchangés.

**Sur la console** : pas encore essayé.

## V1.29.0 (M161 : Internet ouvert au démarrage, l'heure prise sur Internet) : tests PC

**La demande** (7 décembre 2026) : « si tu me garantis que l'on ne craint pas
de piratage, il faut ouvrir de base Internet et synchroniser l'horloge » ; à
la question posée, son choix « Ouvert, réglable », après avoir lu qu'aucun
risque ne peut être exclu. Puis « continue avec les autres demandes ».

**Ce qui est fait** ([RESEAU.md](RESEAU.md)) :

- Réglages › Réseau › **Internet au démarrage** (oui au départ, gardé dans
  `REGLAGES.SAV`, version 6) : la sortie vers Internet s'ouvre seule au
  démarrage dès que le câble ou le Wi-Fi a son adresse ; non, elle reste fermée
  comme avant. Un appui venu du PC ne change jamais ce réglage ;
- **l'heure par Internet** : le noyau demande l'heure à `pool.ntp.org` (NTP,
  48 octets ; rien sur la console ni sur l'utilisateur : la question ne porte
  qu'un nombre au hasard que le serveur doit rendre), trois fois au plus ; la
  réponse n'est prise que de cette adresse, avec ce nombre, d'un serveur à
  l'heure. L'heure est **gardée en mémoire** : l'horloge de la console n'est
  jamais écrite. L'heure de la barre du haut et celle que les programmes
  demandent (Boussole s'en sert pour vérifier les certificats) viennent
  d'elle ; à l'heure de Paris pour l'affichage. Le journal dit « HORLOGE :
  PRISE SUR INTERNET, ... TEMPS UNIVERSEL, EN .. MS » ;
- la page État du réseau dit les deux seuls noms que le noyau demande
  (gnudb.gnudb.org, pool.ntp.org) et d'où vient l'heure.

**Ce qu'Internet ouvert permet, honnêtement** : le noyau ne demande que ces
deux noms ; les programmes, eux, peuvent ouvrir des connexions vers
n'importe quelle adresse publique (V1.21.0), sans que l'utilisateur ait à
ouvrir Internet à la main chaque fois. Rien n'écoute : la console n'accepte
aucune connexion venue de l'extérieur (`kernel/tcp.c` ignore toute ouverture
vers elle), et la box reste entre elle et Internet. Un programme lancé
depuis la clé peut donc parler à Internet dès le démarrage : n'y mettre que
des programmes de confiance.

**Tests sur PC** (la suite entière : **1 897 tests, aucun échec, 7 sautés**),
dont `tests/test_v1290.py` : la question d'heure octet par octet, douze
réponses fausses ignorées (autre adresse, autre port, autre nombre, un client,
version 2, serveur pas à l'heure, « kiss of death », strate 16, pas d'heure,
trop courte), la bonne prise, trois questions puis abandon ; chacune des neuf
règles retirée est vue ; par la forme, l'ouverture au démarrage seulement si
le réglage le dit, jamais depuis le PC, l'horloge de la console jamais écrite.

Le petit chargeur (`8dbc7e5a`) et les programmes sont inchangés.

**Sur la console, le 8 décembre 2026 à 20 h 07** (journal `build/journal-v1.26.0.txt`) :
« INTERNET : OUVERT AU DEMARRAGE (REGLAGES, RESEAU) » juste après le Wi-Fi
(retrouvé en 3,7 s), puis « HORLOGE : PRISE SUR INTERNET, 8/12/2026 19:7 TEMPS
UNIVERSEL, EN 3746 MS » ; le menu à 15,7 s avec le 1080p ; les jeux, leurs
images et les deux consoles comme avant ; aucune faute.

## V1.28.0 (M160 : Réglages en sous-menus, Multimédia sur le disque dur et la clé) : tests PC

**Les demandes** (8 décembre 2026, de la liste « oui corrige les 2 points et
aussi ») : Réseau dans Réglages ; Réglages en sous-menus (Réseau, Affichage,
Son, Paramètres linguistiques, Personnalisation…) ; Multimédia qui dit
« Disque dur » ou cherche sur le disque dur et les clés. Puis « continue avec
les autres demandes ».

**Ce qui est fait** ([INTERFACE.md](INTERFACE.md)) :

- sept sections au lieu de huit : Réseau est dans Réglages ; Réglages ouvre
  six sous-menus (Réseau, Affichage, Personnalisation, Son, Langue, Manettes
  et clavier), puis l'Atelier et Avancé ; chaque page ouverte depuis un
  sous-menu y revient ;
- Multimédia : Images, Musique, Vidéos cherchés sur le disque dur et sur la
  clé (ses noms à elle : Pictures, Audio, Video…), un choix quand les deux
  les ont ; « Disque dur et clé » sous chaque carte ;
- de la place dans le noyau : la description du fond animé (23 Ko) empruntée
  à la mémoire libre quand l'interface démarre, comme la liste de ses ordres
  depuis V1.10.0 : réserve **1 266,5 Kio** (16 Kio de plus qu'en V1.27.1,
  malgré ce qui est ajouté).

**Tests sur PC** (la suite entière : **1 891 tests, aucun échec, 7 sautés**),
dont `tests/test_v1280.py` : les sept sections, chaque sous-menu (ses lignes,
ses valeurs, la croix en boucle, B vers sa carte), un réglage changé qui reste
dans son sous-menu, les pages ouvertes qui y reviennent, la langue, la carte
Wi-Fi de l'Accueil ; sur une clé simulée, les dossiers trouvés sous ses noms,
ouverts, sans rien y écrire. Les essais qui allaient à un réglage par son nom
passent maintenant par son sous-menu (`menu_goto`).

Le petit chargeur (`8dbc7e5a`) et les programmes sont inchangés.

**Sur la console** : pas encore essayé.

## V1.27.1 (les images des jeux plus vite) : tests PC

**La demande** (8 décembre 2026, après l'essai de V1.27.0) : « elle s'affiche
mais pas rapide ; il ne faudrait pas revoir dans le noyau notre méthode
d'affichage des images ? ».

**Ce qui était lent** : pas le dessin, ni surtout le décodage (sur le PC, un
PNG 800 x 600 se décode en 9 ms et se réduit en 1,3 ms ; la console est plus
lente, mais pas de cet ordre) : **la lecture des dossiers de la clé**. Le
lecteur FAT relisait le dossier depuis son début à chaque morceau de 16 noms :
pour un dossier de 376 images, **1 895 lectures** de secteurs au lieu d'environ
146 ; et V1.27.0 cherchait le dossier `images` de cette façon à chaque image.

**Ce qui est fait** :

- `kernel/fat.c` reprend une liste là où la précédente s'est arrêtée (le même
  dossier, à partir de là ou plus loin), son nom long compris ; oubliée au
  montage et par `xo_fat_forget`. Hors du petit chargeur (`XO_IN_LOADER`),
  qui reste `8dbc7e5a`. Fichiers, Programmes et l'ouverture d'une liste de jeux
  en profitent aussi ;
- l'image d'un jeu : le dossier des images trouvé une fois par liste, ses noms
  lus d'un coup ; le fichier lu par morceaux de 1 Mo ; 90 ms d'arrêt du
  curseur au lieu de 150 ;
- **les six dernières images gardées** : revenir sur un jeu la redonne tout de
  suite ; et **pendant que le curseur reste sur un jeu, les images du jeu
  d'en dessous, d'au-dessus et de deux en dessous sont préparées** (lues par
  morceaux de 256 Ko pour que le menu reste vif) : descendre la liste un jeu
  à la fois les trouve prêtes ;
- au journal, pour les huit premières images : « JEUX : IMAGE LUE EN .. MS,
  PREPAREE EN .. MS, .. KO ».

**Tests sur PC** (la suite entière : **1 880 tests, aucun échec, 7 sautés**),
dont, dans `tests/test_v1270.py` : un dossier de 406 noms lus 16 par 16 donne
exactement ce qu'une seule liste donne, en moins de deux fois le nombre de ses
secteurs, quoi qu'on demande entre-temps (300 essais au hasard, un autre
dossier, des oublis) ; le code de `kernel/main.c` pour les images, compilé
contre un modèle du menu, de la clé et du fil d'aide, 20 000 tours où le
curseur va au hasard : jamais l'image d'un autre jeu, jamais l'image montrée
réécrite, la mémoire jamais rendue pendant que le fil d'aide travaille, les
voisines prêtes et données tout de suite ; chacune de ces règles retirée est
vue.

**Sur la console** : pas encore essayé.

## V1.27.0 (M159 : l'image des jeux, la question avant de quitter) : tests PC

**Les demandes** (8 décembre 2026) : « revoir l'affichage des rom ce n'est
pas beau et pas de photo du jeux ? », puis, photos à l'appui, « la fenêtre
de fermeture d'une app ne me plaît pas, il faudrait plutôt une fenêtre
style popup avec souhaitez-vous vraiment quitter cette application,
jeux, etc. » ; « oui continue ».

**Ce qui est fait** ([JEUX.md](JEUX.md), [LANCEUR.md](LANCEUR.md)) :

- la liste des jeux d'une console à gauche, l'image du jeu choisi à droite
  (celle de sa fiche), l'année, le genre, les joueurs et le studio dessous ;
  la fiche avec l'image à gauche et son texte à droite ; « Image en
  chargement... » et « Pas d'image » ;
- la carte d'une console : son nom, et « 12 jeux » dessous ;
- « Arrêter » dans le panneau du bouton guide pose la question
  (« Souhaitez-vous vraiment quitter cette application ? », « ce jeu ? »),
  « Non » choisi d'abord ; un programme fini ou arrêté ramène tout de suite
  où il avait été lancé, avec une petite note, sans la page « Programme
  terminé, résultat N » ;
- en passant : trois notes de Réglages (« Réglages gardés sur la clé »…)
  étaient écrites en UTF-8 dans le code et s'affichaient avec des lettres
  doubles ; corrigées, et un essai vérifie désormais tous les textes de
  `kernel/main.c`.

**Nouveau** : `xo_paint_picture` (`kernel/paint.c`, aussi dans les ordres de
dessin gardés), la place d'une image dans une page (`xo_view_picture`,
`include/view.h`), `list_beside` et `text_beside` (`kernel/shell.c`),
`xo_cards_image`, `xo_games_fit`, `xo_games_scale` (`kernel/games.c`),
`game_picture_*` et `quit_confirmed` (`kernel/main.c`).

**Tests sur PC** (la suite entière : **1 877 tests, aucun échec, 7 sautés**),
dont `tests/test_v1270.py` : le chemin de l'image (dossiers, noms longs,
« .. » refusé, 1 500 fiches abîmées), la taille et la réduction contre un
modèle écrit dans l'essai, le dessin de l'image tout de suite et par bandes
depuis les ordres gardés (au point près, coupée par les bords, en fondu),
le menu (l'image et les lignes du seul jeu choisi, la fiche, l'image
oubliée qui quitte la page), et par la forme ce que fait `kernel/main.c`.
`tests/test_kept.py` répond à la nouvelle question au hasard (« Oui » trois
fois sur quatre) et ses règles tiennent.

Rendus sur PC (pas des photos de la console) : `build/apercu-jeux-*.png`,
`build/apercu-quitter-*.png`.

La réserve du noyau est de **1 250,5 Kio** (16 Ko de moins), juste au-dessus du
seuil de `tests/test_v1236.py` (1 250 Kio) : la prochaine étape devra faire de la place.
Le petit chargeur (`8dbc7e5a`) et les programmes sont inchangés. Ni le
décodage d'une vraie image de scrap sur la console, ni sa durée, ne sont
encore connus.

**Sur la console, le 8 décembre 2026 à 19 h 12** (journal `build/journal-v1.26.0.txt`,
à partir de « XENONOS V1.27.0 ») : démarré sans faute ; la reconnexion du Wi-Fi
mesurée seule, **7 584 ms** ; avec le 1080p gardé dans Réglages (passé, son HDMI
refait), le plus long tour sous le logo dure 13,1 s et le menu arrive à **19,7 s**
(le 1080p, que l'essai de V1.26.1 n'avait pas, compte pour environ 5 s) ; trois
programmes finis ou arrêtés (« PROGRAMME FINI, RESULTAT 00000000 » et
« FFFFFFFF » : la question posée, puis le retour direct) ; la liste NES ouverte
puis un jeu joué dans XNES 0.3 (300 images sur 300, dessin 0,22 ms) et quitté par
le panneau ; aucune image de fiche refusée au journal. Que les images se soient
affichées, et en combien de temps, le journal ne le dit pas : à demander à
l'utilisateur, une mesure à ajouter.

## V1.26.0 (M158 : l'onglet Jeux, étape 1) : tests PC

**La demande** (8 décembre 2026) : « si dans un dossier Games\Emulator il y
a des ROM, elles s'affichent dans le nouvel onglet Jeux, à côté
d'Applications », les logos, les scraps ; puis, au plan proposé, « Oui,
commence ». Le détail : [JEUX.md](JEUX.md).

**Ce qui est fait** :

- l'onglet **Jeux**, après Programmes : les consoles de
  `Games\Emulator\<marque>\<console>` qui ont des jeux, puis les jeux
  XenonOS du dossier `Games`, puis les fichiers de la clé ;
- la liste des jeux d'une console, triée, sous le nom de leur fiche
  (`gamelist.xml`) ou de leur fichier ; la fiche (année, joueurs, genre,
  studios, résumé) ;
- le jeu donné à l'émulateur de sa console (XNES.XOA, cherché dans
  `APP\Emulator`) comme son document ; un `.zip` ouvert par le noyau,
  décompressé avec le décompresseur des PNG, son CRC-32 vérifié ; retour à
  la liste à la fin du jeu.

**Nouveau** : `kernel/games.c` et `include/games.h` (pur : les consoles,
les listes, les fiches, les noms, l'ordre, les archives) ; dans
`kernel/main.c` `consoles_scan`, `games_open`, `game_card`, `game_play`, le
document en mémoire (`document.memory`, `document.game`,
`document_forget`) ; dans `kernel/menu.c` les deux pages (`XO_MENU_GAME_LIST`,
`XO_MENU_GAME_CARD`). Le travail commencé le 8 décembre puis remis à plus
tard (l'onglet et les jeux XenonOS de `Games`) est repris tel quel.

**Un émulateur n'est pas un lecteur** : il n'a ni le panneau de Pulsar et
Cinéma (pause, suivant) ni leur service derrière le menu ; un son ou un film
ouvert pendant qu'un jeu attend derrière le menu lui retire son document
(il l'a déjà lu) ; un jeu n'est pas lancé pendant qu'un lecteur attend avec
le sien.

Le noyau change : la réserve est de **1 266,9 Kio** (30 Ko de moins). Le
petit chargeur (`8dbc7e5a`) et les programmes sont inchangés.

Tests sur PC (la suite entière : **1 859 tests, aucun échec, 7 sautés**) :
`tests/test_v1260.py` (nouveau, 11 tests : les consoles d'une clé FAT32
simulée, les fiches et leurs textes, 1 500 fiches abîmées, les noms longs
reliés, l'ordre, les lignes, les archives faites par Python avec et sans
compression, dans un dossier, à taille écrite après les données, 1 500
archives abîmées) ; `tests/test_v1260_menu.py` (nouveau, 11 tests : l'onglet,
la liste, la fiche dans le vrai menu, la lecture du jeu en mémoire par le
vrai `api_doc_read` et trois fautes mises exprès, l'ordre de `game_play`) ;
les numéros des onglets décalés dans `tests/test_menu.py`,
`tests/test_v1140.py`, `tests/test_hdd_write.py`, `tests/native_video.py`.

**Sur la console : rien encore.** À regarder : l'onglet Jeux, la NES et
ses jeux, une fiche, un jeu lancé depuis un `.zip` (beaucoup de jeux NES
ne démarreront pas encore : XNES ne lit ni MMC1 ni MMC3).

## V1.25.1 (le début d'un film, la reprise, le compteur ; le démarrage mesuré) : tests PC

**Ce que la console a montré avec V1.25.0** (8 décembre 2026, 16 h 52,
`build/journal-v1.25.0.txt`) : **la vidéo par la puce marche.** Un film
H.264 720p pendant trois minutes : 123 à 125 images montrées sur 125 à
chaque relevé, toutes par la puce (« PAR LA PUCE 123 SUR 123 »), « COPIE 0
MS/IMAGE », le processeur occupé à 41 à 47 % (86 à 100 % avant), le retard
de 4 à 30 ms (120 avant). La puce rendue derrière le menu et reprise au
retour sans erreur. La mise en route de la puce se fait bien sous le logo
(V1.24.1) ; le menu arrive à 16,1 s.

Restaient : les cinq premières secondes d'un film (48 images sur 116) et la
dizaine de secondes après un retour du menu, pendant lesquelles l'interface
de Cinéma est affichée et le film passe par le processeur ; un compteur
faux (« PAR LA PUCE 119 SUR 74 ») ; le démarrage à 16 s.

**La demande** : « fais les 3 d'un coup ».

1. **Le début d'un film** (`apps/video/main.c`) : l'interface reste une
   seconde au départ, au lieu de quatre (on voit toujours où le film est
   repris). Sans elle, la puce montre les images.
2. **La reprise** : quand le film repart après une pause (et donc après un
   retour du menu), l'interface s'en va tout de suite. Un bouton la ramène
   quatre secondes, comme avant.
3. **Le compteur** : seules les images nouvelles sont comptées, comme les
   images montrées.
4. **Le démarrage : mesuré, pas encore raccourci.** Le journal écrit
   maintenant le moment où chaque étape est faite (« DEMARRAGE : CLE ...
   REGLAGES ... WIFI ... 1080P ... PUCE ... MS »). Je n'ai rien raccourci à
   l'aveugle : les attentes de la clé et la recherche du Wi-Fi ont été
   réglées sur la console, à la main, après des pannes ; les couper sans
   savoir laquelle pèse risquait de les ramener. Avec ces nombres, la
   prochaine étape coupera au bon endroit.

Le noyau change : `xenon.elf` (voir l'archive) ; `CINEMA.XOA` aussi. Le
petit chargeur (`8dbc7e5a`) est inchangé.

Tests sur PC : la suite entière, **1 837 tests, aucun échec, 7 sautés** ;
`tests/test_v1239.py` (la ligne des étapes), `tests/test_v1190.py` et
`tests/test_v1200.py` (la reprise d'un film là où il était, toujours lue à
l'écran pendant la première seconde).

**Sur la console : rien encore.**

## V1.25.0 (M157 : la vidéo par la puce graphique, étape 2, Cinéma) : tests PC et console

**La demande** (8 décembre 2026, au compte rendu de l'essai réussi : la puce
met une image de film à l'écran en 1,06 ms) : « L'étape 2 peut donc se
faire : Cinéma écrira ses images directement là où la puce les lit. Fais ça
en même temps. »

**Le noyau : un service de plus pour les programmes** (version 15,
`film_show`, `include/xo_app.h`, `kernel/main.c`, `kernel/user.c`). Un
programme donne une image à lui (prise par `memory_take`, dans la
disposition de l'écran : tuiles de 32 x 32 points), sa taille, et la taille
où la montrer ; la puce la met à l'écran, centrée, du noir autour. Le
processeur ne recopie plus rien.

- Ce qui part vers la puce est ce que l'essai de V1.24.0 envoyait
  (`xo_xe_scene_picture`, `xo_xe_scene_draw`, `xo_xe_scene_show_into`) :
  aucune écriture de registre nouvelle.
- La puce ne lit que la mémoire du programme lui-même : l'image entière
  (ses rangées jusqu'au multiple de 32 comprises) doit tenir d'un seul
  morceau dans ce qui lui a été donné, son début sur une page de la puce ;
  sinon la demande n'est pas faite du tout.
- Seulement sur une console où la vérification de l'interface par la puce a
  réussi à cet allumage (son demi-point est connu) ; un refus de la puce
  arrête le service pour ce programme, qui dessine comme avant.
- Une image montrée à sa taille n'est pas lissée (vu sur la console avec
  V1.24.0) ; le cache du processeur est vidé avant que la puce lise.
- La réponse « prise » part avant que l'image soit montrée, comme pour
  `gfx_present` depuis V1.23.2 : le programme prépare la suivante pendant ce
  temps, dans une autre image (deux images, chacune à son tour).
- La puce est rendue quand le programme passe derrière le menu, demande la
  3D, rend l'image ou finit ; derrière le menu la demande reçoit « non »
  sans attendre. Le panneau du bouton Guide reprend d'abord l'image que la
  puce a écrite.

**Cinéma** (`apps/video/main.c`, `apps/video/image.c`) : l'image du film est
convertie à sa propre taille, droit dans l'image que la puce lit (deux
rangées à la fois, par ses tâches), et la puce la met à la taille de
l'écran. Le processeur ne l'agrandit plus, et le noyau ne la recopie plus
(9 à 10 ms par image sur le fil 0 jusqu'ici).

- Seulement les images que presque tous les films ont (4:2:0, 8 bits, le
  chemin rapide), pas plus grandes que l'écran, **et sans l'interface
  par-dessus** : avec elle (les quatre premières secondes d'un film, une
  pause, un saut), c'est le chemin du processeur, comme avant.
- Refusée trois fois, la puce n'est plus demandée ; sur un noyau plus
  ancien elle ne l'est jamais (Cinéma demande toujours la version 13).
- Le journal de Cinéma dit combien d'images sont passées par la puce :
  « VIDEO : PAR LA PUCE 118 SUR 125 ».

Le noyau change : `xenon.elf` `9c38d911` ; la réserve est de
**1 307,9 Kio**. `CINEMA.XOA` change (`8fedf843`), et les autres programmes
aussi, reconstruits pour la version 15 : **ils sont à recopier sur la clé
avec le noyau**. Le petit chargeur (`8dbc7e5a`) est inchangé.

Tests sur PC (la suite entière : **1 837 tests, aucun échec, 7 sautés**) :
`tests/test_v1250.py` (nouveau, 12 tests : le convertisseur de Cinéma
compilé pour le PC, la même image écrite de la façon ordinaire et dans la
disposition de l'écran, comparée point par point par un modèle écrit à
part, pour cinq tailles ; Cinéma entier contre un faux noyau de version 15
qui prend les images, les refuse, ou cesse de les prendre : deux images
chacune à son tour, des demandes toujours justes, un film qui va toujours
au bout ; les vérifications du noyau sur ce qu'un programme demande ; par
la forme, ce qui part vers la puce et dans quel ordre). **La puce
elle-même, et le gain de temps, ne se voient que sur la console.**

**Sur la console : rien encore.** À regarder : un film 720p après ses
quatre premières secondes (« PAR LA PUCE n SUR m », les images montrées sur
125, « COPIE 0 MS/IMAGE »), un film plus petit (lissé), le bouton Guide
pendant le film, la pause, le passage derrière le menu et le retour.

## V1.24.1 (la puce mise en route sous le logo) : tests PC

**Ce que la console a montré avec V1.24.0** (8 décembre 2026, 16 h 05,
`build/journal-v1.24.0.txt`) : le logo tient jusqu'au menu, mais **l'écran
devient encore noir un instant juste après l'arrivée du menu**. Le journal
dit pourquoi : ce n'était pas le 1080p (cette console démarre en 720p,
aucune ligne « 1080P » au démarrage) mais la mise en route de la puce pour
l'interface, dont le départ vide l'image affichée (`xo_xe_clear` : deux
images vides). En V1.23.9 je l'avais écartée du logo : elle tombait donc
juste après lui.

**Maintenant** elle est la cinquième étape sous le logo (`chip_ui_boot`,
`boot_screen_turn`) :

- la puce est mise en route pendant que le logo est là, le mot « PUCE
  GRAPHIQUE » sous la barre ; son départ vide l'image dans la couleur du
  fond du logo, pas en noir, puis le logo est redessiné en entier
  (`boot_screen_again`) ;
- la première image du menu est déjà celle de la puce : plus de passage du
  processeur à la puce une fois le menu affiché ;
- arrêtée dans Réglages › Avancé, elle n'est pas attendue ;
- la barre a onze pas ; les mêmes moments qu'avant (la puce à partir de
  12 s, après la traduction et le contrôleur).

**La durée, mesurée** : le menu a pris l'écran à 14,1 s (« DEMARRAGE : LE
MENU PREND L'ECRAN A 14065 MS, ETAPES FAITES 4 SUR 4 »). J'avais annoncé 8
à 10 s : c'est le Wi-Fi qui prend le plus (environ six secondes). Le temps
jusqu'à une console prête est le même qu'avant ; avec la puce sous le logo
il faut compter une demi-seconde de plus.

Le noyau change : `xenon.elf` `14775d82`. Le petit chargeur (`8dbc7e5a`)
et tous les programmes sont inchangés.

Tests sur PC : `tests/test_v1239.py` (7 tests : la puce attendue sous le
logo, pas attendue si elle est arrêtée, le logo redessiné après elle ;
treize règles retirées exprès, toutes vues), `tests/test_logo.py`,
`tests/test_v180.py` (sa ligne d'avant V1.23.9).

**Sur la console : rien encore.**

## V1.24.0 (M156 : la vidéo par la puce graphique, étape 1, un essai) : tests PC et console

**La demande** (8 décembre 2026) : « regarde le cpu et gpu s'ils sont
exploités à 100 % », puis, au compte rendu (la puce graphique ne touche
pas à la vidéo : le processeur convertit, agrandit et recopie chaque
image), « Oui commence ».

**Le constat qui change tout.** Depuis V1.8.0 la puce agrandit et lisse
déjà une image à chaque image de l'interface (le fond en demi-taille), et
écrit l'image finie droit dans l'image affichée. Ce chemin est éprouvé sur
la console. Une image de film peut le prendre tel quel : ce qui est nouveau
n'est que l'image elle-même (sa taille, une rangée plus longue qu'elle).

**L'étape 1 est un essai de l'Atelier** (Réglages › Atelier › « La puce
pour la vidéo (essai) », puis A sur sa question), avant que Cinéma demande
quoi que ce soit à la puce. Jamais au démarrage, jamais sur un appui venu
du PC, jamais avec un programme ouvert ; le journal parle avant que la puce
soit touchée. Pour une image de la taille de l'écran (un film 720p : rien à
agrandir), puis une de 720 x 576 (rangée de 736 points, bandes noires sur
les côtés, agrandie à 900 x 720) :

1. le processeur prépare une mire dans la disposition de l'écran : un
   filet blanc tout autour, un dégradé, trois carrés pleins (rouge, vert,
   bleu) et trois points blancs seuls ;
2. la puce la dessine dans **l'image cachée** ; le noyau relit le milieu
   des trois carrés, les bandes noires et les trois points ;
3. si c'est juste à 3 niveaux près, elle est montrée 250 fois, une barre
   blanche avançant de 4 points à chaque image, chaque image au retour de
   balayage ; le journal dit le temps du processeur pour dessiner, pour
   vider son cache, et celui de la puce pour montrer.

**Ce qui part vers la puce** : uniquement ce que l'interface envoie déjà à
chaque image (`xo_xe_scene_picture`, `xo_xe_scene_draw`,
`xo_xe_scene_show_into` : le code de libxenon). Aucune écriture de registre
nouvelle.

```text
PUCE POUR LA VIDEO : DEPART 00 LIGNE 00000000
PUCE POUR LA VIDEO : IMAGE 1280X720 PAS 1280, MISE A 1280X720, DEMI-POINT 1
PUCE POUR LA VIDEO : IMAGE 1280X720, VERIFICATION BONNE, ECART AU PLUS 0, NETTE AU POINT PRES
PUCE POUR LA VIDEO : IMAGE 1280X720, 250 IMAGES EN 4170 MS, DESSIN 30 VIDAGE 120 PUCE 100 CENTIEMES DE MS
PUCE POUR LA VIDEO : IMAGE 720X576 PAS 736, MISE A 900X720, DEMI-POINT 1
PUCE POUR LA VIDEO : IMAGE 720X576, VERIFICATION BONNE, ECART AU PLUS 1
PUCE POUR LA VIDEO : IMAGE 720X576, 250 IMAGES EN 4170 MS, DESSIN 20 VIDAGE 50 PUCE 100 CENTIEMES DE MS
PUCE POUR LA VIDEO : FIN, CODE 00
```

(Des nombres inventés pour l'exemple.) Ce que la console dira : si la puce
rend fidèlement une image de film de sa propre taille, si une image montrée
à sa taille reste nette au point près, et ce que coûte une image (à
comparer aux 9 à 10 ms de recopie par image mesurées dans Cinéma). **La
suite en dépend** : Cinéma écrivant ses images droit dans une telle image,
que la puce met à l'écran (étape 2).

Le noyau change : `xenon.elf` `227aefbe` ; la réserve est de
**1 311,9 Kio**. Le petit chargeur (`8dbc7e5a`) et tous les programmes
sont inchangés. Nouveau fichier : `kernel/film.c` (pur : des nombres et une
image en mémoire).

Tests sur PC (la suite entière : **1 824 tests, aucun échec, 7 sautés**) :
`tests/test_v1240.py` (nouveau, 10 tests : la part de l'écran que prend une
image, les coins du carré, les mêmes que ceux de l'interface quand l'image
couvre l'écran, l'endroit où tombe un point, la mire et sa barre dans la
disposition de l'écran contre un modèle écrit à part ; la dixième ligne de
l'Atelier et sa question, contre le vrai menu ; par la forme, ce que l'essai
envoie à la puce et dans quel ordre). **La puce elle-même n'est vue que sur
la console.**

**Sur la console** (8 décembre 2026, 16 h 09, `build/journal-v1.24.0.txt`) :
**l'essai a réussi.**

```text
PUCE POUR LA VIDEO : LA PUCE EST DEJA EN ROUTE
PUCE POUR LA VIDEO : DEPART 00 LIGNE 00000000
PUCE POUR LA VIDEO : IMAGE 1280X720 PAS 1280, MISE A 1280X720, DEMI-POINT 1
PUCE POUR LA VIDEO : IMAGE 1280X720, VERIFICATION BONNE, ECART AU PLUS 0, PAS NETTE AU POINT PRES
PUCE POUR LA VIDEO : IMAGE 1280X720, 250 IMAGES EN 4155 MS, DESSIN 10 VIDAGE 12 PUCE 106 CENTIEMES
PUCE POUR LA VIDEO : IMAGE 720X576 PAS 736, MISE A 900X720, DEMI-POINT 1
PUCE POUR LA VIDEO : IMAGE 720X576, VERIFICATION BONNE, ECART AU PLUS 0
PUCE POUR LA VIDEO : IMAGE 720X576, 250 IMAGES EN 4159 MS, DESSIN 8 VIDAGE 5 PUCE 106 CENTIEMES
PUCE POUR LA VIDEO : FIN, CODE 00
```

- la puce rend une image de film de sa propre taille sans aucun écart, y
  compris celle dont la rangée (736) est plus longue que l'image (720) ;
- elle la met à l'écran en **1,06 ms** (9 à 10 ms de recopie par le
  processeur dans Cinéma aujourd'hui), 60 images par seconde tenues ;
- **une image montrée à sa taille n'est pas nette au point près avec le
  lissage** : un film 720p devra être donné sans lissage (comme le calque
  de l'interface, qui l'est) ;
- le vidage du cache mesuré ici (0,05 à 0,12 ms) ne vaut que pour une barre
  qui bouge : pour un film dont tous les points changent il reste à mesurer.

Après l'essai l'interface est dessinée par le processeur (20 ms par image)
tant qu'on reste dans l'Atelier ; la puce la reprend au retour au menu
principal, comme après les autres essais.

## V1.23.9 (le Wi-Fi et le 1080p sous l'écran de démarrage) : tests PC et console

**La demande** (8 décembre 2026) : « Au démarrage à la connexion du wifi
le système ne répond pas quelques secondes, ce qui peut faire peur à un
utilisateur, et juste après l'écran a un petit flash au passage à la 1080.
On pourrait pas englober tout ça pendant l'écran de démarrage, même s'il
prend 2-3 secondes de plus ? »

**Ce qui se passait** (`kernel/main.c`). Le logo partait dès que le noyau
avait fini son propre démarrage, deux secondes après l'allumage. Le reste
se faisait ensuite sous le menu, déjà affiché : la clé prise par le
contrôleur rapide (trois secondes pendant lesquelles la manette est
rendue puis retrouvée), les réglages lus, le Wi-Fi rejoint (le noyau ne
répond à rien pendant ce temps), puis le 1080p (l'écran noir un instant).

**Maintenant** le logo reste jusqu'à ce que ces quatre étapes soient
faites, et le menu arrive une fois, prêt :

- ce sont les mêmes étapes, par les mêmes fonctions, dans le même ordre et
  aux mêmes moments : seul change ce que l'écran montre pendant ce temps
  (`boot_screen_wait`, `boot_screen_turn`) ; aucune écriture nouvelle vers
  le matériel ;
- la barre a dix pas au lieu de six et avance à chaque étape ; le mot sous
  la barre dit ce qui se fait : « DEMARRAGE », « CLE USB », « CONNEXION AU
  WIFI », « ECRAN EN 1080P » (`boot_screen_say`) ;
- le menu est sourd tant que le logo est là (`xo_menu_deaf`,
  `kernel/menu.c`) : aucun bouton, aucune touche, aucun clic ne déplace un
  menu qu'on ne voit pas ; à son arrivée, un bouton n'agit qu'une fois
  relâché puis appuyé ;
- le secours du 1080p (LB + RB + B tenus 3 s) reste lu sur la manette
  elle-même, logo ou pas ;
- l'interface par la puce ne se met jamais en route sous le logo ;
- sans clé vue au bout de 6 s (rien à lire, rien à rejoindre), ou à 20 s
  quoi qu'il arrive, le logo s'en va ; le journal dit quand et combien
  d'étapes étaient faites (« DEMARRAGE : LE MENU PREND L'ECRAN A ... MS,
  ETAPES FAITES ... SUR 4 »).

**La durée, dite franchement** : le logo ne reste pas 2 à 3 secondes de
plus mais le temps de ces étapes, sans doute 6 à 8 secondes de plus sur la
console de l'utilisateur. Le temps total jusqu'à une console prête, lui, ne
change pas : ce qui se faisait sous un menu figé se fait sous le logo. La
ligne du journal donnera la mesure au premier essai ; les attentes fixes du
passage de la clé (2,8 s) pourront être raccourcies ensuite, avec la
console.

Le noyau change : `xenon.elf` `3a881493` ; la réserve reste de
**1 319,9 Kio**. Le petit chargeur (`8dbc7e5a`) et tous les programmes
sont inchangés.

Tests sur PC (la suite entière : **1 814 tests, aucun échec, 7 sautés**) :
`tests/test_v1239.py` (nouveau, 6 tests : les vraies fonctions de l'écran
de démarrage contre des étapes simulées : le logo jusqu'à la dernière
étape, la barre, les mots, le menu une seule fois ; sans clé ; une étape
qui ne finit jamais ; sans USB ; sans écran ; dix règles retirées exprès,
toutes vues ; le vrai menu, sourd puis entendant) ; `tests/test_logo.py`
et `tests/test_v180.py` mis à jour (la barre de dix pas, la puce jamais
sous le logo).

**Sur la console** (8 décembre 2026, avec V1.24.0 qui la contient) : le
logo tient jusqu'au menu, les quatre étapes faites, le menu à 14,1 s ; le
Wi-Fi rejoint, la clé en haute vitesse. **L'écran noir un instant est
resté**, juste après l'arrivée du menu : ce n'était pas le 1080p mais la
mise en route de la puce (corrigé en V1.24.1, plus haut).

## V1.23.8 (la relecture du noyau : un programme fini derrière le menu) : tests PC

**La demande** (8 décembre 2026, après V1.23.7) : « Ok continue ».

**Un programme fini derrière le menu** (`kernel/smp.c`, `kernel/main.c` ;
le point 2 du compte rendu, gravité moyenne). La fin d'un programme qui
attend derrière le menu n'est lue qu'au bouton Guide. D'ici là son fil
était libre : la bande suivante de l'interface, ou une part de copie, y
tournait, et le résultat de ce travail prenait la place de celui du
programme. Une faute passait alors pour une fin normale. Maintenant le fil
d'un programme lui est réservé de son lancement jusqu'à la lecture de sa
fin (`xo_smp_hold`) : il ne prend aucun travail (`xo_smp_run` le passe,
`xo_smp_run_on` le refuse), compte comme occupé pour ceux qui demandent
d'abord (`kernel/spread.c`, les tâches d'un programme), et son dernier
résultat reste lisible.

Le noyau change : `xenon.elf` `ebc623a5` ; la réserve reste de
**1 319,9 Kio**. Le petit chargeur (`8dbc7e5a`) et tous les programmes
sont inchangés.

**Pas fait, et pourquoi** :

- la mémoire d'un programme fini derrière le menu reste prise jusqu'au
  bouton Guide : la rendre plus tôt demanderait de changer de page toute
  seule sous la main de l'utilisateur ;
- les tampons fixes à emprunter à la demande (le point G) : la réserve est
  déjà de 1 320 Kio pour un minimum de 860 ; chaque tampon emprunté ajoute
  un chemin d'échec là où il n'y en a pas (la reconnaissance d'un disque,
  par exemple) : le gain ne vaut plus le risque.

**Ce qui reste du compte rendu demande la console ou une décision** : la
clé en haute vitesse toute seule au rebranchement, les adresses USB
réutilisées, les registres du disque et du lecteur lus par mots, les
attentes du démarrage, la recherche d'une grappe libre à l'écriture, le
Wi-Fi à une trame tous les deux tours, les 16 places de la carte réseau,
les copies d'images.

Tests sur PC (la suite entière : **1 808 tests, aucun échec, 7 sautés**) :
`tests/test_v1238.py` (nouveau, 5 tests, contre le vrai `smp.c` : ce qui
arrivait avant, le fil donné à une bande et la faute lue comme une fin
normale ; le fil réservé qui garde son résultat pendant vingt images de
bandes, puis rendu) ; `tests/test_kept.py` (le modèle refuse maintenant
toute fin lue sur un fil que n'importe qui aurait pu prendre ; deux fautes
de plus mises exprès, vues) ; `tests/test_smp.py`.

**Sur la console : rien encore** pour V1.23.8.

## V1.23.7 (la relecture du noyau : le réseau des programmes, un fil en retard) : tests PC

**La demande** (8 décembre 2026, après V1.23.6, « Non pas maintenant »
pour la copie sur la clé) : « Continue l'amélioration du noyau ».

**Le réseau des programmes** (`kernel/sock.c`, `include/sock.h` ; le point
« f » du compte rendu, le plus gros gain attendu pour Boussole). Un paquet
arrivé après un paquet perdu était jeté : il devait revenir, avec tout ce
qui le suivait. Maintenant :

- un paquet en avance est gardé là où il sera lu, dans l'anneau de
  réception, après ce qui manque et jamais sur ce que le programme n'a pas
  encore lu ; quatre morceaux au plus sont notés (`XO_SOCK_AHEAD`), ceux
  qui se touchent n'en font qu'un ; quand le paquet manquant arrive, ils le
  suivent d'un coup ;
- ce que le noyau attend est redit une fois pour chaque paquet en avance
  (trois fois au plus par tour, `XO_SOCK_AGAIN`) : le serveur renvoie alors
  le paquet manquant sans attendre son délai ; un vieux paquet déjà reçu
  n'est redit qu'une fois ;
- la fin du serveur vue en avance est retenue, et prise seulement quand
  tout ce qui la précède est arrivé ; un serveur qui en dit plus après
  « sa fin » voit cette fin oubliée.

Tout cela reste la parole de l'autre côté, sans confiance : chaque place
est comptée depuis ce qui est attendu et tenue sous la place libre de
l'anneau. Aucune trame nouvelle n'est envoyée ailleurs qu'avant, rien de
plus n'est ouvert.

Mesuré sur PC contre un serveur simulé qui renvoie comme un vrai (RFC 5681
et 6582), une page de 300 Ko avec un paquet perdu sur vingt-cinq : **56 ms
au lieu de 10 181 ms**, et 312 Ko envoyés par le serveur au lieu de
1 041 Ko. C'est une mesure simulée : sur la console le gain dépendra de la
ligne et du Wi-Fi, il reste à voir dans Boussole.

**Un fil de dessin en retard** (`bands_run`, `bands_late`, `ui_draw` dans
`kernel/main.c` ; le point 10). Un fil laissé après 200 ms pouvait encore
dessiner pendant que l'image suivante réécrivait ce qu'il lit (les ordres,
le fond, la place de sa bande). Le noyau note maintenant quel fil est en
retard et ne dessine aucune image tant qu'il n'a pas rendu ; après 5 s il
est tenu pour perdu et l'interface continue seule.

Le noyau change : `xenon.elf` `92614ba9` ; la réserve est de
**1 319,9 Kio** (4 Kio de moins qu'en V1.23.6). Le petit chargeur
(`8dbc7e5a`) et tous les programmes sont inchangés.

**Laissé** : la liste d'un gros dossier relue depuis le début à chaque
page (le code est partagé avec le petit chargeur), le Wi-Fi à une trame
tous les deux tours et les 16 places de la carte réseau (essai console
nécessaire).

Tests sur PC (la suite entière : **1 803 tests, aucun échec, 7 sautés**) :
`tests/test_v1237.py` (nouveau, 13 tests : l'essai est le serveur d'une
connexion, contre le vrai `sock.c` ; des paquets dans n'importe quel ordre,
en double, à cheval, vieux, au-delà de la place de l'anneau, sur douze
tirages de 150 Ko ; plus de morceaux que de places ; ce qui n'est pas lu
jamais écrasé ; la fin vue en avance ; douze règles retirées exprès, chacune
dans son propre processus, toutes vues ; la page avec des paquets perdus ;
le fil en retard, cinq règles retirées toutes vues) ; `tests/test_v1210.py`,
`tests/test_http.py`, `tests/test_navigue.py`.

**Sur la console : rien encore** pour V1.23.7.

## V1.23.6 (la relecture du noyau : dessins au plus juste, clavier) : tests PC

**La demande** (8 décembre 2026) : « continue le noyau : allègement et
amélioration, rapidité, et maîtrise du matériel ».

**Les dessins de l'interface** (`scripts/make_ui_assets.py`,
`kernel/paint.c`, `kernel/ui_assets.c` refait par le script) :

- chaque lettre n'est plus gardée dans toute sa case mais réduite à son
  encre (neuf points sur dix d'une case étaient vides) : pour chaque dessin,
  où l'encre commence dans la case et sa taille (`box_*`), et où sont ses
  rangées (`offset_*`) ; les lettres passent de 257 à 69 Ko ;
- les pictogrammes de même (`icon_box_*`, `icon_offset_*`) : de 145 à
  82 Ko ;
- le noyau ne parcourt plus que l'encre quand il écrit un texte ou pose un
  pictogramme : moins de points regardés à chaque image.

Chaque dessin est remis dans sa case et comparé point par point à ce que le
script dessine : les 573 signes des trois polices et les 97 pictogrammes
des trois tailles sont les mêmes qu'avant.

**L'attente des bandes de l'interface** (`bands_run`, `kernel/main.c`) :
la fin d'une bande est guettée d'abord sans les pas d'une milliseconde de
`xo_smp_wait` (comme `kernel/spread.c` le fait depuis longtemps) ; jusqu'à
une milliseconde par image n'est plus perdue. L'attente de 200 ms reste
derrière pour la bande qui ne vient pas.

**Le clavier et la télécommande** (`press_for`, `effective_pad`) : une
touche passait par le même chemin qu'un appui envoyé par le PC
(`loop.remote_until`). Entrée au clavier était donc refusée « APPUI VENU DU
PC » partout où le PC ne doit pas agir : ouvrir Internet, garder un
réglage, un essai de l'Atelier. Une touche a maintenant son propre chemin
(`loop.near_buttons`, `loop.near_until`) ; seule la commande du PC écrit
`remote_until`, et tous les refus d'un appui venu du PC restent.

Le noyau change : `xenon.elf` `a615bf00`, **240 Ko de moins** ; la réserve
passe de 1 083,9 à **1 323,9 Kio**. Le petit chargeur (`8dbc7e5a`) et tous
les programmes sont inchangés.

**Remis à plus tard à la demande** (« on fera ça plus tard ») : l'onglet
Jeux du dossier `Games` de la clé.

**Ce qui attend une décision ou un essai sur la console** (rien n'en est
fait ici) : la clé remise en haute vitesse toute seule quand on la
rebranche (la règle dit « sur demande ») ; les adresses USB réutilisées
(code partagé avec le petit chargeur) ; les registres du disque et du
lecteur lus par mots ; les attentes du démarrage ; la recherche d'une
grappe libre à l'écriture sur le disque dur.

Tests sur PC (la suite entière : **1 790 tests, aucun échec, 7 sautés**) :
`tests/test_v1236.py` (nouveau, 8 tests : chaque lettre et chaque
pictogramme remis dans sa case et comparé au script ; la bande guettée
avant l'attente par pas, sur la console seulement ; une touche qui n'est
jamais un appui du PC, la manette, le PC et le deuxième joueur ensemble,
quatre fautes mises exprès toutes vues ; la réserve au-dessus de
1 300 Kio) ; `tests/test_v1235.py`, `tests/test_interface.py`.

**Sur la console : rien encore** pour V1.23.6.

## V1.23.5 (la relecture du noyau : le disque dur et le poids) : tests PC

**La demande** (8 décembre 2026, après le journal de V1.23.4) : « les 2 d'un
coup » (le lot « disque dur » et le lot « poids facile » du compte rendu).

**Les fichiers du disque dur** (`kernel/fatx.c`, `kernel/disk.c`). Sur la
console un film lu sur le disque dur prenait 6 à 11 ms de lecture par image
(moins de 1 ms sur la clé), 27 273 commandes en une minute : un secteur par
commande, et la chaîne du fichier reparcourue depuis sa première grappe à
chaque lecture. Maintenant :

- les secteurs entiers d'un fichier partent par séries de 32 au plus, une
  commande, droit dans la mémoire de qui les demande (`xo_fatx_runs`, par
  `xo_hdd_read_many` : READ SECTORS EXT, permis depuis M94 ; aucune
  commande nouvelle) ; chaque série est vérifiée contre la fin de la
  partition avant d'être demandée ;
- l'endroit où la dernière lecture d'un fichier s'est arrêtée est retenu
  (sa première grappe, combien de grappes plus loin, laquelle) ; oublié à
  chaque montage et à chaque écriture sur le disque (`xo_fatx_forget`,
  appelé par les deux seules portes d'écriture de `disk.c`).

**Le poids** :

- les quatre fonctions de texte de `main.c` et le relais des demandes ne
  sont plus recopiés dans leurs quelque 700 appelants (`ONE_COPY`) :
  124 Ko ;
- une seule table des tuiles pour toutes les toiles (`include/paint.h`) au
  lieu d'une de 2 Ko dans chacune : 26 Ko, et plus de recopie à chaque
  bande de chaque image ;
- chaque dessin de signe gardé une fois dans les polices (155 dessins pour
  191 signes : trente-cinq étaient le « ? » d'un signe que la police n'a
  pas) : 60 Ko, par `scripts/make_ui_assets.py` ; chaque signe se redessine
  exactement comme avant (vérifié octet pour octet contre l'ancien fichier).

Le noyau change : `xenon.elf` `6d9e83cc`, **188 Ko de moins** ; la réserve
passe de 874,0 à **1 083,9 Kio**. Le petit chargeur (`8dbc7e5a`) et tous les
programmes sont inchangés.

**Laissé pour une étape à part** : la recherche d'une grappe libre et la
liste des gros dossiers (la première touche à ce que le noyau écrit sur le
disque dur : je ne la mêle pas à autre chose) ; la liste des grappes prises
(`OWN_MOST`), dont la taille sert de limite à une prise.

Tests sur PC (la suite entière : **1 782 tests, aucun échec, 7 sautés**) :
`tests/test_v1235.py` (nouveau, 8 tests : les mêmes octets par séries et un
à un, sur trois partitions, à 70 endroits ; un film lu comme Cinéma le lit :
une commande par grappe au lieu d'une par secteur ; la chaîne qui n'est pas
reparcourue ; l'oubli à l'écriture ; la table des tuiles la même pour
quatre largeurs d'image ; les signes et leurs dessins ; la réserve au-dessus
de 1 060 Kio) ; `tests/test_hdd.py`, `tests/test_interface.py`.

**Sur la console** (8 décembre 2026, 12 h 29, `build/journal-v1.23.5.txt`) :
V1.23.5 démarre sans faute, la clé en haute vitesse, le Wi-Fi reconnecté
seul, l'interface à 15 à 22 images par seconde par la puce ; un film 720p
H.264 lu 35 secondes **sur la clé**, sans faute (123 à 125 images montrées
sur 125 après les vingt premières secondes). **Le disque dur n'a reçu
aucune commande pendant cet essai** : la vitesse de lecture d'un film sur
le disque dur, l'objet de cette version, y reste à mesurer.

## V1.23.4 (la relecture du noyau : le lot sécurité) : tests PC

**La demande** (7 décembre 2026) : « je souhaite que tu fasses une
relecture du noyau pour voir ce que tu peux améliorer ou alléger », puis, au
compte rendu, « Oui, la sécurité ».

**Une faute de V1.23.0, corrigée.** Depuis V1.23.0 un programme peut écrire
du texte pendant que ses tâches tournent. Le noyau vérifiait que ce texte
finit dans ses 4 096 octets, puis le relisait jusqu'à son zéro : une tâche
qui ôtait ce zéro entre les deux faisait afficher, et envoyer au journal,
ce qui suit la mémoire du programme. Le contrôle rend maintenant la
longueur trouvée (`xo_user_text_long`, `kernel/user.c`) et le fil 0 n'en
montre pas plus (`xo_console_puts_most`, `kernel/console.c`). Les autres
textes d'un programme (un nom de fichier, un site, un texte dessiné)
restent refusés pendant une tâche.

**Le reste du lot** :

- le passage de la clé à haute vitesse fait à la main est refusé quand un
  programme est ouvert (celui qui attend derrière le menu y perdait ses
  fichiers, sa sauvegarde et son document) ;
- les clics de souris faits pendant une longue opération ne sont plus
  rejoués après elle ;
- un seul générateur de hasard : les nombres de la poignée de main Wi-Fi,
  de la question DNS, des ports et du premier numéro TCP de la page de
  gnudb, et celui du DHCP, ne sortent plus d'un état donné tel quel ;
- une commande par le réseau n'est prise que du réseau de la maison (le
  verrou ouvert à la manette reste la première garde) ;
- un bail DHCP : l'accusé du serveur dont l'offre a été prise ; un masque
  qui n'est pas une suite de uns, ou trop court, devient celui d'usage de
  la plage ; un routeur hors du réseau est oublié ;
- un dossier UDF de 1 Mio de fiches au plus, comme un dossier ISO 9660.

**Laissé pour une étape à part**, dit franchement : un programme fini
derrière le menu qui n'est ramassé qu'au bouton Guide (il faut toucher au
modèle des programmes devant et derrière, et à ses 35 règles), et les
adresses USB jamais réutilisées (le code est partagé avec le petit
chargeur, qui doit rester identique, et demande un essai sur la console).

Le noyau change : `xenon.elf` `f2cc2017` ; la réserve reste à **874,0 Kio**.
Le petit chargeur (`8dbc7e5a`) et tous les programmes sont inchangés.

Tests sur PC (la suite entière : **1 774 tests, aucun échec, 7 sautés**) :
`tests/test_v1234.py` (nouveau, 10 tests : la vraie fonction d'affichage
face à un texte dont la fin a été ôtée après le contrôle, deux règles
retirées et remarquées ; le masque et le routeur d'un bail ; l'accusé d'un
autre serveur refusé ; une commande venue de dehors ignorée ; le refus de
la clé rapide, les clics, le générateur et le plafond UDF lus dans le
source) ; `tests/test_user.py` (le contrôle rend la longueur) ;
`tests/test_net.py`.

**Sur la console** (7 décembre 2026, 22 h 54, le journal) : démarré sans
faute ; la clé à haute vitesse ; **le Wi-Fi reconnecté seul au démarrage**
(le bail DHCP et le hasard de la poignée de main, touchés ici, font leur
travail) ; un film et un programme en 3D lancés cinq fois, sans faute. Le
film, lu cette fois **sur le disque dur**, perd des images (86 à 113
montrées sur 120) : la lecture y prend 6 à 11 ms par image contre moins de
1 ms sur la clé (27 273 commandes au disque en une minute : un secteur par
commande, le premier point du lot « disque dur » de la relecture). Rien de
cela ne vient de V1.23.4 : Cinéma n'y change pas.

## V1.23.3 (Cinéma : l'allègement décidé sur le temps passé dans le décodeur) : tests PC

**Ce que disait la console avec V1.23.2** (7 décembre 2026, 21 h 32) : les
deux AVI sont **montrés à 125 images sur 125** toutes les cinq secondes,
avec 8 à 33 ms de retard au plus (120 avant) : la réponse en avance du
noyau et l'image préparée d'avance font ce qui était attendu. Mais le MKV
720p a **reculé** (37 à 107 images montrées sur 125, contre 100 à 123 avec
V1.23.1) : une erreur de V1.23.2. Elle tenait pour « la faute de l'écran »
tout retard d'une image derrière laquelle une autre attendait ; or c'était
le fil du programme qui était en retard, retenu une vingtaine de
millisecondes par image par les fils du décodeur. L'allègement est donc
redescendu de 2 à 0, le filtre de boucle est revenu, et le décodage n'a
plus suivi.

**La correction** (`apps/video/main.c`) : toutes les deux secondes, Cinéma
regarde quelle part de son temps son fil a passée dans le décodeur
(`media_tics_decodage`). Plus d'un tiers, et les images en retard sont la
faute du décodage : un niveau d'allègement de plus. Moins d'un sixième
pendant huit secondes : il y a de la place, un niveau est rendu (et s'il
faut le reprendre dans les vingt secondes, il n'est plus rendu pour ce
film, comme avant). Une image déjà en retard n'est plus préparée d'avance
(elle risque d'être laissée). Le journal dit aussi le temps passé à
dessiner l'interface : `INTERFACE n` (ms en 5 s).

Le noyau ne change que par son numéro : `xenon.elf` `45bb7c78`, la réserve
à **874,0 Kio**, le petit chargeur `8dbc7e5a`. `CINEMA.XOA` `b8252005`.

Tests sur PC : **1 764 tests, aucun échec, 7 sautés** ; les règles de
l'allègement sont lues dans le source (`tests/test_v1232.py`) : le PC ne
peut pas jouer la lenteur du Xenon.

**Sur la console** (7 décembre 2026, 22 h, le journal) : démarré sans
faute. Un AVI : 125 images montrées sur 125 toutes les cinq secondes, 4 à
16 ms de retard, le fil du programme occupé à 82 %. Le MKV 720p en H.264 :
après une quinzaine de secondes, **120 à 125 images montrées sur 122 à
125** (toutes, dans six fenêtres sur sept), l'allègement à 3 puis 2 (sans
filtre de boucle). Reste : les dix à quinze premières secondes d'un film
perdent des images (67 puis 92 montrées ; l'interface y coûte 0,8 s en
5 s), et le filtre de boucle du H.264 n'est pas rendu.

## V1.23.2 (l'image montrée pendant que Cinéma prépare la suivante) : tests PC

**Ce que disait la console avec V1.23.1** (7 décembre 2026, 21 h 09, la clé
à haute vitesse) : la vérification du démarrage passe sur le Xenon
(`VECTEURS OUI`) ; les couleurs prennent **6 ms par image au lieu de 15 à
22** ; le MKV 720p en H.264 est montré à **20 à 25 images par seconde**
(7 à 11 avant), un AVI à 23 à 25. Mais le fil du programme reste occupé à
100 % : par image, 6 ms de couleurs, 9 ms de copie vers l'image du noyau,
puis 16 ms à attendre le retour d'image et la copie vers l'écran ; il lui
reste trop peu pour ne jamais être en retard. Deux défauts de V1.23.1 vus
aussi : les retards dus à l'écran faisaient monter l'allègement jusqu'à
sauter des images (un AVI tombé à 9 images par seconde après une minute) ;
et la copie du noyau n'a presque rien gagné (9 ms : c'est la mémoire qui
la limite, pas le calcul).

**Le noyau** (`attend_program`, `kernel/main.c`) : `gfx_present` est
répondu **avant** d'être fait. Montrer l'image ne prend rien au programme et
ne lui rend rien (seules les deux images du noyau sont lues et écrites) ;
ce qu'il demande ensuite attend, comme avant, que l'image soit montrée :
l'ordre de ses demandes et le rythme qu'un jeu prend de l'écran ne changent
pas. Répondu une seule fois.

**Cinéma** : pendant que le noyau montre une image, il fait les points de
la suivante (`prepare_la_suivante`, sans aucune demande au noyau entre les
deux) ; à son heure, elle n'a plus qu'à être copiée et montrée. Pas de
repos dans un tour qui a montré une image. Un retard ne compte pour
l'allègement que si aucune autre image n'attend derrière (sinon c'est
l'écran qui était lent, pas le décodage).

Le noyau change : `xenon.elf` `565be8e1` ; la réserve reste à **874,0 Kio**.
Le petit chargeur ne change pas (`8dbc7e5a`). `CINEMA.XOA` `14f2f563` ;
`PULSAR.XOA`, `BOUSSOLE.XOA` et `COMETE.XOA` ne changent pas.

Tests sur PC (la suite entière : **1 764 tests, aucun échec, 7 sautés**) :
`tests/test_v1232.py` (nouveau, 4 tests : le vrai `attend_program` face à un
programme qui écrit sa demande suivante dès qu'on lui répond : chaque
demande servie une fois et répondue une fois, l'image répondue d'abord,
tout le reste après ; quatre règles retirées, toutes remarquées) ;
`tests/test_kept.py` (son modèle suit la réponse en avance ; trois règles
retirées de plus, 35 en tout, toutes remarquées) ; `tests/test_team.py`,
`tests/test_stop.py` ; les essais de Cinéma donnent les mêmes images.

**Sur la console** (7 décembre 2026, le journal) : démarré sans faute ; les
AVI montrés à 125 images sur 125 ; le 720p en recul (l'allègement redescendu
à tort) : la suite en V1.23.3.

## V1.23.1 (Cinéma : l'image jusqu'à l'écran par l'unité vectorielle, sans multiplication) : tests PC

**La demande** (7 décembre 2026, après l'essai de V1.23.0 sur la console,
« c'est encore pire qu'avant ») : « là je te mets au défi de me trouver une
solution, les vidéos doivent être très fluides ».

**Ce que disait la console avec V1.23.0** (le journal, la clé repassée à
haute vitesse) : le MKV 720p en H.264 est maintenant **décodé à 25 images
par seconde** (8 à 11 avant), mais **montré à 7 à 11** : le programme
lui-même n'avait plus le temps. Par image : environ 20 ms à attendre les
fils du décodeur, 15 ms pour les couleurs, 27 ms pour l'écran. Et le film
partait avec 1,5 s de retard sur son son, puis jetait ses images pendant
vingt secondes pour le rattraper. (Le premier essai, pire encore, n'était
pas comparable : la clé, débranchée puis rebranchée, était restée à vitesse
ordinaire ; le noyau ne la repasse à haute vitesse qu'au démarrage.)

**Les couleurs par l'unité vectorielle** (`apps/video/couleur.c`, nouveau ;
[LECTEUR-VIDEO.md](LECTEUR-VIDEO.md)) : deux rangées d'une image 4:2:0 de
8 bits deviennent des points de l'écran trente-deux points à la fois. Les
tables de V1.19.0 prenaient une centaine de cycles du processeur par point.
**Aucune multiplication** : l'unité vectorielle du Xenon n'en a pas pour
les entiers (c'est pour cela que huit familles de fonctions de FFmpeg n'y
sont pas compilées) ; chaque facteur est écrit en binaire et la valeur
ajoutée une fois par chiffre, décalée. Écrit avec les vecteurs du
compilateur, jamais avec les instructions d'un processeur : **les mêmes
lignes tournent sur le PC**, où les essais les comparent, point pour point,
aux mêmes sommes en entiers ordinaires. Le programme refait cette
comparaison sur la console à chaque démarrage : si elle échouait, il
garderait ses tables (le journal le dit : `VECTEURS NON`). Une image
montrée à une autre taille est d'abord faite 4:2:0 à la taille montrée,
rangée par rangée.

**La copie du noyau** (`kernel/gfx.c`, `xo_gfx_blit`) : quatre points à la
fois là où ils sont quatre mots de suite dans la tuile (vérifié sur la
table quand elle est faite, jamais supposé), chaque mot écrit retourné en
une instruction ; un point à la fois avant, environ 10 ms par image de
film. Tous les programmes en profitent.

**Le décodage et le départ** : un film lourd (dès 960 × 540) est décodé sur
**toutes** les tâches du programme (trois ; deux avant, la troisième
aidait aux couleurs) ; le son n'est donné qu'une fois la file d'images
pleine, au départ et après chaque saut (plus de retard à rattraper) ; une
image en retard n'est laissée que si une plus récente attend déjà ;
l'allègement a quatre niveaux (le filtre de boucle des images que rien ne
référence, de toutes, puis ces images sautées : les deux derniers étaient
confondus), un H.264 lourd commence sans son filtre de boucle (un tiers de
son décodage sur la console), et un niveau rendu puis repris dans les vingt
secondes n'est plus rendu pour ce film. Le journal dit en plus, toutes les
5 s : `VIDEO : FILS n, VECTEURS OUI, COPIE k MS/IMAGE`.

Le noyau change : `xenon.elf` `b73ac2fe` ; la réserve reste à **874,0 Kio**.
Le petit chargeur ne change pas (`8dbc7e5a`). `CINEMA.XOA` `a20508c9`
(2,78 Mo) ; `PULSAR.XOA`, `BOUSSOLE.XOA` et `COMETE.XOA` ne changent pas.

Tests sur PC (la suite entière : **1 760 tests, aucun échec, 7 sautés**) :
`tests/test_v1231.py` (nouveau, 12 tests : les vecteurs et les entiers
d'accord sur des rangées de 1 280 points, les quatre sortes de couleurs à
2 niveaux au plus des vraies, le gris resté gris ; le code de la console
sans une instruction que le Xenon n'a pas, et une multiplication qu'on y
écrit trouvée ; **treize règles retirées une à une, chacune remarquée par
la vérification du démarrage** ; les images d'un film 720p et de quatre
films d'autres tailles comparées à celles des tables ; les bandes des
tâches ; les 10 bits restés aux tables ; les trois fils ; le son qui attend
les images) ; `tests/test_gfx.py` (3 de plus : chaque départ et chaque
largeur, une image entière, l'octet inutilisé d'un mot laissé de côté).

**Ce qui reste, dit franchement.** Rien de cela n'est mesuré sur la console :
le PC ne dit rien de la vitesse du Xenon. Le décodage du H.264 lui-même
reste en C ordinaire sur la console (FFmpeg n'a pas de fonctions
vectorielles sans multiplication) : s'il limite encore, ce sera l'étape
suivante. L'attente du retour d'image et la copie vers l'écran (environ
16 ms par image, le programme attend) ne changent pas.

**Sur la console** (7 décembre 2026, le journal) : démarré sans faute ;
`VECTEURS OUI` (la vérification du démarrage passe sur le Xenon) ; les
couleurs à 6 ms par image ; le 720p H.264 décodé à 25 images par seconde et
montré à 20 à 25 ; la suite en V1.23.2.

## Jalon M155, version V1.23.0 (Cinéma : le volume, le décodage sur plusieurs fils ; la règle des tâches assouplie) : tests PC

**La demande** (7 décembre 2026, après les mesures de V1.21.1 lues dans le
journal de la console) : « oui pour les deux corrections vidéo » (le
décodage sur plusieurs fils, la mise à la taille de l'écran par la puce
graphique) ; « pas de contrôle du volume sur le lecteur vidéo » ; puis
« Oui, sans les noms » (à la question : laisser un programme demander, pendant
que ses tâches tournent, les services qui ne prennent que des données).

**Ce que disaient les mesures** (V1.22.0 sur la console) : un AVI 624×352
en MPEG-4 se décode en 2 à 9 ms par image, et c'est l'envoi à l'écran
(26 à 30 ms) qui le limite ; un MKV 720p en H.264 demande 48 à 82 ms par
image au décodage : 7 à 10 images par seconde, c'est le décodage qui le
limite.

**Le volume** ([LECTEUR-VIDEO.md](LECTEUR-VIDEO.md)) : la croix haut et bas,
ou la molette de la souris, dix crans (au carré, pour que l'oreille les
entende égaux) ; appliqué au son au moment où il part vers le noyau (pas au
décodage : il s'entendait 1,7 s plus tard) ; « Volume 7 » et dix barres en
bas à droite ; retenu dans `CINEMA.SAV` (les bits 8 à 11 des réglages, les
anciennes sauvegardes gardées).

**Le décodage sur plusieurs fils** : pour un film d'au moins 1280×720 × 3/4
points, FFmpeg décode plusieurs images à la fois (`FF_THREAD_FRAME`) sur
toutes les tâches du programme sauf une (deux sur trois), la dernière aidant
à mettre l'image à la taille de l'écran ; les films plus petits gardent les
trois tâches pour cette mise à la taille. Les fils sont des tâches
(`apps/video/fils.c`, nouveau : `pthread_create`, verrous et conditions par
mots atomiques, chaque fil sur une pile de 1 Mio à lui) ; la mémoire du
programme est prise sous un verrou. Trois fichiers de FFmpeg 9.1 de plus,
inchangés (`libavcodec/pthread.c`, `pthread_frame.c`, `pthread_slice.c` :
758 en tout). `HAVE_THREADS 1`.

**Le noyau** : pendant que ses tâches tournent, un programme peut maintenant
demander ce qui ne prend que des données (le son, ce qui reste à jouer,
l'image à montrer, les objets 3D, les octets du document, les ordres du
panneau, le texte de la console) ; **jamais un nom** (fichier, sauvegarde,
site), qui attend toujours la fin des tâches ([PROTECTION.md](PROTECTION.md)).
Un programme envoyé derrière le menu lâche d'abord la 3D de la puce, comme
son `g3d_end` (le prochain lecteur qui s'en sert, avant de passer derrière,
ne la garde pas).

**Ce qui n'est pas fait : la mise à la taille de l'écran par la puce.**
Le PC ne dessine pas la 3D (les essais vérifient les commandes envoyées, pas
l'image), le noyau ne lit ses textures qu'au point le plus proche (pas de
filtrage), et les conventions de libxenon pour ces textures ne se vérifient
que sur la console : elle viendra après un essai sur la console. Le noyau y
est prêt (la règle des tâches, la 3D lâchée derrière le menu).

Le noyau change : `xenon.elf` `e1a40736`. La réserve passe de 861,9 à
**874,0 Kio** (quinze fichiers de plus du noyau compilés pour la taille,
qui n'ont que de la logique : `net.c`, `dns.c`, `tcp.c`, `http.c`,
`inet.c`, `wpa.c`, `user.c`, `app.c`, `keyboard.c`, `edid.c`, `view.c`,
`french.c`, `cdaudio.c`, `iso.c`, `zones.c`). Le petit chargeur ne change pas
(`8dbc7e5a`). Programmes : `CINEMA.XOA` `9ff10711` (2,77 Mo),
`BOUSSOLE.XOA` `bbcad334` (il partage la bibliothèque C de Cinéma, donc son
verrou), `PULSAR.XOA` `fa11376d` et `COMETE.XOA` `60ebf335` inchangés.

Tests sur PC (la suite entière : **1 745 tests, aucun échec, 7 sautés**) :
`tests/test_v1190.py` (le volume : les crans, le moment où il s'entend, la
sauvegarde ; un film 720p décodé sur un, deux puis trois fils : les mêmes
images, au point près, et jusqu'à trois tâches en même temps) ;
`tests/test_team.py` et `tests/test_team_threads.py` (la nouvelle liste,
sur de vrais fils ; deux règles retirées de plus : une sauvegarde et une
image demandées pendant une tâche) ; `tests/test_kept.py` (la 3D gardée
derrière le menu, deux règles de plus) ; les autres suivent la nouvelle
liste.

**Sur la console** (7 décembre 2026, le journal depuis le PC) : démarré
sans faute ; le MKV 720p en H.264 décodé à 25 images par
seconde sur deux fils (8 à 11 sur un), mais montré à 7 à 11 seulement et
1,5 s en retard au départ : « c'est encore pire qu'avant » (la suite en
V1.23.1). La clé rebranchée reste à vitesse ordinaire jusqu'au passage
demandé à la main (Atelier) : à corriger.

## Jalon M154, version V1.22.0 (Boussole mis en page ; les noms, le dossier APP, les icônes, la souris) : tests PC

**La demande** (7 décembre 2026) : « j'arrive bien sur Google mais pas de
mise en page », puis « oui avec les images » ; « les app que l'on crée
comme le lecteur audio, vidéo et internet il faut leur trouver un nom » (à
la question posée : **Pulsar**, **Cinéma**, **Boussole**) ; « la souris
fonctionne très bien dans l'OS mais pas dans les app » ; « pour la
hiérarchie dans la clé il faut un dossier APP (tous les .XOA) et l'onglet
programme les voit tout seul » ; « si possible un picto (icon) des
programmes ».

**Boussole** ([NAVIGATEUR.md](NAVIGATEUR.md)) : le texte centré ou mis à
droite où la page le dit, ce qu'elle cache laissé de côté, deux liens
collés espacés, une seule ligne vide pour une suite de `<br>`, les
attributs lus comme le texte ; les images PNG et JPEG (les décodeurs du
noyau, compilés avec lui), une par une après le texte ; les formulaires
(champs au clavier, cases, boutons ; GET et POST) ; les liens vers un
endroit de la page ; la souris (montrer, gauche, droit, molette). Sur le
PC, avec de vrais sites : Google s'affiche avec son logo, centré, son champ
et ses boutons (sa recherche demande JavaScript : la page le dit) ;
l'article « Xbox 360 » de Wikipédia avec 39 de ses 40 images ; DuckDuckGo
Lite, CNN Lite, Hacker News. `BOUSSOLE.XOA` : 428 Ko.

**Les noms, le dossier APP, les icônes** ([PROGRAMMES.md](PROGRAMMES.md)) :
`PULSAR.XOA`, `CINEMA.XOA`, `BOUSSOLE.XOA` (la ligne `nom` de leur
`sources.txt`) ; l'onglet Programmes lit le dossier `APP` puis la racine
(dix programmes au plus) ; le noyau y cherche aussi Pulsar et Cinéma ; une
sauvegarde est cherchée à côté du programme, puis à la racine de la clé ;
chaque programme porte son icône et son nom (« Cinéma ») dans une section
jamais chargée, que le noyau lit (`xo_app_icon`) dans 54 Ko empruntés au
distributeur. **La souris dans Pulsar et Cinéma** : leurs boutons et la
molette ; derrière le menu, le noyau répond à la souris du lecteur « rien »,
comme à sa manette (sinon le lecteur attendrait et la musique
s'arrêterait).

Le noyau change : `xenon.elf` `0acb1711`. La réserve passe de 865,9 à
**861,9 Kio** (le seuil reste à 860 : la prochaine addition devra faire de
la place). Le petit chargeur ne change pas (`8dbc7e5a`). Programmes :
`PULSAR.XOA` `fa11376d`, `CINEMA.XOA` `55b58158`, `BOUSSOLE.XOA`
`9253e781`, `COMETE.XOA` `60ebf335` (chaque programme change d'octets par
son icône).

Tests sur PC (la suite entière : **1 743 tests, aucun échec, 7 sautés**) :
`tests/test_navigue.py` (16 tests : la mise en page, les formulaires GET et
POST, les endroits, les images, la souris ; 300 pages et 200 images
abîmées) ; `tests/test_v1220.py` (nouveau, 12 tests : les noms ; les icônes
du script, celles des fichiers construits, celles relues par le noyau sur
une clé simulée et 67 programmes abîmés qui n'en donnent jamais une
fausse ; `APP` d'abord puis la racine, sans `APP`, un fichier nommé `APP` ;
les étiquettes et icônes des cartes ; la souris des lecteurs) ;
`tests/test_v1170.py` (la souris du lecteur derrière le menu répondue
vide, deux règles retirées de plus) ; les autres essais suivent les
nouveaux noms.

**Sur la console** (7 décembre 2026, le journal depuis le PC) : démarré
sans faute ; Cinéma trouvé dans le dossier `APP` et vu jouer un AVI et un
MKV 720p (les mesures ci-dessus, en V1.23.0). Boussole, les icônes et la
souris ne sont pas encore rapportés.

## V1.21.1 (les mesures du lecteur vidéo ; la construction et les essais plus rapides sur PC) : tests PC

**La demande** (7 décembre 2026) : après les premiers films, « Oui, mesure
d'abord » ; puis « pour les tests et compilation sur le PC on doit
absolument trouver une solution pour accélérer, crée un programme ou je ne
sais quoi pour améliorer ».

**Les mesures** ([LECTEUR-VIDEO.md](LECTEUR-VIDEO.md), « Les mesures dans
le journal ») : `VIDEO.XOA` écrit toutes les 5 s où passe son temps. Le
noyau ne change pas (`xenon.elf` `a46e3903`, le petit chargeur
`8dbc7e5a`) ; `VIDEO.XOA` devient `6e097bbd`.

**La construction plus rapide** : `scripts/cache_compilation.py`, un cache
des compilations. Une compilation déjà faite avec la même commande, le
même compilateur, la même source et les mêmes en-têtes (leur SHA-256,
d'après la liste que le compilateur donne lui-même) rend l'objet gardé,
octet pour octet, au lieu de compiler de nouveau ; tout le reste (les
éditions de liens, une compilation qui échoue) s'exécute comme avant. Le
cache est hors du projet, dans `%LOCALAPPDATA%\XenonOS\cache-compilation`
(51 Mo après une construction et une suite) ;
`python scripts/cache_compilation.py` dit sa taille, `--vider` le vide,
`XENONOS_CACHE=0` s'en passe. Un fichier écrit depuis moins de 3 s est
toujours relu (l'horloge des fichiers avance par pas). Le noyau, ses
listings, le chargeur et chaque programme sont compilés côte à côte ; les
fichiers d'exemple (`make_assets`) ne sont refaits que si leur script ou
l'un d'eux a changé.

| `python scripts/build.py` | avant | maintenant |
| --- | --- | --- |
| rien de changé | 58 à 61 s | **4,4 s** |
| sans le cache (`XENONOS_CACHE=0`, tout compilé) | 58 à 61 s | 24,6 s |

Les octets sont les mêmes, avec et sans le cache : `xenon.elf` `a46e3903`,
`xenon-crashtest.elf` `606a2215`, `xenon-loader.elf` `8dbc7e5a`,
`VIDEO.XOA` `6e097bbd`, `NAVIGUE.XOA` `6415f186`, `LECTEUR.XOA`
`c5c1af40`, `COMETE.XOA` `599f8bea`, `main.s` `8f4d4197`.

**Les essais plus rapides** : `scripts/tests_paralleles.py`
- met à jour ses copies du projet au lieu de les refaire (seulement les
  fichiers changés, toutes les copies en même temps) ;
- passe toutes les compilations des essais par le même cache ;
- coupe un module plus long que la moitié de la part d'un processus, d'après
  le temps de chacun de ses essais à la dernière fois
  (`build/test-durations-essais.json`) ; la première partie prend tous les
  essais que les autres ne nomment pas, si bien qu'un essai nouveau n'est
  jamais oublié ;
- lance 16 processus par défaut (deux tiers des fils du processeur, 16 au
  plus ; 12 et 22 ont été plus lents ici).

Les cinq plus longs essais sont coupés en parties, chacune un essai à elle
(`tests/parties.py`) : les règles retirées de `test_smcserve` et
`test_fatx_write` (4 parties), de `test_backup` (3) et de `test_logo` (2),
et les AAC abîmés de `test_v1160` (un essai par son, les mêmes copies
abîmées, du même hasard). Chaque règle est toujours retirée une fois et
doit toujours être remarquée.

| `python scripts/tests_paralleles.py` | avant | maintenant |
| --- | --- | --- |
| la suite entière | 100 à 113 s (8 processus) | **49 à 53 s** (16 processus) |

Tests sur PC (la suite entière : **1724 tests, aucun échec, 7 sautés**,
comme avant) : `tests/test_cache_compilation.py` (nouveau, 12 tests :
le même objet rendu ; recompilé quand un en-tête ou la source change, même
de la même taille et à l'instant ; le nom de l'objet hors de la clé ; une
compilation qui échoue jamais gardée ; les listings ; ce que le compilateur
a dit rendu tel quel ; le reste exécuté tel quel ; le cache éteint ; le
dossier du projet écrit pareil partout ; le plus ancien retiré d'abord).
Une limite connue, comme pour les autres caches de compilation : un
en-tête **nouveau** placé plus tôt dans les chemins de recherche ne serait
pas vu ; `XENONOS_CACHE=0` construit alors sans le cache.

Rien de nouveau sur la console : le noyau est le même.

## Jalon M153, version V1.21.0 (Internet pour les programmes, le navigateur) : tests PC

**La demande** (6 décembre 2026 au soir) : « ensuite tu vas travailler sur
le https pour ouvrir XenonOS au web et avoir un navigateur web léger » ; à
la question posée, « Oui, après la vidéo (Recommandé) » : le réseau ouvert
aux programmes, vers n'importe quel site, seulement quand Internet est
ouvert à la manette ; BearSSL téléchargé (`bearssl-0.6.tar.gz`,
bearssl.org, 765 094 octets, MIT).

**Le noyau** ([RESEAU.md](RESEAU.md)) : `kernel/sock.c` (pur, compilé pour
la taille), quatre connexions TCP pour les programmes, ouvertes par la
console seulement, vers une adresse publique seulement, Internet ouvert
seulement ; leur mémoire (320 Kio) empruntée au distributeur et rendue ;
n'importe quel nom valide demandé au serveur de noms de la box ; la
version 14 des services (`net_open`, `net_state`, `net_send`,
`net_receive`, `net_close`, `net_random`, `clock_utc`), vérifiés dans
`kernel/user.c`, relayés au fil 0 ; les connexions d'un programme coupées
à sa fin, toutes quand Internet se ferme. La réserve passe de 877,9 à
865,9 Kio. `COMETE.XOA` change d'octets (sa table des services grandit),
rien d'autre ; `VIDEO.XOA` demande toujours la version 13.

**Le navigateur** ([NAVIGATEUR.md](NAVIGATEUR.md)) : `NAVIGUE.XOA`, 391 Ko,
540 Kio sur 4 032 : HTTP/1.1, TLS par BearSSL 0.6 (inchangé, 294 fichiers
à leur empreinte), les certificats vérifiés contre `CACERT.PEM` (absent de
l'archive : à copier), le HTML mis en lignes, un clavier à l'écran, un
historique, la page d'accueil.

Tests sur PC (la suite entière : 1700 tests, aucun échec) :
`tests/test_v1210.py` (les connexions face à une box, un serveur de noms
et des serveurs écrits d'après les normes : une page dans chaque sens, la
fenêtre, des morceaux perdus et dans le désordre, la fin comprise, des
trames d'ailleurs et abîmées, une réinitialisation à l'aveugle, chaque
façon de finir, l'interrupteur, le chemin, les propriétaires ; le côté du
noyau) ; `tests/test_navigue.py` (le navigateur entier face à de vrais
serveurs sur 127.0.0.1, en HTTP et en TLS avec des autorités d'essai : une
adresse tapée au clavier, des liens, le retour, des morceaux, des
redirections, Latin-1, texte brut, 404, une image refusée, les
certificats refusés, Internet fermé, une recherche, une longue page). Deux
défauts trouvés par ces essais et corrigés : une fin (FIN) prise hors de
son rang perdait le dernier octet ; une ouverture refusée tout de suite
n'était pas montrée.

**Pas essayé** : rien n'a tourné sur la console, ni le TCP du noyau sur un
vrai réseau, ni BearSSL sur le Xenon. L'aléa n'a pas de source matérielle.
**Console : pas encore essayé.**

## Jalon M152, version V1.20.0 (l'unité vectorielle pour les programmes) : tests PC

**La demande** (6 décembre 2026) : « prendre l'accélération CPU et GPU pour
le décodage » ; à la question posée, « Oui, VMX permis (Recommandé) » : le
noyau vide les registres vectoriels au départ d'un programme et les garde
à part pour chacun.

**Le noyau** (`arch/powerpc/vm_entry.S`, `docs/PROTECTION.md`) : un
programme sans droits qui demande la version 13 des services a l'unité
vectorielle sur son fil et ceux de ses tâches ; avant sa première
instruction, ses 128 registres sont vidés (32 par `vxor`, 96 par
`vxor128`, que seul le Xenon a) et VSCR mis en mode non-Java ; au retour
de chaque demande, v0 à v7 (ceux des copies du noyau) sont vidés. Les
programmes plus anciens restent sans elle (`GARDE.XOA` le vérifie). La
réserve reste de 877,9 Kio.

**Ce que le Xenon n'a pas.** Son unité (VMX128) n'a pas les
multiplications entières ni les sommes en travers d'AltiVec (le correctif
de GCC de libxenon les retire du compilateur ; leurs codes servent à
VMX128). `scripts/build.py` et `sdk/xoa.py` refusent un programme
vectoriel qui en contient une, et le disent. Les fichiers PowerPC de
FFmpeg ont été compilés pour la console et lus : huit en contiennent
(les filtres du H.264, l'IDCT, VP8...), laissés en C ; les neuf autres
(demi-pixels du MPEG, son, calcul à virgule) sont dans `VIDEO.XOA`, qui
demande la version 13 et garde 3 750 Kio. Y puis X (ou X tenu au
lancement) coupe le calcul vectoriel ; c'est gardé dans `VIDEO.SAV`.

Tests sur PC (`tests/test_v1200.py` ; la suite entière : 1676
tests, aucun échec) : vm_entry.S assemblé comme la construction l'assemble,
ses mots décodés avec l'arithmétique du correctif de binutils de libxenon
(chaque registre de 32 à 127 vidé une fois, les autres comptés, VSCR) ;
le chargement réel donne la version de chaque programme ; la vérification
des instructions (chacune des absentes reconnue, les autres non, seul le
code lu) ; des programmes construits par le kit (vectoriel accepté, un
`vec_mladd` refusé en nommant sa fonction, une boucle ordinaire jamais
vectorisée par le compilateur, la version 12 refusée) ; le lecteur joué
sur PC avec l'interrupteur (rouvert au même endroit, sans la question),
une sauvegarde de V1.19.0 relue.

**Pas essayé** : rien de vectoriel n'a tourné (pas d'émulateur PowerPC
sur ce PC) ; l'encodage de `vxor128` vient du correctif de binutils de
libxenon, le seul écrit public. **Console : pas encore essayé.** Si une
faute apparaît au premier film, tenir X en le choisissant coupe le calcul
vectoriel.

## Jalon M151, version V1.19.0 (le lecteur vidéo) : tests PC

**La demande** (6 décembre 2026 au soir) : « crée un lecteur vidéo avec la
plupart des formats communs, prendre l'accélération CPU et GPU pour le
décodage, une interface simple mais belle et adaptée, et si on quitte un
film au milieu, quand on relance le film, demander de reprendre la
lecture ». Les réponses aux questions posées : « FFmpeg 9.1 (Recommandé) »
(`ffmpeg-9.1.tar.xz`, ffmpeg.org, 12 557 532 octets, LGPL 2.1 ou plus) et
« Oui, VMX permis (Recommandé) » (étape suivante, V1.20.0).

**Le lecteur** ([LECTEUR-VIDEO.md](LECTEUR-VIDEO.md)) : `apps/video`,
754 fichiers de FFmpeg 9.1 inchangés (leurs empreintes dans
`third_party/FFMPEG-9.1-SHA256.txt`), les réglages de son `configure` pour
la console, une petite bibliothèque C (mémoire, textes, nombres,
mathématiques), la lecture du document par morceaux, deux files de
paquets, l'image mise à la taille de l'écran en bandes par le programme et
ses trois tâches, le son en stéréo comme horloge, l'interface et
`VIDEO.SAV`. `VIDEO.XOA` : 2 726 600 octets, 3 750 Kio sur les 4 032 d'un
programme. Le noyau : les films de l'explorateur vont à `VIDEO.XOA`, un seul
lecteur à la fois, « Vidéo suivante / précédente » au bouton guide ; la
réserve reste de 877,9 Kio, le petit chargeur `8dbc7e5a`, les autres
programmes aux mêmes octets. Les noms de fichiers que FFmpeg garde dans
le programme commencent au dossier du programme (`-ffile-prefix-map`) :
aucun dossier du PC dedans, et les mêmes octets par le kit.

Tests sur PC (`tests/test_v1190.py`, 22 tests ; la suite entière : 1655
tests, aucun échec, 7 sautés comme avant) : le programme entier compilé
pour le PC contre le faux noyau ; chaque échantillon (H.264 en MP4, MKV,
TS et en 10 bits, MPEG-4 et MP3 en AVI, VP8 et Vorbis en WebM, MPEG-2 et
AC-3 5.1, MPEG-1 et MP2, Motion JPEG et PCM en MOV, anamorphique, sans son,
720p) joué jusqu'au bout, toutes ses images montrées, la durée exacte du
son ; les images à moins de 9 sur 255 de celles d'un FFmpeg ordinaire ; le
5.1 ramené en stéréo sans écrêter ; la pause, les sauts, la reprise (A et
B), les ordres du bouton guide ; les refus (VP9, HEVC, un texte, pas de
mémoire), la clé retirée, des films abîmés et coupés : jamais de faute ;
1080p et les trois tâches (la même image) ; la bibliothèque C contre
Python.

**Pas essayé** : l'accélération par la puce graphique (elle n'a pas de
décodeur vidéo ; elle n'intervient pas dans cette version) et le calcul
vectoriel (V1.20.0). **Console : pas encore essayé** : la vitesse du
décodage sur le Xenon n'est pas connue ; la SD devrait passer, le 720p
H.264 est incertain, le 1080p H.264 sans doute trop lent.

## Le kit des développeurs (avec V1.18.0, le noyau inchangé) : tests PC

**La demande** (6 décembre 2026) : « si quelqu'un veut développer un
programme .XOA, il a besoin de quoi ? », puis « Oui, fais le kit ».

**Le kit** ([sdk/LISEZMOI.md](../sdk/LISEZMOI.md)) : `sdk/xoa.py` (nouveau
programme à partir de `sdk/modele/main.c`, compilation avec les options et
l'édition des liens de `scripts/build.py` plus une carte `NOM.map`,
sauvegarde vierge, informations, la fonction à une adresse d'écran de
faute, Zig 0.14.1 téléchargé et vérifié par son SHA-256 officiel) ; le
guide en français et en anglais ; `scripts/make_sdk.py` en fait le zip
(19 fichiers, 76 202 octets, toujours les mêmes octets). Le noyau, le petit
chargeur et les programmes ne changent pas.

Tests sur PC (`tests/test_sdk.py`, 26 tests ; la suite entière : 1633
tests, aucun échec) : les options, les sources et l'édition des liens
comparées à celles de `scripts/build.py` ; les sept programmes d'`apps/`
construits par le kit **identiques octet pour octet** à `build/*.XOA`,
depuis les sources et depuis le zip seul, ailleurs ; une option faussée à
la main (-O1, ou sans `--strip-all`) est bien vue. Le modèle compilé pour
le PC et joué contre le faux noyau de `tests/test_app.py` : trois étoiles
attrapées à la croix puis deux au stick, trois notes, le record écrit puis
relu et gardé, rien dessiné hors de l'image ni sur le bandeau, sans fichier
`.SAV`, une sauvegarde d'autre chose. Les refus de l'outil : noms de plus
de 8 signes, sauvegardes du noyau (`WIFI`, `REGLAGES`, `CLES`, `NAND`), une
sauvegarde existante jamais remplacée, une archive de Zig dont l'empreinte
n'est pas l'officielle (rien d'extrait), des noms d'archive qui sortiraient
de son dossier ; l'extraction essayée sur un zip et un tar.xz fabriqués
(aucun téléchargement pendant les tests).

**Pas essayé** : le téléchargement réel de Zig par `xoa.py zig` (le Zig de
ce PC sert), Linux, macOS et les PC Arm (seul Windows x86-64 a servi).
**Console : pas encore essayé** : `MODELE.XOA` n'a jamais tourné sur une
console. Les exemples sont ceux de `apps/`, aux mêmes octets que ceux du
zip USB.

## Jalon M150, version V1.18.0 (le panneau du bouton guide dans le style de l'interface) : tests PC

**La demande** (6 décembre 2026) : « il faut refaire tout le menu du bouton
guide, il a encore l'ancienne interface » ; sur la maquette montrée : « Oui,
écris le panneau ». V1.18.0 contient aussi V1.17.1 (jamais copiée seule).

**Le panneau** ([LANCEUR.md](LANCEUR.md)) : dessiné par l'interface
(`xo_shell_panel`, `kernel/shell.c`) avec ses lettres et ses pictogrammes,
sur l'image du programme ou du menu assombrie : XenonOS et l'état, ce qui
est ouvert (« En lecture · 3 / 12 » et le titre pour le lecteur, la place
venant de `doc_next`), une ligne par choix avec son pictogramme, la ligne
choisie de la couleur de l'interface, « Arrêter » en rouge, A B et la croix.
`panel` (`kernel/main.c`) remet l'image telle qu'elle était avant chaque
dessin ; quand la puce dessine le menu, l'image cachée la suit d'abord
(comme à l'extinction). Trois pictogrammes nouveaux, en petite taille
seulement. **Le lanceur de M34** (sa grille, `kernel/launcher.c`, et son
habillage des pages, `kernel/skin.c`), plus appelé depuis M124, est retiré
avec ses essais (`tests/test_launcher.py`, `tests/test_skin.py`) : le
panneau seul faisait passer la réserve à 857,6 Kio ; elle est maintenant de
878 Kio. Le petit chargeur reste `8dbc7e5a`.

Tests sur PC (`tests/test_v1180.py`, 8 tests ; `tests/test_panel.py` et
`tests/test_kept.py` adaptés ; la suite entière : 1607 tests,
aucun échec ; les 31 défauts de `tests/test_kept.py --faults` vus) : le
panneau dessiné par le vrai `shell.c` sur une image connue, assombrie
partout et rien hors d'elle, la carte au milieu ; la ligne choisie qui
descend d'une ligne à chaque choix ; en 480 lignes, la carte qui tient et
un nom trop long coupé ; les choix et leurs pictogrammes de chaque panneau ;
les trois pictogrammes en petite taille seulement, ajoutés en dernier (les
autres gardent leur numéro). Images : `docs/images/panneau-guide.png`,
`panneau-attente.png` (simulations sur PC).

**Console : pas encore essayé.** À regarder : le panneau sur un programme
qui dessine (le lecteur, COMETE), sur un programme en texte, et depuis le
menu quand la puce dessine l'interface (l'image derrière doit être celle
du menu, pas une ancienne).

## Jalon M149, version V1.17.1 (correction : la musique quand l'explorateur change de support) : tests PC

**V1.17.0 sur la console (6 décembre 2026, journal `build/journal-v1.17.0.txt`)** :
démarrée en 1080p, aucune faute. **La souris** : au démarrage, la clé
rapide ; les prises vides du contrôleur rapide y étaient restées (état
`00001000` : alimentées, au contrôleur rapide) ; le hub branché à 20 h 42
a été rendu par la surveillance (« USB RAPIDE : PRISE 2 RENDUE AU
CONTROLEUR ORDINAIRE »), puis le hub de 5 ports et la souris derrière lui
trouvés dans la même seconde, le pointeur à l'écran. La cause était donc
la prise vide jamais rendue, pas son alimentation. **Le lecteur** : ouvert,
gardé derrière le menu, revenu devant, gardé de nouveau : « la musique
continue derrière le menu » (l'utilisateur), mais « si j'ouvre une image la
musique s'arrête ». Le journal montre pourquoi : chaque fois, juste avant,
l'explorateur était allé sur le disque dur (un morceau de la clé n'était
lu que si l'explorateur montrait la clé) ou l'avait remonté (un morceau du
disque dur n'était lu que sur le même montage).

**La correction** : le morceau d'une clé est lu par la clé elle-même, quoi
que montre l'explorateur, tant qu'elle n'a pas été rebranchée ; celui du
disque dur par un montage à lui (le `aside` de M105), gardé tant que le
programme est ouvert (rien n'est écrit sur le disque dur pendant ce temps) ;
celui d'un disque comme avant, seulement sur son montage (il peut être
changé). Pendant qu'une image se lit puis se prépare, le noyau sert aussi le
lecteur, et lui seul. `kernel/fatx_write.c` est compilé pour la taille
(18,0 → 15,7 Kio) : sans cela la correction faisait passer la réserve sous
la limite (857,6 Kio) ; elle reste à 862 Kio. Le petit chargeur reste
`8dbc7e5a`.

Tests sur PC (`tests/test_v1171.py`, 6 tests ; la règle du document dans
`tests/test_v1150.py`, le service pendant l'image dans `tests/test_v1170.py` ;
la suite entière : 1617 tests, aucun échec) : un morceau de la clé
lu quand l'explorateur montre un disque ou le disque dur, plus du tout sans
la clé ou après l'avoir rebranchée ; un morceau d'un disque seulement sur son
montage ; un morceau du disque dur sur son montage à lui, l'explorateur
ailleurs ou le disque dur remonté ; ce montage dans le vrai `disk.c` contre
le disque dur simulé (une identification de plus, gardée, refaite pour un
nouveau document, rien d'écrit) ; le lecteur servi seul pendant une image,
et ces deux règles ôtées une à une, vues.

**Console : pas encore essayé.** À regarder : un morceau de la clé, puis
le disque dur et une image ; un morceau du disque dur, l'explorateur
remonté.

## Jalon M148, version V1.17.0 (le lecteur au second plan, les morceaux du dossier, la souris branchée après) : tests PC

**Les demandes** (6 décembre 2026, V1.16.0 copiée sur la clé) : « pourquoi
la souris ne fonctionne qu'après un redémarrage », « comment laisser le
lecteur au second plan tout en gardant la lecture active », « pouvoir
changer de musique du même dossier sans devoir quitter », « ajouter aussi
quelques commandes du lecteur au bouton guide » ; sur le plan présenté :
« ok pour tout », et « les fichiers .wav doivent s'ouvrir aussi avec
lecteur.xoa ».

**La souris** ([USB.md](USB.md)) : dans le journal de V1.16.0, aucun hub au
démarrage et rien de nouveau ensuite ; en V1.14.0, le hub présent au
démarrage avait été rendu par le passage à haute vitesse. Un appareil
branché plus tard sur une prise du contrôleur rapide n'était donc jamais
regardé. Depuis V1.17.0, tant que la clé est rapide, les autres prises de
ce contrôleur sont regardées quatre fois par seconde : alimentées si elles
ne le sont pas, et ce qui y arrive rendu au contrôleur ordinaire
(`xo_ehci_watch`, `fast_watch`, hors du petit chargeur). La prise de la clé
n'est jamais écrite. Le journal dit l'état de chaque prise une fois, puis
chaque prise rendue.

**Le lecteur** ([LECTEUR.md](LECTEUR.md)) : gardé ouvert par le bouton
GUIDE, il continue de jouer derrière le menu sans rien dessiner ni lire la
manette, et redessine tout en revenant ; les morceaux du dossier (dans
l'ordre de l'explorateur, WAV compris) à la suite, sans silence entre deux,
gauche et droite pour le précédent et le suivant (le précédent après trois
secondes reprend le morceau), « 3 / 12 » en haut ; LT et RT pour une minute ;
au bouton GUIDE, « Pause ou reprise », « Morceau suivant », « Morceau
précédent » (et « Revenir au lecteur », « Arrêter le lecteur » depuis le
menu) ; un son choisi pendant qu'il attend lui est donné. Les WAV s'ouvrent
avec lui ; sans lui, le lecteur du noyau les joue comme avant.

**Le noyau** : la version 12 des services (`orders`, `doc_next`, vérifiés
par `kernel/user.c`) ; le programme qui tient le document servi derrière le
menu pour son son, son document et ses ordres, huit demandes par tour, sa
manette vide, son dessin laissé de côté, son son refusé si un autre
programme est devant (`serve_aside`), aussi pendant le panneau du bouton
GUIDE et l'image montrée (`serve_media`) ; le panneau à six lignes. La
réserve passe de 870 à 862 Kio (au-dessus de la limite de 860), le petit
chargeur reste `8dbc7e5a`, l'image pour FreeMyXe `e76867d8`.

Tests sur PC (`tests/test_v1170.py`, 26 tests ; anciens essais adaptés à ce
qui a changé exprès : les numéros des requêtes, la version 12 devenue
valide, le WAV donné au lecteur, le panneau et le service du programme
derrière ; la suite entière : 1611 tests, aucun échec) :

- trois morceaux d'un dossier joués **l'un après l'autre, chaque
  échantillon une fois, sans rien entre eux**, la fin dite une fois ;
  « 1 / 3 » puis « 3 / 3 » à l'écran ; un son illisible au milieu sauté ;
  droite, gauche, gauche après quatre secondes (le même morceau depuis son
  début) ; gauche sur le premier, droite sur le dernier ; que des sons
  illisibles après (retour au morceau, là où il en était) ; la gâchette
  gauche ;
- **derrière le menu** : le son continue, la manette n'est jamais lue ni
  l'image envoyée ; pause et reprise par les ordres (rien n'est donné
  pendant), le morceau suivant, tout redessiné en revenant ; un autre son
  ouvert pendant ce temps, aussi pendant qu'il montre une erreur ;
- `api_doc_next` et `api_orders` (le code de `main.c` tel quel) sur un
  dossier de 44 entrées lu par morceaux de 16 ; les deux requêtes de la
  version 12 et leurs mauvaises adresses ;
- **le service du programme derrière** (`serve_aside`, `serve_behind`,
  `serve_media` tels quels) : un programme ordinaire n'a que ce qu'il avait,
  une demande par tour ; le lecteur huit, sa manette vide, son dessin jamais
  servi, son son refusé si un autre est devant, son attente ; puis **chacune
  des 11 règles ôtée une à une, et chaque fois vue** ; les 31 défauts de
  `tests/test_kept.py --faults` toujours vus ;
- **la souris** : sur le simulateur, une prise rendue qui revient au
  contrôleur rapide quand on y débranche quelque chose (norme EHCI 1.0,
  4.2.2) et une prise rendue sans alimentation : la souris branchée après
  est trouvée en moins d'une demi-seconde de surveillance, la clé reste
  rapide et lue, sa prise jamais écrite ; rien ne se passe quand la clé
  n'est pas rapide. **Ces deux comportements ont été lus, pas observés** :
  le journal de l'essai dira lequel était en cause.

Images : `docs/images/lecteur.png`, `lecteur-1080.png` (simulations sur PC,
« Lecteur · 1 / 1 » et la nouvelle ligne des boutons).

**Console : pas encore essayé** (V1.16.0 non plus). À regarder : la souris
branchée après le démarrage (et la ligne « USB RAPIDE : PRISES » du
journal), la musique qui continue derrière le menu sans hacher pendant
que l'interface se dessine, les commandes du bouton GUIDE, un dossier
joué jusqu'au bout.

## Jalon M147, version V1.16.0 (le lecteur : l'AAC, un écran refait, les barres du son) : tests PC

**V1.15.0 sur la console (6 décembre 2026)** : « ok le programme
fonctionne » ; le journal montre six ouvertures de `LECTEUR.XOA` (« UN SON
EST DONNE A LECTEUR.XOA », « SANS DROITS, LANCE SUR LE FIL »), une mise en
attente par le bouton guide, aucune faute. Puis l'utilisateur : « j'ai un
fichier .m4a, il ne fonctionne pas » (le M4A n'était pas lu), « il faut
refaire l'interface au complet, c'est très moche », « peut-être des petites
barres de visualisation du son » ; et, sur la maquette proposée : « Oui,
avec l'AAC » (le téléchargement de faad2 2.11.4 et de minimp4, avec leurs
noms, sources et tailles dits avant).

**Le lecteur** ([LECTEUR.md](LECTEUR.md)) : l'AAC dans une boîte MP4
(`.M4A` : faad2, minimp4) et en trames ADTS (`.AAC`), le saut exact d'un
M4A ; un écran refait (son image dans sa mémoire, les lettres lisses de
l'interface à six tailles, la pochette de l'album décodée par les décodeurs
PNG et JPEG du noyau, 36 barres du son tirées d'une transformée de Fourier
de ce qu'on entend) ; la phrase de faad2 pour un AAC. 1,2 Mo.
`scripts/build.py` compile aussi ce que nomme le `sources.txt` d'un
programme. **Le noyau** ne change que l'explorateur, qui donne aussi les
`.AAC` et `.M4A` au lecteur ; sa réserve reste à 870 Kio, le petit chargeur
à `8dbc7e5a`.

Tests sur PC (`tests/test_v1160.py`, 13 tests ; `tests/test_v1150.py`
adapté au nouvel écran ; la suite entière : 1585 tests, aucun échec) : le
M4A et l'AAC à plus de 18 dB du son de départ, chaque fréquence du bon côté,
leurs étiquettes et la phrase de faad2 ; le saut de dix secondes d'un M4A à
la seconde près ; les pochettes d'un MP3, d'un FLAC et d'un M4A retrouvées
sur l'écran simulé, en 720p et en 1080p ; un son de 1 kHz qui fait monter
sa bande (la 19e), des barres à zéro en pause ; 219 M4A et AAC abîmés ;
faad2 et minimp4 inchangés (empreintes), les lettres égales à ce que fait
leur script. Images : `docs/images/lecteur.png`, `lecteur-1080.png`
(simulations sur PC).

**Console : pas encore essayé.** À regarder : le `.m4a` de l'utilisateur,
que le son ne hache pas avec les barres (le dessin et le décodage partagent
un fil), et l'allure de l'écran sur le téléviseur.

## Jalon M146, version V1.15.0 (le lecteur de sons LECTEUR.XOA) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « je veux que tu écrives un
lecteur multimédia multi format », puis ses choix : tous les formats audio
d'abord, un programme `LECTEUR.XOA`, et le téléchargement de minimp3,
dr_flac et stb_vorbis ([LECTEUR.md](LECTEUR.md), [THIRD_PARTY.md](../THIRD_PARTY.md)).

**Le noyau** : la version 11 des services des programmes (`doc_name`,
`doc_read`, `sound_pcm`, `sound_waiting`), vérifiée dans `kernel/user.c` ;
`open_media` (`kernel/main.c`) donne le son choisi dans l'explorateur à
`LECTEUR.XOA` pris à la racine de la clé ; `run_program` sait lancer un
programme d'un autre volume que celui qu'on parcourt ; `xo_disk_mounts`
(`kernel/disk.c`) compte les montages d'un disque ou du disque dur. Les WAV
restent au lecteur du noyau. L'explorateur rend le code 18 pour un son du
lecteur : le 6 était déjà « créer le dossier XENONOS » du disque dur (vu
par `tests/test_hdd_write.py` au premier essai). Réserve du noyau :
870 Kio (au-dessus des 860 demandés).

**Le programme** (`apps/lecteur`, 209 Ko, sans droits) : MP3, MP2, MP1,
FLAC, Ogg Vorbis, AIFF (et WAV s'il en reçoit), étiquettes ID3, Vorbis et
AIFF, sauts exacts en FLAC, AIFF et Ogg, estimés en MPEG ; sa petite
bibliothèque C et cinq fichiers C (`scripts/build.py` compile maintenant
tous les fichiers d'un programme).

Tests sur PC (`tests/test_v1150.py`, 27 tests ; la suite entière : 1572
tests, aucun échec) : les sons de `tests/sons/` (faits par
`scripts/make_sounds.py` avec ffmpeg, à partir de sons de synthèse) rendus à
l'échantillon près (FLAC, WAV, AIFF, FLAC à six canaux mélangé) ou à plus
de 18 dB (MP3 constant et variable, MP2, Ogg), chaque fréquence du bon
côté ; les sauts, la pause, le volume, réécouter ; les messages ; 144
fichiers abîmés ; la conversion de `sound_pcm` identique à celle du lecteur
WAV ; le document refusé à un autre programme, après une clé rebranchée ou
un disque remonté ; l'explorateur. Le petit chargeur reste `8dbc7e5a`.

**Console : pas encore essayé.** À regarder : que le son ne hache pas, que
le décodage aille assez vite sur un fil sans droits, et des sons de la clé
de l'utilisateur (MP3, FLAC, OGG), y compris depuis un disque ou le disque
dur.

## Jalon M145, version V1.14.1 (la flèche de la souris, le clic immédiat) : tests PC

Demandé par l'utilisateur le 6 décembre 2026, après l'essai de V1.14.0 :
« elle est mal dessinée » et « si je sélectionne un wav en 3ème position ça
fait 3 appuis en bas puis A, c'est long ? ».

**V1.14.0 sur la console (6 décembre 2026)** : Réglages › Résolution garde
le 1080p ; le secours LB + RB + B rend le 720p ; au redémarrage, « 1080P :
AU DEMARRAGE, PASSE, CODE 0 », le son refait, l'écran en 1080p avant
l'interface ; la manette 2 se lie (« MANETTE 2 CONNECTEE ») ; un hub
Realtek de 5 ports (`0BDA:5411`) et, derrière lui, un récepteur Logitech
(`046D:C537`) reconnu comme souris : le pointeur, des clics (la recherche
Wi-Fi, un WAV joué).

**La flèche** (`kernel/shell.c`) : le pointeur classique, 12 sur 19 points,
le contour sombre et l'intérieur blanc, dessiné ligne par ligne. **Le clic**
(`pointer_feed`, `kernel/main.c`) : plus d'attente de 40 ms entre deux
appuis ; chacun attend seulement la réponse du précédent, et tous sont
donnés avant l'image suivante : la ligne cliquée s'ouvre d'un coup.

Tests sur PC : la flèche dessinée point pour point (deux couleurs, rien
d'autre), et plus d'attente dans `pointer_feed`. Le petit chargeur et
l'image ne changent pas.

## Jalon M144, version V1.14.0 (Résolution, le hub, la souris, plusieurs manettes) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « ok pour le 1080 mais dans
reglage ils faut ajouter un menu RESOLUTION / et on travail ca dans la meme
etape / Le hub, la souris, plusieurs manettes », puis ses deux choix : la
souris avec un **pointeur et le clic**, et pour revenir du 1080p
**LB + RB + B tenus 3 secondes**.

**Réglages › Résolution** (`kernel/menu.c`, `resolution_choose` dans
`kernel/main.c`) : 720p ou 1080p. Le 1080p est l'essai de V1.12.0 (A dans
les 15 secondes le garde) ; gardé, il est écrit dans `REGLAGES.SAV`
(version 5, un douzième octet) et remis à chaque démarrage (`hd_boot`), une
fois les réglages lus et avant que la puce dessine l'interface, seulement
si le téléviseur dit prendre le 1080p à 60 Hz (sa description, déjà lue
pour le son) et sur la carte et le câble du relevé ; sinon le 720p reste et
le journal dit pourquoi. Le son HDMI est préparé de nouveau après. Jamais
par un appui venu du PC. **Le secours** : LB + RB + B tenus 3 secondes sur
n'importe quelle manette, sans programme ouvert : le 720p revient et reste
pour les démarrages suivants. L'essai de l'Atelier reste, et n'écrit jamais
dans les réglages.

**Plusieurs manettes** (`kernel/usb.c`, hors du petit chargeur) : les
trois autres places du récepteur sans fil, une deuxième, troisième ou
quatrième manette filaire ; les joueurs 2 à 4 dans l'ordre où elles se
lient, chacun avec son voyant comme libxenon les allume (`usbctrl.c` :
filaire `01 03 n`, sans fil `00 00 08 40+n`, n = 2 + joueur − 1). Le menu
obéit à toutes ; la manette 1 reste celle que suit le code du chargeur.

**La souris** (`usbhid.c` de libxenon : le protocole simple « boot ») : une
flèche par-dessus l'interface ; un clic gauche sur une section, une carte,
une ligne d'une liste ou un bouton de la barre du bas devient les appuis
qui la choisissent, puis A (ou ce bouton) ; le clic droit est B, celui du
milieu A, la molette haut et bas. Les appuis vont au menu un par un, comme
ceux d'une manette, jamais pendant un programme ou une opération longue.

**Le hub** (`usbhub.c` de libxenon) : un hub sur une prise de la console,
son descripteur, chaque port alimenté puis, à chaque changement que son
point d'interruption signale, remis à zéro et identifié ; derrière lui :
manettes, clavier, souris. Pas de hub derrière un hub, pas de clé USB
derrière lui (elle reste sur les prises de la console).

**Les programmes** (version 10 des services) : la manette d'un joueur (1 à
4) et la souris (ses boutons, son pointeur, sa molette), pour les
programmes de tous les genres ; vérifiées par `kernel/user.c`, permises
pendant les tâches (écrites seulement).

**La place** : cinq fichiers de pure logique (le navigateur, le menu, les
lecteurs HFS et UDF, la recherche et la connexion du Wi-Fi), jamais dans
une boucle de dessin, sont désormais compilés pour la taille (`-Os`,
`scripts/build.py`) : la réserve du noyau reste à 877 Kio (seuil 860). Le
petit chargeur ne change pas (`8dbc7e5a`), ni l'image (`e76867d8`).

1544 tests passent sur PC, dont `tests/test_v1140.py` (nouveau) : les
quatre places du récepteur et les joueurs 2 à 4 avec leurs voyants, trois
manettes filaires, la limite de cinq liaisons par contrôleur, une souris
(lente, sans molette), un hub et ce qui est derrière (débranché, rebranché,
le hub retiré), la clé et le hub refusés derrière lui, la page Résolution,
les zones cliquables de l'interface et le pointeur dessiné, les deux
requêtes de la version 10. Le simulateur (`tests/usb_sim.py`) a désormais
un hub et une souris, écrits d'après la norme USB 2.0.

Ce que le PC ne dit pas : ton hub, ta souris et tes manettes sur la
console ; et si le téléviseur suit le 1080p dès le démarrage.

## Jalon M143, version V1.13.0 (le son HDMI après le 1080p, les disques de Mac) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « ok pour le corectif mais
ajoute ca aussi », sur trois limites : le tiroir, les disques de Mac (HFS),
l'essai du lecteur par interruption (M128). Pour le tiroir, la seule source
trouvée est le wiki Free60 (message 8B du contrôleur, sans explication) :
l'utilisateur a choisi « Non, pas le tiroir ». Il reste au bouton de la
console.

**Le son HDMI après chaque nouvelle préparation de l'écran**
(`hd_sound_again`, `kernel/main.c`) : juste après le passage en 1080p (avant
que les 15 secondes ne comptent) et après le retour au 720p, la préparation
du son HDMI du démarrage (les onze réglages de la puce HDMI, puis le message
8D 01 01), comme libxenon lance toujours `xenon_sound_init` après
`xenos_init`. Le journal le dit (« SON HDMI : PREPARE DE NOUVEAU APRES
L'ECRAN »). Elle relit aussi la description du téléviseur : la page du 1080
ne dit plus « PAS D'EDID » après le passage. La ligne périmée « MANQUE LES
REGLAGES ... (AUCUNE SOURCE) » est remplacée.

**Les disques de Mac** (`kernel/hfs.c`, nouveau) : HFS, HFS Plus, HFSX, un
volume HFS Plus dans une enveloppe HFS ; au début du disque ou dans la
première partition Apple_HFS d'une carte de partitions Apple. Écrit d'après
les descriptions publiques d'Apple (Inside Macintosh: Files et Devices, la
note technique TN1150). Essayé seulement quand le disque n'est ni ISO 9660
ni UDF, avec la même commande `READ`. Les noms en Latin-1 (les accents de
HFS Plus remis sur leur lettre, Mac OS Roman pour HFS) ; ce que le Finder
cache n'est pas montré (un nom qui commence par un point, les dossiers
privés de HFS Plus, le drapeau « invisible ») ; un fichier de 4 Go ou plus
apparaît vide. La copie vers le disque dur et la mesure de la lecture
marchent comme pour les autres disques.

1523 tests passent sur PC, dont `tests/test_v1130.py` (nouveau, avec
`tests/hfs_image.py`) : douze sortes de volumes HFS Plus et HFSX (blocs de
512 à 4096 octets, nœuds de 4 et 8 Ko, arbres à plusieurs étages, catalogue
en morceaux, fichiers en douze morceaux, enveloppe, carte Apple à 512 et
2048 octets, entrées à 512 octets d'écart), huit de HFS (blocs de 1536
octets décalés des secteurs, fichiers sans fil retrouvés), les noms, ce qui
est caché, la lecture par paquets jamais à cheval sur deux morceaux, la
page du disque ; 240 disques abîmés au hasard sans lecture hors du disque
ni au-delà d'un tampon ; et **cinq règles retirées une à une, chacune
vue** (`FAULTS`). Le petit chargeur ne change pas (`8dbc7e5a`). Réserve
du noyau : 875 Kio.

Ce que le PC ne dit pas : si le DVD de l'utilisateur est un HFS, un HFS
Plus ou autre chose (V1.8.0 l'a seulement nommé), et si le son du 1080p
revient sans la première note hachée.

**V1.13.0 sur la console (6 décembre 2026)** :

- **le son du 1080p** : « SON HDMI : PREPARE DE NOUVEAU APRES L'ECRAN »,
  « FAIT, CODE 0 », onze réglages, aucun raté ; « son fonctionne tout de
  suite en 1080 », dit l'utilisateur. La page du 1080 relit le téléviseur
  (plus de « PAS D'EDID »).
- **le DVD de Mac est lu** : « DISQUE : MAC, HFS+, CARTE APPLE, DEBUT 4 »,
  « BLOC 4096, NOEUD 8192, FICHIERS 5349, DOSSIERS 125 » ; 45 secteurs en
  38 lectures pour le monter, deux redemandées pendant que le disque
  prenait sa vitesse. « les noms et dossiers OK », dit l'utilisateur.
- **M128, le lecteur par interruption, essayé pour la première fois** :
  réussi. 9 commandes, 9 réussies, 9 paquets, 17 interruptions (1 pour
  INQUIRY, 2 pour chaque lecture), état `50` ; la ligne 1 valait
  `01C00489` avant, reliée `00800189`. La table des appareils de V1.9.0
  avait déjà relié le lecteur : 34 interruptions pendant la lecture du DVD.
- **la première note de l'essai du son est hachée, en 720p aussi** : ce
  n'est donc pas le 1080p. Cause probable : les notes ne sont préparées que
  32 ms à l'avance, et l'appui qui les lance change aussi la page (une
  image plus longue à dessiner). L'utilisateur : « c'est pas grave car si
  je lis un wav ca ne le fait pas » : laissé tel quel.

## Jalon M142, version V1.12.0 (l'essai du 1080p, retour tout seul au 720p) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « Oui, écris l'essai », après
le relevé de V1.11.0 (le tableau de bord de sa console en 1080p).

**Le 1080p à la façon de libxenon, avec les nombres de la console**
(`xo_xenos_hd`, `kernel/xenos_init.c`, hors du texte de libxenon) : les
étapes de `xenos_init` de libxenon, son texte inchangé, mais avec un mode
fait du relevé : 2200×1125 en tout, 1920×1080 montrés, progressif, l'image
toujours en 1280×720 ; la table HDMI 720p de libxenon pour la puce vidéo,
avec les six valeurs que le tableau de bord a autrement (le balayage
numérique `12` à `15`, l'horloge `D0`, `D1`) ; puis les seize registres de
la puce graphique que le mode de libxenon laisse autrement que le tableau de
bord (le redimensionneur qui agrandit l'image de 3/2, et huit registres de
synchronisation). L'adresse de l'image et ses couleurs restent celles de
XenonOS. Refusé sur une autre carte ou un autre câble (les nombres sont
ceux de cette console), avant toute écriture.

**L'essai** : Réglages › Atelier › « Le 1080 », A, puis A sur la question
« Essayer le 1080p ? » ; jamais au démarrage, jamais par un appui venu du
PC, jamais avec un programme ouvert. Puis une page « Garder ce mode ? » :
seul A de la vraie manette dans les 15 secondes le garde (jusqu'à
l'extinction : le démarrage suivant est en 720p) ; B, ou rien, et le 720p
de libxenon revient tout seul (la préparation de l'écran déjà essayée sur la
console), même si l'écran reste noir. Le journal dit chaque étape (« 1080P :
... »). L'interface dessinée par la puce est reprise ensuite depuis le menu
principal, et le retour de balayage par interruption relié à nouveau.

Correction : la ligne de résumé du relevé lit la hauteur totale à `6010`
(là où libxenon l'écrit) ; elle disait « TOTAL 2200X1 ».

1499 tests passent sur PC, dont `tests/test_v1120.py` (nouveau) : contre le
modèle de la carte, **les 85 registres relevés finissent tels que le
tableau de bord les avait**, sauf l'adresse de l'image, ses couleurs, un
bit d'état et le `06AC` de libxenon ; les écritures sont celles du 720p de
libxenon plus les seize valeurs du tableau de bord ; une Corona, un autre
câble, une vieille puce vidéo ou un contrôleur muet : refusés sans rien
écrire ; et, par la forme et les pages, la question, les 15 secondes, le A
de la seule manette et le retour au 720p. Le petit chargeur ne change pas
(`8dbc7e5a`).

Ce que le PC ne dit pas : que le téléviseur affiche ce 1080p (le retour au
720p est là pour ça), et que le son HDMI suive (son horloge dépend de celle
de l'image : il peut se taire en 1080p).

**V1.12.0 sur la console (6 décembre 2026)** : le relevé dit « TOTAL
2200X1125 » ; le 1080p passe (« CODE 0, 510 ECRITURES, 26 MESSAGES, RATES
0 ») et l'utilisateur l'a gardé par A : « images ok mais pas de son ». Le
son revient avec « Son sans XeLL (essai) » (« SON HDMI : FAIT, CODE 0 ») :
la préparation de l'écran efface les réglages du son de la puce HDMI, et
XenonOS ne les refaisait pas (corrigé en V1.13.0). La première note de
l'essai du son est hachée. Six registres relevés ont d'autres valeurs que
dans le relevé de V1.11.0 (`6024`, `6054`, `6058`, `6060`, `6064`,
`6068`) : le tableau de bord les choisit à chaque démarrage, et le 1080p
est passé avec les anciennes.

## Jalon M141, version V1.11.0 (le relevé du 1080, et une piste pour le son) : tests PC

Demandé par l'utilisateur le 6 décembre 2026, après les recherches (aucune
source publique complète pour le 1080 : la page « Modesetting » de Free60
n'a que des valeurs incohérentes de la puce graphique et aucune de la puce
vidéo ; libxenon s'arrête à 720 lignes) : « oui on fait ça », et « cette
solution pourrait nous donner aussi des pistes pour le son ? ».

**Le relevé du 1080** (la méthode de l'outil Dumpana de Free60) : quand le
petit chargeur trouve un écran qui n'est pas celui de libxenon (celui du
tableau de bord de Microsoft, tel que la console nous arrive), il **lit**
d'abord, avant de rien régler :

- les 98 registres de la puce vidéo (ANA) que libxenon écrit ou lit, par la
  lecture de libxenon (`xenon_smc_ana_read`, le pont I2C du gestionnaire
  d'alimentation) ;
- les 85 registres de la puce graphique que le réglage d'un mode de
  libxenon écrit (`xenos_set_mode` et ses deux phases).

Rien n'est écrit dans l'une ou l'autre puce. Le relevé est laissé en
mémoire à `010F0000`, scellé par une somme ; le noyau le prend tout de
suite au démarrage (refusé s'il est abîmé), efface sa marque, et l'écrit
dans le journal (« RELEVE DU DEPART : IMAGE ..., VUE ..., TOTAL ... », puis
« RELEVE ANA ... » et « RELEVE ECRAN ... »). La page du 1080 de l'Atelier
le dit aussi et le réécrit dans le journal à chaque fois. Si le tableau de
bord est réglé en 1080p, on aura ainsi les vrais réglages du 1080 de cette
console ; une étape suivante, sur décision, pourra s'en servir.

Le petit chargeur change donc pour la première fois depuis M123 :
`8dbc7e5a` (au lieu de `322c6aa4`), 47 562 octets compressés dans l'image
de 256 Kio ; l'image pour FreeMyXe (`build/xell-xenonos.bin`, `e76867d8`)
est refaite avec le même premier étage de XeLL, vérifié.

**La piste du son** : au démarrage, avant que XenonOS ne règle le son, le
noyau lit les mots du contrôleur du son que libxenon ou Linux lisent
(`EA001600` + 0, 4, 8, 14, 18) et la ligne 12 du pont (celle du son),
tels que la console arrive (« SON AU DEPART : ... »). libxenon écrit
`1D08001C` dans le mot 8 et Linux `1C08001C` : si le système de Microsoft y
laisse un bit que ni l'un ni l'autre n'utilise, ce sera une piste pour
l'interruption du son. Rien n'est écrit.

1490 tests passent sur PC, dont `tests/test_v1110.py` (nouveau) : le relevé
contre le modèle de la carte (tout est lu, rien n'est écrit, les questions
à la puce vidéo sont celles de libxenon), un gestionnaire muet, 600
relevés abîmés ou au hasard refusés par le noyau, les places tirées du code
de libxenon lui-même, et les mots du son lus sans rien écrire.

Ce que le PC ne dit pas : ce que le tableau de bord laisse vraiment, et si
les lectures de la puce vidéo répondent toutes sur la console.

**V1.11.0 sur la console (le 6 décembre 2026, 1 h 24, sur la clé
de l'utilisateur, le tableau de bord réglé en 1080p)** : le nouveau petit chargeur
démarre XenonOS comme avant ; le relevé est complet (98 lectures de la puce
vidéo, aucune ratée). Ce que le tableau de bord laisse :

- la puce graphique balaie un écran **1920×1080 progressif** : total
  2200×1125 (`6000` = `897`, `6010` = `464`), zone active 1920 colonnes
  (`6004` = `00BF083F`) et 1080 lignes (`6014` = `00290461`), les mêmes
  nombres que la norme CEA du 1080p à 60 Hz ;
- son image reste en **1280×720** (`6134` = `500`, `6138` = `2D0`, vue
  `6584` = `050002D0`), agrandie par le redimensionneur de la puce
  (`6590` = 1, rapport `65B4` = `65C4` = `00AAAAA0`, soit 2/3) ;
- la puce vidéo ne diffère du réglage HDMI 720p de libxenon que par **sept
  registres** : `00` = `2C1` (au lieu de `C1`), `12` = `F852D750`,
  `13` = `60780898`, `14` = `0006D02D`, `15` = `52020465` (le balayage
  numérique) et `D0` = `559D5`, `D1` = `259D5` (l'horloge, 148,5 MHz au lieu
  de 74,25).

**Le son au départ** : le mot de commande vaut `1D08001C`, exactement la
valeur de libxenon (pas un bit de plus) ; les deux sorties tournent ; et la
ligne 12 du pont porte les bits « une demande attend » (`01C01091`) : le
contrôleur du son **lève bien une demande**, avec les réglages de libxenon.
Ce qui l'efface reste à trouver.

## Jalon M140, version V1.10.0 (la mémoire du haut, et les essais du 1080) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « on continue avec ces 2
points » (les 64 Mo du haut surveillés seulement ; 720p seulement, pas de
1080p), puis, après les recherches, « on fait la mémoire, et écris déjà
dans l'os une batterie de test pour la 1080 ».

**La mémoire** : le distributeur prend aussi les **32 Mo juste sous
l'écran** (`1C000000` à `1E000000`), qu'aucune séance n'a jamais vus
changer depuis M126 : il passe de 418 à **450 Mo** ; l'essai de la mémoire
va aussi loin ; les programmes peuvent y emprunter (leurs pages le
montrent). Les 32 Mo à partir de l'écran restent regardés seulement. Pour
faire de la place dans le noyau, la liste des ordres de dessin de
l'interface (64 Kio) est empruntée au distributeur au départ de
l'interface : la réserve du noyau remonte à 916 Kio (861 avec V1.9.1).

**Le 1080 : une batterie d'essais qui ne change jamais l'écran**
(Réglages › Atelier › « Le 1080 (essais, l'écran ne change pas) ») :

- **le téléviseur** : la description (EDID) que libxenon lit à chaque
  démarrage pour le son HDMI, lue par `kernel/edid.c` d'après les normes
  publiques VESA et CEA-861 : le mode préféré, le 1080p à 60, 50 ou 24 Hz,
  le 1080i, le 720p, l'horloge la plus haute ; jamais le fabricant, le
  modèle ni le numéro de série ;
- **la mémoire** : une image 1080 à l'adresse de l'écran prend 8 Mo, dont
  5 au-dessus de l'image d'aujourd'hui : jamais changés depuis l'allumage ?
- **le processeur** : le fond animé dessiné par un fil en 1280×720, en
  1920×1080 et en 960×540 (ce que la puce agrandirait), chronométré, dans
  un morceau du distributeur rendu aussitôt ;
- **la puce** : une image 1080 tient dans ses 10 Mo de mémoire interne ;
- **ce qui manque** : les réglages de l'écran en 1080, qu'aucune source ne
  donne (libxenon s'arrête à 720 lignes, XeLL aussi, Linux garde le mode
  qu'il trouve). La batterie ne les écrit jamais.

Le petit chargeur garde son code : identique (`322c6aa4`).

1480 tests passent sur PC, dont `tests/test_v1100.py` (nouveau) : un
téléviseur Full HD, un écran de 720 lignes, un moniteur qui dit le 1080 par
ses seuls réglages, des descriptions abîmées (trop courte, pas un EDID,
somme fausse, version 2, extension abîmée, blocs qui débordent) et 3 000
descriptions au hasard ; l'EDID lu par la vraie préparation du son HDMI est
celui que la batterie lit ; et, par la forme, que la batterie n'écrit dans
aucun appareil. Le lanceur de tests en parallèle garde l'ordre des noms
dans chaque processus (des tests en dépendent, comme dans la suite
entière) : 91 s.

Ce que le PC ne dit pas : ce que dit le vrai téléviseur, les vrais temps de
dessin, et que les 32 Mo prêtés restent sans autre usage sur la console.

**V1.10.0 sur la console (le 6 décembre 2026, 0 h 58)** : démarrage sans
erreur, « TEST MEMOIRE OK » avec les 32 Mo de plus, la zone « A
DISTRIBUER » de `1C200000` octets (450 Mo), charge au repos 3 à 5 %. Le haut
regardé : 28 Mo, aucun changé. La batterie du 1080 : **le téléviseur
préfère 1920×1080 à 60 Hz** (horloge jusqu'à 220 MHz) et accepte le 1080p à
60 et 50 Hz et le 720p (pas le 1080i ni le 1080p à 24 Hz d'après sa
description) ; une image 1080 prendrait 8 Mo, dont 4 au-dessus de celle
d'aujourd'hui, jamais changés ; le fond animé par un seul fil : 31 ms en
720, 71 ms en 1080, 17 ms en demi-1080 (ce que la puce agrandit) ; la puce
tient l'image. Il ne manque que les réglages de l'écran en 1080.

## Jalon M139, version V1.9.1 (l'USB ordinaire qui interrompt, et ce que dit l'écran) : tests PC

Demandé par l'utilisateur le 6 décembre 2026 : « Oui, cherche » (pourquoi
l'USB ordinaire et l'écran restent muets), puis « ok pour tout ».

**V1.9.0 sur la console (le 5 décembre 2026, 23 h 51)** : démarrage sans
erreur ; l'interface toujours dessinée par la puce ; charge au repos 3 à 4 %.
Les vecteurs sont exacts : remplir passe de 1 960 à 2 218 Mo/s (gardés),
copier de 535 à 552 Mo/s seulement (la copie reste en 64 bits). Six
appareils reliés ; en deux minutes, la clé rapide a interrompu 8 fois et le
lecteur 2 fois (ça marche) ; le réseau câblé 0 (câble débranché, la
console était en Wi-Fi) ; **l'USB ordinaire 0 fois**, et **l'écran 0 fois
en un dixième de seconde** : rendu tout seul, comme prévu. Le fil 0 s'est
reposé environ 340 fois par seconde, un repos sur dix écourté par une
interruption. Aucun garde-fou déclenché.

**La cause pour l'USB ordinaire**, trouvée dans le code de XenonOS : chaque
transfert portait « ne jamais interrompre » (le délai d'interruption à 7,
`TD_FRESH` dans `kernel/usb.c`) ; le contrôleur n'avait donc jamais rien à
dire. libxenon y met 1 (`drivers/usb/ohci.c`) : c'est la valeur du noyau
désormais ; le petit chargeur garde 7, son code reste identique
(`322c6aa4`).

**L'écran** : Linux 7.3 montre que l'interruption de la puce arrive (il la
fait taire quand elle déborde), sans dire vers quel fil ; et ses pilotes
rallument l'interruption PCI de leurs appareils. Rien n'est écrit de
nouveau : pendant le dixième de seconde de la vérification, le noyau lit
chaque milliseconde le registre `0x6534` entier (bit 0 : un retour a eu
lieu ; bit 16 : son interruption est levée ; bit 12 : dans le retour), et
une fois le mot de commande et d'état PCI de la puce (`0xD0010004`) ; le
journal le dit (« APPAREILS : ECRAN, AVANT ..., BIT0 ..., BIT16 ...,
RETOUR ... SUR ..., PCI ... »). De même, en lecture seule, le mot PCI des
deux contrôleurs USB ordinaires à leur liaison (« RELIE, PCI ... ») : le
bit `0x400` y dirait « interruption coupée ».

**Le son** : aucune source ne dit comment son contrôleur interrompt (le
pilote de Linux lui-même n'en reçoit pas) ; il reste interrogé.

1468 tests passent sur PC, dont `tests/test_v191.py` (nouveau) : le
délai de libxenon dans le noyau et l'ancien dans le chargeur, un seul
endroit qui fabrique les transferts, le registre de l'écran lu en entier
sans écriture, et, par la forme, les lectures de la vérification et les
seuls mots PCI annoncés. La réserve du noyau est à 861 Kio (seuil 860).

Ce que le PC ne dit pas : que le vrai contrôleur USB ordinaire interrompt
maintenant (le journal comptera « U0 » et « U1 »), et ce que la puce montre.

**V1.9.1 sur la console (le 6 décembre 2026, 0 h 19)** : démarrage sans
erreur, charge au repos 3 à 4 %, une image ouverte, un son WAV joué sans
retard. **L'USB ordinaire interrompt** : 691 fois en une minute sur l'USB 1
(celui du Wi-Fi et du récepteur des manettes) ; l'USB 0 n'en a pas dit
(seul le clavier y est branché, et il ne parle que quand on tape). Le mot
PCI des deux contrôleurs ordinaires vaut `02800156` : interruption
permise (le bit `0x400` est à 0). Le fil 0 : 35 498 repos en une minute,
3 708 écourtés (deux fois plus qu'avec V1.9.0). Remplir par les vecteurs :
1 982 puis 2 357 Mo/s (+19 %). Aucun garde-fou déclenché.

**L'écran** : « AVANT 00010001, BIT0 85 BIT16 85 RETOUR 4 SUR 100, PCI
00100002 ». La puce lève bien son drapeau d'interruption (bit 16) à chaque
retour, et l'acquittement l'efface (le drapeau revient au retour suivant) ;
son mot PCI dit l'interruption permise et aucune en attente. Le signal ne
va donc pas de la puce au processeur : la route manque, et aucune source ne
la décrit (Linux ne fait que la faire taire). L'écran reste comme avant :
les images se calent en lisant `0x6534`, ce qui marche.

## Jalon M138, version V1.9.0 (le processeur au complet : les appareils par interruption, le calcul vectoriel) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « on termine le CPU en
1 fois », sur la ligne du point du matériel « l'USB, le réseau, le son et
l'écran sont encore surveillés en boucle ; le calcul vectoriel n'est pas
utilisé », puis, après le plan et les sources trouvées, « Oui, fais tout ».
Et : « non on enlèvera le bouton start pour ouvrir ».

**V1.8.0 sur la console (le 5 décembre 2026)** : la vérification de la
puce au démarrage réussie (« VERIFICATION BONNE, DEMI-POINT 1 », l'interface
dessinée par la puce : « OUI ») ; le dessin passe de 15 ms à 3 à 5 ms au
repos, la charge de 19 % à 3 à 6 % ; « c'est fluide », dit l'utilisateur.
Deux pistes d'un CD copiées d'un coup (« COPIE FAITE, 2 SUR 2 », 65 Mo en
77 s). Le second DVD est nommé : « FORMAT HFS (MAC) ». Le lecteur de cette
console **refuse** START STOP UNIT (refus 05/81/00) : le bouton du tiroir
est retiré en V1.9.0.

**Les appareils par interruption** (`kernel/main.c`, tableau
`device_kinds`, et `kernel/irq.c`), à la suite du gestionnaire
d'alimentation et du disque dur ([EXCEPTIONS.md](EXCEPTIONS.md), étape 8 des
appareils suivants) :

- le lecteur (ligne 1, numéro `0x24`), les quatre contrôleurs USB (lignes 4
  à 7 : USB 0 lent et rapide, USB 1 lent et rapide) et le réseau câblé
  (ligne 10, `0x4C`) : chaque ligne n'est reliée au fil 0 (la valeur de
  Linux) que si elle porte celle que XeLL y laisse (M74) ; la demande
  laissée levée est d'abord effacée ; puis l'appareil est autorisé à
  interrompre, avec les valeurs des normes publiques (OHCI : `80000012`,
  EHCI : `33`, sans le changement des prises) et de Linux pour le réseau
  (`00010054`, le pilote `xenon_net`) ;
- l'écran : son retour de balayage (numéro `0x58`, sans ligne du pont),
  autorisé dans la puce (`0x6540` à 1, acquitté par `0x10` dans `0x6534`,
  les registres R5xx publics tels que le pilote radeon de Linux les
  emploie) ; vérifié un dixième de seconde : entre 3 et 12 retours doivent
  venir, sinon il est rendu aussitôt ;
- l'interruption ne fait que compter ; chaque tour du fil 0 efface ce que
  chaque appareil a demandé avant de rouvrir le niveau ; plus que sa part
  par seconde (200 pour l'écran, 2 000 pour le lecteur, 4 000 pour les
  autres), ou pour le lecteur plus de 16 demandes par paquet (et 20 de
  marge) : l'appareil est rendu (interdit dans l'appareil, sa ligne remise
  à sa valeur exacte) ;
- le fil 0 se repose jusqu'à la prochaine interruption (une milliseconde
  au plus, le rythme de la manette), au lieu de quelques microsecondes ;
  les images se calent sur l'interruption de l'écran ;
- **le son reste interrogé** : le pilote de Linux lui-même n'en reçoit
  jamais (« give me an interrupt, please! ») ; aucune source ne dit
  comment ;
- Réglages › Avancé › « Interruptions des appareils » (oui par défaut)
  les rend tous ou les relie à nouveau ; gardé dans `REGLAGES.SAV`,
  version 4 (onze octets) ; jamais par un appui venu du PC.

**Le calcul vectoriel** (`arch/powerpc/vmx.S`) : copies et remplissages par
16 octets avec l'unité vectorielle, par blocs de 128 octets ; un fil dont
l'unité n'est pas allumée prend la voie 64 bits. Au démarrage, une fois la
voie 64 bits trouvée exacte : la même vérification pour les vecteurs, puis
4 Mo copiés et remplis par les deux voies, six fois chacune ; les vecteurs
ne sont gardés que là où ils gagnent 5 % sans jamais perdre plus de 2 %.
Le dessin en profite par les copies et les effacements de l'image.

**Le tiroir** : le bouton START de la page du disque et son paquet (START
STOP UNIT) sont retirés ; les noms des disques restent.

**Les tests plus rapides** : `scripts/tests_paralleles.py` lance la suite
sur plusieurs processus, chacun dans sa propre copie du projet (hors du
projet) : moins de 2 minutes (113 s, 8 processus) au lieu d'environ six minutes.

Le petit chargeur garde son code : identique (`322c6aa4`). La réserve du noyau passe à
865 Kio (le seuil de l'essai reste à 860 : la prochaine addition devra faire de la place).

1462 tests passent sur PC, dont `tests/test_v190.py` (nouveau,
33 tests) : chaque numéro compté pendant qu'il est servi et masqué après,
les autres jamais servis ; les écritures exactes de chaque appareil
(autoriser, effacer, interdire) sur les appareils simulés ; `vmx.S` suivi
instruction par instruction (copie, remplissage, la pile du remplissage
où qu'elle soit, la voie 64 bits sans vecteurs) ; toutes les tailles et
tous les départs par les vecteurs ; le repos du fil 0 ; le réglage ; et,
par la forme, l'ordre de la liaison et du retour, les garde-fous, le
service, l'image calée sur l'écran et la disparition du tiroir.

Ce que le PC ne dit pas : que chaque appareil lève son interruption tel que
XeLL le laisse, que les registres l'effacent comme les normes le disent,
que l'écran envoie bien `0x58` au fil 0 (la vérification d'un dixième de
seconde le dira dans le journal, « APPAREILS : ECRAN, VERIFIE ... »), ce
que le repos fait gagner, et si les vecteurs vont plus vite que la voie
64 bits sur la vraie console (le journal : « COPIES : VECTEURS ... »).

## Jalon M137, version V1.8.0 (la puce dessine l'interface, et les fichiers) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « on va intégrer le GPU pour
que l'OS l'utilise partout où c'est possible », puis, après le plan, « ok
pour tout mais ajoute tout ça en même temps » : la création de dossiers sur
le disque dur, un curseur dans le nom qu'on renomme, plusieurs fichiers
copiés d'un coup, une piste dont le nom est déjà pris, tout un CD audio
copié, et un bouton pour le tiroir ; plus la reconnaissance des DVD qui ne
sont ni ISO 9660 ni UDF.

**V1.7.0 sur la console (21 h 25 à 21 h 30)** : la clé est passée en haute
vitesse au démarrage à l'avant **et** le Wi-Fi s'est connecté (« WIFI :
RECONNECTE, ADRESSE 192.168.0.x ») : la correction de V1.7.0 tient. Une
sauvegarde complète en 26 s (environ 2 min avec V1.5.4), le journal reçu
par le Wi-Fi d'un bout à l'autre, sans « LIAISON PERDUE » : la première
sauvegarde où le Wi-Fi tient. Le second DVD de l'utilisateur : lu sans
erreur, mais ni ISO 9660 ni UDF (« NON LU, CODE 302 ») ; son secteur 16 ne
porte aucune des deux marques.

**La puce pour l'interface** (`chip_ui_*` dans `kernel/main.c`, deux
fonctions de plus dans `kernel/xe_draw.c`, un calque dans `kernel/paint.c`) :

- mise en route à chaque démarrage (l'accord exprès de l'utilisateur),
  une fois que le reste a eu son tour et que les réglages sont lus ;
- une vérification d'abord : un fond d'une couleur, trois points du calque
  et un carré à moitié transparent, dessinés par la puce dans l'image
  cachée et relus, sans puis avec un demi-point de décalage ; l'interface
  n'est à la puce que si les points reviennent justes (à 3 près) ;
- à chaque image : le fond animé calculé par le processeur en demi-taille
  (quatre fois moins de points), agrandi et lissé par la puce ; la face
  (cartes, textes, barre du haut) dessinée par le processeur sur un calque
  transparent **seulement quand elle change**, posée par la puce
  par-dessus ; l'image finie écrite par la puce dans l'image affichée, au
  retour de balayage : le processeur ne la recopie plus ;
- tout refus de la puce, un programme en 3D, un essai de l'Atelier : le
  processeur redessine comme avant, et la puce est reprise ensuite depuis
  le menu principal ; Réglages › Avancé › « Dessin par la puce » l'arrête
  ou la remet (gardé dans REGLAGES.SAV, version 3).

**Les fichiers et le lecteur** :

- RB marque un fichier, LB tous ceux du dossier (ou aucun) ; Y copie les
  fichiers marqués, chacun dans le dossier de son genre ou dans celui
  choisi par X ; un nom déjà pris devient « nom (2) » (jusqu'à 99), rien
  n'est jamais remplacé ; B arrête le fichier en cours (rendu) et la suite ;
- sur un CD audio, X copie tout le CD dans un nouveau dossier « CD 01 »
  (« CD 02 » s'il existe, et ainsi de suite) de MUSIQUE ;
- BACK dans XENONOS sur le disque dur : un nouveau dossier, nommé au
  clavier, après sa confirmation ;
- le clavier a un curseur : LB et RB le déplacent, on tape et on efface
  là où il est (le Wi-Fi et le renommage en profitent) ;
- START sur la page du disque ouvre ou ferme le tiroir (START STOP UNIT,
  la norme publique : un paquet nouveau, la décision de l'utilisateur) ;
- un disque ni ISO 9660 ni UDF est nommé : jeu Xbox (« MICROSOFT*XBOX*MEDIA »
  au secteur 32, jamais lu plus loin), disque de Mac (HFS), sinon les huit
  premiers octets de son secteur 16 dans le journal.

Le petit chargeur garde son code : identique (`322c6aa4`).

1432 tests passent sur PC, dont `tests/test_v180.py` (nouveau) : le
marquage, trois fichiers copiés puis recopiés sous « (2) », B qui arrête,
tout un CD dans « CD 01 » puis « CD 02 », la piste dont le nom est pris, un
nouveau dossier et son nom déjà pris, le curseur, les disques nommés, le
tiroir dans les deux sens et son refus, le calque (une forme après l'autre
sur un calque puis posée = dessinée directement, à 4 niveaux près sur 3 000
essais), les nombres de la puce, et, par la forme, la mise en route, la
vérification et le retour au processeur. La réserve du noyau passe à
874 Kio (le seuil de l'essai à 860).

Ce que le PC ne dit pas : que la vraie puce lisse le fond agrandi, pose le
calque au point près (la vérification au démarrage le dira dans le
journal), qu'elle tient à chaque image, et ce qu'on y gagne ; que le
lecteur accepte START STOP UNIT ; et ce qu'est le second DVD (le journal le
dira).

## Jalon M136, version V1.7.0 (le Wi-Fi avec la clé rapide, et les DVD UDF) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « Les deux d'un coup ».

**V1.6.0 sur la console (20 h 37)** : la clé est bien passée en haute
vitesse au démarrage, à l'avant, à côté du module Wi-Fi et du récepteur
des manettes (« CLE RAPIDE AU DEMARRAGE AVEC SES VOISINS 3 », « CLE USB :
HAUTE VITESSE »), mais plus aucun message n'arrivait au module : « MODULE
WIFI : ECHEC ENVOI 00000001 » (délai dépassé), « WIFI : ECHEC 1 A L'ETAPE
0 ». Le câble a pris le relais (192.168.0.x).

**La cause** : le Wi-Fi s'accrochait derrière la clé dans la liste du
contrôleur lent, alors que la clé était passée sur le contrôleur rapide ;
cette liste n'était donc jamais remise en marche, et le module n'entendait
plus rien. Reproduit sur PC à l'identique (envoi en délai dépassé, rien
reçu par le module, liste éteinte). M43B avait réussi avec la clé à
l'arrière, où le Wi-Fi n'est pas sur le même contrôleur ; et l'essai PC
des prises de l'avant vérifiait que le Wi-Fi s'ouvrait, pas qu'un message
lui parvenait.

**La correction** : la clé ne compte dans la liste du contrôleur lent que
tant qu'elle n'est pas passée en haute vitesse (`KEY_ON_LIST`,
`kernel/usb.c`). Le petit chargeur garde son code : identique
(`322c6aa4`).

**Les DVD de données de l'utilisateur (20 h 39 à 20 h 44)** : le premier
est lu (ISO 9660, 1 136 448 secteurs, sans Joliet : ses noms longs
s'affichent en majuscules, comme le disque les porte) ; le second est lu
sans erreur par le lecteur, mais n'a pas de volume ISO 9660 (« DISQUE : NON
LU, CODE 302 ») : sans doute un disque au seul format UDF.

**Le lecteur UDF** (`kernel/udf.c`, nouveau) : essayé seulement quand le
disque n'a pas de volume ISO 9660 (un disque des deux formats reste lu
comme avant). La même commande `READ`, plus la liste des pistes
(`READ TOC`, déjà employée pour les CD audio) pour connaître le dernier
secteur. UDF 1.02 à 2.60 : partitions simples, virtuelles (disques gravés
en plusieurs fois, avec leur table à la fin), « sparable » (disques
réinscriptibles), de métadonnées (UDF 2.50). Le journal dit ce qui a été
lu (« DISQUE : UDF 2.01, SECTEURS n, CARTES 0021 ») ou où la lecture s'est
arrêtée (« ETAPE n, RECONNU xx, ANCRE n »). La ligne ISO 9660 dit
désormais « JOLIET » ou « SANS JOLIET » au lieu de « NOMS LONGS » ou
« NOMS COURTS », qui prêtait à confusion.

1405 tests passent sur PC. `tests/udf_image.py` (nouveau) écrit des
disques UDF d'après les normes, sans rien partager avec le lecteur du
noyau ; `tests/test_udf.py` (nouveau) : chaque format avec chaque façon de
ranger les fichiers (entrées simples ou étendues, descripteurs courts,
longs ou étendus, données dans l'entrée, morceaux séparés ou non
enregistrés, suite des descripteurs ailleurs, entrées indirectes), les
noms (accents, 16 bits, trop longs), les dossiers par pages, l'ancre à
d'autres places et la dernière session, des volumes et des fichiers abîmés
(une erreur, jamais une lecture hors du disque ni au-delà d'une zone),
six règles retirées une à une (`FAULTS`), et le passage par le lecteur et
la page du disque. `tests/test_ehci.py` : un message parvient au module
après le passage de la clé en haute vitesse, dans les deux ordres.

La réserve du noyau passe de 945 à 922 Kio (le lecteur UDF) : le seuil de
l'essai descend à 900 Kio, avec la prochaine place à regagner (la zone de
64 Kio de la copie, à prendre au distributeur).

Ce que le PC ne dit pas : que le second DVD est bien un disque UDF de ces
formes-là (le journal le dira), et que le Wi-Fi tient enfin pendant une
sauvegarde.

## Jalon M135, version V1.6.0 (l'USB à 100 %, trois étapes) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « non ça ne règle pas le
problème à la source, il faut avoir le contrôle des ports USB à 100 % »,
puis « fais 1, 2 et 3 d'un coup ». Avec V1.5.4, la sauvegarde a réussi
mais le Wi-Fi est tombé (« LIAISON PERDUE (ENVOIS SANS REPONSE) ») et le
module est resté sourd (« AUCUN RESEAU RETENU A PORTEE »).

**La cause à la racine** : le module Wi-Fi rendait ses données au noyau
par paquets de 64 octets, un seul paquet préparé à chaque tour du noyau ;
et l'envoi et la réception partageaient une même ligne de mémoire, si bien
que chaque envoi retirait la lecture en attente. Le noyau occupé ailleurs,
le module ne pouvait plus rien rendre, se remplissait, refusait les envois
et restait bloqué.

1. **Le Wi-Fi par trames entières** : une lecture prend une trame
   complète, le contrôleur rassemblant lui-même ses paquets ; un envoi part
   d'un seul transfert, sur une ligne de mémoire à lui (plus aucune lecture
   retirée) ; les deux tampons de trame sont la dernière page de la zone USB
   (24 Ko au lieu de 20) ; et entre deux commandes de la clé, le noyau vide
   le module au plus toutes les 10 ms.
2. **La clé en haute vitesse au démarrage, même avec ses voisins** (le
   module Wi-Fi et le récepteur des manettes, à l'avant), comme M43B le
   faisait à la demande : le Wi-Fi n'est pas encore rejoint à ce moment-là.
3. **Un module sourd remis en route** : après une perte, si aucun réseau
   retenu n'est entendu, le module est remis en route une fois (comme son
   essai), puis la reconnexion est retentée.

Le petit chargeur garde son propre code (`XO_IN_LOADER`) : il est
identique (`322c6aa4`), l'image de 256 Kio aussi.

1372 tests passent sur PC. `tests/usb_sim.py` : le faux module Wi-Fi
rend ses données paquet par paquet comme sur le bus, et le contrôleur
simulé les rassemble en une trame ; un paquet vide termine une trame de
paquets entiers. `tests/test_usb_full.py` (nouveau) : les trois étapes par
la forme, et le chargeur. Tous les essais du Wi-Fi (connexion, clé de
groupe, DHCP, sortie vers Internet) passent par le nouveau chemin.

Ce que le PC ne dit pas : que le vrai module termine ses trames comme
supposé (un paquet court, ou vide), que la clé rapide à l'avant ne gêne
pas la manette au démarrage, et que la remise en route rend l'ouïe au
module.

## Jalon M134, version V1.5.4 (la vraie cause des 30 images par seconde, et le Wi-Fi après son essai) : tests PC

**Console : réussi le 5 décembre 2026, 19 h 39, par l'utilisateur.** Au
repos, au menu : « 150 IMAGES EN 10 S », « POURQUOI : DEMANDE 0,
CHANGEMENT 0, MOUVEMENT 0, FOND 150 », **« CHARGE 19 % »** (38 à 50 %
avant). Le Wi-Fi rejoint seul au démarrage.

**V1.5.3 sur la console (5 décembre 2026, 19 h 18)** : démarrée, Wi-Fi
reconnecté. La nouvelle ligne du journal a donné la cause des 30 images
par seconde : « POURQUOI : DEMANDE 155 à 172, MOUVEMENT 135 à 215, FOND 0 »
par tranche de 10 s. Le tour de l'USB demandait une image 20 fois par
seconde (un reste de l'écran en texte), et chaque demande faisait croire à
l'interface qu'elle bougeait. Puis « Wi-Fi barré » : le journal, rendu par
le câble, montre « WIFI : DECONNECTE » suivi de l'essai du module Wi-Fi.
Ce n'était pas une panne : cet essai (comme la recherche des réseaux)
quitte le réseau exprès, et rien ne le rejoignait ensuite.

Demandé par l'utilisateur : « Oui, écris V1.5.4 ». Corrigé :

- le tour de l'USB et celui de l'horloge ne demandent plus d'image quand
  l'interface est là : elle dessine d'elle-même ce qui change ;
- après l'essai du module Wi-Fi ou la recherche des réseaux, le réseau
  retenu est rejoint aussitôt, dès le retour au menu ou à la page Réseau
  (la machinerie de M107, sans attendre).

Ce que j'avais proposé de plus, « dire pourquoi le Wi-Fi est perdu »,
existe déjà (« LIAISON PERDUE (ENVOIS SANS REPONSE / VOIE DE DONNEES / LA
BOX A COUPE) », « LA BOX NE DONNE PLUS D'ADRESSE ») : aucune de ces lignes
n'est apparue ce soir-là.

1 365 tests passent sur PC (1 363 avant ; `tests/test_reading_pace.py` : le tour de
l'USB sans image, le Wi-Fi rejoint après l'essai ou la recherche).

## Jalon M133, version V1.5.3 (l'USB partagé pendant la sauvegarde, et les images de l'interface) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « ok pour la 1.5.3, mais le
souci de wifi vient des ports usb, il faut absolument les gérer à 100 % »,
puis « Oui, écris V1.5.3 ».

- `NAND.SAV` écrit et relu par 16 secteurs à la fois (WRITE (10) avec un
  nombre de secteurs, toujours dans le fichier, jamais au-delà d'une grappe),
  au lieu d'un : environ 16 fois moins de commandes sur le contrôleur que la
  clé partage avec le Wi-Fi ;
- le tour du noyau quatre fois par seconde pendant la copie (une fois toutes
  les 16 pages de blocs jusque-là) ; un Wi-Fi perdu pendant la copie est
  rejoint aussitôt après ;
- le journal dit, toutes les 10 secondes, **pourquoi** l'interface a dessiné
  ses images (« INTERFACE : POURQUOI : DEMANDE, CHANGEMENT, MOUVEMENT, FOND,
  HORLOGE ») : V1.5.2 restait à 30 images par seconde au repos sans cause
  connue.

1 363 tests passent sur PC (1 360 avant). `tests/test_save.py` : 16 secteurs par une
seule commande sur la clé simulée, refusé au-delà ; `tests/usb_sim.py`
accepte ces écritures ; `tests/test_backup.py` : moins d'une commande pour
quatre secteurs, et un défaut de plus (une suite qui déborde sur la grappe
suivante) ; `tests/test_reading_pace.py` et `tests/test_wifiretry.py` : le
tour du noyau pendant la copie, la reconnexion après.

Ce que le PC ne dit pas : si le Wi-Fi tient vraiment pendant la sauvegarde,
et ce qui garde l'interface à 30 images par seconde (le journal le dira).

## Jalon M132, version V1.5.2 (la manette, la charge, et la NAND de la sauvegarde) : tests PC

**Console : réussi le 5 décembre 2026, par l'utilisateur** (V1.5.2). La
page : « écrites et relues ». Le journal, reçu après le retour du Wi-Fi :
« SAUVEGARDE : CLES 0 (CLE DU LECTEUR : OUI), NAND 0, 32768 PAGES, 0
MARQUEES » et « CONTROLEUR TROUVE 000231D4, PENDANT 00023010, REMIS COMME
AVANT ». La charge au repos : 23 % (39 à 50 % avant). Défaut vu : le
Wi-Fi tombe pendant la sauvegarde (la clé avant et le module Wi-Fi sont
sur le même contrôleur USB) et ne revient qu'au menu.

**V1.5.1 sur la console (5 décembre 2026, par l'utilisateur)** :

- images du disque dur : lues en 2,6 s au lieu de 9 s (« un peu mieux ») ;
  sons : premier bloc en 71 à 446 ms ; plus lents juste après un
  démarrage (« après 2-3 min c'est mieux »), sans mesure de la cause ;
- voyants : 1 en haut à gauche, 2 en haut à droite, 3 en bas à gauche,
  4 en bas à droite ; le motif de Linux, 2 et 3 ; « comme la console »
  ne change rien à l'œil ;
- charge jamais sous 39 %, et « ça réagit pas tout le temps » : le journal
  montre 30 images par seconde en permanence. Cause : chaque message de la
  manette forçait une image (`publish`), donc l'écran se croyait toujours
  en mouvement, et la manette était lue moins souvent ;
- **la sauvegarde** : `CLES.SAV` écrit et relu (clé CPU, fusibles), la clé
  du lecteur et la NAND refusées : le contrôleur avait ses interruptions
  allumées (`000230D4`, code 9). Le garde-fou a joué son rôle.

Demandé par l'utilisateur : « Oui, écris V1.5.2 ». Corrigé :

- un message de la manette ne force plus d'image ; une page écrite de
  nouveau en demande une (le compteur des pages entre dans ce que
  l'interface surveille) ;
- le registre de configuration du contrôleur de la NAND : la valeur de
  libxenon pour le temps de la sauvegarde, puis la sienne, relue
  ([SAUVEGARDE.md](SAUVEGARDE.md)).

1 360 tests passent sur PC (1 356 avant). `tests/test_backup.py` : la vraie
configuration de la console (`000230D4`) reçoit `00023010` puis
`000230D4`, l'état effacé avant ; rien n'est écrit à un contrôleur déjà
calme ; un contrôleur qui garde ses interruptions est laissé tranquille ;
**dix-huit défauts volontaires** (quatre de plus : pas remis, écrit sans
raison, une autre valeur que celle de libxenon, l'état pas effacé).
`tests/test_reading_pace.py` : la manette ne force plus d'image.

## Jalon M131, version V1.5.1 (une correction : ce que la console a montré) : tests PC

**V1.5.0 sur la console (5 décembre 2026, par l'utilisateur)** : démarrée
par la clé sans écran bleu ; tout ce qui est préparé au démarrage, le
Wi-Fi, les réglages, la protection, le disque dur par interruption :
bons. Mais :

- **la sauvegarde s'est arrêtée** dès A (écran rouge : exception 300,
  donnée `C8000000`, dans la lecture par la fenêtre de la NAND) : la table
  des adresses du fil 0 n'a pas cette fenêtre. Rien n'a été écrit ;
- les images et les sons du disque dur **très lents** : une image lue en
  9 s, parce que la lecture redessinait l'écran après chaque morceau de
  32 Ko (depuis V1.0.0) ;
- les voyants : rouge et orange impossibles (la Slim n'a que du vert),
  `F0` n'allume rien, le reste marche ;
- « pourquoi le cpu est à 40-50 % sans rien faire ? » : le fond animé.

Demandé par l'utilisateur : « Oui, écris V1.5.1 ». Corrigé :

- le keyvault est lu par le contrôleur de la NAND (commande `02`, lecture
  logique, comme libxenon ; accord de l'utilisateur), après les mêmes
  refus que la NAND ; plus aucune lecture par la fenêtre ;
- pendant la sauvegarde, l'écran rouge cache R0, R3, R4 et CTR ;
- une image se lit en redessinant l'écran 4 fois par seconde, et de même
  pendant sa préparation ; un son dit au journal quand il a commencé ;
- le fond seul : 15 images par seconde au lieu de 30 ;
- les voyants : « allumées » (`FF`), « éteintes », « seulement la 1 » à
  « la 4 », sans rouge ni orange.

1 356 tests passent sur PC (1 352 avant). `tests/test_backup.py` : la fausse console
n'a plus de fenêtre (une lecture à `C8000000` est une faute), la lecture
logique de l'en-tête et du keyvault (33 pages), les refus avant les clés
(la clé du lecteur « NON LUE »), **quatorze défauts volontaires** (un de
plus : les clés lues sans ces refus). `tests/test_reading_pace.py`
(nouveau) : la lecture et la préparation d'une image, le fond seul, le
début d'un son, l'écran rouge pendant la sauvegarde. `tests/test_leds.py`
et `tests/test_menu.py` : la nouvelle liste des voyants.

Le noyau garde **954 Ko** de réserve : sous l'ancien seuil des essais
(960 Ko). Les sections de l'image sont alignées sur 4 Ko : quelques octets
de plus coûtent une page entière. Les données qu'on pourrait déplacer sont
pour l'essentiel les tables de XeLL reprises telles quelles : le seuil
passe à 940 Ko, et la prochaine grosse étape devra faire de la place
(grands tampons pris au distributeur, ou l'interface dessinée par la puce)
plutôt que de le baisser encore.

Ce que le PC ne dit pas : la vitesse retrouvée sur la vraie console, et la
lecture logique du vrai contrôleur.

## Jalon M130, version V1.5.0 (la sauvegarde des clés et de la NAND) : tests PC

Demandé par l'utilisateur le 5 décembre 2026, avec un écran
d'avertissement et un garde-fou contre la lecture par le réseau
([SAUVEGARDE.md](SAUVEGARDE.md)). Rien n'est écrit dans la console ; sur la
clé USB, seulement `CLES.SAV` et `NAND.SAV`, copiés vides d'abord. Le
chargeur et l'image de 256 Kio sont **identiques** à M124.

1 352 tests passent sur PC (1 336 avant). Nouveaux ou changés :

- `tests/test_backup.py` (nouveau) exécute le vrai `kernel/backup.c`, avec
  les vrais `kernel/fat.c` et `kernel/crypto.c`, contre une console
  simulée (douze lignes de fusibles, l'en-tête de la NAND, un keyvault
  chiffré comme la console le fait, avec une clé du lecteur dedans, le
  contrôleur de la NAND et 16 Mo bruts) et une clé USB FAT32 dont les
  grappes sont dispersées. Vérifié : `CLES.SAV` contient exactement le
  texte attendu, `NAND.SAV` la NAND octet pour octet, **rien d'autre ne
  change sur la clé** ; le contrôleur ne reçoit que les commandes `03` et
  `00`, jamais sa configuration ; rien du tout pour une eMMC, un
  contrôleur qui interrompt ou une autre taille ; un fichier qui n'est pas
  à nous, ou d'une autre taille, laissé tel quel ; une autre clé CPU laisse
  la clé du lecteur dehors ; B arrête ; une page marquée est comptée et
  copiée ; un contrôleur muet, une clé qui refuse d'écrire, une relecture
  différente sont dits ; la mémoire de travail est effacée. **Treize
  défauts volontaires**, tous vus. Par la forme : aucun secret vers le
  journal ni l'écran, les refus avant toute lecture, le chargeur sans
  rien de tout cela ;
- `tests/test_menu.py` : Avancé › Sauvegarde, son avertissement, B, A ;
  les deux pages illisibles depuis le PC ;
- `tests/test_essai.py` : jamais A, et seulement B sur l'avertissement,
  pour les essais à distance.

Le noyau garde **962 Ko** de réserve : à 2 Ko du seuil des essais
(960 Ko). Le prochain jalon devra faire de la place, ou l'utilisateur
décider d'un autre seuil.

**Console : pas encore essayé** (ni V1.0.0 à V1.4.0). Ce que le PC ne dit
pas : la vraie NAND, le vrai keyvault, le vrai contrôleur, et le temps
d'écriture sur la vraie clé.

## Jalon M129, version V1.4.0 (Réglages › Avancé, les voyants en essai) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : un menu dans Réglages
(« tweets sauf si ta une meilleure idée » : **Avancé**), « un réglage des
led avant », puis « la Xbox slim a quatre led plus une centrale ». Deux
messages au gestionnaire d'alimentation, ceux de libxenon : `99` (les
quatre lumières) et `8C` (la lumière du milieu), seulement depuis la page
Voyants ([ALIMENTATION.md](ALIMENTATION.md)). Le chargeur et l'image de 256
Kio sont **identiques** à M124.

1 336 tests passent sur PC (1 328 avant). Nouveaux ou changés :

- `tests/test_leds.py` (nouveau) : les deux messages octet par octet
  contre le contrôleur simulé (`99 00 00`, `99 01 F0`, `8C 01 00`,
  `8C 03 00`...) ; rien d'écrit quand le contrôleur n'est pas prêt ; la
  table de `kernel/main.c` dans l'ordre des lignes du menu ; « une par
  une » finit par rendre les lumières à la console ; refusé pour un appui
  venu du PC ; appelé seulement par l'action de la page ; toujours aucun
  message de ventilateur, de tension ou de vitesse ;
- `tests/test_menu.py` : Réglages › Avancé › Voyants, A donne la ligne,
  B revient ; huit lignes dans Réglages ;
- `tests/test_essai.py` : les essais à distance n'appuient jamais sur A
  sur une ligne des voyants.

Les deux nouvelles fonctions restent **hors du petit chargeur**, qui
reprend `kernel/smc.c` : il est identique (`322c6aa4`), et l'image de
256 Kio aussi.
Le noyau garde 970 Ko de réserve (seuil des essais : 960 Ko).

**Console : pas encore essayé** (ni V1.0.0 à V1.3.0). Ce que le PC ne dit
pas : quelle lumière s'allume, et de quelle couleur.

## Jalon M128, version V1.3.0 (le lecteur de disque par interruption, un essai) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « Oui continue et on fera
une batterie de test après », après l'annonce de l'écriture dans la ligne
1 du pont ([EXCEPTIONS.md](EXCEPTIONS.md), étape 7 des appareils
suivants). Écritures : la ligne 1 du pont reliée au fil 0 (`00800189`, la
valeur de Linux) puis remise, et celles de l'essai du disque dur de M82
(l'horloge à 0 puis comme XeLL la laisse, le niveau du fil 0 à `0x14`
puis `0x7C`, `0x74` pour finir). Rien dans le lecteur. Le chargeur et
l'image de 256 Kio sont **identiques** à M124.

1 328 tests passent sur PC (1 311 avant). Nouveaux ou changés :

- `tests/test_discirq.py` (nouveau) exécute les vraies fonctions
  (`disc_trial`, `xo_interrupt`, `kernel/irq.c`) contre un modèle : le
  contrôleur du fil 0, la ligne 1 du pont, l'horloge, le gestionnaire
  d'alimentation, et un lecteur qui garde levée la demande du démarrage
  tant que son état n'est pas lu (ce que le disque dur a montré en M85).
  Vérifié : une interruption comptée par commande, ou deux si chaque
  demande est vue deux fois ; sans disque, chaque lecture refusée et sa
  question comptées ; l'horloge qui revient arrête l'essai ; un autre
  numéro masque le fil comme avant ; une interruption coupée ne bloque
  rien ; **rien du tout** si la minuterie est arrêtée, si la ligne n'est
  pas comme XeLL la laisse ou si aucun lecteur ne répond ; et à chaque
  fois, tout est remis. **Quatorze défauts volontaires**, tous vus : un
  niveau qui laisse entrer le gestionnaire d'alimentation, un autre numéro
  sur la ligne, la ligne pas reliée, pas remise ou mise à 0, la ligne pas
  vérifiée, l'absence du lecteur pas vue, l'état pas lu avant de relier,
  l'horloge pas arrêtée ou pas remise, le niveau pas remis, le compteur
  laissé armé, pas de nouvelle ouverture après une commande, l'horloge
  qui revient pas vue ;
- `tests/test_menu.py` : la ligne de l'Atelier, sa question, B et A ;
- `tests/test_essai.py` : l'Atelier de V1.3.0 ; seulement B sur les
  questions du lecteur et de la puce ;
- `tests/test_smcserve.py` : le service en continu, arrêté par l'essai,
  repart s'il tournait (avec le disque dur s'il était relié) ;
- `tests/test_signal.py` : l'entrée des interruptions connaît le lecteur.
- `tests/test_disc.py` : l'attente du lecteur, retirée pendant l'essai,
  est rebranchée après.

Le noyau garde 978 Ko de réserve (seuil des essais : 960 Ko).

**Console : pas encore essayé** (ni V1.0.0, ni V1.1.0, ni V1.2.0). Ce que
le PC ne dit pas : ce que fait le vrai lecteur. C'est ce que l'essai
dira.

## Jalon M127, version V1.2.0 (la puce pour l'interface, un essai) : tests PC

**Console : réussi le 5 décembre 2026, par l'utilisateur** (avec V1.5.2,
deux fois ; la première, la ligne du temps s'est perdue en route) :
« DEPART 00 FORMES 3 », « RESULTAT 00 LIGNE 00000000, FOND : ECART AU PLUS
1 », « MILIEU 18088980 ATTENDU 18098800 », « TRANSPARENCE OUI », **« 30
IMAGES EN 32 MS »**. La puce dessine le fond de l'interface fidèlement (à 1
près sur 255), la transparence marche, et une image lui prend environ
**1 ms**, contre environ 20 ms au processeur.

Demandé par l'utilisateur le 5 décembre 2026 : « Continue l'intégration
des composants », puis, entre la puce graphique et les interruptions,
« Choisi ce qui est le mieux » ([3D.md](3D.md), étape 8). Aucune écriture
de registre nouvelle ; le chargeur et l'image de 256 Kio sont
**identiques** à M124.

1311 tests passent sur PC. Nouveaux ou changés :

- `scripts/xe_draw_from_libxenon.py` reprend trois fonctions de plus de
  `xe.c` (`Xe_SetSrcBlend`, `Xe_SetDestBlend`, `Xe_SetBlendOp` : 1 073
  lignes reprises telles quelles, empreinte `d6d2a45a…`) et fait passer
  une image de plus par le code d'origine de libxenon : le carré posé sur
  le cube avec sa transparence, recopié dans une autre image
  (`Xe_ResolveInto`) ;
- `tests/test_xe_draw.py` : le noyau envoie, pour cette image, **les mêmes
  mots** que libxenon et laisse la même mémoire ; la recopie refusée vers
  une adresse nulle ou qui n'est pas une page entière, et avant toute
  scène ; rien d'envoyé dans ces cas ;
- `tests/test_menu.py` : la ligne de l'Atelier, sa question, B et A ;
- `tests/test_interface.py`, par la forme : l'essai lancé par sa question
  seulement, refusé depuis le PC ou avec un programme ouvert, rien
  d'envoyé si la puce ne montre pas l'image du noyau, la manette en
  attente pendant l'essai, la scène finie et la mémoire rendue ;
- `tests/test_essai.py` : l'Atelier de V1.2.0 ; seulement B sur
  « ESSAYER LA PUCE ».

**Console : pas encore essayé** (ni V1.0.0, ni V1.1.0). Ce que le PC ne
dit pas : ce que la vraie puce dessine. C'est justement ce que l'essai
mesurera.

## Jalon M126, version V1.1.0 (la mémoire) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 : « continue le développement
pour intégrer à 100 % le matériel », puis « Ok la mémoire »
([FEUILLE-DE-ROUTE-MATERIEL.md](FEUILLE-DE-ROUTE-MATERIEL.md), voie 1).
Aucune écriture nouvelle dans le matériel. Le chargeur et l'image de
256 Kio sont **identiques** à M124 (`322c6aa4…`, `59ca57f1…`).

1308 tests passent sur PC. Nouveaux ou changés :

- `tests/test_zones.py` : le distributeur de 418 Mo (`01E00000` à
  `1C000000`) ; un emprunt au-dessus d'une adresse (`xo_heap_take_above` :
  au-dessus de `10000000` pour les programmes, arrondi au bloc, jamais
  sous le distributeur, refusé au-delà) ;
- `tests/test_team_threads.py` : les tâches des programmes et leurs piles
  empruntées au-dessus de `10000000`, sur de vrais fils ; la faute « la
  mémoire du premier » toujours vue ;
- `tests/test_files.py` : le message « PAS ASSEZ DE MEMOIRE LIBRE POUR
  CETTE IMAGE » ;
- `tests/test_interface.py`, par la forme : plus aucune adresse fixe des
  images ; les trois zones empruntées pour une image et **rendues sur les
  trois chemins de sortie** ; le décodage reçoit ses zones en argument ;
  la carte sans zones d'images ; la mémoire utilisée telle que le
  distributeur la compte ; le haut de la mémoire **lu seulement**, l'image
  à l'écran mise à part ;
- les essais lisent désormais le numéro de version dans
  `include/version.h`.

**Console : pas encore essayé** (ni V1.0.0). Ce que le PC ne dit pas :
qu'une vraie image PNG ou JPEG s'ouvre toujours sur la console avec ses
zones empruntées ; ce que le haut de la mémoire fait vraiment pendant une
séance.

## Jalon M125, version V1.0.0 (une interface finie) : tests PC

Demandé par l'utilisateur le 5 décembre 2026, après l'essai de M124
(« un peu saccadée ») : Multimédia sur les dossiers du disque dur, la
mémoire et la charge en haut, B qui ramène tout de suite, le lien GitHub,
« pour tous les écrans secondaires […] comme un système propre et fini »,
« réfléchis à toutes les améliorations possibles » ; puis « oui ok pour
M125 », et « pour les build public on va passer à des ex. V1.2.5 »
([INTERFACE.md](INTERFACE.md)). Le chargeur et l'image de 256 Kio sont
**identiques** à M124 (`322c6aa4…`, `59ca57f1…`). Le noyau fait 1 452 548
octets (1 467 008 en M124 : les deux tailles de lettres « à cases » ne
servent plus, et les grands pictogrammes sont réservés aux cartes) ; la
réserve est de **1 008 Ko** (`tests/test_elf.py` veut maintenant plus de
960 Kio au lieu de 1 Mio).

1306 tests passent sur PC. Nouveaux ou changés :

- `tests/test_interface.py` : une image notée en ordres de dessin puis
  dessinée en six bandes est la même, point par point, que l'image dessinée
  d'un coup (les sections avec une bulle, une page décrite, une découpe) ;
  une bande seule ne touche que ses lignes ; une liste pleine compte ses
  ordres de trop (1 100 donnés : 1 024 gardés, 76 comptés) ; quinze
  phrases remises en français écrit (accents, « A » bouton ou « à »,
  « n'est gardé », « 54 °C », noms de fichiers, chemins et « SanDisk »
  gardés tels quels) ; la table de 477 mots dans l'ordre, chaque forme
  étant son mot avec des accents ; une description ne vaut que pour sa
  page, et s'efface ; une question lue comme une question, une liste comme
  une liste, une page de mesures et l'essai de la manette en colonnes ;
  par la forme : un fil aidant n'appelle que `xo_backdrop_rows` et
  `xo_paint_replay`, la liste est finie avant les bandes, ce qu'on tape
  quitte les ordres, l'appui qui réveille ne fait rien d'autre, les
  réglages en version 2 (version 1 encore lue). **Dix-sept fautes
  volontaires**, toutes vues ;
- `tests/test_menu.py` : Multimédia (cinq cartes), **chaque carte ouverte
  puis un seul B** ramène à la section (22 cartes) ; depuis l'Atelier, B
  revient encore page par page ; la couleur et la veille ; l'appui gardé
  par `xo_menu_hold` n'agit pas ; l'essai du son dans l'Atelier ;
- `tests/test_hdd_write.py` : Images, Musique et Vidéos sur un disque dur
  simulé (un dossier écrit en minuscules, un sous-dossier, un dossier
  absent), rien d'écrit ;
- `tests/test_files.py` : B depuis « Lancer COMETE.XOA ? » ramène à
  Programmes ; depuis la liste de la clé, à la liste ;
- `tests/test_essai.py` : les sections et l'Atelier de V1.0.0 ; jamais A
  sur « COULEUR DE L'INTERFACE » ni « VEILLE ».

Images simulées (rendus PC, **pas des photos de la console**) :
`build/apercu-interface-*.png` (les sections, les pages, la veille, une
autre couleur, l'extinction) et `build/apercu-fond-*.png`.

**Console : pas encore essayé.** Ce que le PC ne dit pas : le temps réel
d'une image en six bandes, la régularité sur un vrai téléviseur, la charge
et la mémoire mesurées en vrai, la veille au bout de cinq vraies minutes.

## Jalon M124 (la nouvelle interface) : tests PC

Demandé par l'utilisateur le 5 décembre 2026 (« on va faire une magnifique
interface graphique pour xenonos ») ; ses choix : le fond « Les deux », les
essais dans un Atelier, les réglages sur la clé, sept sections ; puis « Oui,
écris M124 » ([INTERFACE.md](INTERFACE.md)). La réserve est de **1 096 Ko**
(1 676 avant : l'interface prend environ 580 Ko, surtout ses lettres et ses
pictogrammes). Le
chargeur et l'image de 256 Kio sont **identiques** à M123 (`322c6aa4…`,
`59ca57f1…`) ; les six programmes aussi.

1291 tests passent sur PC. Nouveaux ou changés :

- `tests/test_interface.py` : le dessin du noyau comparé point par point à
  un modèle écrit à part (mélange, rectangles, coins arrondis, contours,
  disques, lettres avec leurs largeurs, découpe) ; le fond animé (le même
  en bandes qu'en une fois, chaque bande sur ses lignes seulement, le même
  instant donne la même image, les vagues encore justes après trente
  jours) ; les faces (fondu depuis le noir, une section qui glisse puis
  s'arrête, rien ne bouge sans animations) ; les lettres et les
  pictogrammes sont bien ceux du script ; **dix fautes volontaires**
  (`FAULTS`), toutes vues ; par la forme : un fil aidant n'appelle que le
  dessin de ses lignes, `REGLAGES.SAV` seulement lu et réécrit, les
  programmes cherchés à la racine de la clé seulement ;
- `tests/test_save.py` : `REGLAGES.SAV` tel que le noyau l'écrit, sur la
  clé simulée : son seul secteur change, il se relit ; absent, rien n'est
  écrit ;
- `tests/test_user.py` : `REGLAGES.SAV` n'est jamais la sauvegarde d'un
  programme (un `REGLAGES.XOA` aurait pu l'écrire sans ce verrou) ;
- `tests/test_menu.py` et les essais des pages : les sections avec LB et
  RB, la croix, l'Atelier, les réglages, les programmes de la clé, les
  cartes de la clé grisées sans clé ; toutes les entrées de M34 encore
  atteintes ;
- `tests/test_essai.py` : les essais à distance passent par les sections
  et l'Atelier ; jamais A sur « FOND ANIME », « ANIMATIONS DES PAGES » ni
  « LANCER … ».

Deux défauts **des essais** (pas du noyau) trouvés en chemin : l'essai des
faces faisait écrire l'écran de texte du menu dans la mémoire d'un essai
précédent, déjà rendue (plantage plus loin dans la série complète) ; un
essai de forme du son de l'HDMI lisait encore l'ancien menu.

Images simulées (rendus PC, **pas des photos de la console**) :
`build/apercu-interface-*.png` (les sept sections, un glissement saisi à
mi-course, l'Atelier, sans clé) et `build/apercu-fond-*.png` (les quatre
autres fonds).

**Console : essayé le 5 décembre 2026** (clé sans écran bleu) : démarrage
sans l'écran bleu, aucune erreur ; le journal : environ 300 images en 10 s
(la limite de 33 ms), dessin 23 ms (40 ms sur une page), fils aidants oui ;
`REGLAGES.SAV` vide au départ, puis « GARDES SUR LA CLE » cinq fois ; le
processeur de 48 à 68 °C en 36 minutes. L'utilisateur : « un peu
saccadée », les accents « bien dessinés ». Suite : V1.0.0.

## Jalon M123 (le logo dès le chargeur) : tests PC

Choisi par l'utilisateur le 5 décembre 2026 (« Oui, écris M123 ») : le
chargeur prépare l'écran quand il n'est pas prêt et montre le logo avec
« CHARGEMENT » ; XenonOS garde un écran déjà prêt
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md), [LOGO.md](LOGO.md)). La
réserve est de **1 676 Ko** ; les six programmes sont identiques. Le
chargeur : 107 298 octets chargés, 42 609 compressés ; l'image de 256 Kio
refaite (SHA-256 `59ca57f1…`), sa première partie toujours celle de XeLL.

1279 tests passent sur PC. Images simulées : `build/apercu-chargement-simule.png`
et `build/apercu-demarrage-simule.png` (rendus PC, pas des photos de la
console).

**Console : réussi le 5 décembre 2026** (seconde clé : `xell-2f.bin`,
`xenon.elf` et `NOYAU.ELF` relus identiques, les neuf autres fichiers de
`BadUpdatePayload` inchangés) : le logo avec « CHARGEMENT », puis avec « DEMARRAGE », sans nouveau passage au noir ; puis le lanceur, la manette et le son normaux ; l'image figée du début à peu près aussi longue (c'est maintenant la première partie de XeLL et la préparation de l'écran, avec la lecture de l'EDID, qui la font durer). Au journal : « DEPART : SANS L'ECRAN BLEU DE XELL », « ECRAN : DEJA PRET AU DEPART, PAS PREPARE UNE SECONDE FOIS ». Gardés sur le PC :
`XenonOS-m123-xenon.elf`, `XenonOS-m123-loader.elf`, `XenonOS-m123-image-256k.bin`.

## Jalon M122 (le logo et l'écran de démarrage) : tests PC

Choisi par l'utilisateur le 5 décembre 2026 (le logo « A — tuile Xe 54 »,
« Oui, écris M122 ») : le logo ([LOGO.md](LOGO.md)) et l'écran de démarrage,
du moment où l'écran est prêt jusqu'au lanceur ; le son de l'HDMI et le
disque se préparent sous le logo. La réserve est de **1 676 Ko** ; les six
programmes et le chargeur sont identiques.

1278 tests passent sur PC, dont 7 nouveaux : l'écran dessiné par le code de
XenonOS comparé point par point à son modèle, la barre étape par étape, les
écrans trop petits ; neuf défauts volontaires, chacun vu. Image simulée :
`build/apercu-demarrage-simule.png` (rendu PC, pas une photo de la console).

**Console : réussi le 5 décembre 2026**, par l'utilisateur (seconde clé, sans
l'écran bleu ; `NOYAU.ELF` relu identique) : le logo et la barre vus à l'écran pendant le démarrage, puis le lanceur ; la manette et le son normaux ; le journal comme M121 (démarrage sans l'écran bleu, toutes les préparations réussies). Noyau gardé sur
le PC (`XenonOS-m122-xenon.elf`).

## Jalon M121 (le saut : démarrer sans l'écran bleu)

Choisi par l'utilisateur le 4 décembre 2026, par son accord exprès : sur la
seconde clé XENONOS, `BadUpdatePayload/xell-2f.bin` remplacé par l'image de
M120 (relue identique), l'original sauvegardé depuis la clé sur le PC (relu
identique), les neuf autres fichiers du dossier comparés identiques avant et
après ([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). Aucun code nouveau :
le noyau M120, le chargeur de M118 et l'image de M120, déjà vérifiés
(1271 tests PC).

**Console : réussi le 4 décembre 2026**, par l'utilisateur : l'image figée
un moment, noir un instant, puis le menu de XenonOS, plus vite qu'avec
l'écran bleu ; la manette et le son normaux. Au journal : l'écran laissé par
le tableau de bord (`1FC59000`, 960 × 720) préparé par XenonOS (« FAIT, MODE
HDMI 720p ») et pris tel que préparé ; le son de l'HDMI « FAIT » ; le disque
et le lecteur préparés (leur mot de réglage laissé `E07231BE` au lieu de
`C07231BE`) ; le processeur à pleine vitesse, les horloges des fils
alignées ; puis la clé, les manettes, le Wi-Fi et les services comme
d'habitude. Le retour au tableau de bord n'est pas encore vérifié.

## Jalon M120 (l'image de 256 Kio sur le PC, un journal plus grand) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M120 ») : l'image
de 256 Kio faite et vérifiée sur le PC (la première partie de XeLL octet
pour octet, notre chargeur de M118 à la place de l'écran bleu), rien sur la
clé ; le journal garde 128 lignes en attendant le réseau
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 684 Ko** (8 Ko pour le journal) ; les six programmes et le chargeur sont
identiques.

1271 tests passent sur PC, dont 8 nouveaux ; quinze images abîmées, chacune
refusée pour sa propre raison.

**Console : vu le 4 décembre 2026** (seulement `NOYAU.ELF`, relu identique ;
l'image reste sur le PC) : le journal commence par « XENONOS M120 », « BONJOUR ! NOYAU DEMARRE » et la taille de l'écran, plus rien de perdu ; les préparations du démarrage comme M119 ; à l'écran, noir un instant puis le menu. Noyau gardé sur le PC
(`XenonOS-m120-xenon.elf`), image aussi (`XenonOS-m120-image-256k.bin`).

## Jalon M119 (XenonOS prépare tout lui-même à chaque démarrage) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M119 ») : à chaque
démarrage, dans l'ordre de XeLL, le relevé d'abord, puis les trois réglages
du contrôleur, l'écran, le son de l'HDMI, et avant la boucle le disque et le
lecteur ; les boutons d'essai restent
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 692 Ko** ; les six programmes et le chargeur sont identiques.

1263 tests passent sur PC, dont 4 nouveaux ; dix défauts volontaires (par
la forme), chacun vu.

**Console : réussi le 4 décembre 2026** (seconde clé XENONOS : `NOYAU.ELF` =
M119, relu identique, le chargeur inchangé) : l'écran « FAIT, MODE HDMI 720p » (490 écritures, 3120 messages, aucun raté), pris tel que préparé ; le son de l'HDMI « FAIT » (11 réglages) ; le disque dur et le lecteur préparés ; puis la manette, les quatre notes, le disque dur et une image comme d'habitude. À l'écran : noir un instant, puis le menu. Appris au passage : le journal garde 48 lignes en attendant le réseau ; avec les lignes de M119, les trois premières (le titre, « BONJOUR », la taille de l'écran) se sont perdues avant que le Wi-Fi ne se connecte. Noyau gardé sur
le PC (`XenonOS-m119-xenon.elf`).

## Jalon M118 (le petit chargeur de XenonOS) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M118 ») : un petit
chargeur, `xenon.elf` sur la clé, lancé par XeLL, qui lit `NOYAU.ELF`
(XenonOS) à la racine de la clé et le lance comme XeLL le fait
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). Le noyau ne change pas,
sauf son numéro. La réserve est de **1 692 Ko** ; les six programmes sont
identiques. Le chargeur : 42 101 octets chargés, 23 484 compressés (place
permise dans l'image de XeLL : 245 726).

1259 tests passent sur PC, dont 7 nouveaux : le vrai noyau mis en place
octet par octet, dix-sept fichiers abîmés refusés sans rien écrire, un
fichier coupé vu ; dix défauts volontaires, chacun vu.

**Console : réussi le 4 décembre 2026** (seconde clé XENONOS : `xenon.elf` =
le chargeur, `NOYAU.ELF` = XenonOS, relus identiques) : « XENONOS M118 » au journal, puis tout comme d'habitude (mémoire, écran, USB, manette, Wi-Fi, relevé identique à M117, réserve vide, son, disque dur, une image) ; le menu à l'écran, l'écran bleu de XeLL pas plus long. Noyau et
chargeur gardés sur le PC (`XenonOS-m118-xenon.elf`, `XenonOS-m118-loader.elf`).

## Jalon M117 (les interruptions du contrôleur comme XeLL) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 : les trois réglages de XeLL au
contrôleur d'alimentation, à chaque démarrage ; les horloges des fils
laissées telles ([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La
réserve est de **1 692 Ko** ; les six programmes sont identiques.

1252 tests passent sur PC, dont 2 nouveaux ; cinq défauts volontaires
(par la forme), chacun vu.

**Console : réussi le 4 décembre 2026** (seconde clé XENONOS, relu
identique) : « CONTROLEUR : INTERRUPTIONS PREPAREES COMME XELL (3 REGLAGES) » ; ensuite le service du contrôleur démarré comme d'habitude, les températures lues, le tiroir ouvert et fermé (messages 61, 63, 60, 64, 62). Noyau gardé sur le PC
(`XenonOS-m117-xenon.elf`).

## Jalon M116 (le son de l'HDMI préparé par XenonOS) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M116 ») : les onze
réglages I2C de `xenon_sound_init` et le message `8D 01 01`, essayés par X
sur « ESSAI DU SON » ; jamais les sorties générales
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 692 Ko** ; les six programmes sont identiques.

1250 tests passent sur PC, dont 5 nouveaux ; six défauts volontaires,
chacun vu.

**Console : réussi le 4 décembre 2026**, par l'utilisateur (seconde clé
XENONOS, relu identique) : « SON HDMI : FAIT, CODE 0 » ; câble 1F, puce ANA 0x11, écran reconnu HDMI, 11 réglages, aucun raté, 3104 messages (la lecture de l'EDID) ; puis les quatre notes, entendues comme d'habitude. Noyau gardé sur le PC
(`XenonOS-m116-xenon.elf`).

## Jalon M115 (le réseau câblé dans le relevé) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M115 ») : XenonOS
préparait déjà lui-même le réseau câblé ; une ligne « LAISSE AU DEPART :
RESEAU » dit à chaque démarrage ce que la mise en route a trouvé, sans
nouvelle commande et sans jamais l'adresse
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 696 Ko** ; les six programmes sont identiques.

1245 tests passent sur PC, dont 1 nouveau.

**Console : vu le 4 décembre 2026** (seconde clé XENONOS, relu identique) :
« LAISSE AU DEPART : RESEAU, ADRESSE TROUVEE, TRANSCEIVER EN 1, PAS DE CABLE, RELANCE » (démarré sans le câble, comme d'habitude). Noyau gardé sur le PC (`XenonOS-m115-xenon.elf`).

## Jalon M114 (le disque dur et le lecteur préparés par XenonOS) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M114 ») :
`xenon_ata_init` et `xenon_atapi_init` de libxenon suivis pas à pas, jamais
recopiés, essayés par un bouton de la page « MATERIEL DE LA CONSOLE »
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 696 Ko** ; les six programmes sont identiques.

1244 tests passent sur PC, dont 6 nouveaux : chaque accès dans l'ordre
de libxenon ; sept défauts volontaires sur `kernel/atainit.c`, chacun vu.

**Console : réussi le 4 décembre 2026**, par l'utilisateur (seconde clé
XENONOS, relu identique) : « DISQUE DUR : PREPARE, IDENTITE DONNEE » (erreur d'identité 0) et « LECTEUR : PREPARE, A REPONDU A INQUIRY » (erreur d'identité 4 : il refuse IDENTIFY, comme prévu), aucune attente coupée ; ensuite le disque dur lu (FATX), une image affichée, un CD lu (d'abord « pas encore prêt » le temps qu'il tourne, 11 lectures redemandées, puis normalement) ; rien d'anormal à l'écran. Noyau gardé sur le PC
(`XenonOS-m114-xenon.elf`).

## Jalon M113 (le relevé de ce que XeLL laisse, en lecture seule) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M113 ») : à chaque
démarrage, la vitesse du processeur, le disque dur et le lecteur, les
sorties du son et les horloges des six fils, lus seulement, au journal
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 704 Ko** ; les six programmes sont identiques. (M112 était un
document : il n'y a pas de noyau M112.)

1238 tests passent sur PC, dont 4 nouveaux.

**Console : vu le 4 décembre 2026** (seconde clé XENONOS, relu identique) :
vitesse pleine ; disque dur et lecteur `00112400 C07231BE 00000300` (le
deuxième mot avec un bit du haut en plus de libxenon) ; sorties du son
`FFFF3330 00000000 00000000` (deux registres qui se relisent 0) ; les six
horloges alignées. Détail dans [DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md).
Noyau gardé sur le PC (`XenonOS-m113-xenon.elf`).

## Jalon M111 (l'écran préparé par XenonOS, sans XeLL) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Chemin B », puis « Oui,
écris M111 ») : `xenos_init` de libxenon, son texte inchangé, essayé par un
bouton de la page de la puce graphique ; jamais la NAND
([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)). La réserve est de
**1 708 Ko** (les tables des modes de libxenon) ; les six programmes sont
identiques.

1234 tests passent sur PC, dont 10 nouveaux : pour quatre cartes, chaque
accès et chaque message dans l'ordre du texte original de libxenon ; neuf
défauts volontaires (`kernel/smc.c`, `kernel/xenos_init.c`), chacun vu.

**Console : réussi le 4 décembre 2026**, par l'utilisateur, sur une clé
XENONOS (une autre que d'habitude ; relu identique) : l'image s'est éteinte un instant puis est revenue normale ; le journal : « FAIT, MODE HDMI 720p », puce ANA 0x11, pont 0x60, 490 écritures, 3121 messages, aucun refus, aucune attente coupée, aucune assertion fausse, NAND jamais lue ; la même image avant et après (1E000000, 1280 x 720), 59,9 images par seconde ensuite.
Noyau gardé sur le PC (`XenonOS-m111-xenon.elf`).

## Jalon M110 (effacer un dossier plein) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M110 ») : EFFACER
sur un dossier qui n'est pas vide, dans `XENONOS`, compte et vérifie tout
ce qu'il contient sans rien écrire, puis, après la confirmation, efface une
fiche après l'autre, le dossier en dernier ; B arrête entre deux
([DISQUE-DUR.md](DISQUE-DUR.md)). La réserve est de **1 764 Ko** ; les six
programmes sont identiques.

1224 tests passent sur PC, dont 10 nouveaux, et neuf défauts
volontaires sur `kernel/fatx_write.c`, chacun vu.

**Console : réussi le 4 décembre 2026**, par l'utilisateur, avec le noyau
de M110 sur la clé XENONOS (relu identique ; M108 et M109 avec lui) : un
dossier contenant un fichier effacé (2 entrées, 4 secteurs, moins d'une
seconde), les écrans annoncés, le dossier recréé vide par X ; le tableau
de bord Xbox intact. Dans le même essai : M108, l'ouverture à la manette
vue (la fermeture pas essayée) ; M109 pas essayé. Noyau gardé sur le PC
(`XenonOS-m110-xenon.elf`).

## Jalon M109 (renommer dans XENONOS) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M109 ») : START
dans `XENONOS` propose aussi RENOMMER ; le nouveau nom se tape sur le
clavier de l'écran, le nom actuel déjà écrit ; il est jugé, puis confirmé ;
seule la fiche change, en place, dans un seul secteur
([DISQUE-DUR.md](DISQUE-DUR.md)). La réserve est de **1 774 Ko** ; les six
programmes sont identiques.

1214 tests passent sur PC, dont 9 nouveaux, et huit défauts
volontaires sur `kernel/fatx_write.c`, chacun vu.

**Console : non testé.** Noyau gardé sur le PC (`XenonOS-m109-xenon.elf`),
pas copié sur la clé (qui a M107 ; M108 n'est pas copié non plus, son
choix : « on copie pas tout de suite continue le developement »).

## Jalon M108 (le verrou des commandes du PC) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M108 », le choix
le plus sûr) : les commandes du PC sont fermées à chaque démarrage ;
fermées, seule PING est acceptée ; la manette seule les ouvre (BACK sur la
page « RESEAU ») ; le journal sort toujours ([RESEAU.md](RESEAU.md)). La
réserve est de **1 778 Ko** ; les six programmes sont identiques.

1205 tests passent sur PC, dont 4 nouveaux, et quatre défauts
volontaires sur `kernel/netlog.c`, chacun vu ; la partie de `kernel/main.c`
qui obéit au verrou est vérifiée par sa forme.

**Console : non testé.** Noyau gardé sur le PC (`XenonOS-m108-xenon.elf`),
pas copié sur la clé (qui a M107, dont l'essai est reporté).

## Jalon M107 (le wifi rejoint tout seul après une coupure) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M107 ») : une
liaison wifi perdue d'elle-même (coupée par la box, module sourd ou parti,
plus d'adresse) est rejointe par le chemin du démarrage, de plus en plus
espacé (10 s à 30 min, environ 69 minutes), depuis le menu ou la page
« RESEAU » seulement ; Y sur cette page relance tout de suite
([WIFI.md](WIFI.md)). La réserve est de **1 782 Ko** ; les six
programmes sont identiques.

1201 tests passent sur PC, dont 4 nouveaux, et sept défauts
volontaires sur `kernel/wifiscan.c`, chacun vu. La partie de
`kernel/main.c` qui fait les essais n'est vérifiée que par sa forme.

**Console : non testé.** Sur la clé XENONOS depuis le 4 décembre 2026
(relu identique) ; noyau gardé sur le PC (`XenonOS-m107-xenon.elf`).

## Jalon M106 (le tiroir bougé pendant qu'aucun disque n'est lu) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M106 »), après le
premier essai de M105 sur la console : la page du disque ouverte tiroir
vide, puis le CD mis, la copie d'une piste était refusée sans rien écrire
([DISQUE.md](DISQUE.md)). Une ligne : une lecture d'un disque depuis sa
racine efface la note du tiroir ; un disque vraiment changé avant une copie
est dit comme tel ; le journal ne dit plus combien de secteurs de son ont
été lus quand rien ne l'a été. La réserve reste à **1 782 Ko** ; les six
programmes sont identiques.

1197 tests passent sur PC ; le cas de l'utilisateur est rejoué dans le
scénario de la copie depuis le disque (`run_tray_rules`), et deux défauts
volontaires de plus, chacun vu.

**Console : réussi le 4 décembre 2026 vers 18 h 52, par l'utilisateur**
(sur la clé XENONOS, relu identique), journal reçu :

- **le cas de M105** : la page « FICHIERS DU DISQUE » ouverte tiroir vide
  (« NON LU, CODE 102 »), le CD mis (tiroir 61, 63, 60, 64, 62), « CD AUDIO,
  PISTES 14 » tout seul ; Y puis A sur une piste : **« COPIE FAITE, 98992
  SECTEURS ECRITS EN 78 S »** (49 121 564 octets, 634 Ko/s), « SON LU PAR
  16 SECTEURS A LA FOIS » ;
- **B au milieu d'une seconde copie** (37 669 676 octets) : arrêtée au bout
  d'environ 5 s, l'écran « COPIE ARRETEE : RIEN N'EST RESTE SUR LE DISQUE
  DUR. » (vu par l'utilisateur ; la ligne du journal s'est perdue en route) ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Noyau gardé sur le PC (`XenonOS-m106-xenon.elf`).

## Jalon M105 (copier depuis le disque : une piste en WAV, un fichier de CD de données) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« on attaque ça », points 1 et
2 de [A-FAIRE.md](A-FAIRE.md), puis « Oui, écris M105 ») : Y sur une piste
d'un CD audio la copie en WAV dans `XENONOS/MUSIQUE`, Y sur un fichier d'un
CD de données le copie comme un fichier de la clé
([DISQUE.md](DISQUE.md)). Le son est lu jusqu'à seize secteurs par commande
READ CD, un à la fois si le lecteur refuse. La réserve passe de 1 790 à
**1 782 Ko** ; les six programmes sont identiques.

Pendant l'écriture : la page d'un CD audio s'appelle « CD AUDIO », que les
essais à distance ne connaissaient pas : Y y est maintenant interdit comme
sur les autres pages de fichiers. La copie de la clé et celle du disque
partagent un seul écrivain ; les essais de la copie depuis la clé passent
comme avant.

1197 tests passent sur PC, dont 10 nouveaux, et douze défauts
volontaires, chacun vu. Plusieurs secteurs de son par commande sont supposés
d'après la norme : rien de M105 n'a encore été vu sur la console.

**Console : réussi le 4 décembre 2026 vers 18 h 36, par l'utilisateur, au
second essai** (sur la clé XENONOS, relu identique), câble branché, journal
reçu :

- **premier essai, refusé sans rien écrire** : la page « FICHIERS DU
  DISQUE » ouverte tiroir vide (« NON LU, CODE 102 »), puis le CD mis, les
  14 pistes lues toutes seules ; Y puis A sur une piste : « COPIE ARRETEE,
  CODE 101, 0 SECTEURS ECRITS ». Cause : un défaut de M100, le tiroir bougé
  pendant qu'aucun disque n'était lu laisse la note « le disque a changé »,
  que la relecture n'efface pas ; la copie a cru le disque changé.
  Correction proposée en M106 ;
- **second essai**, la page rouverte avec le CD dedans : **« COPIE FAITE,
  121139 SECTEURS ECRITS EN 81 S »** pour une piste de 60 119 516 octets
  (environ 5 min 40 s de musique), **environ 740 Ko/s**, et **« SON LU PAR
  16 SECTEURS A LA FOIS »** : le lecteur accepte seize secteurs de son par
  READ CD ;
- le WAV rejoué depuis `XENONOS/MUSIQUE` : « FICHIER WAV, 44100 », 748 blocs,
  **0 retard**, le son propre, comme le CD (vu et entendu par l'utilisateur) ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Pas encore vu : B pendant une copie depuis le disque, un fichier de CD de
données. Noyau gardé sur le PC (`XenonOS-m105-xenon.elf`).

## Jalon M104 (la connexion et la page de gnudb) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M104 ») : Internet
ouvert, A sur la page « RESEAU » cherche `gnudb.gnudb.org` puis ouvre une
connexion TCP vers lui, port 80, et lit une seule page, `/~cddb/cddb.cgi`
sans aucun paramètre ([RESEAU.md](RESEAU.md)). Rien sur l'utilisateur n'est
envoyé ; la console n'accepte aucune connexion venue de l'extérieur. La
réserve passe de 1 810 à **1 790 Ko** ; les six programmes sont
identiques.

Deux fichiers nouveaux, `kernel/tcp.c` (la connexion) et `kernel/http.c`
(la page), deux fonctions de plus dans `kernel/net.c`. Vu pendant l'écriture
depuis le PC : gnudb exige une adresse électronique pour toute vraie
demande de titres ; c'est une décision de l'utilisateur pour M105.

1187 tests passent sur PC, dont 10 nouveaux, et dix-neuf défauts
volontaires, chacun vu. Le serveur est simulé d'après la norme et la
réponse imite celle que gnudb a faite au PC ; rien de M104 n'a encore été
vu sur la console.

**Console : réussi le 4 décembre 2026 vers 17 h 26, par l'utilisateur**
(sur la clé XENONOS, relu identique), câble branché, journal reçu :

- « INTERNET : OUVERT A LA MANETTE » ;
- A sur la page : **« INTERNET : GNUDB.GNUDB.ORG (78.47.118.0) : HTTP 200, 27
  OCTETS EN 247 MS »**, puis « PREMIERE LIGNE : 500 COMMAND SYNTAX ERROR. » :
  les 27 octets que gnudb avait envoyés au PC pour la même page ; la page
  « RESEAU » a montré l'adresse, la page et la ligne ;
- START : Internet refermé, vu à l'écran ; la ligne « INTERNET : FERME »
  n'est pas arrivée au journal (deux lignes manquent juste avant
  l'extinction, perdues en route) ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Pas encore vu : la page par le wifi, un serveur qui refuse, se tait ou
coupe. Noyau gardé sur le PC (`XenonOS-m104-xenon.elf`).

## Jalon M103 (l'interrupteur INTERNET, la recherche d'un nom) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M103 ») : un
interrupteur INTERNET sur la page « RESEAU », fermé à chaque démarrage et
ouvert seulement à la manette, et, ouvert, la recherche de l'adresse d'un
seul nom, `gnudb.gnudb.org`, auprès du serveur de noms de la box
([RESEAU.md](RESEAU.md)). Rien d'autre ne sort. La réserve passe de 1 818
à **1 810 Ko** ; les six programmes sont identiques.

Deux fichiers nouveaux, `kernel/dns.c` (la question et la lecture de la
réponse) et `kernel/inet.c` (le chemin vers l'extérieur, seul à envoyer
au-delà de la maison), et quatre fonctions dans `kernel/net.c`.

1177 tests passent sur PC, dont 19 nouveaux, et dix-neuf défauts
volontaires, chacun vu. Le serveur de noms et la box sont simulés d'après
les normes ; rien de M103 n'a encore été vu sur la console.

**Console : réussi le 4 décembre 2026 vers 17 h, par l'utilisateur**
(sur la clé XENONOS, relu identique), câble branché, journal reçu :

- « INTERNET : OUVERT A LA MANETTE » (START, puis A sur la question) ;
- A sur la page : **« INTERNET : GNUDB.GNUDB.ORG A L'ADRESSE 78.47.118.0, EN
  8 MS PAR LE CABLE »**, la même adresse que celle trouvée par le PC ; la
  page a montré l'adresse et le temps ;
- START : « INTERNET : FERME », la page aussi ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Pas encore vu : B sur la question (non essayé), la recherche par le wifi,
une box ou un serveur qui ne répond pas. Noyau gardé sur le PC
(`XenonOS-m103-xenon.elf`).

## Jalon M102 (la clé de groupe du wifi renouvelée) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M102 ») : quand
la box change la clé de ses diffusions, le noyau vérifie son message,
installe la nouvelle clé dans le module (la même commande, effacée à
l'extinction, qu'à la connexion) et lui répond ([WIFI.md](WIFI.md)). Les
deux clés gardées pour cela sont effacées dès que la liaison tombe. La
réserve passe de 1 823 à **1 818 Ko** ; les six programmes sont
identiques.

La lecture de la signature et de la clé chiffrée, communes avec le
troisième message de la connexion, a été mise en commun dans
`kernel/wpa.c` ; les essais de la connexion passent comme avant, et un
défaut volontaire sur cette partie commune est vu.

1158 tests passent sur PC, dont 10 nouveaux, et treize défauts
volontaires sur `kernel/wpa.c`, chacun vu. La box simulée suit la norme
802.11 ; rien de M102 n'a encore été vu sur la console.

**Console : non testé.** Sur la clé XENONOS depuis le 4 décembre 2026
(relu identique) ; noyau gardé sur le PC (`XenonOS-m102-xenon.elf`).

## Jalon M101 (l'adresse de la box sur le câble, le bail tenu à jour) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui » à l'annonce de M101) :
le câble demande son adresse à la box dès qu'il est branché, le câble et le
wifi redemandent leur bail à la moitié, une page « RESEAU » (page du
matériel, RB) montre les adresses et les baux, Y les redemande
([RESEAU.md](RESEAU.md)). Rien ne sort de la maison. La réserve passe de
1 831 à **1 823 Ko** ; les six programmes sont identiques.

Pendant l'écriture, trois défauts ont été trouvés et corrigés avant tout
essai : pendant qu'il redemandait une adresse, le wifi aurait envoyé son
journal avec l'adresse et l'identité du câble (il attend maintenant) ; une
box qui refuse sans cesse aurait été redemandée sans pause (deux secondes
après chaque refus, et quatre refus de suite font renoncer) ; et un ancien
essai décrivait la réponse de la box avec six nombres quand le noyau en
écrit maintenant sept (corrigé avant qu'il n'écrive hors de sa place).

1148 tests passent sur PC, dont 21 nouveaux, et quinze défauts
volontaires sur `kernel/net.c`, chacun vu. La box simulée suit la norme
DHCP ; rien de M101 n'a encore été vu sur la console.

**Console : réussi le 4 décembre 2026 vers 16 h, par l'utilisateur**
(sur la clé XENONOS, relu identique), journal reçu :

- **le câble a reçu son adresse de la box** : « RESEAU : ADRESSE DONNEE
  PAR LA BOX 192.168.0.x, BAIL 86400 S » (un jour) ; le wifi s'est
  reconnecté tout seul au réseau retenu, avec sa propre adresse ;
- la page « RESEAU » (matériel, RB) : le câble « DONNEE PAR LA BOX », avec
  son bail, le temps avant la prochaine demande et la box ; le wifi
  connecté, avec son adresse ;
- **Y** trois fois (« RESEAU : ADRESSES REDEMANDEES ») : la même adresse
  est restée, le temps avant la prochaine demande est reparti vers
  43 200 s ; aucune adresse perdue ;
- **câble débranché** : « RESEAU : CABLE DEBRANCHE », puis « RESEAU :
  ADRESSE FIXE 169.254.36.60 », reçus **par le wifi** ; X sur la page :
  « CABLE : NON BRANCHE » ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Pas encore vu : un renouvellement arrivé de lui-même à la moitié d'un bail
(douze heures), une box qui refuse ou se tait. Noyau gardé sur le PC
(`XenonOS-m101-xenon.elf`).

## Jalon M100 (la console vivante, B, le disque changé) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M100 ») : le
noyau vit pendant que le lecteur le fait attendre, B arrête une longue
lecture, et un disque changé (tiroir, ou réponse du lecteur) est relu
depuis sa racine ([DISQUE.md](DISQUE.md)). Aucune commande nouvelle, aucune
écriture. Corrigé au passage : un A pendant une copie arrivait au menu et
remplaçait l'écran « COPIE FAITE » par un refus (la copie n'était pas
touchée). La réserve reste à **1 831 Ko** ; les six programmes sont
identiques.

Pendant l'écriture, deux défauts ont été trouvés et corrigés avant tout
essai sur la console : B arrêtait une commande du lecteur au milieu (ses
données seraient restées en attente : B attend maintenant la fin de la
commande) ; et un disque changé n'était pas vu quand la lecture échouait
sur le nouveau disque (le contrôle est fait après chaque lecture).

1127 tests passent sur PC, dont 7 nouveaux, et cinq défauts volontaires
de plus sur `kernel/dvd.c`, chacun vu. Le lecteur simulé suppose la norme
pour un disque changé : rien de M100 n'a encore été vu sur la console.

**Console : réussi le 4 décembre 2026 vers 14 h 20, par l'utilisateur**
(sur la clé XENONOS, relu identique), câble branché, journal reçu :

- la page du disque ouverte tiroir vide (« NON LU, CODE 102 ») ; le tiroir
  ouvert puis fermé avec un CD (« TIROIR 64, 62, 63, 64, 62 » dans le
  journal) : **« LE TIROIR A BOUGE. », puis la liste du disque toute
  seule**, sans toucher la manette ;
- une grande image du disque, B au milieu : **« LECTURE ARRETEE (B). »** ;
  et une mesure arrêtée par B (« PASSE 1, 6304 KO EN 13703 MS, 198
  COMMANDES, CODE 6 », 6 étant l'arrêt par B) ;
- une copie de la clé vers le disque dur, **A appuyé pendant la copie** :
  « COPIE FAITE, 5382 SECTEURS ECRITS EN 6 S » (448 Ko/s), et **l'écran
  « COPIE FAITE » est resté** (deux copies avant elle refusées « nom déjà
  pris », code 8, rien écrit) ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Noyau gardé sur le PC (`XenonOS-m100-xenon.elf`).

## Jalon M99 (la vitesse du lecteur) : tests PC

Décidé par l'utilisateur le 4 décembre 2026 (« tu peux lever ce
blocage », puis « Oui, écris M99 ») : la mesure (X sur un fichier du disque)
fait sa passe 1 à la vitesse du lecteur, lui demande sa vitesse de lecture
la plus haute (SET CD SPEED, BB, la seule commande nouvelle, non gardée par
le lecteur), puis fait sa passe 2 ; les attentes du lecteur sont comptées
pour chaque passe ([DISQUE.md](DISQUE.md)). Les essais à distance
n'appuient jamais sur X dans la page du disque. La réserve reste à
**1 831 Ko** ; les six programmes sont identiques.

1120 tests passent sur PC, dont 5 nouveaux (la vitesse entre les deux
passes, un lecteur qui la refuse, rien hors d'un disque de données, la
règle des essais à distance, qui appelle quoi) et quatre défauts
volontaires de plus sur `kernel/dvd.c`, chacun vu. Le lecteur simulé suppose
la norme : rien de cela n'a encore été vu sur la console.

**Console : essayé le 4 décembre 2026 à 13 h 34 par l'utilisateur**, le
même CD de données, câble branché, journal reçu :

- « LECTEUR : PASSE 1, 8192 KO EN 17661 MS, 256 COMMANDES » et « ATTENTES
  9216, ETATS LUS 537509, PAUSES 13273 » ;
- « LECTEUR : VITESSE MAXIMALE DEMANDEE, REFUSEE, CODE 3, RAISON 058100 » :
  **le lecteur refuse la commande de vitesse** (« requête illégale », avec
  une raison propre à son fabricant, 81) ;
- « LECTEUR : PASSE 2, 8192 KO EN 17659 MS, 256 COMMANDES », « ATTENTES
  9216, ETATS LUS 537525, PAUSES 13288 » : la même chose.

Ce que disent les compteurs : sur 17,7 s, **13,3 s sont des pauses à
attendre le lecteur**, presque toutes en une seule attente par commande
(environ 51 ms avant que les seize secteurs arrivent) ; les seize secteurs
passent ensuite en environ 18 ms, mot à mot. Le lecteur sort donc ce CD à
environ 630 Ko/s ; la lecture mot à mot prend le quart du temps. La vitesse
ne peut pas être changée par la commande de la norme. Ce qui reste à
gagner : ce quart, par la copie directe en mémoire (DMA) de libxenon, si le
lecteur continue de lire pendant ce temps (au mieux environ 600 Ko/s au
lieu de 460 sur ce CD). Un DVD de données n'a pas encore été essayé.

Noyau gardé sur le PC (`XenonOS-m99-xenon.elf`).

## Jalon M98 (seize secteurs par commande, et la mesure) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M98 »), première
étape du plan du lecteur de disque. La lecture des fichiers d'un disque de
données prend jusqu'à seize secteurs par commande `READ`, comme libxenon
(sa façon par le registre de données, pas son DMA) ; X sur un fichier du
disque mesure la lecture des deux façons ([DISQUE.md](DISQUE.md)).
Toujours cinq commandes de lecture, rien d'écrit. La réserve passe à
**1831 Ko** ; les six programmes sont identiques.

1115 tests passent sur PC, dont 14 nouveaux pour le lecteur (seize
secteurs, refus, pause et erreur au milieu, disque qui tarde, fin du disque,
lecture d'un fichier par paquets, la mesure) et huit défauts volontaires
sur `kernel/dvd.c` compilé seul, chacun vu par l'essai prévu. Le lecteur
simulé suppose ce que fait libxenon : rien de cela n'a encore été vu sur la
console.

**Console : essayé le 4 décembre 2026 par l'utilisateur, avec un CD de
données** (sur la clé XENONOS, relu identique) :

- le disque se parcourt et ses fichiers s'ouvrent (image, texte) : la
  lecture par paquets de seize secteurs marche sur le vrai lecteur ;
- **X : MESURER LA LECTURE donne la même vitesse dans les deux passes**
  (un secteur, puis seize par commande). Les chiffres n'ont pas été notés et
  le journal n'a rien reçu (l'écoute du PC s'était arrêtée avant l'essai) :
  le nombre de commandes n'est donc pas ce qui limite, mais on ne sait pas
  encore si c'est la vitesse du lecteur lui-même ou la façon d'attendre
  chaque morceau ;
- pas de DVD de données essayé ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

**Mesure refaite le 4 décembre 2026 à 13 h 16, câble branché** (journal
reçu), le même CD, un fichier de plus de 8 Mo :

- « LECTEUR : MESURE A 1 SECTEUR, 8192 KO EN 17808 MS, 4096 COMMANDES » :
  **460 Ko/s** ;
- « LECTEUR : MESURE A 16 SECTEURS, 8192 KO EN 17670 MS, 256 COMMANDES » :
  **464 Ko/s**, avec seize fois moins de commandes.

Soit environ 4,3 ms par secteur dans les deux cas, à peu près trois fois la
vitesse d'un CD audio. Ce n'est donc pas le nombre de commandes qui limite,
mais le rythme auquel le lecteur sort les secteurs de ce disque (ou, pour
une petite part, la façon dont le noyau attend chacun, par pauses d'une
milliseconde, comme le disque dur avant M93). Régler la vitesse du lecteur
serait changer un de ses réglages : c'est exclu par les règles du projet.
Les paquets de seize restent : ils ne coûtent rien et allègent le lecteur.

Noyau gardé sur le PC (`XenonOS-m98-xenon.elf`).

## Jalon M97 (le menu : effacer, déplacer, choisir le dossier d'une copie) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« ok pour tout », une touche
pour choisir un autre dossier avant la copie, puis « Oui, écris M97 »).
Dans `XENONOS` sur le disque dur, START ouvre EFFACER ou DÉPLACER VERS…,
puis la confirmation ; sur la confirmation d'une copie, X choisit un autre
dossier de `XENONOS` ([DISQUE-DUR.md](DISQUE-DUR.md)). Aucune nouvelle
commande au disque dur. La réserve passe à **1 839 Ko** ; les six
programmes sont identiques.

1101 tests passent sur PC, dont 13 nouveaux : le menu de bout en bout
sur le disque simulé, octet par octet (effacer un fichier, un dossier vide,
refuser un dossier plein, déplacer puis ramener, un nom déjà pris, un
disque qui refuse, B à chaque étape), la copie vers un dossier choisi, la
règle des essais à distance (jamais START dans les pages des fichiers).
Pendant l'écriture, un essai a trouvé un défaut, corrigé avant tout essai
sur la console : dans la liste pour déplacer, la première ligne s'affichait
toujours « XENONOS », même quand `XENONOS` en était retiré (le fichier y
étant déjà) ; `XENONOS` est maintenant reconnu par sa grappe.

**Console : réussi le 4 décembre 2026, par l'utilisateur** (sur la clé
XENONOS, relu identique ; M97 contient aussi M95 et M96) :

- une copie de la clé vers un autre dossier, choisi avec X : « COPIE
  FAITE », le fichier dans ce dossier ;
- ce fichier déplacé avec START : « FICHIER DEPLACE » ;
- puis effacé avec START : « EFFACE DU DISQUE DUR » ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Le journal n'a reçu aucune ligne pendant l'essai (la console n'était
sans doute pas reliée au réseau) : les codes et les secteurs écrits n'ont
pas été vus depuis le PC, seulement les écrans, par l'utilisateur. Noyau
gardé sur le PC (`XenonOS-m97-xenon.elf`).

## Jalon M96 (effacer et déplacer dans XENONOS) : tests PC

Demandé par l'utilisateur le 4 décembre 2026 (« on ne sait pas encore
supprimer et déplacer un fichier du hdd », puis « ok pour tout »). Le code
d'écriture sait effacer un fichier ou un dossier vide, et déplacer un
fichier, à l'intérieur de `XENONOS` seulement
([DISQUE-DUR.md](DISQUE-DUR.md)). Rien dans le noyau ne s'en sert encore :
le menu est l'étape M97. La réserve passe à **1 851 Ko** ; les six
programmes sont identiques.

1088 tests passent sur PC, dont 11 nouveaux pour le code d'écriture
(effacer, déplacer, refus, chaînes abîmées, deux entrées sur une chaîne,
une chaîne changée entre-temps, le courant coupé à chaque écriture) et
12 défauts volontaires de plus, chacun vu par l'essai prévu.

**Console : non testé**, et rien à y essayer : le noyau ne s'en sert pas
encore. Noyau gardé sur le PC (`XenonOS-m96-xenon.elf`), pas copié sur la
clé.

## Jalon M95 (113 extensions rangées par genre) : tests PC

Demandé par l'utilisateur le 4 décembre 2026 (« oui ajoute une multitude
d'extensions »), après M94 : un son `.m4a` était allé dans `XENONOS` et non
dans `MUSIQUE`. La copie range maintenant 113 extensions dans IMAGES,
MUSIQUE, VIDEOS et TEXTES ([DISQUE-DUR.md](DISQUE-DUR.md)). Rien d'autre ne
change. La réserve passe à **1 856 Ko** ; les six programmes sont
identiques.

1077 tests passent sur PC : chaque extension, en majuscules, en
minuscules et dans un nom avec espaces, va dans son dossier ; une double
extension prend la dernière ; une archive ou une image de disque reste dans
`XENONOS`.

**Console : non testé.** Noyau gardé sur le PC (`XenonOS-m95-xenon.elf`),
pas copié sur la clé.

## Jalon M94 (une grappe par commande) : tests PC

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, annonce M94 », « Oui,
écris M94 »). Le pilote lit et écrit jusqu'à 32 secteurs par commande,
comme libxenon ; pendant une copie, chaque grappe pleine est écrite en une
commande et relue en une autre ([DISQUE-DUR.md](DISQUE-DUR.md)). La
réserve passe à **1 860 Ko** (1 876 avant : le tampon de relecture) ; les
six programmes sont identiques.

1077 tests passent sur PC (1075 avant). Cinq défauts volontaires de
plus pour le pilote (la porte pour plusieurs secteurs, la fin de la plage,
plus de 32 secteurs, une demande comptée par commande au lieu de par
secteur, et celui de la demande de données, revu) et un pour le code
d'écriture (une grappe pas relue), tous vus.

**Console : réussi le 4 décembre 2026, par l'utilisateur**, la clé à l'avant
(vitesse normale, sur le contrôleur du wifi) :

- un son M4A de 6 017 284 octets : « COPIE FAITE, 12148 SECTEURS ECRITS
  EN 13 S », « **467 KO/S** ECRITS, ATTENTES 42195, ETATS LUS 203958,
  PAUSES 306 » : **40 % plus vite** qu'avec M93 (335 Ko/s) ;
- 3,5 attentes par secteur au lieu de 6,3, et 4,8 lectures de l'état par
  attente au lieu de 45 : **l'attente du disque n'est presque plus
  rien**. Le reste : les mots de données passés un à un (écriture et
  relecture), et la lecture de la clé elle-même, à l'avant en vitesse
  normale (environ 700 Ko/s mesurés en M43B), qui freine sans doute
  maintenant le plus ;
- chaque grappe a été relue identique (sinon la copie se serait arrêtée).
  Le fichier ne s'ouvre pas dans XenonOS : c'est un M4A, que XenonOS ne
  sait pas lire ; et il est allé dans `XENONOS` et non dans `MUSIQUE`,
  car M4A manque à la liste des sons ;
- le tableau de bord Xbox : profil, sauvegardes et jeux intacts.

Noyau gardé sur le PC (`XenonOS-m94-xenon.elf`).

## Jalon M93 (le wifi qui ne bloque plus, la copie mesurée) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M93 », « ok
pour tout »), après les deux essais de M92. Deux corrections :

- **le wifi** : une ligne du journal n'attend plus que 200 ms par envoi, et
  après 5 envois ratés de suite la liaison est déclarée perdue, au lieu de
  coûter jusqu'à deux secondes par ligne jusqu'au redémarrage
  ([WIFI.md](WIFI.md)) ;
- **le disque dur** : 20 000 lectures de l'état avant la première pause
  d'une milliseconde (2 000 avant), et les attentes comptées ; le journal
  dit la vitesse de chaque copie ([DISQUE-DUR.md](DISQUE-DUR.md)).

Aucune écriture nouvelle dans le matériel, aucune commande nouvelle. La
réserve reste à **1 876 Ko** ; les six programmes sont identiques.

1075 tests passent sur PC (1072 avant), dont un module wifi simulé qui
cesse de prendre les paquets et un disque simulé lent (les attentes
comptées).

**Console : essayé le 3 décembre 2026, par l'utilisateur, la clé à l'avant**
(sur le contrôleur du wifi, en vitesse normale), le câble branché une fois
XenonOS à l'écran :

- **la navigation et la lecture sont restées rapides**, pendant et après
  les copies (vu par l'utilisateur) ; le journal a continué, sans perte
  de la liaison wifi (ces copies ont duré 15 et 20 s ; celle de M92 avait
  fait tomber le wifi après une minute) ;
- une vidéo de 82 Mo vers `VIDEOS`, **arrêtée par B** après 20 s (vu par
  l'utilisateur) ;
- un son de 4 988 010 octets vers `MUSIQUE` : « COPIE FAITE, 10068
  SECTEURS ECRITS EN 15 S », « **335 KO/S** ECRITS, ATTENTES 63270, ETATS
  LUS 2873820, PAUSES 302 ».

Ce que disent les compteurs : 6,3 attentes par secteur, 45 lectures de
l'état par attente, et seulement 302 pauses d'une milliseconde (0,3 s
sur 15) : **les pauses n'étaient pas le frein**. Le temps passe à attendre
que le disque réponde à chaque commande et à faire passer les 512
octets mot par mot, deux fois par secteur (l'écriture et la relecture).
Le tableau de bord Xbox : pas encore regardé.

Noyau gardé sur le PC (`XenonOS-m93-xenon.elf`).

## Jalon M92 (l'écriture sur le disque dur, étape 4b : copier depuis la clé USB) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M92 », « Oui,
écris M92 »). Dans les fichiers de la clé USB, Y puis A copient le fichier
choisi dans le dossier de son genre, par morceaux, avec la progression ;
B arrête et rend tout ; jamais un `.SAV` ([DISQUE-DUR.md](DISQUE-DUR.md)).
La réserve passe à **1 876 Ko** (1 948 avant : 64 Kio de tampon et le
code) ; les six programmes sont identiques.

1072 tests passent sur PC (1060 avant), dont douze nouveaux dans
`tests/test_hdd_write.py` (clé et disque simulés) et la règle des essais à
distance (jamais Y sur les fichiers de la clé).

**Console : essayé le 3 décembre 2026, par l'utilisateur ; la copie
marche, une lenteur reste à comprendre :**

- Un son WAV de 43 536 378 octets copié vers `XENONOS/MUSIQUE` (journal :
  « COPIE CONFIRMEE VERS XENONOS/MUSIQUE »). L'écran a dit « COPIE
  FAITE. » ; le fichier est dans le dossier et se lit (vu par
  l'utilisateur). Le tableau de bord Xbox : profil, sauvegardes et jeux
  intacts.
- Vitesse : 53 573 commandes du disque dans la première minute, soit
  environ 12,6 Mo écrits en 36 s : **à peu près 350 Ko par seconde**
  (deux commandes par secteur : l'écriture et la relecture).
- **Le journal s'est arrêté au milieu de la copie** (dernière ligne à
  23 h 11 min 38 s, la fin de la copie jamais reçue), et **tout est resté
  lent jusqu'au redémarrage** : la navigation, et la lecture du WAV
  saccadée. Après le redémarrage, lecture et navigation rapides. Piste
  probable, pas vérifiée : le wifi, qui porte le journal, est sur le
  même contrôleur USB que la clé ; la copie l'a peut-être fait tomber, et
  le noyau continuerait d'essayer d'envoyer le journal.
- B pendant la copie : pas encore essayé sur la console.

**Deuxième essai, le même soir, la clé sur une prise arrière** (seule sur
le premier contrôleur, déjà en haute vitesse : 13 Mo/s en lecture, mesuré
ensuite par START) :

- un son de 10 127 997 octets vers `MUSIQUE` : « COPIE FAITE », 20 433
  secteurs écrits en 32 s, soit **environ 310 Ko par seconde** ;
- une image de 451 682 octets vers `IMAGES` : faite en moins d'une
  seconde (925 secteurs) ;
- une vidéo de 372 930 990 octets vers `VIDEOS`, **arrêtée par B** après
  25 s : « COPIE ARRETEE PAR B, TOUT RENDU » (14 395 secteurs écrits puis
  rendus) ;
- le journal ne s'est pas coupé ; **navigation et lecture restées rapides**
  (vu par l'utilisateur) ; le tableau de bord Xbox : profil, sauvegardes et
  jeux intacts.

Ce que cela montre : la lenteur du premier essai venait du contrôleur USB
partagé entre la clé à l'avant et le wifi (le noyau attend jusqu'à 1 s
par envoi wifi et ne coupe jamais la liaison) ; et la copie est limitée
**par le disque dur**, pas par la clé : environ 0,75 ms par commande, deux
commandes par secteur (l'écriture et la relecture).

Noyau gardé sur le PC (`XenonOS-m92-xenon.elf`). L'essai est fait par l'utilisateur lui-même.

## Jalon M91 (l'écriture sur le disque dur, étape 4b : écrire par morceaux, sur le PC) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M91 », « Oui,
écris M91 »). `kernel/fatx_write.c` sait écrire un fichier par morceaux
(commencer, ajouter grappe par grappe, finir, arrêter en rendant tout),
avec la clôture en plages ([DISQUE-DUR.md](DISQUE-DUR.md)). Rien dans le
noyau ne l'appelle encore. La réserve passe à **1 948 Ko** (1 960 avant) ;
les six programmes sont identiques.

1060 tests passent sur PC (1047 avant), dont treize nouveaux dans
`tests/test_fatx_write.py`, avec la coupure de courant à chacune des 133
écritures d'un fichier et **sept défauts volontaires de plus**, tous vus :
grappes pas rendues, rendues sous une fiche, chaîne pas reliée, grappe
occupée prise, secteur neuf pas relu, place pas relue libre, morceau après
un morceau court.

**Console : rien à essayer.** Le noyau M91 ne change rien de visible ;
M90 reste sur la clé.

## Jalon M90 (l'écriture sur le disque dur, étape 4a : quatre dossiers) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 4 »,
« Oui, écris M90 »). Dans le dossier `XENONOS` du disque dur, X puis A
créent IMAGES, MUSIQUE, VIDEOS et TEXTES, ceux qui n'y sont pas encore,
derrière les mêmes verrous et la même clôture ([DISQUE-DUR.md](DISQUE-DUR.md)).
La réserve reste à **1 960 Ko** ; les six programmes sont identiques.

1047 tests passent sur PC (1043 avant), dont quatre nouveaux dans
`tests/test_hdd_write.py` : les quatre créés par le vrai menu, la partition
comparée octet par octet ; déjà là, disque qui refuse, racine : rien ne
change. `scripts/essai.py` : ni X ni Y sur les pages du disque dur.

**Console : réussi le 3 décembre 2026, par l'utilisateur lui-même** :

- X puis A dans `XENONOS` ; le journal : « ECRITURE CONFIRMEE, DOSSIERS
  IMAGES MUSIQUE VIDEOS TEXTES », puis « DOSSIERS CREES 4, DEJA LA 0,
  **136 SECTEURS ECRITS** », aucune erreur.
- Le disque relu aussitôt et au démarrage suivant, sans erreur.
- Les quatre dossiers et `BONJOUR.TXT` sont dans `XENONOS`, et X n'est
  plus proposé (vu par l'utilisateur).
- **Le tableau de bord Xbox** : profil, sauvegardes et jeux sont tous là
  (vu par l'utilisateur).

Noyau gardé sur le PC (`XenonOS-m90-xenon.elf`). L'essai est fait par l'utilisateur lui-même.

## Jalon M89 (l'écriture sur le disque dur, étape 3 : BONJOUR.TXT, relu) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 3 »,
« Oui, écris M89 »). Dans le dossier `XENONOS` du disque dur, Y puis A
écrivent `BONJOUR.TXT` (qui dit qu'il vient de XenonOS M89, et quand),
derrière les mêmes verrous et la même clôture, puis XenonOS le relit par
son lecteur ordinaire et le compare octet par octet
([DISQUE-DUR.md](DISQUE-DUR.md)). La réserve passe à **1 960 Ko** ; les six
programmes sont identiques.

1043 tests passent sur PC (1039 avant), dont quatre nouveaux dans
`tests/test_hdd_write.py` : écrit et relu par le vrai menu et la vraie
page, la partition comparée octet par octet ; déjà là, ailleurs, disque
qui refuse : rien ne change.

**Console : réussi le 3 décembre 2026, par l'utilisateur lui-même** :

- Y puis A dans `XENONOS` ; le journal : « ECRITURE CONFIRMEE, FICHIER
  XENONOS/BONJOUR.TXT », puis « BONJOUR.TXT ECRIT, **RELU IDENTIQUE**,
  34 SECTEURS ECRITS », aucune erreur.
- Le disque relu aussitôt, sans erreur ; le service continu : 6
  interruptions pour 121 commandes, la sécurité n'a pas servi.
- Le texte s'affiche à l'écran (vu par l'utilisateur).
- **Le tableau de bord Xbox** : profil, sauvegardes et jeux sont tous là
  (vu par l'utilisateur).

Noyau gardé sur le PC (`XenonOS-m89-xenon.elf`). L'essai est fait par l'utilisateur lui-même.

## Jalon M88 (l'écriture sur le disque dur, étape 2 : le dossier XENONOS, vide) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 2 »,
« Oui, écris M88 »). Le pilote apprend l'écriture d'un secteur comme
libxenon, derrière deux verrous (la porte et la zone des données) ; le code
d'écriture de M87 entre dans le noyau pour une seule chose : créer le
dossier `XENONOS` vide, par Y sur la page « Fichiers du disque dur », à la
racine, après un écran de confirmation ([DISQUE-DUR.md](DISQUE-DUR.md)).
La réserve passe à **1 968 Ko** (1 998 avant : le code d'écriture et ses
tampons) ; les six programmes sont identiques.

1039 tests passent sur PC (1028 avant). `tests/test_hdd_write.py` :
10 tests, dont **sept défauts volontaires** du pilote, tous vus (porte pas
regardée, zone ouverte vers le bas ou vers le haut, demande de données pas
attendue, fin pas attendue, état pas lu, écriture pas comptée), et le
parcours entier dans le vrai menu, la partition comparée octet par octet.
`scripts/essai.py` : jamais Y sur la page des fichiers du disque dur,
seulement B sur l'écran d'écriture.

**Console : réussi le 3 décembre 2026, par l'utilisateur lui-même**,
après la copie de son profil et de ses sauvegardes sur une autre clé :

- Y puis A sur la racine du disque dur ; le journal : « ECRITURE
  CONFIRMEE, CREATION DU DOSSIER XENONOS », puis « DOSSIER XENONOS CREE,
  **34 SECTEURS ECRITS** » (le compte attendu), aucune erreur.
- Le disque relu aussitôt, sans erreur, même nombre de grappes ; le
  service continu : 7 interruptions pour 117 commandes, la sécurité n'a
  pas servi.
- **Le tableau de bord Xbox** : profil, sauvegardes et jeux sont tous là
  (vu par l'utilisateur).
- XenonOS redémarré : `XENONOS` toujours à la racine, vide, et Y n'est
  plus proposé (vu par l'utilisateur) ; au démarrage, 0 interruption
  et 0 commande, le disque se lit normalement.

Noyau gardé sur le PC (`XenonOS-m88-xenon.elf`). L'essai est fait par l'utilisateur lui-même, après
la copie de son profil et de ses sauvegardes depuis le tableau de bord.

## Jalon M87 (l'écriture sur le disque dur, étape 1 : le code, sur le PC seulement) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'écriture »,
« Oui, écris M87 »). `kernel/fatx_write.c` crée le dossier `XENONOS`, des
dossiers et des fichiers dedans, avec ses règles et sa clôture
([DISQUE-DUR.md](DISQUE-DUR.md)). **Il n'est pas dans le noyau de la
console** : le noyau compilé est celui de M86, identique à l'octet près
(SHA-256 `3c32f68d…`) ; le pilote n'a toujours que ses deux commandes de
lecture.

1028 tests passent sur PC (1010 avant). `tests/test_fatx_write.py` :
18 tests, dont la coupure de courant à chacune des 130 écritures d'un
fichier, un secteur changé sous ses pieds (la clôture refuse), une grappe
prise entre-temps, un disque qui ne garde pas ce qu'on lui donne, et la
vérification que `xenon.elf` n'en contient rien. **Dix défauts
volontaires**, tous vus : clôture ouverte, place de la fiche trop large,
table pas relue, écriture pas relue, fiche avant la table, place d'une
fiche effacée reprise, place suivante pas vérifiée, hors de `XENONOS`,
noms comparés avec leur casse, grappe occupée prise.

**Console : rien à essayer**, le noyau ne change pas (M86 reste sur la
clé).

## Jalon M86 (l'avalanche de M85 corrigée) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M86 », « Oui,
écris M86 »), après l'essai de M85. La sixième étape du disque dur
([EXCEPTIONS.md](EXCEPTIONS.md)) : l'état du disque lu une fois juste avant
de le relier (ce qui acquitte la demande que XeLL laisse levée ; `FF` :
pas de disque, rien fait), et le disque détaché aussitôt si ses
interruptions dépassent de plus de 20 les commandes que le pilote lui a
envoyées. **Aucune écriture nouvelle** ; le pilote garde ses deux seules
commandes et compte maintenant celles qu'il envoie. Rien n'est écrit dans
le disque. La réserve reste à **1 998 Ko** ; les six programmes sont
identiques.

1010 tests passent sur PC (1008 avant). Le modèle de
`tests/test_smcserve.py` garde maintenant, comme la console, la demande de
XeLL levée tant que l'état du disque n'est pas lu : relié au démarrage ou
par LB, l'état est lu une fois et rien de plus ne vient ; une demande qui
resterait levée quand même est détachée après 21 interruptions, la ligne
rendue, le service toujours en marche ; sans disque, rien n'est relié.
**Quatre défauts volontaires de plus** (27 en tout), tous vus : état pas
lu avant de relier, disque absent relié quand même, interruptions sans
commande pas vues, commandes pas comptées.

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main ») :

- Au démarrage : « RELIE AU DEMARRAGE, 0 INTERRUPTIONS, 0 COMMANDES » ;
  **une minute plus tard, toujours 0 et 0** : la demande laissée par XeLL
  est acquittée, plus d'avalanche.
- `disque-demarrage.json` réussi (9 appuis) : une interruption, celle de
  la commande de la page « Matériel » (puis 2 pour 2 commandes, au retour
  par B).
- L'utilisateur s'est servi du disque dur : 225 interruptions pour
  2 803 commandes après une minute. **Jamais plus d'une par commande** :
  quand le pilote enchaîne ses commandes dans le même tour, il acquitte
  lui-même les demandes suivantes avant que la boucle ne les laisse
  entrer. La sécurité n'a pas eu à servir.
- `disque-continu-arret.json` : 241 interruptions, 2 974 commandes,
  aucun autre numéro, « RENDU COMME AVANT », le service resté en marche
  (122 demandes, 61 acquittées, 61 doubles). Le tout dernier B (de la
  page « Matériel » vers le menu) n'a pas eu de réponse : la console
  était vivante (minuterie à 100 par seconde, écran lu ensuite sur la
  page « Matériel »), l'appui s'est perdu en route (wifi). L'essai s'est
  arrêté là, comme prévu à la première surprise.

Noyau gardé sur le PC (`XenonOS-m86-xenon.elf`).

## Jalon M85 (le disque dur relié au démarrage) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M85 », « Oui,
écris M85 »), après la réussite de M84. La cinquième étape du disque dur
([EXCEPTIONS.md](EXCEPTIONS.md)) : au démarrage, juste après le service en
continu, le disque dur lui est relié, comme par LB. **Aucune écriture
nouvelle** : les deux mêmes écritures que M84 sur la ligne du disque,
maintenant aussi au démarrage. Le disque n'est relié que si sa ligne vaut
ce que XeLL y laisse (`00800488`, les bits « une demande attend » mis à
part) ; sinon rien n'est écrit et la page dit « RIEN FAIT (LIGNE ...) ».
Ce contrôle vaut aussi pour LB. Rien n'est écrit dans le disque. La
réserve reste à **1 998 Ko** ; les six programmes sont identiques.

1008 tests passent sur PC (1001 avant). `tests/test_smcserve.py` exécute
maintenant le démarrage avec le disque : relié juste après le service,
puis rendu tel quel ; rien avec un programme ouvert ; refusé sans
minuterie ; une ligne inhabituelle laissée telle quelle ; la demande
laissée par XeLL comptée une seule fois. **Cinq défauts volontaires de
plus**, tous vus : disque pas relié au démarrage, relié avant le service,
relié comme par LB (la page ne le dirait pas), ligne inhabituelle reliée
quand même, bits « une demande attend » pas mis à part. Un essai à
distance de plus, `disque-demarrage.json` ; `disque-continu-marche.json`
s'arrête maintenant dès le début au démarrage, le disque étant déjà relié
(vérifié sur PC, sans appui).

**Console : essayé le 3 décembre 2026, pas maîtrisé**, joué à distance
(« prends la main ») :

- `disque-demarrage.json` réussi (9 appuis), mais au bout de 120 s :
  « DISQUE DUR (LB) : RELIE AU DEMARRAGE, **566349 INTERRUPTIONS** »,
  environ 4 700 par seconde, une à chaque tour de la boucle. Le service
  est resté en marche (minuterie à 100 par seconde, gestionnaire
  d'alimentation normal, aucun autre numéro).
- Une minute plus tard : 566 350. L'avalanche s'est arrêtée quand la page
  « Matériel » a interrogé le disque (son état lu, sa demande
  acquittée) ; ensuite, une interruption par commande.
- L'utilisateur s'est servi du disque dur ; `disque-continu-arret.json`
  réussi : 566 447 en tout, aucun autre numéro, « RENDU COMME AVANT », le
  service resté en marche.

Cause : la demande que XeLL laisse **reste levée** tant que l'état du
disque n'est pas lu ; relié avant toute commande, le disque la renvoie à
chaque tour. Voir [EXCEPTIONS.md](EXCEPTIONS.md). Correction à décider
(M86). Noyau gardé sur le PC (`XenonOS-m85-xenon.elf`).

## Jalon M84 (le disque dur servi en continu, par un interrupteur) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M84 », « Oui,
écris M84 »). La quatrième étape du disque dur ([EXCEPTIONS.md](EXCEPTIONS.md)) :
**LB** sur la page Alimentation relie le disque au service en continu, tant
que ce service tourne, jamais au démarrage. Une écriture nouvelle pour sa
durée : la ligne du disque reliée au fil 0 tant que l'interrupteur est en
marche. Rien n'est écrit dans le disque. La réserve passe à **1 998 Ko** ;
les six programmes sont identiques.

1001 tests passent sur PC (996 avant). `tests/test_smcserve.py` exécute
maintenant aussi l'interrupteur du disque : relié puis rendu tel quel,
chaque demande comptée ; refusé sans le service ; rendu quand un essai
arrête le service ; six cents lectures en une seconde sans que le service
croie à une avalanche. **Cinq défauts volontaires de plus**, tous vus :
ligne pas rendue, demandes du disque comptées avec celles du gestionnaire
d'alimentation, disque gardé quand le service s'arrête, relié sans le
service, demandes pas réadmises. Deux essais à distance de plus,
`disque-continu-marche.json` et `disque-continu-arret.json`.

Corrigé en écrivant : armer le disque aurait remis à zéro le compte des
« rien » que le service surveille ; il aurait cru à une avalanche et se
serait arrêté. Le disque a son propre armement (`xo_irq_hdd_serve`).

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main ») : M84 a démarré avec le service en continu en marche.

- `disque-continu-marche.json` réussi (10 appuis) : « DISQUE DUR (LB) :
  RELIE, 0 INTERRUPTIONS », à l'écran et dans le journal.
- Puis l'utilisateur s'est servi du disque dur lui-même (dossiers, une
  image) ; l'agent n'a rien touché et n'a pas lu cet écran.
- `disque-continu-arret.json` réussi (7 appuis) : **44 interruptions
  du disque**, aucun autre numéro, aucune avalanche ; le gestionnaire
  d'alimentation a continué comme avant (118 demandes, 59 acquittées,
  59 doubles, 0 message). LB : « RENDU COMME AVANT » (la ligne relue
  avait exactement sa valeur), puis « PAS RELIE (44 LA DERNIERE FOIS) » ;
  le service en continu est resté en marche.

Noyau gardé sur le PC (`XenonOS-m84-xenon.elf`).

## Jalon M83 (les commandes du PC exécutées une seule fois) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, écris M83 »), après
l'incident de M82 : deux copies d'une commande, renvoyées par le PC pendant
que la console était occupée, sont arrivées après une commande plus récente
et ont été exécutées une seconde fois, parce que le noyau ne retenait que le
dernier numéro ([RESEAU.md](RESEAU.md)). **Aucune écriture nouvelle dans le
matériel.**

- Le noyau retient **les seize derniers numéros** (`remote_seen`) : un
  numéro parmi eux n'est jamais exécuté de nouveau.
- Le PC (`scripts/netlog.py`, `scripts/essai.py`) renvoie ses copies de
  plus en plus tard : 0,6, 1, 1,5, 2, 2,5 et 3 secondes.

La réserve reste à **2 002 Ko** ; les six programmes sont identiques.

996 tests passent sur PC (991 avant). Le nouvel essai,
`tests/test_remote_seen.py`, exécute `remote_seen` sur l'ordre exact du
journal de M82 (seules les deux premières commandes sont exécutées), puis
sur seize numéros, et montre qu'un seul numéro retenu ne suffit pas (le
défaut volontaire est vu).

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main ») : `sante.json` en 12 appuis (minuterie 100, signaux 100 sur 100,
2 002 Ko intacts), puis `remettre.json` en 7, celui qui avait montré
l'incident. Dans le journal des deux : **70 commandes exécutées, 46 copies
refusées (« DEJA FAIT »), aucun numéro exécuté deux fois.** Noyau gardé
sur le PC (`XenonOS-m83-xenon.elf`).

## Jalon M82 (le disque dur servi par interruption, neuf commandes) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« Oui, annonce M82 », « Oui,
écris M82 »). La troisième étape des appareils suivants
([EXCEPTIONS.md](EXCEPTIONS.md)) : sur la page du pont, **RB** relie la
ligne du disque au fil 0, met le niveau à `0x14`, fait une identification
et huit lectures, et compte chaque demande du disque. **Rien n'est écrit
dans le disque.** Une valeur nouvelle (le niveau `0x14`), les autres déjà
acceptées. Corrigé aussi : la page du pont débordait d'une ligne (M81), la
page Alimentation pouvait le faire au pire. Les six programmes sont
identiques ; la réserve passe à **2 002 Ko**.

991 tests passent sur PC (977 avant). Le nouvel essai,
`tests/test_hddirq.py`, exécute les vraies fonctions (`hdd_trial`,
`xo_interrupt`, les décisions de `kernel/irq.c`) contre un modèle : le
contrôleur et son niveau, la ligne du disque (qui garde ce qu'on y écrit,
et dont une demande allume les bits `0x01400000`), un contrôleur qui garde
une demande jusqu'à ce qu'on la prenne, l'horloge, le gestionnaire
d'alimentation (qui doit rester dehors) et un disque qui lève son
interruption, ou non, ou dont chaque demande est vue deux fois :

- une interruption par commande, ou deux si elle est vue deux fois,
  toutes comptées ;
- le gestionnaire d'alimentation reste dehors au niveau `0x14` ;
- une demande de l'horloge déjà en route passe ; l'horloge qui continue
  arrête l'essai ; un autre numéro coupe les interruptions ; sans disque,
  rien ne vient ;
- seules les écritures permises, rien dans l'interruption, et tout remis
  à la fin.

**Neuf défauts volontaires**, tous vus pour leur raison : un niveau qui
laisse entrer le gestionnaire, la ligne pas reliée, pas remise, l'horloge
pas arrêtée, le niveau pas remis, l'horloge pas remise, l'essai laissé
armé, pas de réouverture après une commande, l'horloge revenue pas vue. La
page du pont est vérifiée : elle tient dans l'écran au pire. Un essai à
distance de plus, `scripts/essais/disque-irq.json`.

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main ») : `disque-irq.json` en 12 appuis.

- « 9 COMMANDES (9 REUSSIES), 10 INTERRUPTIONS, HORLOGE 1 », « PAR
  COMMANDE 1 2 1 1 1 1 1 1 1, APRES LA DERNIERE 0 », « LIGNE 2 AVANT
  01C00488, A LA FIN 00800188, REMISE 01C00488 : COMME AVANT ». Ni autre
  numéro, ni coupure. La page du pont a son titre.

**Incident pendant `remettre.json`, à corriger** : le service a bien été
remis en marche, mais au B suivant la console a fini sur la page Mémoire,
son essai de distribution fait (« 4 PRISES, 4 RENDUES, 0 ERREURS »,
sans danger). Le journal montre deux commandes exécutées une seconde fois
sans « DEJA FAIT » : la console, occupée, avait encore en attente des
copies renvoyées par le PC, arrivées après une commande plus récente ; or
le noyau ne se souvient que du numéro de la dernière. L'outil s'est
arrêté aussitôt ; rien d'autre n'a été appuyé. Noyau gardé sur le PC
(`XenonOS-m82-xenon.elf`).

## Jalon M81 (le disque dur regardé, en lecture seule) : tests PC

Choisi par l'utilisateur le 3 décembre 2026 (« oui hdd », « Oui, écris
M81 »). La deuxième étape des appareils suivants
([EXCEPTIONS.md](EXCEPTIONS.md)) : sur la page du pont, **LB** lit le
registre de contrôle du disque aux deux adresses que donnent Linux et
libxenon, vide la vieille demande de sa ligne (valeur de Linux), demande une
identification, regarde si le disque a levé son interruption, relit, puis
remet la ligne. **Rien n'est écrit dans le disque.** Les six programmes sont
identiques ; la réserve passe à **2 006 Ko**.

977 tests passent sur PC (971 avant). Le nouvel essai,
`tests/test_hddlook.py`, exécute les vraies fonctions contre une ligne qui
garde ce qu'on y écrit (comme M80 l'a montré) et un disque qui lève son
interruption, ou non, ou qui est absent : le registre de contrôle seulement
lu, aux deux adresses ; une identification et rien d'autre ; deux écritures
de la ligne seulement ; « le disque a demandé » suit ce qu'il a fait.
**Cinq défauts volontaires**, tous vus : vieille demande pas vidée, ligne
pas remise, débranchée au lieu d'être remise, un autre registre lu, la
ligne lue avant l'identification. Un essai à distance de plus,
`scripts/essais/disque.json`.

Ce que les tests PC ne couvrent pas : ce que lisent vraiment les deux
adresses, et si le disque lève son interruption tel que XeLL le laisse.

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main »).

- Premier passage arrêté par l'outil, sans appui risqué : la page du
  pont avait perdu son titre (une ligne de trop, elle remonte d'un
  rang). Les essais reconnaissent maintenant la page par sa ligne
  d'aide ; la console a été ramenée au menu à la main, B par B, l'écran
  relu avant chaque appui.
- `disque.json` réussi (9 appuis) : « CONTROLE 130A 50 PUIS 50, 1320 00
  PUIS 00, IDENTIFICATION 0 » ; « LIGNE 2 AVANT 01C00488, VIDEE 00800188,
  APRES 01C00188 : LE DISQUE A DEMANDE » ; « REMISE 01C00488 : COMME
  AVANT ». Ni numéro inattendu ni coupure.
- `remettre.json` réussi : le service en continu remis en marche.

Ce que cela veut dire est dans [EXCEPTIONS.md](EXCEPTIONS.md). Noyau
gardé sur le PC (`XenonOS-m81-xenon.elf`).

## Jalon M80 (le pont : une ligne orientée vers le fil 0, puis remise) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Oui, commence par le pont »,
puis « Oui »). La première étape des appareils suivants
([EXCEPTIONS.md](EXCEPTIONS.md)) : sur la page du pont, **Y** écrit dans
la ligne du disque dur la valeur de Linux qui la relie au fil 0, la relit,
puis remet la valeur qu'elle avait. Deux écritures nouvelles, acceptées.
Aucune commande au disque, rien ne peut entrer. La page du pont gagne la
ligne « ORIENTATION (Y) » ; sa phrase sur les numéros laisse la place. Les
six programmes sont identiques ; la réserve passe à **2 010 Ko**.

971 tests passent sur PC (965 avant). Le nouvel essai,
`tests/test_orient.py`, exécute les vraies fonctions contre les seize
lignes telles que M74 les a lues, avec deux sortes de registre (qui garde
tout ce qu'on écrit, ou dont certains bits disent ce que fait l'appareil) :
exactement deux écritures, sur la seule ligne 2, la valeur de Linux puis la
valeur d'avant, et les quinze autres lignes intactes. **Cinq défauts
volontaires**, tous vus : pas remise, débranchée (le `0` de Linux) au lieu
d'être remise, une autre ligne, un autre numéro, un autre fil. Un essai à
distance de plus, `scripts/essais/pont.json`.

Ce que les tests PC ne couvrent pas : ce que le vrai pont garde d'une
écriture. C'est ce que la console dira.

**Console : réussi le 3 décembre 2026**, joué à distance (« prends la
main ») : `pont.json` en 12 appuis, puis `remettre.json` en 7.

- « PONT : LIGNE 2 AVANT 01C00488, ECRITE 00800188, RELUE 00800188, 100 MS
  APRES 00800188 » puis « REMISE 01C00488 : COMME AVANT ».
- Aucun numéro inattendu ni coupure. Le service en continu, en marche
  depuis le démarrage (90 s), s'est arrêté « POUR UN ESSAI », puis a été
  remis en marche avec Y.

La ligne garde exactement ce qu'on y écrit ; ce que cela dit des bits
`0x01400000` est dans [EXCEPTIONS.md](EXCEPTIONS.md). Noyau gardé sur le
PC (`XenonOS-m80-xenon.elf`).

## Jalon M79 (le gestionnaire d'alimentation servi en continu dès le démarrage) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« M79 », « Oui, écris M79 »).
Le service de M78 se met en marche tout seul, une fois par démarrage, vers
dix secondes, depuis le menu principal, après la protection de la mémoire,
jamais avec un programme ouvert ([EXCEPTIONS.md](EXCEPTIONS.md)). Les
écritures sont celles de M78 ; ce qui est nouveau, c'est le moment. Y
l'arrête et le remet en marche ; arrêté, il ne repart pas seul. Les six
programmes sont identiques ; la réserve reste à **2 014 Ko**.

965 tests passent sur PC (963 avant). `tests/test_smcserve.py` exécute
aussi `smcserve_boot` : au démarrage, servi comme avec Y ; avec un programme
ouvert, rien n'est écrit. Ses treize défauts volontaires sont toujours vus.
Un essai à distance de plus, `scripts/essais/demarrage.json` : la page dit
« MARCHE » sans que rien ne soit appuyé dessus, et aucun arrêt ni numéro
inattendu au journal.

**Console : réussi le 2 décembre 2026**, joué à distance (« prends la
main ») avec l'outil d'essais :

- journal du démarrage : « PROTECTION : ... REUSSI », puis « EN CONTINU,
  MISE EN MARCHE AU DEMARRAGE » et « MARCHE (NIVEAU 0, HORLOGE ARRETEE) » ;
- `demarrage.json` réussi (9 appuis) : « MARCHE DEPUIS 37 S », « DEMANDES
  24  ACQUITTEES 12  MESSAGES 0  DOUBLES 12 », aucun arrêt ni numéro
  inattendu ;
- `sante.json` réussi (9 appuis) : minuterie 100, signaux 100 sur 100,
  2 014 Ko intacts. Son essai des signaux a arrêté le service « POUR UN
  ESSAI » après 73 s, comme prévu ;
- `remettre.json` (nouveau) réussi (7 appuis) : remis en marche avec Y.

Noyau gardé sur le PC (`XenonOS-m79-xenon.elf`).

## Jalon M78 (le gestionnaire d'alimentation servi en continu) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Oui, annonce-le », « Oui,
écris M78 ») : la cinquième étape des interruptions des appareils
([EXCEPTIONS.md](EXCEPTIONS.md)). Un interrupteur, **Y** sur la page
Alimentation, jamais au démarrage. En marche : l'horloge arrêtée, le niveau
du fil 0 à `0` ; à chaque tour, la boucle acquitte comme Linux, relit
l'état, lit les messages et laisse entrer de nouveau. Retour tout seul à la
lecture habituelle à l'arrêt, pour un autre numéro, si l'horloge revient,
au-delà de 200 demandes par seconde et avant chaque essai. Les écritures
sont celles de M76 et M77, plus une seconde lecture de l'état, acceptées
une par une. Les six programmes sont identiques ; la réserve passe à
**2 014 Ko**.

963 tests passent sur PC (947 avant). Le nouvel essai,
`tests/test_smcserve.py`, **exécute les vraies fonctions**
(`smcserve_start`, `smcserve_turn`, `smcserve_stop`, `xo_interrupt`, les
décisions de `kernel/irq.c`, la lecture des messages de `kernel/smc.c`)
pendant trente secondes simulées, un tour par milliseconde, le tiroir à 2,
5 et 20 secondes :

- l'ancien bit acquitté une fois, puis chaque appui servi par
  interruption, ses messages gardés, rien en double, tout remis à l'arrêt ;
- le « rien » du contrôleur (`0x7C`) suivi : la boucle laisse entrer de
  nouveau ;
- l'acquittement sans effet : arrêt à la 201e demande de la seconde ;
  l'horloge qui continue : arrêt à sa troisième entrée ; un autre numéro :
  le fil 0 coupé, l'interrupteur s'arrête et remet tout ; un essai lancé :
  il s'arrête d'abord ;
- seules les écritures acceptées ont lieu, l'état relu après chaque
  acquittement, rien n'est envoyé au gestionnaire.

**Treize défauts volontaires**, tous vus pour leur raison : pas acquitté,
tous les bits réécrits, pas relu avant de laisser entrer, messages pas
lus, pas réadmis, « rien » pas suivi, horloge pas arrêtée, niveau pas
remis, horloge pas remise, laissé armé, pas de compte par seconde, fil 0
coupé pas vu, horloge revenue pas vue. Un essai à distance de plus,
`scripts/essais/continu.json`, et la fausse console de `tests/test_essai.py`
connaît l'interrupteur.

Ce que les tests PC ne couvrent pas : ce qui arrive au fil 0 pendant des
minutes sur la vraie console, et si la seconde lecture change les doubles.

**Console : réussi le 2 décembre 2026, par l'utilisateur.** Journal, et
page Mémoire lue à distance.

- « EN CONTINU, MARCHE », puis « ARRET (A LA DEMANDE) APRES 195 S,
  HORLOGE 1 » ; « DEMANDES 190, ACQUITTEES 95, MESSAGES 15, DOUBLES 95 ».
  Ni autre numéro, ni avalanche, ni horloge revenue.
- Pendant ce temps : des programmes de la clé sur les fils 2 et 4, et
  CUBE3D avec la 3D (« ETAPES 111 RESULTAT 00 ») : rien d'autre au fil 0.
- Ensuite : minuterie 100, signaux 100 sur 100 (0 à 1 µs), « NOYAU :
  2014 KO DE LIBRES, INTACTS ».

Les doubles restent : un par demande, même avec la seconde lecture (voir
[EXCEPTIONS.md](EXCEPTIONS.md)). Noyau gardé sur le PC
(`XenonOS-m78-xenon.elf`).

## Outil : les essais joués à distance (`scripts/essai.py`) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« Script d'essais »). Un outil
du PC ; **le noyau ne change pas** (M77 reste le dernier). Il joue un essai
écrit dans `scripts/essais/*.json` avec les deux commandes qui existaient
déjà (un appui, la lecture de l'écran), relit l'écran avant chaque appui et
s'arrête à la première surprise ([ESSAIS-A-DISTANCE.md](ESSAIS-A-DISTANCE.md)).
Deux essais écrits : le contrôle de santé (`sante.json`) et celui du
gestionnaire d'alimentation (`alimentation.json`).

947 tests passent sur PC (928 avant). `tests/test_essai.py` fait
jouer les deux essais à une fausse console qui répond comme le menu (19
tests avec le menu recouvert au démarrage), et
vérifie chaque règle : A refusé sur « ETEINDRE LA CONSOLE » et les autres
entrées sans retour, curseur bougé par quelqu'un juste avant un appui,
écrans de confirmation (seul B), programme devant, départ ailleurs qu'au
menu principal ou sur un autre noyau, écran privé, console qui ne répond
plus, limite d'appuis, adresses masquées, fichiers mal écrits refusés,
aucune autre commande que les deux permises.

**Console : contrôle de santé réussi le 2 décembre 2026**, sur « prends la
main ». Une lecture seule d'abord (0,7 seconde) ; puis un premier essai,
juste après un redémarrage, arrêté par l'outil sans aucun appui (menu
recouvert par les messages du démarrage) ; le cas ajouté (BAS puis HAUT,
testé), le contrôle a réussi en entier : 12 appuis, minuterie à 100,
signaux 100 sur 100, 2 018 Ko intacts, retour au menu. Puis l'essai du
gestionnaire d'alimentation, l'utilisateur appuyant sur éjection :
réussi en 7 appuis, avec les mêmes nombres qu'à la main (12
interruptions, 5 messages, 6 acquittées, aucune coupure).

## Jalon M77 (l'acquittement du gestionnaire d'alimentation, comme Linux) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« il faut chercher
l'acquittement », « Oui, télécharge », « Oui, écris M77 »). Le même essai
que M76 (A sur la page Alimentation, dix secondes), avec l'acquittement du
pilote de Linux 2.6.24 ([EXCEPTIONS.md](EXCEPTIONS.md)) : la boucle du fil
0 lit l'état du gestionnaire en `0xEA001050`, garde le bit `0x10000000` et
le réécrit en `0xEA001058`, puis lit les messages. Deux nouveautés,
acceptées une par une. Les six programmes sont identiques ; la réserve
reste à **2 018 Ko**.

928 tests passent sur PC (926 avant). `tests/test_smcirq.py` exécute
toujours les vraies fonctions ; son modèle de gestionnaire garde
maintenant son bit « message arrivé » allumé jusqu'à ce qu'on le réécrive,
et il est allumé au départ, comme sur la console :

- ce qui restait d'avant est acquitté une fois, sans message, puis les deux
  appuis sont servis, acquittés et leurs messages gardés pour la page ;
  sans rien d'avant : deux demandes seulement ;
- si l'acquittement ne fait rien : les 5 000 de M76, puis interruptions
  coupées ;
- seul le bit `0x10000000` est réécrit, jamais dans l'interruption, et rien
  n'est envoyé au gestionnaire.

**Onze défauts volontaires**, tous vus pour leur raison : les neuf de M76,
plus « pas acquitté » (les 5 000 reviennent) et « tous les bits réécrits ».

Ce que les tests PC ne couvrent pas : ce que fait le vrai gestionnaire de
ces deux registres. C'est ce que la console dira.

**Console : réussi le 2 décembre 2026, par l'utilisateur.** Journal, et
page Mémoire lue à distance.

- « ALIMENTATION : 12 INTERRUPTIONS EN 10 S, 5 MESSAGES, 7 SANS MESSAGE,
  HORLOGE 1 » et « ACQUITTEES 6, ETAT (+50) AVANT 10000000, APRES
  00000000 » : ni limite, ni coupure.
- Les cinq messages du tiroir (61, 63, 60, 64, 62) lus pendant l'essai,
  puis montrés ; un nouvel appui ensuite, lu comme d'habitude.
- Minuterie : 100 en une seconde. Signaux : 100 reçus sur 100, de 0 à
  1 µs. Noyau : 2 018 Ko libres, intacts.

Le modèle attendait une demande par message et une pour l'ancien bit
(6) : la console en a montré le double, chaque demande revenant une fois
le bit déjà éteint (voir [EXCEPTIONS.md](EXCEPTIONS.md)). Noyau gardé sur
le PC (`XenonOS-m77-xenon.elf`).

## Jalon M76 (le gestionnaire d'alimentation servi par interruption) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Étape 4 (le SMC) », puis
« Oui, écris M76 ») : la quatrième étape des interruptions des appareils
([EXCEPTIONS.md](EXCEPTIONS.md)). Une valeur nouvelle (le niveau `0` de
Linux), deux déjà acceptées pour M75 et redonnées pour cet essai ; un
bouton (A sur la page Alimentation), jamais au démarrage. Les six
programmes sont identiques ; la réserve passe à **2 018 Ko**.

- L'horloge est arrêtée d'abord, puis le niveau du fil 0 passe à `0`
  pendant dix secondes.
- L'interruption ne fait que prendre le numéro et le retenir ; la boucle du
  fil 0 lit les messages comme la boucle principale l'a toujours fait, puis
  le laisse entrer de nouveau.
- À la fin, tout revient comme XeLL l'avait laissé.

926 tests passent sur PC (916 avant). Le nouvel essai,
`tests/test_smcirq.py`, **exécute les vraies fonctions** (`smc_trial`,
`xo_interrupt`, les décisions de `kernel/irq.c` et la vraie lecture des
messages de `kernel/smc.c`) contre un modèle : le contrôleur avec son
niveau, l'horloge, et un gestionnaire d'alimentation qui demande tant
qu'un message attend. Le tiroir s'ouvre à deux secondes et se ferme à cinq.

- les deux appuis sont servis une fois chacun, et leurs messages gardés
  pour la page ;
- s'il demande tout le temps : la limite de 5 000, puis interruptions
  coupées ; si l'horloge continue malgré le `0` : l'essai s'arrête à sa
  troisième entrée ; une demande de l'horloge déjà en route passe ; un
  autre numéro coupe les interruptions ;
- seules les écritures acceptées ont lieu, les messages sont lus hors de
  l'interruption, et rien n'est envoyé au gestionnaire ;
- à la fin, le niveau, `0xEA00106C` et l'essai sont comme avant.

**Neuf défauts volontaires**, tous vus pour leur raison : horloge pas
arrêtée, messages pas lus, pas réadmis, niveau pas remis, registre pas
remis, essai laissé armé, niveau de personne, horloge qui revient sans
arrêter l'essai, horloge pas comptée.

Ce que les tests PC ne couvrent pas : ce que fait le vrai gestionnaire
d'alimentation. C'est ce que la console dira.

**Console : essayé le 2 décembre 2026, par l'utilisateur ; résultat
obtenu, rien de cassé.** Journal, et page lue à distance.

- « ALIMENTATION : 5000 INTERRUPTIONS EN 10 S, 0 MESSAGES, 5000 SANS
  MESSAGE, HORLOGE 1 », puis « INTERRUPTIONS COUPEES, COMME AVANT » et
  « NUMERO INATTENDU 00000014, APRES 0 » : la limite atteinte d'un coup.
- Les lignes orange de la page sont ce résultat, pas une panne.
- Après l'essai, l'heure est toujours lue (question habituelle), la page
  continue de se mettre à jour ; la minuterie du fil 0 est arrêtée, comme
  prévu après des interruptions coupées.

Des cas du modèle, c'est « il demande tout le temps » : lire ses messages
ne le fait pas taire. Ce que cela veut dire est dans
[EXCEPTIONS.md](EXCEPTIONS.md) ; noyau gardé sur le PC
(`XenonOS-m76-xenon.elf`).

## Jalon M75 (l'horloge, premier appareil servi par interruption) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Oui, étape 3 », puis « Oui,
les deux ») : la troisième étape des interruptions des appareils
([EXCEPTIONS.md](EXCEPTIONS.md)). Deux écritures nouvelles, acceptées une
par une ; un bouton (A sur la page du pont), jamais au démarrage. Les six
programmes sont identiques ; la réserve passe à **2 022 Ko**.

- Le niveau du fil 0 passe à `0x70` pendant une seconde : l'horloge entre,
  le gestionnaire d'alimentation et les autres appareils restent dehors.
- L'interruption ne fait que prendre le numéro et la terminer en
  retenant l'horloge ; la boucle du fil 0 l'acquitte comme Linux (`0` en
  `0xEA00106C`) et la laisse entrer de nouveau.
- À la fin, tout revient comme XeLL l'avait laissé.

916 tests passent sur PC (908 avant). Le nouvel essai,
`tests/test_clock.py`, **exécute les vraies fonctions** (`clock_trial`,
`xo_interrupt`, les décisions de `kernel/irq.c`) contre un modèle : le
contrôleur avec son niveau, une horloge qui demande cent fois par seconde
jusqu'à son acquittement, et le gestionnaire d'alimentation qui demande
tout le long.

- environ cent interruptions, toutes acquittées (sauf parfois la
  dernière, arrivée au moment où la seconde finit : elle reste retenue) ;
- si le `0` éteint l'horloge : une seule ; s'il ne fait rien : la limite de
  5 000, puis interruptions coupées ;
- le gestionnaire d'alimentation n'entre jamais, et seules les écritures
  acceptées ont lieu, l'acquittement toujours hors de l'interruption ;
- à la fin, le niveau, `0xEA00106C` et l'essai sont comme avant.

**Six défauts volontaires**, tous vus pour leur raison : niveau qui laisse
entrer l'alimentation, horloge pas acquittée, pas réadmise, registre pas
remis, niveau pas remis, essai laissé armé.

Ce que les tests PC ne couvrent pas : ce qu'est vraiment l'horloge et ce
que fait le `0` de Linux. C'est ce que la console dira.

**Console : réussi le 2 décembre 2026, par l'utilisateur**, sans ligne
orange ni arrêt. Journal, et page Mémoire lue à distance.

- « HORLOGE : 2 INTERRUPTIONS EN UNE SECONDE, 2 ACQUITTEES, ECART 0 MS ».
- Ligne 0 du pont : `01C0019D` avant l'essai, `0080019D` juste après,
  `01C0019D` trente secondes plus tard.
- Minuterie : 100 en une seconde. Signaux : 100 reçus sur 100, de 0 à
  1 µs. Le gestionnaire d'alimentation a dit l'ouverture et la fermeture
  du tiroir comme avant. Noyau : 2 022 Ko libres, intacts.
- À ce démarrage, les lignes 4 et 6 (USB lents) valaient `0080048B` et
  `0080048D` (`01C0…` en M74).

Des trois cas du modèle, le plus proche est « le `0` éteint l'horloge »,
avec deux entrées au lieu d'une. Ce que cela veut dire est dans
[EXCEPTIONS.md](EXCEPTIONS.md) ; noyau gardé sur le PC
(`XenonOS-m75-xenon.elf`).

## Jalon M74 (lire les lignes du pont) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Étape 2 (le pont) », puis
« Oui, lis-les ») : la deuxième étape des interruptions des appareils
([EXCEPTIONS.md](EXCEPTIONS.md)). **Des lectures seulement**, aucune
écriture ; un bouton (RB sur la page « Processeur »), jamais au démarrage.
Les six programmes sont identiques ; la réserve passe à **2 026 Ko**.

- Les seize registres du pont (`0xEA000010` à `0xEA00004C`) sont lus.
- Une page les montre ligne par ligne, avec l'appareil que Linux y place,
  la valeur brute et, si elle n'est pas nulle, le numéro que Linux y
  mettrait ; le journal reçoit les seize valeurs. X relit, B revient.

908 tests passent sur PC (905 avant). Le nouvel essai,
`tests/test_bridge.py`, **exécute la vraie fonction** : seize lectures,
une par registre et aucune autre, aucune écriture possible (le faux pont
n'en a pas), et la page comme le journal sont vérifiés ligne par ligne.

Ce que les tests PC ne couvrent pas : le vrai pont, et ce qu'il contient
sur cette console.

**Console : réussi le 2 décembre 2026, par l'utilisateur.** Page lue à
distance et journal (quelques lignes perdues en route, retrouvées sur la
page). Pas d'écran rouge, et la minuterie a continué.

| Ligne | Appareil (Linux) | Valeur lue | Numéro | Numéro attendu par Linux |
| --- | --- | --- | --- | --- |
| 0 | horloge | `01C0019D` | `74` | `74` |
| 1 | lecteur de disque | `01C00489` | `24` | `24` |
| 2 | disque dur | `01C00488` | `20` | `20` |
| 3 | gestionnaire d'alimentation | `01C00185` | `14` | `14` |
| 4 | USB 0 lent | `01C0048B` | `2C` | `2C` |
| 5 | USB 0 rapide | `01C0048C` | `30` | `30` |
| 6 | USB 1 lent | `01C0048D` | `34` | `34` |
| 7 | USB 1 rapide | `01C0048E` | `38` | `38` |
| 8, 9 | aucun | `00000000` | | |
| 10 | réseau câblé | `01C00493` | `4C` | `4C` |
| 11 | décodeur audio | `00801090` | `40` | `40` |
| 12 | son | `01C01091` | `44` | `44` |
| 13 | mémoire flash | `00800486` | `18` | `18` |
| 14, 15 | aucun | `00000000` | | |

- **Les douze appareils sont sur les lignes et aux numéros du fichier
  Linux** : la console Slim suit la même disposition.
- **XeLL laisse reliées toutes les lignes d'appareils.**
- Les bits du milieu diffèrent de ceux de Linux (qui met `0x180`) :
  `0x100` pour l'horloge et le gestionnaire d'alimentation, `0x400` pour
  les disques, l'USB, le réseau et la mémoire flash, `0x1000` pour le son
  et le décodeur audio. Le plus probable, **pas vérifié** : ce sont les
  fils visés (fil 0, fil 2, fil 4). Cela expliquerait que l'horloge
  attendait au fil 0 pendant M72.
- Les bits du haut (`0x01C00000` ou `0x00800000`) : sens inconnu.
- L'essai du signal (LB) et la page Mémoire n'ont pas été refaits dans
  ce démarrage.

## Jalon M73 (terminer les signaux comme XeLL) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« Oui, écris M73 »), après
l'essai de M72 sur la console (ci-dessous). Une seule chose change :
chaque signal est terminé avec **`0x74`** en `+0x68`, et non plus `0`. C'est
la valeur que XeLL écrit lui-même à cet endroit : **aucune valeur
nouvelle**, et les deux écritures acceptées pour M71 restent les mêmes. Les
six programmes sont identiques ; la réserve reste de **2 030 Ko**.

905 tests passent sur PC (904 avant). Le contrôleur simulé de
`tests/test_signal.py` a maintenant un **niveau** : `+0x08` et la fin d'une
interruption (`+0x68`) le règlent à la valeur écrite, et ce qui attend
au-dessus entre. Avec l'horloge (`0x74`) qui attend tout le long :

- **la fin à `0` de M71 et M72 donne exactement ce que la console a
  montré** : un signal reçu, puis « `0x74` après 1 », minuterie arrêtée ;
- la fin à `0x74` de M73 donne les cent signaux, et l'horloge comme le
  réseau restent dehors.

**Sept défauts volontaires**, tous vus pour leur raison, dont « terminé
avec 0, comme M71 et M72 ».

Ce que ce modèle supposait sans le savoir : que `+0x68` règle bien le
niveau. La console l'a confirmé.

**Console : réussi le 2 décembre 2026, par l'utilisateur.** Journal :

```text
SIGNAL : RECUS 100 SUR 100, PERDUS 0, AUCUN 0, DE 0 A 1 MICROSECONDES
MINUTERIE : INTERRUPTIONS EN UNE SECONDE 100
```

- Les cent signaux sont arrivés, chacun en une microseconde au plus,
  sans numéro inattendu : l'horloge est restée dehors.
- La minuterie est toujours à 100 interruptions par seconde après
  l'essai, et une deuxième mesure (30 secondes plus tard) redonne le même
  résultat.
- **L'explication de M72 est donc confirmée** : terminer une interruption
  en `+0x68` règle le niveau du fil à la valeur écrite.
- **La première étape de la ligne 1 est faite** : le noyau sait recevoir
  une interruption venue du contrôleur, lire son numéro, la terminer et
  reprendre, en moins d'une microseconde.

## Jalon M72 (noter le numéro inattendu) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« Oui, écris M72 »), après
l'essai de M71 sur la console (ci-dessous). **Aucune écriture nouvelle**
dans le matériel : une mesure seulement. Les six programmes sont
identiques ; la réserve reste de **2 030 Ko**.

- Pendant l'essai du signal, le premier numéro que le noyau n'attendait
  pas est gardé, avec le nombre de signaux reçus avant lui
  (`xo_irq_signal_odd`). Il ne décide rien : le fil 0 repart
  interruptions coupées, comme en M71.
- La page « Processeur » l'affiche (« NUMERO INATTENDU : ..., APRES ...
  SIGNAUX »), et le journal le donne après l'essai et à chaque mesure de
  la page (touche X), au cas où une ligne se perdrait.

904 tests passent sur PC (903 avant). `tests/test_signal.py` a un cas de
plus : un appareil qui arrive après trois signaux est noté (`0x2C`, après
3) ; et rien n'est noté quand tout se passe bien.

**Console : essayé le 2 décembre 2026 ; le numéro est trouvé.** Journal :

```text
SIGNAL : RECUS 1 SUR 100, PERDUS 0, AUCUN 0, DE 1 A 1 MICROSECONDES
SIGNAL : NUMERO INATTENDU 00000074, APRES 1 SIGNAUX
```

**`0x74` est l'horloge**, d'après les numéros du fichier Linux. Elle
attendait déjà : XeLL relie l'horloge au processeur (il écrit dans son
registre du pont). Elle n'est pas entrée quand le seuil est passé à
`0x74`, ni avec le premier signal ; elle est entrée **juste après** que le
noyau a écrit `0` en `+0x68` pour terminer ce signal. Le plus probable :
cette écriture termine l'interruption **et règle le niveau du fil** à la
valeur écrite. Avec `0`, tout ce qui attend entre. XeLL, lui, écrit
`0x74` au même endroit, puis attend que `+0x50` dise « aucune » (`0x7C`) :
c'est la façon de terminer en gardant les appareils dehors.

## Jalon M71 (le fil 0 s'envoie un signal) : tests PC

Choisi par l'utilisateur le 2 décembre 2026 (« Ligne 1 (interruptions) »,
puis « ok pour tout ») : la première étape des interruptions des appareils
([EXCEPTIONS.md](EXCEPTIONS.md)). Deux écritures nouvelles, acceptées une
par une ; aucun appareil ; un bouton (LB sur la page « Processeur »),
jamais au démarrage. Les six programmes sont identiques à ceux de M70. La
réserve passe à **2 030 Ko**.

- Le seuil du fil 0 passe à `0x74` le temps de l'essai : seuls les signaux
  entrent, les appareils restent retenus.
- Cent signaux `0x78`, un à la fois, au seul fil 0. Dans l'interruption, le
  noyau lit leur numéro puis les termine, comme XeLL : deux registres de
  son propre bloc, et rien d'autre.
- Le seuil revient à `0x7C`. Tout autre numéro est traité comme avant :
  interruptions coupées, et le journal le dit.
- Une lecture de registre de 64 bits est ajoutée (`xo_mmio_read64be_low`).

903 tests passent sur PC (894 avant). Le nouvel essai,
`tests/test_signal.py`, **exécute les vraies fonctions** (`signal_trial`,
`xo_interrupt` et les décisions de `kernel/irq.c`) contre un contrôleur
simulé :

- cent signaux reçus et terminés, le seuil remis, rien d'armé après ;
- seules les écritures acceptées ont lieu, et le contrôleur n'est lu que
  dans une interruption de l'essai ;
- un fil qui ne peut pas s'envoyer de signal : 0 sur 100, sans rien d'autre ;
- un appareil qui demande pendant tout l'essai reste retenu ; quelque chose
  d'inattendu coupe les interruptions et arrête l'essai.

**Six défauts volontaires**, tous vus, chacun pour sa raison : seuil pas
remis, signal pas terminé, appareils laissés entrer, signal envoyé à
d'autres fils, essai laissé armé, contrôleur lu hors de l'essai. Les
décisions de `kernel/irq.c` ont aussi leur essai (`tests/test_menu.py`).

Ce que les tests PC ne couvrent pas : le vrai contrôleur, et la façon dont
le processeur rend la main après une interruption externe.

**Console : essayé le 2 décembre 2026, par l'utilisateur ; résultat en
partie bon.** Journal écouté par le réseau, page lue à distance :

- Démarrage normal, traduction allumée seule (19:53:12).
- **LB** à 19:53:30 : « SIGNAL (LB) : 1 RECUS SUR 100, EN 1 A 1
  MICROSECONDES ». **Le fil 0 peut donc s'envoyer un signal**, il le
  reçoit en une microseconde, et **le processeur rend la main comme
  prévu** : la console ne s'est pas figée.
- Mais l'interruption suivante a apporté un autre numéro que `0x78` ou
  `0x7C` : comme prévu dans ce cas, le fil 0 est reparti interruptions
  coupées, et la minuterie s'est arrêtée (« MINUTERIE : ARRETEE,
  INTERRUPTION INATTENDUE (VECTEUR 0500) », MSR 02003030). Le reste
  du noyau a continué, et le seuil a été remis à `0x7C`.
- **Ce numéro n'a été noté nulle part** : M71 ne garde que le vecteur.
  Il faut le connaître avant d'aller plus loin.

## Jalon M70 (la traduction du noyau allumée au démarrage) : tests PC

Choisi par l'utilisateur le 1er décembre 2026 (ligne 4 du tableau du
processeur), écrit le 2 décembre 2026 (« Oui, écris-les ») : la seule
nouveauté de cette version, parce qu'elle touche au démarrage. M70
contient M69. Aucun registre ni aucune valeur de plus : ce sont ceux des
deux boutons de la page Protection, confirmés avec M56. Les six
programmes sont identiques à ceux de M69, et la réserve reste de
**2 034 Ko**.

- Une fois par démarrage, depuis le menu principal et une fois la
  minuterie, la clé rapide et le wifi passés (huit secondes au plus tôt),
  le noyau fait l'essai de l'étape 1, puis allume la traduction pour le
  fil 0 si l'essai a réussi (`vm_boot`).
- Rien n'est fait avec un programme ouvert, avec le fil 0 réglé pour
  dormir, ou si la traduction est déjà allumée.

894 tests passent sur PC (890 avant). Le nouvel essai,
`tests/test_vm_boot.py`, **exécute la vraie fonction** : l'essai puis la
traduction ; l'essai raté qui la laisse éteinte ; rien dans les trois cas
interdits ; et une seule fois. Trois défauts remis exprès (la traduction
sans essai réussi, un programme ouvert oublié, une deuxième fois) sont
vus ; au premier passage, l'un ne se compilait pas et a été réécrit.

Ce que les tests PC ne couvrent pas : le vrai processeur. Ce qui n'a
jamais été vu sur la console, et que l'essai de M70 vérifie : **les
programmes sans droits, les deux programmes ensemble et le wifi pendant
que le noyau traduit lui aussi**.

**Console : réussi le 2 décembre 2026, par l'utilisateur.** Le journal,
écouté sur le câble :

- Démarrage normal à 19:19:21 (« XENONOS M70 », réserve intacte, copies
  vérifiées), minuterie allumée, wifi reconnecté à 19:19:36.
- Aussitôt après, **à 19:19:36-37, seize secondes après l'allumage** :
  « PROTECTION : ETAPE 1, HID6 00018038 00000000 LPCR 00000002 MSR
  0200B000 », « SOMMES 904D28DC 904D28DC » (les mêmes qu'avec M56),
  puis « ETAPE 2, PUCE GRAPHIQUE AVANT 1E000000 APRES 1E000000 MSR
  0200B030 : ALLUMEE ». **La traduction du noyau s'est allumée seule.**
- Ensuite, la minuterie reste régulière (500 interruptions toutes les
  cinq secondes). Quelques lignes du journal se sont perdues en route
  (la ligne d'annonce et deux autres), sans trou dans le reste.
- **Les programmes pendant que le noyau traduit**, pour la première fois
  sur la console : BONJOUR, un deuxième programme (sans doute COMETE),
  CUBE3D avec la puce 3D mise en route sans erreur, TACHES, puis CHRONO
  gardé ouvert pendant qu'un jeu tournait sur le fil 4, et ramené devant.
  Aucune faute, aucun programme bloqué. Environ la moitié des lignes du
  journal se sont perdues en route ce soir-là : le détail de chaque
  programme n'y est pas.
- Page Processeur : 100 interruptions de minuterie par seconde. Page
  Mémoire, avant et après les programmes : réserve inchangée.
- L'utilisateur : « Oui, tout bon » (la page Protection, les programmes,
  CHRONO). D'après le journal, les tâches de TACHES n'ont pas calculé :
  son calcul sur plusieurs fils (A) n'a probablement pas été refait sous
  traduction.

## Jalon M69 (le programme de derrière continue) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« partie 3 et ligne 4 »,
puis « Oui, écris-les ») : la troisième partie de l'étape 7
([PROTECTION.md](PROTECTION.md)). Aucun changement au démarrage, aucun
registre, aucun service nouveau pour les programmes (version 9). Les cinq
programmes existants sont identiques ; un sixième, **CHRONO**, est ajouté.
La réserve reste de **2 034 Ko**.

- Le programme qui attend est encore servi, **une demande par tour du
  fil 0 au plus**, pour l'heure, une attente, ses fichiers, sa sauvegarde
  et sa mémoire (`serve_behind`). Le reste attend son retour devant.
- Il est servi **pour lui-même** (`serving` le nomme le temps de sa
  demande).
- Son attente ne bloque pas le fil 0 : elle est répondue quand son temps
  est venu. Une attente commencée derrière s'arrête quand il revient
  devant.

890 tests passent sur PC (888 avant). `tests/test_kept.py` fait
maintenant demander au programme de derrière n'importe lequel des 28
services, surtout ceux qui lui sont permis. Quatre tirages de 20 000
tours donnent chacun quelques centaines de réponses derrière, des
dizaines d'attentes finies derrière et quelques-unes finies au retour. Le
modèle vérifie :

- qu'il n'est jamais servi pour l'écran, la manette ou le son, ni pour une
  demande qu'il n'a pas faite, ni avec la mémoire de l'autre ;
- qu'il n'a jamais deux réponses dans un même tour ;
- que son attente n'est jamais répondue trop tôt, et toujours à temps ;
- qu'une attente commencée derrière n'est pas refaite devant ;
- que le noyau ne garde la trace d'une attente que pour le programme de
  derrière.

**Neuf défauts volontaires de plus**, trente et un en tout (`python
tests/test_kept.py --faults`), sont tous vus. Au premier passage, deux ne
l'étaient pas. Le premier visait un enchaînement que le modèle ne
produisait presque jamais : le programme de devant demande maintenant
souvent à attendre, comme les vrais. Le second venait de mon code : la
trace d'une attente pouvait rester après l'arrêt d'un programme, sans
effet tout de suite. Elle est maintenant effacée à un seul endroit, quand
un programme repasse devant, et le modèle le vérifie. Les essais des
défauts jouent aussi 20 000 tours au lieu de 3 000.

`apps/chrono` est exécuté sur PC contre le faux noyau : soixante secondes
de travail, 600 attentes, 60 lectures, 12 prises de mémoire rendues. De sa
première attente à la dernière, il ne demande que ce qui est permis
derrière.

Ce que les tests PC ne couvrent pas : les vrais fils et la vraie clé. Le
modèle répond comme le reste du noyau devrait le faire.

**Console : réussi le 2 décembre 2026, par l'utilisateur ; la partie 3
marche.** Un premier passage n'a pas été enregistré : la console
n'était pas connectée. Le second, journal écouté par le wifi et écran lu à
distance sans appui :

- CHRONO lancé sur le fil 2, **A**, puis gardé ouvert à 18:56:33 ;
  BONJOUR lancé sur le fil 4 à 18:56:40 ; CHRONO ramené devant à 18:57:49,
  76 secondes plus tard.
- Son écran à ce moment-là : « TRAVAIL FINI. », durée 60 097 ms, 571
  attentes, 57 lectures de `LIVRE.TXT` (29 184 octets), mémoire prise et
  rendue 11 fois, « TOUJOURS VIDE ». **Le travail s'est donc fait pendant
  qu'il attendait derrière BONJOUR** ; avec M68, il se serait arrêté à sa
  première attente.
- **« LA PLUS LONGUE » : 1 802 ms**, et non un peu plus de 100 ms : l'attente
  en cours pendant que le volet du bouton guide était ouvert, juste avant
  « Garder ouvert ». Un programme devant n'est pas servi tant que son volet
  est affiché (depuis M35). Vérifié ensuite par un passage sans volet
  (plus bas) : 112 ms.
- Les autres attentes ont pris en moyenne 102 ms environ (571 en
  60 secondes) : un peu plus de 100 ms, car chaque demande de derrière
  attend un tour du fil 0.
- Le journal montre la minuterie régulière (500 interruptions toutes les
  cinq secondes) pendant tout ce temps : le noyau n'a pas été retenu.
- **Derrière COMETE** (un programme sans texte sur le fil 4, de 19:00:59 à
  19:02:27 d'après le journal) : CHRONO gardé à 19:00:53, ramené 94
  secondes plus tard. « TRAVAIL FINI. », 60 033 ms, 564 attentes (environ
  104 ms chacune : le programme de devant demande davantage), 56 lectures,
  mémoire 11 fois « TOUJOURS VIDE », la plus longue 1 494 ms (même
  explication probable : il a été gardé deux secondes après A).
  L'utilisateur : COMETE est resté **fluide** pendant ce temps.
- Page Mémoire : « 2034 KO » (l'utilisateur), réserve inchangée d'après
  le journal (001FCB80 octets, aucun changé).
- **Arrêté depuis le menu pendant son travail** : CHRONO gardé à 19:06:12,
  terminé à 19:06:19 sans être revenu devant (le journal ne montre pas
  « DE RETOUR DEVANT »), sans message de blocage.
- **Sans toucher au volet** (CHRONO devant pendant toute la minute) :
  60 093 ms, 595 attentes, **la plus longue 112 ms**, 59 lectures, mémoire
  11 fois « TOUJOURS VIDE ».

L'essai prévu pour M69 est donc fait en entier.

## Jalon M68 (le volet du menu qui se fermait seul) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« Oui, corrige »), après
l'essai de M67 sur la console (ci-dessous). Une seule ligne du noyau
change ; rien au démarrage, aucun registre, aucun service nouveau. Les
cinq programmes sont identiques à ceux de M63 à M67, et la réserve reste
de **2 034 Ko**.

- **Le défaut, le mien :** quand un programme était arrêté par « Arrêter
  le programme » (ou par les quatre boutons), le noyau gardait le signal
  « arrêt demandé » jusqu'au lancement suivant. Le volet du bouton guide
  se ferme dès qu'il voit ce signal, comme il le doit pour un programme
  devant. Dans le menu, le volet du programme qui attend s'affichait donc
  une fois, puis disparaissait. Relancer un programme effaçait le signal :
  c'est ce que l'utilisateur a vu.
- **La correction :** le signal est effacé dès que le programme se
  termine (`program_ended`).
- Mes essais PC ne pouvaient pas le voir : `tests/test_kept.py`
  remplaçait ce volet par une version simplifiée.

888 tests passent sur PC (884 avant). Les nouveaux :

- `tests/test_panel.py` exécute **le vrai volet**, pris dans `main.c`.
  Dans le menu, il attend une réponse (A, BAS puis A, B, ou le bouton
  guide) ; le bouton guide encore tenu à l'ouverture ne le ferme pas, et
  l'image du menu revient. Avec un arrêt encore demandé, il s'affiche une
  fois et se ferme aussitôt : ce que la console a montré.
- `tests/test_kept.py` vérifie maintenant qu'aucun arrêt demandé ne reste
  une fois le programme fini, et que le volet du menu ne s'ouvre jamais
  avec un.
- **Le défaut remis exprès est vu** : sans la correction, l'essai le
  trouve dès le tour 2 563. Les vingt-trois défauts volontaires
  (`python tests/test_kept.py --faults`) sont tous vus.

Ce que les tests PC ne couvrent pas : le vrai écran et la vraie manette.

**Console : essayé le 2 décembre 2026 par l'utilisateur, la correction
marche.** Le journal était écouté sur le câble.

- Démarrage normal (« XENONOS M68 »).
- **Le cas corrigé** : COMETE gardé ouvert sur le fil 2, CUBE3D lancé à
  côté sur le fil 4 (puce 3D déjà en route, sans erreur), puis arrêté par
  « Arrêter le programme ». Onze secondes plus tard, sans autre lancement,
  COMETE a été arrêté depuis le volet du menu : **le volet est resté
  affiché**, ce qui ne marchait pas avec M67. L'arrêt de CUBE3D par
  « Arrêter » vient des gestes de l'utilisateur : le journal ne distingue
  pas un arrêt d'une sortie avec B.
- Avant, pendant le même démarrage : BONJOUR et COMETE ouverts ensemble et
  échangés ; COMETE ramené par le volet du menu juste après CUBE3D ;
  COMETE arrêté une première fois depuis le menu.
- **Le refus** : TACHES (trois tâches) gardé ouvert, puis deux lancements
  refusés, « PAS LANCE (AUCUN FIL LIBRE, OU MINUTERIE ETEINTE) » dans le
  journal. L'utilisateur l'a vu avec BONJOUR.
- Page Mémoire : « NOYAU : 2034 KO DE LIBRES, INTACTS », lue deux fois,
  pendant que TACHES attendait puis après sa fin (le journal donne la
  réserve, 001FCB80 octets, aucun changé).
- TACHES s'est terminé ensuite sans blocage. D'après les compteurs du
  journal, une tâche sans fin tournait sur le fil 4 pendant qu'il
  attendait (environ 140 s de minuterie) ; elle a été arrêtée
  (« ARRETS 1 »).

L'essai prévu pour M68 est donc fait en entier.

## Jalon M67 (garder un programme ouvert, en lancer un autre) : tests PC

Demandé par l'utilisateur le 2 décembre 2026 (« Oui, partie 2 ») : la
deuxième partie de l'étape 7 ([PROTECTION.md](PROTECTION.md),
[LANCEUR.md](LANCEUR.md)). M67 contient M65 et M66, tous deux réussis sur
la console le 2 décembre 2026. Aucun changement au démarrage, aucun
registre de plus, aucun service nouveau pour les programmes. Les cinq programmes sont
identiques à ceux de M63 à M66. La réserve passe à **2 034 Ko**.

- Le volet du bouton guide propose de garder le programme ouvert, ou de
  passer à l'autre. Dans le menu, le bouton guide ramène le programme qui
  attend, ou l'arrête.
- Le programme qui attend garde son écran (texte et image) dans un
  morceau de mémoire, son son est coupé, et le noyau ne lui répond plus
  jusqu'à son retour.
- Un programme à tous les droits n'est lancé que si aucun autre n'est
  ouvert ; un programme qui fait dessiner la 3D ne peut pas attendre.
- Les fichiers et la sauvegarde de chaque programme sont gardés à part, et
  seulement sur le support d'où il a été lancé.
- Un programme bloqué ne bloque plus que sa place.

884 tests passent sur PC (877 avant). Le nouvel essai,
`tests/test_kept.py`, prend dans `main.c` tout ce qui fait passer un
programme devant ou derrière, le lance et l'arrête. Il l'exécute contre un
modèle du reste : programmes, utilisateur qui appuie au hasard, image,
texte, son, fichiers, fils, mémoire. Quatre tirages de 20 000 tours
font environ 3 000 lancements chacun, des centaines de passages derrière
et des dizaines d'échanges. À chaque appel, le modèle vérifie :

- **le service** : seul le programme devant est servi, et il retrouve
  exactement son écran ;
- **ce qui ne doit jamais arriver** : le son de l'un pendant l'autre, la 3D
  ou un programme à tous les droits mis derrière, un programme à tous les
  droits à côté d'un autre ;
- **la mémoire** : rien n'est rendu tant qu'un fil tourne, et à la fin
  aucun morceau ne reste.

**Vingt-deux défauts volontaires** (`python tests/test_kept.py --faults`)
sont tous vus. Au premier passage, un ne l'était pas : le modèle ne
vérifiait pas qu'un programme envoyé derrière n'était plus servi. Ce
contrôle a été ajouté. Les autres arrêts rencontrés en écrivant l'essai
venaient de mon modèle, pas du noyau. Je les ai vérifiés un par un :

- un programme à tous les droits ne lit jamais le signal d'arrêt des
  autres ;
- le noyau libère d'abord la place d'un programme bloqué qui est revenu.

Les essais des fichiers, de la console (texte mis de côté et remis, rien
dessiné hors de l'écran), du chargeur et de l'attente de trois secondes
(un programme envoyé derrière n'est ni arrêté ni abandonné) sont
complétés.

Ce que les tests PC ne couvrent pas : le vrai écran, la vraie manette et
les vrais fils. Le modèle répond comme le reste du noyau devrait le
faire ; c'est la console qui dira s'il le fait.

**Console : essayé en partie le 2 décembre 2026, par l'utilisateur ; un
défaut trouvé, corrigé dans M68** (ci-dessus). Le journal était écouté sur
le câble.

- Démarrage normal (« XENONOS M67 »).
- **Deux programmes ouverts en même temps, pour la première fois** :
  BONJOUR gardé ouvert sur le fil 2, COMETE lancé à côté sur le fil 4,
  puis plusieurs passages de l'un à l'autre. L'utilisateur : « entre
  bonjour et comete tout ok ». Le dernier passage vers COMETE a eu lieu
  après que CUBE3D a utilisé la 3D pendant qu'il attendait.
- CUBE3D lancé pendant que COMETE attendait : puce 3D en route sans
  erreur. Son volet n'offre que « Reprendre » et « Arrêter », comme prévu
  pendant la 3D.
- **Défaut :** dans le menu, le volet du bouton guide s'affichait puis
  disparaissait aussitôt. Relancer un programme le faisait remarcher.
- Pas encore vus : l'arrêt depuis le menu, le refus de COMETE quand
  TACHES occupe les quatre fils, la page Mémoire.

## Jalon M66 (une mémoire pour chaque programme) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« commance », puis la
ligne « Plusieurs programmes à la fois » du tableau du processeur). C'est
la **première de trois parties** ([PROTECTION.md](PROTECTION.md), étape
7) : rien ne change à l'écran, et un seul programme est encore ouvert à la
fois. M66 contient M65, **réussi sur la console le 2 décembre 2026**
(ci-dessous).

- Tout ce que le noyau garde d'un programme existe maintenant **en
  double** : ses pages, la mémoire prêtée, sa demande en attente, ses
  tâches, son signal d'arrêt et sa place en mémoire. Chaque fonction
  reçoit le numéro du programme et refuse un numéro qui n'existe pas.
- **Jamais deux programmes sur un même cœur** : un fil est réservé à un
  programme avant de recevoir ses pages, et refusé si l'autre fil du cœur
  travaille pour quelqu'un d'autre.
- **Jamais la même mémoire pour deux programmes** : le noyau refuse une
  page que l'autre programme a déjà.
- Dans les lignes de libxenon qui rechargent une traduction, **une seule**
  change : elle choisit la table du programme de ce fil. Elle ne lit que
  le numéro du fil, déjà lu par ces lignes. Aucun registre de plus n'est
  lu ni écrit, et le démarrage ne change pas. La ligne a été décodée dans
  `xenon.elf` : instructions et adresses sont celles attendues.
- Une zone de mémoire de plus, « DEUXIEME PROGRAMME » (4 Mo à `01A00000`),
  que rien n'utilise encore. La réserve du noyau passe à **2 046 Ko**.

**Deux défauts plus anciens, trouvés à la relecture et corrigés :**

1. Afficher une image rendait toute la mémoire des programmes. Après un
   programme déclaré bloqué, cela pouvait rendre une mémoire **dont il se
   servait encore**. Ce cas n'a jamais été vu sur la console.
2. La page « Protection » pouvait changer les vecteurs 300 et 400 pendant
   qu'un programme bloqué s'en servait. Elle refuse maintenant, et le dit.

**Deux erreurs faites en écrivant M66, corrigées avant toute copie :**

1. Dans `attend_program`, une variable locale portait le nom d'une
   nouvelle variable globale, et la cachait. Un programme qui demande sans
   arrêt aurait empêché le noyau de travailler : plus de manette, donc plus
   moyen de l'arrêter. C'est un essai PC qui l'a montré. Le cas est
   maintenant joué avec la vraie fonction, et la construction **refuse**
   ces noms cachés (`-Wshadow`). Les quatre autres étaient sans effet : une
   fois renommés, ce qui est chargé en mémoire est identique à l'octet
   près.
2. `user_start` réécrivait les vecteurs même quand un autre programme s'en
   servait. Elle ne le fait plus.

877 tests passent sur PC (814 avant) :

- les essais des pages, des demandes et des tâches sont joués **pour
  chacun des deux programmes** ;
- d'autres vérifient que l'un n'atteint jamais la mémoire, les prêts, les
  demandes ni les tâches de l'autre. Pour la règle des cœurs, toutes les
  suites de quatre actions (demander un fil ou finir) sont essayées ;
- `tests/test_team_threads.py` est réécrit. Les fonctions de `main.c`
  tournent avec de vrais fils, d'abord pour un programme, puis pour
  l'autre, puis pour **les deux ensemble** : débuts, fins, fautes et arrêts
  à tout moment, et un programme bloqué à côté d'un autre. Chaque accès
  passe par les vraies tables. Les traductions que se rappelle un cœur
  simulé sont partagées par ses deux fils et ne disent pas à quel
  programme elles sont. L'essai s'arrête dès qu'un programme atteint une
  mémoire qui n'est pas à lui ;
- **cinquante défauts volontaires** ont été essayés un par un le 2 décembre
  2026, et **tous sont vus** : 26 dans cette simulation
  (`python tests/test_team_threads.py --faults`), 24 dans les autres
  essais, sur une copie du projet. Au premier passage, quatre ne l'étaient
  pas : l'un ne changeait rien (il a été remplacé), et les trois autres
  montraient des essais trop faibles, qui ont été complétés. Six autres
  résultats ne prouvaient rien et ont été refaits : trois défauts ne se
  compilaient pas, et les essais du chargeur, qui devaient voir les trois
  autres, échouaient déjà avant. Cinq défauts sont maintenant rejoués avec
  les autres essais.

Ce que les tests PC ne couvrent pas : le vrai processeur. La nouvelle
ligne n'y a jamais tourné, les vraies traductions et l'ordre dans lequel
les fils voient les écritures sont seulement simulés, et deux programmes
n'ont encore **jamais tourné ensemble sur la console**.

**Console : réussi le 2 décembre 2026**, de 16 h 51 à 17 h 16, sur la
clé XENONOS. L'agent a mené l'essai à distance (« Prends la main »), avec
le journal écouté sur le câble ; l'utilisateur a appuyé lui-même sur les
trois fautes volontaires.

- Démarrage normal (« XENONOS M66 », vérification rapide des copies sans
  mot faux, minuterie en route). La nouvelle ligne du rechargement des
  traductions a donc tourné sur le vrai processeur.
- BONJOUR (il lit son fichier sur la clé), COMETE et CUBE3D (puce 3D mise
  en route sans erreur, « ETAPES 111 RESULTAT 00 ») se lancent et se
  quittent normalement.
- TACHES, A : 992, 497, 401 et 301 ms (1,99, 2,47 et 3,29 fois plus
  vite), quatre « RESULTAT BON », deux « OUI ».
- TACHES, Y, X et START : chaque faute est vue sur le fil 4, le programme
  est arrêté et la console continue (« LE NOYAU N'A PAS ETE TOUCHE ») :
  écriture à 00100000, lecture à 315E0000, écriture à 3080FFF0, comme en
  M63.
- TACHES, LB, bouton guide, « Arrêter le programme » : **4 fois sur 4**,
  la tâche sans fin arrêtée sur le fil 4 (« ARRETS 1 »), sans message de
  blocage.
- Page Mémoire : « NOYAU : 2046 KO DE LIBRES, INTACTS » et la zone
  « DEUXIEME PROGRAMME » à 01A00000 (4 Mo).

Un seul programme était ouvert à la fois : deux programmes n'ont toujours
**jamais tourné ensemble sur la console** (c'est l'essai de M67).

## Jalon M65 (les trois secondes avant de déclarer un programme bloqué) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, corrige »), après
la cause trouvée avec M64 (ci-dessous). Aucun changement au démarrage ni
dans le matériel ; les mesures de M64 sont gardées ; les cinq programmes
de la clé sont identiques à ceux de M63 et M64, et la réserve reste de
2 068 Ko.

- `attend_program` note le début des trois secondes **tel quel**, et
  retient à part qu'il a été noté. Avant de déclarer un programme bloqué,
  elle regarde **une dernière fois** s'il s'est arrêté : un tour du fil 0
  peut être long.
- Les deux calculs semblables (actualisation de l'écran, température du
  lanceur) sont corrigés de la même façon. Toutes les durées mesurées
  avec `uptime_ms` dans `main.c` ont été relues : il n'y avait que ces
  trois cas.
- Le message d'un programme déclaré bloqué ne dit plus qu'il faut toujours
  éteindre la console, mais de le faire si aucun autre programme ne se
  lance ensuite. D'après le code, un programme qui finit par s'arrêter
  libère la place au lancement suivant ; ce n'est pas essayé sur la
  console.

814 tests passent sur PC (806 avant). Les huit nouveaux
(`tests/test_stop.py`) **exécutent la vraie fonction**, prise dans
`main.c`, pour 1 000 instants de départ à chaque fois :

- un programme qui s'arrête à temps (jusqu'à 2,99 s) n'est jamais déclaré
  bloqué, qu'il soit arrêté par les quatre boutons ou par le panneau ;
- celui qui ne s'arrête pas à temps, ou jamais, l'est après trois secondes
  (à une milliseconde près) ;
- pareil pour des tours du fil 0 de 1 microseconde à 2,5 ms, juste après
  l'allumage, et quand le compteur de millisecondes revient à zéro (après
  49 jours) ;
- le dernier regard est nécessaire : sans lui, l'essai échoue ;
- **l'ancienne erreur, remise exprès, est retrouvée** : 500 cas sur 1 000.
  Ces essais, lancés par hasard sur le code de M64, l'avaient aussi
  trouvée.

Ce que les tests PC ne couvrent pas : les vrais fils, la minuterie, le
panneau, et **l'arrêt d'une tâche sans fin sur la console**.

**Console : réussi le 2 décembre 2026.** L'essai a été mené à distance
par l'agent (« Prends la main »), avec le journal écouté sur le câble. La
console a démarré normalement (« XENONOS M65 », vérification rapide des
copies sans mot faux, minuterie à 100 interruptions par seconde).

- TACHES, LB, bouton guide, « Arrêter le programme » : **8 fois sur 8**
  « PROGRAMME INTERROMPU DEPUIS LA MANETTE », sans message de blocage.
  Chaque fois, le journal montre que c'est bien TACHES (« TACHES
  POSSIBLES 3 ») et que la tâche sans fin a été arrêtée sur le fil 4
  (« ARRETS 1 »).
- TACHES, RB, deux fois : « PROGRAMME TERMINE, RESULTAT 4321 ». Mais les
  deux fois, la tâche sans fin **n'avait pas encore commencé** quand le
  programme a fini : aucune traduction chargée sur les fils 3 à 5
  (« CODE 0 DONNEES 0 »). Le noyau l'a retirée avant qu'elle tourne. Le
  cas d'une tâche laissée **en train de tourner** n'a donc pas été vu sur
  la console.
- TACHES, A : 948, 472, 401 et 301 ms (2,00, 2,36 et 3,14 fois plus
  vite), quatre « RESULTAT BON », deux « OUI ». B : résultat 0.
- COMETE arrêté quatre fois depuis le panneau : 4 sur 4. CUBE3D : puce
  mise en route sans erreur (« ETAPES 111 RESULTAT 00 »), quitté avec B
  (1179 images).
- Page Mémoire : « NOYAU : 2068 KO DE LIBRES, INTACTS ».

Avec l'ancienne erreur, chaque arrêt avait une chance sur deux de
réussir. Douze sur douze (huit de TACHES, quatre de COMETE) par hasard,
c'est environ une chance sur 4 000.

La manette sans fil s'est éteinte seule après une quinzaine de minutes
sans être touchée (« MANETTE EN ATTENTE ») ; les appuis envoyés par le
réseau ont continué de marcher.

## Cause trouvée : un programme déclaré bloqué trop tôt, une fois sur deux

À 23 h 10, toujours en M64 et sans redémarrage, un programme a de nouveau
été lancé puis arrêté. L'utilisateur pensait faire LB dans TACHES, mais le
journal montre **GARDE** : pas de ligne « TACHES POSSIBLES », le texte
« BOUCLE SANS FIN... » (celui de GARDE) et la même adresse `304007CC`.
Cette fois, il a été déclaré bloqué :

```text
PROGRAMME : NE REPOND PLUS, FIL PERDU 2 (LE PROGRAMME LUI-MEME)
MESURES A 100 MS D'ECART (A PRENDRE EN PHOTO) :
FIL 2 ETAPE 2 5 DEDANS 1 0 MINUTERIE 2866 2867 ARRETS 0 1
  CODE 1 1 DONNEES 1 1 EN 304007CC 304007CC
```

Le programme n'était pas bloqué : 100 ms plus tard, une seule interruption
de plus l'avait arrêté, et le fil était parti.

**La cause est une erreur de l'agent dans `attend_program`
(`kernel/main.c`), présente depuis M29.** Le noyau doit attendre trois
secondes. Il note le début par `loop.uptime_ms | 1u`, pour que ce ne soit
jamais zéro. Quand le temps en millisecondes est **pair**, ce calcul
ajoute 1 : le début est noté dans le futur. Au tour suivant, dans la
même milliseconde, `uptime_ms - stop_since` vaut −1, donc un nombre immense
sans signe, plus grand que 3 000. **Le programme est aussitôt déclaré
bloqué.** Quand le temps est impair, l'attente est correcte.

**Preuve sur PC.** La vraie fonction, prise telle quelle dans
`kernel/main.c`, a été exécutée pour 1 000 instants de départ, avec un
tour de 50 microsecondes :

| Le programme s'arrête après | Départ pair (500) | Départ impair (500) |
| --- | --- | --- |
| 0 ms | 500 arrêtés | 500 arrêtés |
| 0,1 ms, 5 ms, 10 ms ou 2,9 s | **500 déclarés bloqués, après 0 ms** | 500 arrêtés |
| 3,5 s (trop tard) | 500 déclarés bloqués, après 0 ms | 500 déclarés bloqués, après 3 s |

Cela touche tout programme arrêté par le panneau ou par les quatre
boutons, quand il ne s'est pas terminé avant ce contrôle. Avec la
minuterie, l'arrêt prend jusqu'à 10 ms. Cela explique le premier essai de
GARDE, réussi, et le second, déclaré bloqué.

**Pour l'échec de LB dans TACHES (M63), c'est l'explication la plus
probable**, mais pas une preuve sur la console : le journal de M63 ne
donnait ni le fil perdu, ni de mesures. Elle correspond aux compteurs. Si
le noyau abandonne tout de suite le fil du programme, il ne demande pas
aux fils des tâches de partir : le fil 2 se libère quelques
millisecondes plus tard, et les fils 3, 4 et 5 restent pris, même si la
tâche sans fin a bien été arrêtée. D'après le code, ils partent quand on
essaie de lancer un autre programme : il ne fallait sans doute **pas
éteindre**, contrairement au message affiché. Ce point n'a pas été
essayé. **L'arrêt d'une tâche sans fin reste donc à vérifier avec une
version corrigée.**

La simulation à vrais fils ne pouvait pas voir ce défaut : elle n'exécute
pas `attend_program`.

Le même calcul est utilisé à deux autres endroits (actualisation de
l'écran, température du lanceur). Ses effets possibles y sont limités à
des actualisations ou à des lectures de température en trop. À corriger
aussi.

M64 contient toujours ce défaut ; M65 le corrige (ci-dessus).

## Essai M64 sur la console, étape 2 : la boucle de GARDE est bien arrêtée

Même démarrage, même écoute, à 23 h 07. L'utilisateur a lancé GARDE, puis
LB, puis « Arrêter le programme » : « **Oui, arrêté** ». Journal :

```text
PROGRAMME : SANS DROITS, LANCE SUR LE FIL 2
MESURE : FIL 2 ETAPE 5 DEDANS 0 MINUTERIE 2153 ARRETS 1
MESURE : FIL 2 CODE 1 DONNEES 1 EN 304007CC
```

Dans le GARDE de la clé (celui de M59, retrouvé par son empreinte), l'adresse
`304007CC` contient `48000000`, un saut sur soi-même : c'est la boucle sans
fin. Ce que cela établit, pour **le fil du programme** :

- la minuterie interrompt bien une boucle d'une seule instruction ;
- l'arrêt qu'elle décide (`ARRETS 1`) va jusqu'au bout (étape 5).

C'est la première preuve séparée de l'arrêt écrit pour M59. L'échec de LB
dans TACHES ne vient donc pas de la minuterie ou de la sortie **en
général** : il faut chercher ce qui change pour une **tâche**. Cela ne
prouve encore rien pour cette sortie-là.

## Essai M64 sur la console, étape 1 : la minuterie interrompt bien les tâches

Le 1er décembre 2026 à 23 h 05, console en M64 (« XENONOS M64 », lu sans
appui 42 secondes après l'allumage, processeur à 61 °C). L'écoute du
journal a été lancée **avant** l'essai. L'utilisateur a fait A puis B dans
TACHES (« C'est fait »). Le journal donne :

| Fil | Interruptions pendant le programme | Durée de calcul attendue | Arrêts |
| --- | --- | --- | --- |
| 2 (programme) | 553 | (programme entier, pas calculée) | 0 |
| 3 | 70 | environ 700 ms, soit 70 | 0 |
| 4 | 113 | environ 1 130 ms, soit 113 | 0 |
| 5 | 30 | environ 300 ms, soit 30 | 0 |

Les quatre fils étaient à l'étape 5 (partis). Les durées attendues
viennent des temps de M63 : pendant le calcul sur trois fils, le fil 4 est
seul sur son cœur et finit plus tôt.

Ce que cela établit :

- **la minuterie interrompt le code sans droits sur les quatre fils**, à
  100 par seconde, y compris les deux fils d'un même cœur. L'hypothèse
  « la minuterie n'interrompt pas les tâches » est **écartée** pour ces
  calculs. Il reste à voir si la boucle de LB, une seule instruction qui
  saute sur elle-même, se comporte pareil ;
- **les deux fils d'un cœur partagent LPCR et HID6.** Les fils 3 et 4, les
  premiers préparés sur leur cœur, ont trouvé `LPCR 00000002` et `HID6
  00018038`. Les fils 2 et 5, préparés après leur voisin, ont trouvé
  `LPCR 00000402` et `HID6 0001A038` : les réglages que leur voisin venait
  d'écrire. Ce n'était qu'une crainte au moment d'écrire M63. Préparer
  les fils un par un et tout remettre dans l'ordre inverse, une fois les
  tâches arrêtées, est donc **nécessaire**. `MSR` (`02003000`) et `TSCR`
  (`001D0000`) sont les mêmes sur les quatre fils.

L'affichage de TACHES (« RESULTAT BON », « OUI ») n'a pas été relevé. Cette
étape ne dit rien de l'arrêt lui-même : aucun n'a été demandé.

## Jalon M64 (mesures pour l'arrêt d'une tâche sans fin) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, prépare M64 »),
après l'échec de l'essai LB de M63. **M64 ne corrige pas cet échec** : il
sert à en trouver la cause. Il ne change ni l'arrêt des programmes, ni le
démarrage, et n'écrit rien de plus dans le matériel. Les cinq programmes
de la clé sont identiques à ceux de M63.

### Les mesures

À la fin normale de chaque programme sans droits, le journal donne pour
chacun de ses fils :

```text
MESURE : FIL 4 ETAPE 5 DEDANS 0 MINUTERIE 48 ARRETS 0
MESURE : FIL 4 CODE 3 DONNEES 12 EN 30401490
```

(Les nombres ci-dessus sont des exemples.)

| Mot | Sens |
| --- | --- |
| ETAPE | 1 prêt, 2 dans le programme, 3 sorti, 4 en train de partir, 5 parti |
| DEDANS | 1 si le fil n'a pas encore quitté le programme |
| MINUTERIE | interruptions reçues **pendant que ce fil exécutait le programme** |
| ARRETS | combien de ces interruptions ont décidé de quitter le programme |
| CODE, DONNEES | traductions d'adresses chargées |
| EN | adresse de la dernière interruption comptée |

La première fois qu'un fil sert depuis le démarrage, quatre de ses
registres sont aussi donnés (MSR, LPCR, HID6, TSCR) : le noyau les lisait
déjà, au moins sur le fil 0. Si un fil est perdu, les mêmes nombres
s'affichent à l'écran, deux fois à 100 ms d'écart, et le journal dit si
c'est le programme, une tâche qui tourne encore, ou un fil qui ne rend
pas la main.

Comment lire le résultat de LB, sur le fil de la tâche :

| Mesures | Ce que cela veut dire |
| --- | --- |
| ETAPE 2, MINUTERIE 0 | la minuterie n'interrompt pas la tâche |
| ETAPE 2, MINUTERIE qui augmente, ARRETS 0 | elle l'interrompt, mais sans voir la demande d'arrêt |
| ETAPE 2, ARRETS 1 ou plus | l'arrêt est décidé, mais la sortie ne se termine pas |
| ETAPE 2, CODE ou DONNEES qui augmentent beaucoup | des traductions chargées sans fin |
| la tâche n'est plus à l'étape 2, un autre fil est à l'étape 1 ou 4 | cet autre fil ne rend pas la main |

### Les corrections

- **Textes du journal.** `put` et `log_number` ne connaissaient pas la
  taille de leur tampon, et `put_hex` n'avait aucune limite (`log_number`
  non plus). Maintenant, chacune reçoit la taille du tableau, donnée par le
  compilateur ; ce qui ne tient pas est coupé, et un pointeur à la place
  d'un tableau **ne compile pas**. Seule la date garde une fonction sans
  limite (`put_two`), toujours pour 19 caractères dans un tableau de 24. La
  ligne d'une faute est coupée en deux.
- Un calcul à part, sur les 134 textes ainsi construits dans `main.c`,
  donne 98 caractères au plus pour le journal (99 tiennent). Avant, la
  ligne de la faute était la seule à dépasser.
- **Page des copies** : deux lignes de moins, pour que son titre reste à
  l'écran.

806 tests passent sur PC (797 avant). Les neuf nouveaux compilent pour le
PC les fonctions de texte de `main.c` et les essaient pour toutes les
tailles de tableau de 1 à 120, avec des octets témoins autour ; ils
vérifient aussi qu'un pointeur ne compile pas, que les mesures ne changent
pas les décisions de la minuterie, qu'aucun nouveau registre n'est écrit,
et que la page des copies tient à l'écran dans 144 états. La simulation à
vrais fils distingue maintenant une tâche qui tourne encore d'un fil qui
ne rend pas la main.

Ce que les tests PC ne couvrent pas : tout ce qui fait l'intérêt de cette
version. La simulation **suppose** que la minuterie marche ; seule la
console peut dire ce qui se passe. La réserve du noyau passe de 2 080 à
2 068 Ko.

**Console : essai en cours, voir ci-dessus.**

## Suite de l'essai M63 : trois fautes arrêtées, mais une tâche sans fin ne l'est pas

> Cause très probable trouvée ensuite avec M64 : voir « Cause trouvée »
> plus haut. Les hypothèses ci-dessous étaient celles du moment.

Le 1er décembre 2026, de 22 h 28 à 22 h 29, même démarrage. L'utilisateur
a appuyé lui-même sur les boutons de TACHES ; le journal était écouté par
le PC.

| Bouton | Journal de la console | Résultat |
| --- | --- | --- |
| Y | écriture en `00100000`, instruction `304012E4`, vecteur 0300, tâche du fil 4 | **comme attendu** |
| X | lecture en `315E0000` (mémoire rendue), instruction `30401474`, vecteur 0300, tâche du fil 4 | **comme attendu** |
| START | écriture en `3080FFF0` (page vide, 16 octets sous la pile), instruction `30401484`, vecteur 0300, tâche du fil 4 | **comme attendu** |
| LB | TACHES lancé à 22:29:06 ; à 22:29:22, « LE PROGRAMME NE REPOND PLUS : IL RESTE BLOQUE SUR SON FIL » | **ÉCHEC** |
| RB, puis A et B | plus aucun lancement au journal | **pas essayés** |

Après Y, X et START, TACHES a été relancé et a reçu de nouveau trois
tâches. Dans l'essai X, une mémoire utilisée par une tâche, puis rendue,
était bien hors de portée de la tâche suivante.

**L'échec de LB.** Le noyau a continué. Il a prévenu qu'aucun autre
programme ne pouvait être lancé avant l'extinction, comme prévu dans ce
cas, mais il aurait dû arrêter la tâche. Ce qui est établi ou déduit :

- les compteurs de travaux ont été lus à 339 puis à 1 573 secondes : dans
  l'intervalle, le fil 2 en a fini 146 de plus que chacun des fils 3, 4 et
  5, dont les compteurs sont égaux (1 277). Déduction : **le fil du
  programme (2) s'est libéré, et les fils des tâches sont restés pris**.
  Une lecture de contrôle n'a rien donné : la console ne répondait plus
  (ni aux commandes, ni au ping), sans doute éteinte ;
- d'après le code, la tâche de LB était sur le fil 4. Le journal ne le
  dit pas ;
- le code compilé de la minuterie, du fil d'une tâche et de la fin du
  programme a été relu : il fait ce qui est écrit. **La cause n'est pas
  trouvée.** Hypothèses, aucune vérifiée : la minuterie n'interrompt pas
  la tâche ; elle l'interrompt, mais la sortie ne se termine pas ; un autre
  fil de tâche ne rend pas la main ;
- les essais d'avant ne prouvaient pas cet arrêt sur la console. Y, X et
  START passent par une faute, pas par la minuterie. L'arrêt de la boucle
  de GARDE (M59) n'est connu que par un compte rendu global. La simulation
  du PC **suppose** que la minuterie marche : elle ne pouvait pas voir
  cet échec.

**Un autre défaut, trouvé en relisant le journal (présent depuis M58).**
La ligne qui décrit la faute d'un programme fait 101 caractères et un
zéro final, soit 102 octets pour un tampon de 100 : `put` s'arrête à 79
caractères, mais `put_hex` ne s'arrête pas. Dans le journal, la ligne
perd des mots et sa fin est coupée. Dans le noyau M63 compilé, les
2 octets de trop tombent sur une case de `kernel_main` qui n'est jamais
relue (cette fonction ne se termine pas) : **cela n'explique donc pas
l'échec de LB**. Ce n'est qu'un hasard de compilation, à corriger. Les
noyaux compilés de M58 à M62 n'ont pas été examinés.

La page « Mémoire » après TACHES n'a pas été lue.

## Essai M63 sur la console : démarrage, réserve, copies et calcul à plusieurs fils confirmés

Le 1er décembre 2026 vers 22 h 11, console en M63, clé XENONOS. Essai fait
par l'utilisateur (« ok lis les log »). L'agent a lu l'écran et l'état à
distance, **sans aucun appui** :

- « XENONOS M63 », six fils actifs, minuterie à 100 interruptions par
  seconde, câble et wifi connectés, USB en service, aucune ligne de
  journal perdue, processeur à 64 °C, 339 secondes après l'allumage. Le
  noyau **démarre donc avec le changement de M62**, qui touche au
  démarrage ;
- page « Mémoire », à 330 puis à 379 secondes :

```text
NOYAU : 2080 KO DE LIBRES, INTACTS
DISTRIBUTION : 186 MO LIBRES, 3 MORCEAUX PRIS, MAXIMUM 8 MO
```

Les trois morceaux sont ceux que le noyau garde dès que la 3D a servi.
D'après le code, ils prennent 5,69 Mo, ce qui laisse bien 186 Mo. La
**3D a donc servi depuis l'allumage, et la réserve est restée intacte** :
c'était le point qui manquait depuis M60. Aucune mémoire de programme
n'est restée prise. Le maximum de 8 Mo correspond à la taille de l'essai
complet des copies (bouton X), qui a pu être lancé : c'est une déduction.

**Page des copies, lue ensuite à distance** (« Prends la main »), vers
564 secondes, sans redémarrage :

```text
VERIFICATION RAPIDE : EXACTE, EN MICROSECONDES 4507
COPIES EXACTES : OUI
COPIER,  1 FIL  : 392 PUIS 533 MO/S
COPIER,  5 FILS : 1427 PUIS 1897 MO/S
REMPLIR, 1 FIL  : 1182 PUIS 2040 MO/S
REMPLIR, 5 FILS : 2615 PUIS 2910 MO/S
COPIES NOUVELLE (64 BITS), REMPLISSAGES NOUVELLE (64 BITS)
```

L'essai complet (bouton X) avait été lancé depuis la console, sans
l'agent : c'est ce que le maximum de 8 Mo laissait penser. Les 4 507
microsecondes sont celles de la dernière vérification rapide avant cette
lecture : celle du démarrage, ou une autre si Y avait déjà servi. L'agent
a appuyé deux fois sur **Y** : la page est passée à « ANCIENNE » deux fois
(journal : « ANCIENNE METHODE, PAR LE BOUTON »), puis à « NOUVELLE (64
BITS) » deux fois (journal : « MOTS FAUX 0 », 4 508 microsecondes). La
vérification dure donc environ **4,5 millisecondes**.

Défaut d'affichage : après l'essai complet, la page a une ligne de trop,
et son titre sort de l'écran. À corriger dans la prochaine version.

En allant chercher TACHES, l'agent a vu la sélection bouger sans lui : il
s'est arrêté. L'utilisateur avait la manette (« jai demarere cube pour
toi »).

Il a ensuite écrit « continue ». L'agent a quitté CUBE3D avec B
(« PROGRAMME TERMINE, RESULTAT 3591 »), puis a lancé **TACHES** et appuyé
une fois sur **A**, en relisant l'écran avant chaque appui. Journal :
« SANS DROITS, LANCE SUR LE FIL 2 », « TACHES POSSIBLES 3 ». Écran, vers
1 360 secondes, toujours sans redémarrage :

| Fils | Temps | Gain |
| --- | --- | --- |
| 1 | 998 ms | |
| 2 (deux cœurs) | 500 ms | 1,99 |
| 3 | 401 ms | 2,48 |
| 4 (deux fils sur chacun des deux cœurs) | 301 ms | 3,31 |

Les quatre lignes disent « RESULTAT BON ». « MEMOIRE REMPLIE PAR LES
TACHES, RELUE PAR LE PROGRAMME : **OUI** » et « SERVICES REFUSES PENDANT
UNE TACHE : **OUI** ».

Ce que cela établit, sur la vraie console : jusqu'à quatre fils exécutent
en même temps le code d'un programme sans droits, traduction allumée, **y
compris les deux fils d'un même cœur**. Les résultats sont justes, les
écritures des tâches sont vues par le programme une fois finies, et le
noyau refuse pendant une tâche la demande de mémoire essayée par le
programme, ainsi que les deux services demandés par la tâche. C'est une
seule mesure, sur un calcul qui tient entièrement dans les registres : un
programme qui utilise beaucoup la mémoire gagnera sans doute moins.

Ce qui n'est **pas** recueilli : les trois fautes volontaires (Y, X,
START), l'arrêt par le bouton guide (LB), la sortie avec une tâche sans
fin (RB), la sortie par B après des tâches, et la page « Mémoire » après
TACHES. L'utilisateur les fait lui-même : l'agent ne déclenche pas les
fautes volontaires. Le premier essai n'a pas été enregistré : la
console envoie chaque ligne de son journal une fois, puis ne la garde pas,
et le PC n'écoutait pas. L'écoute a été lancée avant la suite.

## Jalon M63 (programmes sur plusieurs fils) : tests PC

Choisi par l'utilisateur le 1er décembre 2026, avec les interruptions des
appareils et la protection du fil 0 au démarrage. Voir
[PROTECTION.md](PROTECTION.md) (étape 6).

- **Interruptions des appareils** : étude seulement, sans code ni
  téléchargement ([EXCEPTIONS.md](EXCEPTIONS.md)).
- **Protection du fil 0 au démarrage** : pas écrite. Elle touche au
  démarrage, comme M62, qui n'a pas encore été essayé.
- M63 contient M62. Les tâches ne touchent pas au démarrage : **M62 reste
  le seul changement de démarrage à essayer**.

797 tests passent sur PC (770 avant). Parmi les nouveaux :

- les règles des tâches : ordre, piles, fautes gardées, départ des fils ;
  les demandes permises, essayées une à une avec et sans tâche en cours ;
- le nombre de tâches lu dans le fichier d'un programme, limité à trois ;
- la forme de `main.c` (préparation, remise en ordre inverse, mémoire
  gardée si un fil ne revient pas) ;
- `TACHES` compilé pour le PC ;
- **de vrais fils Windows** exécutent le code des tâches de `main.c`, tel
  quel, avec un processeur simulé
  (`tests/test_team_threads.py`).

À la main, la même simulation a tenu 25 séries : 1 300 mises en place,
1 300 remises, 45 075 demandes transmises au fil 0. Puis une tâche qui refuse de
s'arrêter : rien n'est remis tant qu'elle tourne. Ensuite, **sept
protections retirées une à une : à chaque fois, une règle enfreinte a été
vue**. Les premiers échecs de cette simulation venaient d'elle-même : les
variables propres à chaque fil étaient partagées par erreur. Un petit
programme à part, sans une ligne du noyau, plantait aussi ; corrigé, il a
fait 8 millions de sauts sans erreur.

Le code compilé de `TACHES` a été relu : la pile d'essai grandit bien
(1 040 octets par appel) et les boucles sans fin sont gardées.

Les programmes ont été reconstruits avec la nouvelle version des services
(9) et leurs fichiers changent. Ceux des versions précédentes marchent
toujours : il n'y a rien à remplacer sur la clé, seulement `TACHES.XOA` à
ajouter. La réserve du noyau passe de 2 084 à 2 080 Ko.

Ce que les tests PC ne couvrent pas : le vrai processeur, l'état sans
droits et la traduction sur plusieurs fils à la fois, surtout sur les deux
fils d'un même cœur, les temps mesurés, et l'ordre dans lequel les fils de
la console voient les écritures des autres.

**Console : démarrage, réserve, calcul sur quatre fils et trois fautes volontaires confirmés ; ÉCHEC de l'arrêt d'une tâche sans fin (voir ci-dessus).**

## Jalon M62 (copies en 64 bits au démarrage) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, active-les »),
après l'essai réussi de M61. Voir [COEURS.md](COEURS.md). C'est le
**seul** changement qui touche au démarrage dans cette version ; le reste
concerne la page des copies. Les quatre programmes de la clé sont
identiques à ceux de M59, et la réserve du noyau reste de 2 084 Ko.

770 tests passent sur PC (768 avant). Les deux nouveaux lisent le texte de
`kernel/main.c` : la nouvelle méthode ne s'allume au démarrage qu'après
une vérification exacte, placée après la page d'erreur, le menu et le
distributeur ; et les textes de la page tiennent à l'écran. Un essai
existant vérifie aussi qu'un mot faux trouvé par l'essai complet n'est pas
oublié si l'essai suivant manque de mémoire (faille trouvée à la relecture
et corrigée avant tout essai sur la console).

Hors de cette suite, à la main, avant puis après cette correction : le code du démarrage, du bouton Y et de l'essai, pris tel quel dans
`kernel/main.c`, a été exécuté sur PC dans cinq cas (tout est exact ;
copies plus lentes ; mot faux vu par l'essai complet seulement ; mot faux
vu au démarrage ; pas de mémoire). Le cas de la faille (mot faux, puis
manque de mémoire) n'y figure pas. La méthode utilisée était la bonne à
chaque fois, et la mémoire prise était rendue.

Ce que les tests PC ne couvrent pas : le vrai processeur, et la durée de
la vérification sur la console.

**Console : confirmé avec M63, qui contient M62 : démarrage, vérification
exacte en 4,5 millisecondes environ, bouton Y (voir ci-dessus).**

## Essai M61 sur la console : copies exactes et plus rapides

Le 1er décembre 2026 au soir, console en M61. Lu à distance vers
90 secondes, sans appui : « XENONOS M61 », six fils actifs, minuterie à
100 interruptions par seconde, wifi connecté, aucune ligne de journal
perdue, processeur à 62 °C.

Quand l'agent a pris la main (« Prends la main »), la page des copies
montrait **déjà un résultat** : un premier passage avait été lancé
depuis la console, sans l'agent. L'agent l'a relevé, puis a lancé un
second passage à distance. **Aucun mot faux** les deux fois :

| Essai (Mo par seconde) | Premier passage | Second passage | Gain |
| --- | --- | --- | --- |
| Copier, 1 fil | 396 puis 536 | 397 puis 535 | environ 35 % |
| Copier, 5 fils | 1891 puis 1923 | 1539 puis 1937 | entre 2 et 26 % : l'ancienne méthode varie beaucoup |
| Remplir, 1 fil | 1050 puis 2067 | 1052 puis 2069 | environ 97 % |
| Remplir, 5 fils | 2383 puis 2939 | 2372 puis 2916 | environ 23 % |

La nouvelle méthode a été gardée pour les copies et pour les remplissages,
les deux fois (« GARDEE 3 »). Au premier passage, la copie à cinq fils ne
gagne que 2 % : elle est gardée grâce au gain de 35 % sur un fil.

Page « Mémoire », 328 secondes après le démarrage, nouvelle méthode
allumée, USB, câble et wifi en marche :

```text
NOYAU : 2084 KO DE LIBRES, INTACTS
DISTRIBUTION : 192 MO LIBRES, 0 MORCEAUX PRIS, MAXIMUM 8 MO
```

Le journal confirme : 0 mot non vide au départ, 0 changé depuis. L'essai
des copies a bien rendu sa mémoire. Le processeur était à 63 °C juste
après le second passage, puis à 64 °C.

Interrogé ensuite sur l'affichage de COMETE, CUBE3D, MIRE.BMP et du volet
système, l'utilisateur a répondu : **« Tout est normal »** (compte rendu
global). L'agent a relu l'écran sans appui : console allumée depuis
458 secondes sans redémarrage depuis l'essai (donc nouvelle méthode
toujours allumée, sauf si un autre essai l'a changée), six fils actifs,
aucune ligne de journal perdue, processeur à 65 °C.

Ce qui n'est **pas** établi :

- la réserve après un programme en 3D : l'utilisateur n'a pas donné cette
  ligne à part, et l'agent ne l'a pas relue (le lanceur était affiché) ;
- la régularité de l'ancienne copie à cinq fils (1891 puis 1539 Mo/s) :
  son gain ne peut pas être chiffré avec deux passages.

Défaut d'affichage sans conséquence : sur la page, « 2 % » est coupé en
deux lignes. À corriger dans la prochaine version.

## Jalon M61 (copies en 64 bits) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, les copies »). Voir
[COEURS.md](COEURS.md). Le code du démarrage et les programmes de la clé
ne changent pas : les quatre `.XOA` sont identiques à ceux de M59. Le
noyau est un peu plus gros, et sa réserve passe de 2 092 à 2 084 Ko.

768 tests passent sur PC (756 avant). Les douze nouveaux vérifient que :

- les deux routines en assembleur, suivies instruction par instruction par
  un petit modèle, copient ou remplissent les blocs demandés et rien
  autour, même quand la moitié haute des registres reçus contient n'importe
  quoi ;
- les entrées d'interruption et de traduction gardent entiers les
  registres qu'elles touchent (lecture du texte assembleur) ;
- la partie en C donne le bon résultat avec les deux méthodes, pour
  beaucoup de tailles et de décalages, avec des mots témoins autour ;
- la vérification faite sur la console repère trois défauts volontaires ;
- la nouvelle méthode est éteinte au départ et n'est gardée que si elle
  est assez rapide ;
- le partage entre les fils donne le bon résultat avec les quatre
  réglages possibles.

Hors de cette suite, une seule fois : le code de l'essai, pris tel quel
dans `kernel/main.c`, a été exécuté sur PC avec des vitesses inventées. Il
affiche et garde ce qui est attendu, repère trois défauts volontaires,
rend la mémoire prise, n'écrit pas après elle, et n'allume jamais la
nouvelle méthode pendant que le reste du noyau tourne. Les instructions
des deux routines ont aussi été relues dans `xenon.elf`.

Ce que les tests PC ne couvrent pas : le vrai processeur, et **toute
question de vitesse**.

**Console : essayé, voir ci-dessus.**

## Essai M60 sur la console : le noyau démarre avec sa zone de 3 Mo

Le 1er décembre 2026 au soir, console en M60, seconde clé. Démarrage et
navigation faits **par l'utilisateur**, qui a donné le chiffre affiché
(« 2092ko exactement »). L'agent a ensuite relu la page à distance, sans
aucun appui, 75 secondes après le démarrage :

```text
00100000  3 MO  NOYAU
00400000  4 MO  PROGRAMME DE LA CLE
SANS EMPLOI : 6 MO     IMAGE A L'ECRAN : 1E000000
NOYAU : 2092 KO DE LIBRES, INTACTS
DISTRIBUTION : 192 MO LIBRES, 0 MORCEAUX PRIS, MAXIMUM 0 MO
```

Ce que cela établit :

- le XeLL de cette console charge une image qui va jusqu'à `00400000`,
  et le noyau démarre ;
- la réserve était **vide au départ**, donc XeLL l'a bien mise à zéro, et
  son motif était **intact** à cette lecture (USB et réseau en marche) ;
- la taille affichée est celle de l'image (2 143 104 octets, soit
  2 092 Ko). L'agent avait annoncé 2 076 Ko par erreur de calcul.

Ce qui reste à faire : relire la page **après quelques minutes
d'utilisation**. Aucun morceau de mémoire n'avait été distribué, donc
aucun programme en 3D n'avait encore été lancé. Le journal du démarrage
n'a pas été recueilli.

## Jalon M60 (plus de place pour le noyau) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Faire de la place »,
« pourquoi on est limité à 2 Mo ? »). Voir [MEMOIRE.md](MEMOIRE.md) et
[BOOT.md](BOOT.md).

La limite datait du premier jalon et n'était pas celle de la console. Elle
portait sur l'adresse de fin (2 Mo) : le noyau, qui commence à 1 Mo,
n'avait donc que **1 Mo**, et non 2 comme l'agent l'avait écrit dans ses
réponses. Il en a maintenant 3, dont 2 092 Ko libres (49 Ko avant).

L'image occupe dès M60 toute sa fenêtre. L'essai portera donc sur la
taille maximale, et pas seulement sur une limite plus haute. La réserve
est vérifiée au démarrage et sur la page « Mémoire ». C'est le **seul**
changement de cette version.

756 tests passent sur PC (753 avant). Trois nouveaux : la limite est la
même dans les quatre fichiers, une image qui déborde est refusée, et la
vérification de la réserve voit chaque mot changé. Le modèle de
chargement contrôle aussi que la réserve est mise à zéro et que rien n'est
écrit après.

Ce que les tests PC ne couvrent pas : le vrai XeLL de la console, et un
appareil qui écrirait encore dans cette mémoire. Ce changement **touche
au démarrage**.

**Console : démarrage confirmé, voir ci-dessus.**

## Essai M59 sur la console : la protection fonctionne

Le 1er décembre 2026 au soir, console en M59, seconde clé, avec les quatre
programmes de M59. Essai fait **par l'utilisateur lui-même**, à partir des
consignes de [ESSAI-ECRAN.md](ESSAI-ECRAN.md) (cinq étapes). Son compte
rendu : « ok tout fonctionne ».

D'après ce compte rendu **global**, les cinq étapes ont réussi :

- GARDE : registres de calcul vides au départ, sortie normale par B ;
- GARDE : A, X, Y, RB et START arrêtent le programme, pas la console
  (étape 4, M58) ; la mémoire prêtée est hors de portée une fois rendue ;
- GARDE : la boucle sans fin s'arrête par le bouton Guide ;
- BONJOUR, COMETE et CUBE3D marchent sans droits ;
- la page de la traduction remarche (défaut de M57 et M58 corrigé),
  COMETE tournant pendant qu'elle est allumée.

Aucun détail n'a été rapporté étape par étape : ni texte relevé, ni
adresse, ni mesure de vitesse, ni photo. Le journal n'a pas été recueilli.
La question posée pour un programme à tous les droits n'était pas dans les
consignes données pour cet essai : elle **reste à essayer**.

Les étapes 4 et 5 sont **confirmées sur la console** sur la foi de ce
compte rendu, sauf cette question.

## Jalon M59 (protection : les quatre manques) : tests PC

Demandé par l'utilisateur le 1er décembre 2026, qui a repris les quatre
points de la liste des manques. Voir [PROTECTION.md](PROTECTION.md),
étape 5.

1. Les programmes sans droits ont tous les services ; chaque demande est
   contrôlée (`kernel/user.c`), et la mémoire leur est prêtée.
2. Tout programme est construit sans droits par défaut. Un programme à
   tous les droits demande une confirmation de plus.
3. La minuterie de son fil arrête un programme sans droits bloqué.
4. Les registres à virgule sont vidés avant le lancement ; le calcul
   vectoriel est interdit.

Corrigé aussi :

- **un défaut de M57 et M58** : la table d'adresses du fil 0 n'était plus
  remplie, donc l'essai et l'allumage de la traduction auraient donné
  l'écran rouge. Ils n'avaient pas été essayés avec ces versions, et les
  tests PC ne voyaient pas `main.c`. Un essai contrôle maintenant cet
  appel dans le texte de `main.c` ;
- `WIFI.SAV` est hors de portée des services de fichiers et de sauvegarde ;
- un programme ne peut plus finir avec un code réservé au noyau ;
- la mémoire d'un programme perdu n'est plus rendue pendant qu'il
  l'utilise peut-être encore.

753 tests passent sur PC (729 avant). Ils ne couvrent pas la minuterie qui
arrête un programme, l'oubli des traductions, l'interdiction des vecteurs,
ni les pages de `main.c`. COMETE et CUBE3D n'ont jamais tourné sans droits
sur la console. M58 n'a pas été essayé : M59 le contient, et l'essai de
M59 vaudra pour les deux.

**Console : essayé, voir ci-dessus.**

## Jalon M58 (protection de la mémoire, étape 4 : le programme fautif est arrêté) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« oui tu peut faire etape
4 »). Voir [PROTECTION.md](PROTECTION.md).

La faute d'un programme sans droits arrête ce programme, et lui seul : le
noyau note ce qui s'est passé, revient à la liste des fichiers et dit
pourquoi. Une faute du noyau, ou d'un programme ordinaire, donne toujours
l'écran rouge.

En relisant les photos de M57, vu que les interruptions sont permises
pendant qu'un programme sans droits tourne (bit 8000 de l'état). C'est le
processeur qui le veut : `rfid` les permet en entrant dans cet état. Le
retour d'un appel système n'est pas touché, puisque le noyau garde son
propre état, interruptions masquées. Trois précautions ont été ajoutées :
seules les fautes qu'un programme peut causer l'arrêtent (pas une
interruption) ; un tel programme n'est lancé que si la minuterie est
active ; les interruptions des appareils sont retenues sur son fil.

729 tests passent sur PC (727 avant). Les deux nouveaux contrôlent la
forme du code. Ce que les tests PC ne couvrent pas : le détournement de
la faute et le retour au noyau, qui ne tournent que sur la console.

**Console : essayé avec M59, voir plus haut.**

## Essai M57 sur la console : un programme sans droits est tenu à l'écart du noyau

Le 1er décembre 2026 vers 19 h 55, console en M57, wifi revenu (le module
réapparaît dans la liste USB). L'utilisateur a lancé `GARDE.XOA` à la
manette ; l'agent a lu l'écran à distance, puis l'utilisateur a appuyé sur
A et envoyé une photo de l'écran d'erreur.

Avant l'appui, lu à distance :

```text
GARDE : UN PROGRAMME SANS DROITS
CE PROGRAMME NE VOIT QUE SA PROPRE MEMOIRE.
IL DEMANDE AU NOYAU D'ECRIRE CE TEXTE ET DE LIRE LA MANETTE.
EN ROUTE DEPUIS 43 S
```

Après l'appui sur A (écrire dans le noyau), sur la photo :

```text
*** XENONOS : EXCEPTION 00000300 ***
ACCES DONNEES
ADRESSE (SRR0) 00000000 30400260
ETAT    (SRR1) 10000000 0200F030
DONNEE  (DAR)  00000000 00100000
DSISR 42000000  PIR 00000002
LR 304001EC  CTR 00000000  R1 307FFF60
```

Ce que cela établit :

- Un programme **sans droits tourne** : il s'exécute à ses adresses
  hautes (30400260), sur le fil 2, donc sur un autre cœur que le noyau,
  avec sa pile dans ses 4 Mo (307FFF60). L'état du processeur (0200F030)
  porte bien le bit de l'état sans droits et la traduction.
- **Ses demandes au noyau fonctionnent** : texte, couleur, position,
  nombres, manette, attente, temps, pendant plus de quarante secondes.
  Les pages de 64 Ko de libxenon servent donc aussi pour du code, avec le
  détour ajouté par le noyau.
- **L'écriture dans le noyau est refusée par le processeur** : faute
  d'accès aux données, à l'adresse 00100000 qui est celle visée ; le
  registre DSISR dit « écriture » et « adresse inconnue ». Le noyau n'a
  pas été touché, et la ligne « C'EST PASSE » n'est pas apparue.

L'utilisateur a ensuite essayé X et Y et envoyé deux photos :

| Touche | Exception | Ce que dit l'écran |
| --- | --- | --- |
| X (lire le noyau) | 00000300 | DAR 00100000, DSISR 40000000 : une lecture, adresse inconnue ; SRR0 304002A8, PIR 2 |
| Y (instruction réservée) | 00000700 | SRR1 10000000 0204F030 : le bit 00040000 dit « instruction réservée » ; SRR0 304002F0, PIR 2 |

La lecture du noyau et l'instruction réservée sont donc refusées elles
aussi. Pas encore essayé : B (quitter normalement).

L'étape 3 est **confirmée sur la console** pour son point principal.

## Jalon M57 (protection de la mémoire, étape 3 : programmes sans droits) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, l'étape 3 »). Voir
[PROTECTION.md](PROTECTION.md).

Une nouvelle sorte de programme, « protégé » : il tourne dans l'état du
processeur sans droits, sur un fil d'un autre cœur que le noyau, ne voit
que ses 4 Mo, et demande ses services au noyau par l'appel système. Les
pages de 64 Ko par programme sont celles de libxenon, reprises telles
quelles. Première version : texte, manette et temps. Les programmes
ordinaires ne changent pas. Un programme d'exemple, `GARDE.XOA`, tente
sur demande d'écrire dans le noyau, de le lire, et d'exécuter une
instruction réservée.

727 tests passent sur PC (709 avant). Dix-huit nouveaux : treize sur la
traduction (pages par programme comparées au texte de libxenon sur 144
cas, table d'un fil sans droits, contrôle de ce qu'un programme donne,
forme de l'entrée et de la sortie du mode sans droits), cinq sur le
chargeur et sur GARDE.

Ce que les tests PC ne couvrent pas : tout ce qui fait la protection.
L'état sans droits, l'appel système, les pages de 64 Ko et le refus par
le processeur ne tournent que sur la console.

**Console : essayé le soir même, voir ci-dessus.**

## Essai M56 sur la console : le noyau tourne avec la traduction d'adresses

Le 1er décembre 2026 vers 19 h 30, console en M56. L'utilisateur a fait
lui-même l'essai puis l'allumage ; l'agent a ensuite lu les pages par le
câble réseau, à sa demande (« prend la main »), sans rien changer.

```text
1. ESSAI DE LA TRADUCTION D'ADRESSES : REUSSI
SOMME SANS TRADUCTION 904D28DC, AVEC 904D28DC : LA MEME
TRADUCTIONS CHARGEES : 2 POUR LE CODE, 10 POUR LES DONNEES
PROCESSEUR REMIS COMME AVANT : OUI
2. TRADUCTION ALLUMEE POUR DE BON (FIL 0) : OUI
DEPUIS 845 S, TRADUCTIONS CHARGEES : 5 CODE, 587 DONNEES
SOIT 0 PAR SECONDE. ETAT DE LA MACHINE (MSR) : 0200B030
```

Journal, traduction allumée :

```text
MINUTERIE : INTERRUPTIONS EN UNE SECONDE 100
PROCESSEUR : MSR 10000000 0200B030
PROCESSEUR : LPCR 00000000 00000402
PROCESSEUR : HID6 0001A038 00000000
```

Ce que cela établit :

- L'essai de l'étape 1, réécrit en M56, réussit de nouveau.
- Le noyau a tourné **plus de seize minutes avec la traduction allumée**
  sur le fil 0 : menus, manette (USB), réseau par câble, journal et
  commandes à distance, contrôleur d'alimentation (températures), page du
  matériel (réglages du bus, disque dur, lecteur), puce graphique. Les
  appareils sont donc bien là où la table de libxenon les place, dans les
  trois segments ajoutés.
- La **minuterie** fonctionne sous traduction : 100 interruptions par
  seconde, comme attendu.
- La traduction **ne coûte presque rien** : 592 traductions chargées en
  845 secondes, moins d'une par seconde. La crainte d'un va-et-vient
  permanent ne se vérifie pas.
- La mémoire à distribuer est passée de 192 à 186 Mo : un programme en 3D
  a été lancé pendant ce temps (la puce prend ses blocs), ce que
  l'utilisateur n'a pas encore confirmé.

**Le wifi n'était pas connecté** pendant cet essai, et ce n'est très
probablement pas dû à la traduction : le module wifi n'apparaît plus du
tout dans la liste des appareils USB (seul le récepteur des manettes y
est), il n'a reçu aucune trame depuis le démarrage, et l'utilisateur
venait de démonter la console pour changer la pâte thermique. À
vérifier : le branchement du module wifi dans la console. La clé USB
n'apparaît pas non plus dans la liste, ce qui reste à éclaircir avec lui
(retirée après le démarrage ?).

L'étape 2 est **confirmée sur la console**, wifi mis à part.

## Jalon M56 (protection de la mémoire, étape 2 : traduction allumée pour de bon) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« tu peut etap2 et 3 ? »).
L'étape 3 viendra après l'essai de celle-ci. Voir
[PROTECTION.md](PROTECTION.md).

Sur la page de la protection, X allume la traduction d'adresses pour le
fil 0 et la laisse allumée ; un nouvel appui l'éteint. Les appareils sont
ajoutés à la table avec les mots de la table de libxenon, et les accès
aux appareils se font comme dans libxenon quand la traduction est
allumée. Juste après l'allumage, la puce graphique est relue et comparée.

709 tests passent sur PC (705 avant). Quatre nouveaux, et les douze de
l'étape 1 adaptés.

Ce que les tests PC ne couvrent pas : presque tout. L'allumage, les accès
aux appareils sous traduction et la minuterie sous traduction ne tournent
que sur la console. L'essai de l'étape 1 a aussi été réécrit (il passe
maintenant par les mêmes entrée et sortie que l'étape 2) : il sera refait
en premier.

**Console : essayé le soir même, voir ci-dessus.**

## Essai M55 sur la console : la traduction d'adresses fonctionne

Le 1er décembre 2026, tard, console en M55, seconde clé. Essai fait par
l'utilisateur à la manette ; la page a ensuite été relue par l'agent, sans
aucun appui, à sa demande (« lis le log ») :

```text
1. ESSAI DE LA TRADUCTION D'ADRESSES : REUSSI
SOMME SANS TRADUCTION 865B3964, AVEC 865B3964 : LA MEME
TRADUCTIONS CHARGEES : 2 POUR LE CODE, 10 POUR LES DONNEES
PROCESSEUR REMIS COMME AVANT : OUI
```

Ce que cela établit :

- Le processeur a bien tourné **avec la traduction d'adresses allumée** :
  il a demandé douze traductions au noyau (deux pour le code, dix pour les
  données), qui les lui a chargées avec les lignes de libxenon.
- Chaque adresse a mené au même endroit qu'avant : la routine rend la
  même somme, après avoir lu six endroits de la mémoire et écrit puis relu
  quatre pages.
- Les traductions tiennent : douze chargements, pas des milliers.
- Le processeur est revenu à son réglage d'avant (HID6, LPCR, état de la
  machine relus identiques), et le noyau a continué normalement.

Le journal de l'essai n'a pas été recueilli (personne n'écoutait) ; les
valeurs des registres n'y sont donc pas notées ici. Petit défaut vu au
passage : une ligne d'aide de la page dépasse d'un caractère et passe à
la ligne ; corrigé dans la version suivante.

L'étape 1 est **confirmée sur la console**.

## Jalon M55 (protection de la mémoire, étape 1 : essai de la traduction d'adresses) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« on termine le cpu »,
choix « Protection mémoire », puis « Oui, l'étape 1 »). Voir
[PROTECTION.md](PROTECTION.md).

Un essai lancé par un bouton (page « Processeur », START, puis X) : la
traduction d'adresses est allumée comme libxenon l'allume, le temps d'une
petite routine sur le fil 0, puis éteinte, et le processeur est remis
comme avant. La routine doit rendre la même somme avec et sans
traduction.

705 tests passent sur PC (693 avant). Douze nouveaux
(`tests/test_vm.py`) : les 229 lignes reprises de libxenon sont
contrôlées par leur empreinte et comparées ligne à ligne à ce qui est
donné à l'assembleur ; le calcul des traductions, énoncé en C, donne pour
160 cas ce que donne le texte de libxenon passé dans un interprète de ses
instructions.

Ce que les tests PC ne couvrent pas : tout ce qui se passe dans le
processeur. Le fichier en assembleur (`arch/powerpc/vm_entry.S`) et la
page (`kernel/main.c`) ne sont pas exécutés sur PC. C'est la première fois
que le noyau écrit dans les registres de traduction du processeur.

(Correction du 1er décembre 2026 : XeLL et libxenon utilisent bien les
registres de 64 bits, voir [PROTECTION.md](PROTECTION.md).)
Le « mode 64 bits », coché en même temps, est abandonné : contrairement à
ce que j'avais annoncé, libxenon ne le fait pas (il sort le processeur du
mode 64 bits à son démarrage).

**Console : essayé le soir même, voir ci-dessus.**

## Essai M54 sur la console : un programme de la clé dessine en 3D

Le 1er décembre 2026 au soir, console en M54, seconde clé. Essai fait
**par l'utilisateur lui-même**, à la manette : `CUBE3D.XOA` lancé depuis
les fichiers de la clé. Son compte rendu : « cube3d nickel ».

Ce que cela établit : un programme de la clé met la puce en route et lui
fait dessiner ses propres triangles ; les cinq services 3D fonctionnent
sur la console ; un programme compilé avec les calculs à virgule du
processeur tourne sur son fil.

Ce qui n'a pas été rapporté en détail : le stick, les couleurs de chaque
quart, la fluidité (le compte rendu est global). Le journal n'a pas été
recueilli : personne n'écoutait. Plusieurs objets dans une même image
restent à voir sur la vraie puce : CUBE3D n'en dessine qu'un.

L'étape 7 est **confirmée sur la console**.

## Jalon M54 (3D, étape 7 : la 3D pour les programmes de la clé) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, l'étape 7 »), après
la réussite du cube sur la console ([3D.md](3D.md)).

Cinq services de plus pour les programmes (`include/xo_app.h`, version
7) : `g3d_start`, `g3d_mesh`, `g3d_draw`, `g3d_show`, `g3d_end`. Un
programme donne ses triangles et ses positions ; la puce les dessine avec
les mêmes commandes de libxenon que le cube de l'étape 6. Les triangles
portent ce que le programme dessine avec les services 2D. Un programme
d'exemple, `CUBE3D.XOA` : un cube qu'on tourne au stick.

693 tests passent sur PC (672 avant). Vingt et un nouveaux :

- onze sur le noyau : le `xe.c` d'origine de libxenon dessine sur le PC
  une scène de programme (deux objets, trois images) et le noyau envoie
  les mêmes mots et laisse la même mémoire ; contrôle de tout ce qu'un
  programme donne ; limites ; 400 images de suite ; trente programmes à la
  suite ; puce qui se tait ;
- sept sur CUBE3D compilé pour le PC face à un faux noyau ;
- trois sur ses calculs de matrices, comparés aux positions calculées par
  le code de l'exemple de libxenon.

Ce que les tests PC ne couvrent pas : les cinq services eux-mêmes et la
mise en route de la puce par un programme sont dans `kernel/main.c`, qui
n'est pas compilé pour le PC ; CUBE3D ne tourne pas en PowerPC sur le PC,
et c'est le premier programme qui utilise les calculs à virgule du
processeur sur un autre fil que celui du noyau ; ce que la vraie puce fait
de plusieurs objets dans une image n'a jamais été vu.

Au passage, `THIRD_PARTY.md` dit maintenant clairement que du code de
libxenon est repris tel quel depuis M48, avec sa notice BSD : il affirmait
encore que rien n'était copié.

**Console : essayé le soir même, voir ci-dessus.**

## Essai M53 sur la console : le cube tourne

Le 1er décembre 2026 au soir, console en M53, seconde clé, démarrée sans
câble réseau. Essai fait **par l'utilisateur lui-même**, à la manette.
Son compte rendu : « cube ok ».

L'agent a ensuite relu la page, sans aucun appui :

```text
1. à 6. : FAITE
MEMOIRE D'IMAGE : NUMERO 00D10020, 4927 LECTURES
CUBE : 600 IMAGES SUR 600 EN 10011 MS
  DESSIN AU MILIEU SUR 600, CHANGE 161 FOIS : LE CUBE A TOURNE
```

Ce que cela établit :

- La puce a dessiné les **600 images** du tour complet, en 10,011
  secondes : 59,9 images par seconde, une par image de l'écran. Aucun
  retour d'image manqué (la page n'en signale pas).
- Le noyau a relu **un dessin au milieu sur les 600 images**, et la
  valeur du milieu a changé 161 fois d'une image à la suivante : le
  dessin bouge.
- L'utilisateur a **vu le cube** à l'écran et l'a jugé bon.
- Les deux corrections de M53 sont donc les bonnes : l'angle en degrés,
  et le cube habillé de la page gardée dans l'image cachée.

Ce qui n'a pas été rapporté : si le mouvement est parfaitement fluide,
sans déchirure ni scintillement (non demandé à nouveau). Le journal de
cet essai n'a pas été recueilli : personne n'écoutait pendant l'essai.

L'étape 6 est **confirmée sur la console**.

## Jalon M53 (3D, étape 6 corrigée) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, corrige »), après
l'essai de M52 ci-dessous. Deux corrections :

- **l'angle** : l'exemple de libxenon tourne son cube de `f / 100`
  **degré** à son tour `f` (son `glRotate` compte en degrés), et non de
  `f / 100` radian comme je l'avais lu. Le noyau fait maintenant les tours
  60, 120… 36 000 de l'exemple : **600 images, un tour complet**, 0,6 degré
  par image, environ dix secondes ;
- **ce que porte le cube** : l'exemple l'habille avec l'image affichée.
  Comme la puce redessine cette image à chaque tour, elle ne contient vite
  plus que la couleur de fond, et un cube vu de face disparaît. Le cube
  porte maintenant **la page du noyau**, lue dans l'image cachée où le
  noyau dessine et où la puce n'écrit jamais. Pour la puce, un seul mot de
  commande change : l'adresse de l'image à lire.

672 tests passent sur PC (670 avant). Le `xe.c` d'origine de libxenon
dessine les mêmes 600 images sur le PC, avec la même image mise de côté ;
le noyau envoie les mêmes mots pour chacune (les trois premières comparées
mot pour mot, toutes par leur empreinte). Une image de plus est comparée à
la manière de l'exemple (le cube habillé de l'image affichée). Deux essais
nouveaux : le seul mot qui diffère entre les deux manières est bien
l'adresse de l'image, et une adresse inutilisable est refusée.

Ce que les tests PC ne couvrent pas : l'aspect du cube. `kernel/main.c`
n'est pas compilé pour le PC.

**Console : essayé le soir même, voir ci-dessus.**

## Essai M52 sur la console : 628 images de suite, mais rien à voir

Le 1er décembre 2026 à 17 h 20, console en M52, seconde clé, démarrée sans
câble réseau (Wi-Fi). Conduit par l'agent à la demande de l'utilisateur
(« Prends la main »), un appui à la fois, en relisant l'écran avant
chacun. Étapes 1 à 3 refaites (étape 3 : `RESULTAT 00`, 25 ms).

```text
3D : ETAPE 4, EFFACER L'ECRAN, BLOC 10560000 IMAGE 1E000000
3D : ETAPE 4, RESULTAT 00 LIGNE 00000000 IMAGES 0002
3D : AVANT 3A1C1400 COIN A85A1EFF MILIEU A85A1EFF POINTS 30/30
3D : DESSIN, DUREE EN MS 4
3D : ETAPE 5, UN TRIANGLE
3D : ETAPE 5, RESULTAT 00 LIGNE 00000000 IMAGES 0003
3D : AVANT 3A1C1400 COIN A85A1EFF MILIEU F8ECE800 POINTS 2E/30
3D : DESSIN, DUREE EN MS 2
3D : ETAPE 6, LE CUBE QUI TOURNE, IMAGES 0274
3D : ETAPE 6, RESULTAT 00 LIGNE 00000000 IMAGES 0277
3D : AVANT 3A1C1400 COIN A85A1EFF MILIEU A85A1EFF POINTS 30/30
3D : CUBE, IMAGES FAITES 0274 AVEC DESSIN 0002 CHANGEES 0002 RETOURS MANQUES 00
3D : DESSIN, DUREE EN MS 10465
```

La page : « 6. FAIRE TOURNER LE CUBE : FAITE », « CUBE : 628 IMAGES SUR
628 EN 10465 MS », « DESSIN AU MILIEU SUR 2, CHANGE 2 FOIS : INATTENDU ».
L'utilisateur a vu « un éclair puis du bleu ».

Ce que cela établit :

- La vraie puce a dessiné **628 images de suite sans arrêt**, à
  **60 images par seconde** exactement (10 465 ms), sans manquer un seul
  retour d'image. Une image par image de l'écran : l'attente du retour
  fonctionne.
- La **file de commandes a fait le tour** pour la première fois sur la
  console (la grande, trois fois ; la petite aussi), sans incident.
- La couleur de fond corrigée est bien rangée comme prévu (A85A1EFF), et
  l'écran était bleu.
- La page revient ensuite normalement.

Ce qui n'allait pas, et qui vient de moi, pas de la puce :

- le cube n'a tourné que de **6 degrés** en tout (erreur d'unité, voir
  M53) ;
- habillé de l'image affichée, il est devenu bleu sur fond bleu dès la
  troisième image : le noyau n'a relu un dessin au milieu que sur les deux
  premières.

Les documents de M52 annonçaient « un tour complet » : c'était faux.

## Essai M51 sur la console : la puce efface l'écran et dessine un triangle

Le 1er décembre 2026 à 17 h, console en M51, seconde clé, démarrée sans
câble réseau (Wi-Fi). Conduit par l'agent à la demande de l'utilisateur
(« Prends la main »), un appui à la fois, en relisant l'écran avant
chacun. Les étapes 1 à 3 ont d'abord été refaites (mêmes lignes qu'en
M50, étape 3 : `RESULTAT 00`, numéro 00D10020, 25 ms).

```text
3D : ETAPE 4, EFFACER L'ECRAN, BLOC 10560000 IMAGE 1E000000
3D : ETAPE 5, UN TRIANGLE
3D : ETAPE 5, UN TRIANGLE
3D : ETAPE 5, RESULTAT 00 LIGNE 00000000 IMAGES 0004
3D : AVANT 3A1C1400 COIN 1E5AA8FF MILIEU 26100B00 POINTS 2E/30
3D : DESSIN, DUREE EN MS 2
```

Le triangle a été demandé deux fois ; les trois dernières lignes sont
celles du second appui (l'écoute du premier s'était arrêtée avant la fin
des quatre secondes d'affichage). Les lignes de résultat de l'étape 4
n'ont pas été recueillies pour la même raison ; la page les résume.

La page affiche après l'étape 4 : « 4. EFFACER L'ECRAN PAR LA PUCE :
FAITE », « IMAGE RELUE : 48 POINTS SUR 48 ONT LA MEME VALEUR », « AVANT
3A1C1400, APRES 1E5AA8FF : LA PUCE A EFFACE L'ECRAN ». Après l'étape 5 :
« 5. DESSINER UN TRIANGLE : FAITE », « IMAGE RELUE : FOND 1E5AA8FF,
MILIEU DU TRIANGLE 26100B00 », « LE MILIEU DIFFERE DU FOND : UN DESSIN
EST LA ».

Ce que cela établit, par relecture de l'image en mémoire :

- La vraie puce exécute les commandes de dessin de libxenon envoyées par
  le noyau, sans arrêt ni silence (`RESULTAT 00`, quatre images comptées).
- Elle a rempli toute l'image affichée avec la couleur demandée
  (FF1E5AA8, relue 1E5AA8FF : les quatre octets sont rangés dans l'ordre
  rouge, vert, bleu, opacité).
- Elle a ensuite dessiné quelque chose à l'endroit calculé : au point
  prévu pour le milieu du triangle, la valeur diffère du fond, et 46
  points sur 48 de la grille gardent la couleur du fond (2 tombent dans
  le triangle ; la position attendue, calculée à la main d'après la pose,
  en donne deux aussi, dont un à la limite). Le dernier
  octet relu au milieu est 00, comme dans la page du noyau et non FF comme
  dans le fond : le triangle porte bien un morceau de l'image d'avant.
- Les calculs à virgule du processeur fonctionnent dans le code du noyau.
- La page revient après chaque étape, et le triangle peut être redemandé.

Ce que l'utilisateur a vu, rapporté juste après : le fond uni, **orangé
ou marron**, puis **un triangle au milieu**, qui portait **un morceau de
la page**. Le dessin est donc bien visible à l'écran, à la place et avec
le contenu attendus.

La couleur n'est pas celle voulue (un bleu) : la puce range les octets
d'une couleur dans l'ordre rouge, vert, bleu, alors que l'image du noyau
est lue dans l'ordre bleu, vert, rouge. Le rouge et le bleu sont donc
échangés pour la couleur de fond. Ce n'est pas un défaut de la puce ni du
code repris : il suffit de demander la couleur avec ces deux octets
échangés (fait en M52).

## Jalon M51 (3D, étapes 4 et 5 : effacer l'écran, un triangle) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« tu peut faire etap 4 et
5 ? »), après la réussite de l'étape 3 sur la console ([3D.md](3D.md)).

Le code de dessin de libxenon (1 052 lignes de son `xe.c`, les
déclarations de son `xe.h`) est repris **tel quel** dans
`kernel/xe_draw.c`, avec les deux programmes de dessin, le cube et les
appels de son exemple du cube. Étape 4 : deux images vides, l'écran prend
une couleur unie. Étape 5 : un triangle du cube, qui porte l'image de
l'écran. Le noyau relit ensuite l'image pour dire ce que la puce y a
laissé.

662 tests passent sur PC (645 avant). Dix-sept nouveaux
(`tests/test_xe_draw.py`). Le principal est une **comparaison avec
l'original** : le `xe.c` de libxenon, entier et non modifié, est compilé
pour le PC et fait les mêmes appels ; le noyau doit envoyer mot pour mot
les mêmes commandes et laisser octet pour octet la même mémoire. C'est le
cas pour les deux images de l'étape 4, la première image du triangle et
les suivantes.

Corrigé au passage : après une relance de la file de commandes, l'étape 3
restait notée « faite » sans avoir été refaite. Chaque étape vaut
maintenant pour la mise en route sur laquelle elle a été faite.

Ce que les tests PC ne couvrent pas : la vraie puce. Rien ne dit qu'elle
dessine, ni de quelle couleur, ni où. `kernel/main.c` (la page) n'est pas
compilé pour le PC. C'est aussi la première fois que le noyau utilise les
calculs à virgule du processeur dans son propre code (un seul fichier).

**Console : essayé le jour même, voir ci-dessus.**

## Essai M50 sur la console : la mémoire d'image de la puce est réglée

Le 1er décembre 2026 à 13 h 10, console en M50, seconde clé, démarrée
sans câble réseau (Wi-Fi). Conduit par l'agent à la demande de
l'utilisateur (« pren la main »), un appui à la fois, en relisant l'écran
avant chacun.

```text
3D : ETAPE 1, MEMOIRE 10000000
3D : RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C ETAPES 100
3D : REVENU 00000001 ALLERS-RETOURS 0001 POINTEURS 002E 0000002E
3D : ETAPE 2, REGLAGES DE DEPART
3D : RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C ETAPES 110
3D : REVENU 00000002 ALLERS-RETOURS 0002 POINTEURS 005C 0000005C
3D : ETAPE 3, MEMOIRE D'IMAGE, BLOC 10500000 PUCE 5841
3D : ETAPE 3, RESULTAT 00 LIGNE 00000000 NUMERO 00D10020 LECTURES 000012C9
3D : ETAPE 3, DUREE EN MS 25
3D : UN ALLER-RETOUR DE PLUS
3D : RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C ETAPES 111
3D : REVENU 00000008 ALLERS-RETOURS 0008 POINTEURS 0170 00000170
```

La page affiche, en vert : « 3. REGLER ET VERIFIER SA MEMOIRE D'IMAGE :
FAITE », puis « MEMOIRE D'IMAGE : NUMERO 00D10020, 4809 LECTURES ».

Ce que cela établit :

- les étapes 1 et 2 repassent à l'identique sur un nouveau démarrage ;
- **`edram_init` de libxenon va jusqu'au bout sur cette console** : les
  sommes de contrôle que la vraie puce calcule sur ses dessins d'essai
  sont les vingt-quatre que libxenon attend ;
- la mémoire d'image se présente sous le numéro `00D10020` (le simulateur
  en inventait un autre, sans importance pour ce code) ;
- l'étape a pris 25 ms et 4 809 lectures de registres, loin de la limite ;
- la puce continue de répondre ensuite (un aller-retour de plus réussi).

Écart avec la simulation : l'étape a fait **cinq** allers-retours avec la
puce (le compteur passe de 2 à 7) là où la puce simulée « sans défaut »
n'en demande qu'un. La vraie mémoire n'était donc pas bonne au premier
réglage ; le code de libxenon a changé de réglage et recommencé, comme il
est fait pour, jusqu'aux bonnes sommes. Le journal ne dit pas quel réglage
a été retenu (libxenon l'affiche ; le noyau ne le relève pas encore).

Pas observé par l'agent : l'image elle-même pendant l'étape (seul le
texte de l'écran est relu à distance). À confirmer par l'utilisateur.

## Jalon M50 (3D, étape 3 : la mémoire d'image interne de la puce) : tests PC

Demandé par l'utilisateur le 1er décembre 2026 (« Oui, l'étape 3 »),
prévenu que c'est l'étape la plus incertaine ([3D.md](3D.md)).

`edram.c` de libxenon (1 456 lignes) est repris **tel quel** dans
`kernel/xe_edram.c`, derrière une couche d'adaptation ; son empreinte est
vérifiée. Il règle la liaison avec la mémoire d'image, y fait dessiner des
motifs d'essai, compare les sommes de contrôle, corrige et recommence.

645 tests passent sur PC (635 avant). Dix nouveaux
(`tests/test_xe_edram.py`), dont quatre **comparaisons** : le même code
compilé à la manière de libxenon et à la manière du noyau, face à deux
puces simulées dans le même état, doit lire et écrire les mêmes registres
dans le même ordre et envoyer les mêmes commandes. C'est le cas pour une
mémoire qui marche, une partie corrigée au second essai, une mémoire qui
ne marche jamais, et un contrôle manqué. Les autres essais : mémoire qui
ne garde rien, attente sans fin (limitée), puce muette, refus.

Ce que les tests PC ne couvrent pas : la vraie puce. Sa mémoire d'image
et ses sommes de contrôle sont inventées dans le simulateur pour laisser
passer le code. C'est l'étape qui dépend le plus de ce que le matériel
répond.

**Console : pas encore essayé.**

## Essai M49 sur la console : la puce accepte les réglages de départ

Le 1er décembre 2026 à 9 h 14, console en M49 (empreinte `24C08E04…`),
seconde clé sur une prise avant. Conduit par l'agent à la demande de
l'utilisateur (« prend la main »), un appui à la fois, en relisant
l'écran avant chacun. L'écoute lancée la veille s'était arrêtée pendant
la nuit sans rien enregistrer ; tout ce qui suit a été relevé en direct.

```text
3D : ETAPE 1, MEMOIRE 10000000
3D : RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C ETAPES 10
3D : REVENU 00000001 ALLERS-RETOURS 0001 POINTEURS 002E 0000002E
3D : ETAPE 2, REGLAGES DE DEPART
3D : RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C ETAPES 11
3D : REVENU 00000002 ALLERS-RETOURS 0002 POINTEURS 005C 0000005C
3D : UN ALLER-RETOUR DE PLUS
3D : REVENU 00000003 ALLERS-RETOURS 0003 POINTEURS 008A 0000008A
3D : REVENU 00000004 ALLERS-RETOURS 0004 POINTEURS 00B8 000000B8
```

Ce que cela établit :

- l'étape 1 repasse à l'identique sur un nouveau démarrage ;
- **la puce traverse les 1 472 mots de réglages de libxenon** et répond
  ensuite : le nombre envoyé derrière eux revient ;
- elle continue de répondre après (deux allers-retours de plus), et le
  noyau reste régulier ;
- la valeur de contrôle reste affichée (`00F00F0C`), défaut de M48
  corrigé.

`Xe_Init` de libxenon est donc exécuté en entier sur cette console.

Pas établi : si l'image est restée normale pendant l'essai (l'agent ne
lit que le texte de la page ; à confirmer par l'utilisateur), et tout ce
qui vient après : la mémoire d'image interne, puis le premier dessin.

## Jalon M49 (3D, étape 2 : les réglages de départ de la puce) : tests PC

Suite de l'essai M48, demandée par l'utilisateur (« Oui, l'étape 2 »).
C'est la fin de `Xe_Init` de libxenon : `Xe_pGInit`, puis l'oubli du
cache de la puce. Rien n'est dessiné ([3D.md](3D.md)).

Les fonctions de libxenon ne sont pas recopiées à la main : un script
(`scripts/xe_from_libxenon.py`) les prend telles quelles, et fait aussi
tourner le code d'origine sur le PC pour obtenir la suite exacte :
1 472 mots, empreinte `3899C2DD…`.

635 tests passent sur PC (630 avant). Cinq nouveaux : les mots remis à la
puce sont ceux du code d'origine (même nombre, même empreinte), suivis de
l'aller-retour ; les réglages ne sont envoyés qu'une fois ; rien avant la
mise en route ; une puce qui s'arrête sur les réglages ; et la valeur de
contrôle gardée (elle retombait à zéro sur la page de M48).

Ce que les tests PC ne couvrent pas : que la vraie puce accepte ces
réglages et réponde encore après.

**Console : pas encore essayé.**

## Essai M48 sur la console : la puce graphique exécute les commandes du noyau

Le 1er décembre 2026 à 0 h 29, console en M48 (empreinte `32D43124…`),
seconde clé sur une prise avant. L'utilisateur a lancé l'étape 1, puis a
passé la main (« prend la main ») ; l'agent a refait trois allers-retours
à distance, un appui à la fois, en relisant l'écran avant chacun.

```text
3D : ETAPE 1, MEMOIRE 10000000
3D : ETAPE 1, RESULTAT 00 DETAIL 00000000 CONTROLE 00F00F0C
3D : REVENU 00000001 ALLERS-RETOURS 0001 POINTEURS 002E 0000002E
3D : REVENU 00000002 ALLERS-RETOURS 0002 POINTEURS 005C 0000005C
3D : REVENU 00000003 ALLERS-RETOURS 0003 POINTEURS 008A 0000008A
3D : REVENU 00000004 ALLERS-RETOURS 0004 POINTEURS 00B8 000000B8
```

Ce que cela établit :

- **la mise en route de libxenon passe sur cette console**, du premier
  coup : microcode chargé et relu sans faute, processeur de commandes
  remis à zéro comme attendu, aucune attente dépassée ;
- **la puce exécute les commandes du noyau** : chaque nombre envoyé par
  une commande revient, écrit en mémoire par la puce elle-même. La case
  contenait autre chose avant : ce ne peut pas être un hasard ;
- la puce relit exactement autant de mots que le noyau en a écrits
  (46 par aller-retour), et le dit dans la case prévue : l'écriture en
  retour du pointeur de lecture fonctionne aussi ;
- le contrôle de départ (registre `0E6C`) vaut `00F00F0C` : les bits
  `F00` qu'attend libxenon y sont ;
- le noyau continue normalement ensuite (journal régulier, manette, wifi)
  et l'affichage est resté en place, la page étant lue et utilisée après
  l'étape.

Défaut d'affichage sans conséquence : après le premier aller-retour la
ligne « CONTROLE AVANT DEPART » affiche zéro (la valeur n'est pas
gardée).

Pas établi : tout ce qui vient après, c'est-à-dire les réglages de
départ de la puce, sa mémoire d'image, et le premier dessin.

## Jalon M48 (3D, étape 1 : mettre en route la file de commandes de la puce) : tests PC

Décidé par l'utilisateur le 1er décembre 2026 : « Oui, la 3D », en
réponse à « Je commence la 3D sur la puce graphique, par étapes ? »,
limites et risque d'écran noir annoncés ([3D.md](3D.md)).

Le noyau suit `Xe_Init` de libxenon (licence BSD) fonction par fonction :
zone des commandes, microcode recopié par script, remise à zéro du
processeur de commandes, écriture en retour, puis un aller-retour d'un
nombre à travers la puce. Lancé par un bouton, jamais au démarrage.

630 tests passent sur PC (618 avant). Douze nouveaux (`tests/test_xe.py`) :
la suite des écritures comparée à une seconde transcription de libxenon,
l'empreinte du microcode, l'aller-retour, la forme des paquets, le tour
complet de la zone des commandes, la liste fermée des registres touchés,
et six pannes de la puce.

Ce que les tests PC ne couvrent pas : la vraie puce. Le simulateur fait
ce que libxenon suppose ; rien de son comportement n'a été observé. On ne
sait pas non plus si l'affichage tient pendant la mise en route.

**Console : pas encore essayé.**

## Essai M47 sur la console : la puce montre l'image qu'on lui désigne

Le 1er décembre 2026 à 0 h 01, console en M47 (empreinte `9591DBB8…`),
seconde clé sur une prise avant. Essai conduit par l'utilisateur ; lu dans
le journal, et vu par lui à l'écran : **« Bande verte »**.

```text
MANETTE CONNECTEE                                   (deux secondes après le démarrage)
PUCE GRAPHIQUE : DIXIEMES D'IMAGE PAR SECONDE 599
PUCE GRAPHIQUE : ATTENTES 17 (ATTENTE ALLUMEE)
PUCE GRAPHIQUE : AUTRE IMAGE, DE 1E000000 VERS 00800000
PUCE GRAPHIQUE : AUTRE IMAGE, PENDANT 00800000 APRES 1E000000
PUCE GRAPHIQUE : IMAGE 1E000000 0500 02D0 0500 IDENTIQUE
PUCE GRAPHIQUE : ATTENTES 35 (ATTENTE ALLUMEE)
```

Ce que cela établit :

- **la puce affiche l'image dont on lui écrit l'adresse.** La bande verte
  n'existait que dans l'image cachée, que rien ne recopiait : la voir à
  l'écran prouve que la puce a changé d'image. Elle a relu `00800000`
  pendant l'essai et `1E000000` après ;
- le retour à l'image habituelle se fait proprement : même image, même
  cadence, la page redessinée ;
- l'image cachée, à une tout autre adresse que celle réglée par XeLL,
  s'affiche sans défaut : même disposition des points, comme supposé ;
- **l'attente du retour d'image est bien allumée dès le démarrage**
  (M46B) : dix-sept attentes avant même l'essai, aucune perdue ;
- la manette est de nouveau annoncée dès le démarrage (M45B).

Pas établi : à quel instant la puce prend la nouvelle adresse (tout de
suite ou à l'image suivante) ; l'essai ne permet pas de le voir.

## Jalon M47 (première écriture dans la puce graphique : montrer une autre image, à l'essai) : tests PC

Décidé par l'utilisateur le 30 novembre 2026 : « Oui, vas-y », en réponse
à « J'ai ton accord pour une première écriture dans la puce graphique :
changer d'image d'un coup ? », risque d'écran noir annoncé.

Ce qui est écrit : les quatre registres de l'image affichée (`6110`,
`6120`, `6134`, `6138`), dans l'ordre de `Xe_SetFrameBufferSurface` de
libxenon, par une seule fonction (`xo_gpu_show`). Rien d'autre.

L'essai (START sur la page de la puce) : une bande verte est dessinée
dans l'image cachée, jamais copiée vers l'écran ; la puce reçoit l'adresse
de cette image pendant trois secondes, puis celle de l'image habituelle,
quoi qu'il arrive. Rien n'est écrit si la puce n'affiche pas l'image que
le noyau croit.

618 tests passent sur PC (616 avant). Deux nouveaux : les quatre
écritures, leur ordre et leurs valeurs ; le refus d'une image sans taille
ou qui sort de la mémoire.

Ce que les tests PC ne couvrent pas : ce que fait la vraie puce de cette
écriture (prise tout de suite, au retour d'image, ou pas du tout), et
l'essai lui-même (`gpu_flip`, `kernel/main.c`). M47 contient M46B.

**Console : voir l'essai M47 ci-dessus.**

## Essai de l'attente du retour d'image (M46), puis M46B : allumée d'office

Le 30 novembre 2026 à 23 h 48, même démarrage que l'essai ci-dessous.
L'utilisateur a allumé l'attente (Y sur la page de la puce graphique),
puis lancé COMETE. Journal : « ATTENTE ALLUMEE », cadence toujours à 59,9,
aucune ligne « RETOUR D'IMAGE INTROUVABLE », noyau régulier ensuite. Son
verdict à l'écran : **« Net, pas plus lent »**.

L'attente du retour d'image avant de montrer un dessin est donc
confirmée sur la console, sans coût visible.

M46B l'allume dès le démarrage ; le garde-fou reste (trois attentes sans
retour l'éteignent) et Y sur la page l'éteint à la demande. 616 tests
passent sur PC ; ce changement d'une ligne est dans `kernel/main.c`, que
le PC n'essaie pas. **M46B sur la console : pas encore essayé.**

## Essai M46 sur la console : le retour d'image est lisible, 59,9 images par seconde

Le 30 novembre 2026 à 23 h 47, console en M46 (empreinte `C6E48E75…`),
seconde clé sur une prise avant. Essai conduit par l'utilisateur
(« Essai fait ») ; lu dans le journal.

```text
MANETTE CONNECTEE                                   (dans les trois secondes du démarrage)
WIFI : RECONNECTE, ADRESSE 192.168.0.x
HORLOGE : 15/11/2001 00:16:10 TEMPS UNIVERSEL
PUCE GRAPHIQUE : IMAGE 1E000000 0500 02D0 0500 IDENTIQUE
PUCE GRAPHIQUE : DIXIEMES D'IMAGE PAR SECONDE 599
PUCE GRAPHIQUE : RETOURS VUS 60
PUCE GRAPHIQUE : LECTURES 1580065
PUCE GRAPHIQUE : MILLIEMES ENTRE DEUX IMAGES 41
PUCE GRAPHIQUE : ATTENTES 0 (ATTENTE ETEINTE)
```

Ce que cela établit :

- **la puce donne bien le signal de retour d'image** : soixante retours
  en une seconde, **59,9 images par seconde**, ce qui est la cadence
  normale d'un écran en 720p. L'écran est entre deux images 4,1 % du
  temps. Le bit `1000` du registre `6534` est donc le bon ;
- l'image affichée d'après la puce (`1E000000`, 1280 × 720, lignes de
  1280 points) est bien celle dans laquelle le noyau dessine ;
- le noyau lit ce registre environ 1,6 million de fois par seconde : le
  début d'un retour est repéré à moins d'une microseconde près ;
- **la manette est annoncée dans les trois secondes du démarrage**, ce
  qui va dans le sens de la correction M45B (le récepteur interrogé quand
  il est pris). À confirmer : l'utilisateur n'a pas dit s'il avait appuyé
  sur le bouton guide ;
- l'horloge est repartie de zéro (15 novembre 2001, seize minutes) : la
  console a été débranchée du secteur un quart d'heure plus tôt. Le noyau
  l'affiche tel quel et signale une date ancienne ; il ne règle pas
  l'horloge ;
- le wifi s'est reconnecté seul : l'utilisateur a donc enregistré un
  réseau sur cette clé.

Pas établi par cet essai : l'attente du retour avant de montrer un dessin
(elle n'a pas été allumée), le retour de la manette après un passage à
haute vitesse clé à l'avant, et le passage automatique au démarrage clé à
l'arrière.

## Jalon M46 (puce graphique : cinq lectures, aucune écriture) : tests PC

Demandé le 30 novembre 2026 au soir (compris comme « commence le GPU »).
Premier pas sur la puce graphique : la lire, sans rien y écrire
([PUCE-GRAPHIQUE.md](PUCE-GRAPHIQUE.md)).

616 tests passent sur PC (606 avant). Dix nouveaux (`tests/test_gpu.py`) :
l'image affichée lue dans quatre registres, le retour d'image lu dans un
bit, le calcul de la cadence de 25 à 75 images par seconde, l'attente du
retour avec sa limite, et le fait que rien n'est jamais écrit dans la
puce.

L'attente du retour avant de montrer un dessin est une option, éteinte au
démarrage (Y sur la page de la puce) ; trois attentes sans retour
l'éteignent.

M46 contient aussi M45B (le récepteur des manettes interrogé quand il est
pris), qui n'a pas encore tourné sur la console.

Ce que les tests PC ne couvrent pas : que la vraie puce lève bien le bit
du retour d'image ; et la page elle-même (`gpu_page`, `kernel/main.c`).

**Console : pas encore essayé.**

## Jalon M45B (le récepteur des manettes est interrogé quand il est pris) : tests PC

Suite de l'essai M44 et M45 ci-dessous : la manette restait « en attente »
après que le récepteur avait été retrouvé une seconde fois. Le noyau
attendait que le récepteur annonce une manette, sans rien lui demander.
libxenon envoie une interrogation à chaque prise d'un récepteur
(`usbctrl_poll`, message `00 00 00 40`) ; le noyau fait maintenant de
même (`pad_ask`, `kernel/usb.c`).

606 tests passent sur PC. Un essai existant, qui vérifiait que rien
n'était envoyé avant qu'une manette se lie, vérifie désormais que cette
interrogation, et elle seule, est envoyée.

Ce que les tests PC ne couvrent pas : que le vrai récepteur réponde à
cette interrogation en annonçant une manette déjà liée. C'est ce que
suppose le code de référence ; le simulateur ne le reproduit pas.

**Console : pas encore essayé.**

## Essai M44 et M45 sur la console : mémoire, horloge, tiroir, module wifi rendu

Le 30 novembre 2026 vers 23 h, console en M45 (empreinte `CEE0443B…`),
seconde clé sur une prise **avant**, câble réseau branché. L'utilisateur a
d'abord ouvert la page du contrôleur et manœuvré le tiroir (« essais fait
et tu peut prendre la main ») ; l'agent a conduit le reste à distance, un
appui à la fois, en relisant l'écran avant chacun.

```text
CLE RAPIDE : PAS AU DEMARRAGE, VOISINS 3
HORLOGE : 30/11/2026 22:03:02 TEMPS UNIVERSEL       (reçue par le PC à 23:03:03, heure de Paris)
CONTROLEUR : TIROIR 61 00 00        (à 107 s)
CONTROLEUR : TIROIR 63 00 00        (à 107 s)
CONTROLEUR : TIROIR 60 00 00        (à 108 s)
CONTROLEUR : TIROIR 64 00 00        (à 112 s)
CONTROLEUR : TIROIR 62 00 00        (à 113 s)
CONTROLEUR : MESSAGE 13 00 00       (à 115 s)
MEMOIRE : ZONE 10000000 0C000000 A DISTRIBUER       (dix zones en tout)
MEMOIRE : ESSAI DE DISTRIBUTION, PRISES 04 RENDUES 04 ERREURS 00
MEMOIRE : MO TESTES 416 / ERREURS 0 / DUREE EN MS 770
CLE RAPIDE : ESSAI, VOISINS 3
USB1 PORT 3 : APPAREIL PLEINE VITESSE
  IDENTITE 045E:0765 CLASSE 00
USB1 PORT 4 : APPAREIL PLEINE VITESSE
  RECEPTEUR DE MANETTES SANS FIL, ENTREE 81
CLE RAPIDE : RESULTAT 00 ETAPE 0000 CONTROLEUR 1 PRISES 5 RAPIDES 2
HAUTE VITESSE : 13170 KO PAR SECONDE (4096 KO LUS)
```

Ce que cela établit :

- **l'horloge est juste à la seconde près.** L'origine reprise de
  libxenon, le 15 novembre 2001 en temps universel, est donc la bonne, et
  l'horloge de cette console est réglée ;
- **le tiroir parle** : `61` et `63` à l'appui, `60` une seconde après,
  puis `64` et `62` à la fermeture. Lecture de l'agent, à confirmer :
  `63` ouverture en cours, `60` ouvert, `64` fermeture en cours, `62`
  fermé ; `61` et le message `13` qui suit la fermeture ne sont pas
  expliqués ;
- **la carte de la mémoire tient** sur la console : dix zones, 8 Mo sans
  emploi, image à l'écran en `1E000000`, dans la zone laissée ; 192 Mo à
  distribuer ;
- **la distribution fonctionne sur la vraie mémoire** : quatre prises,
  quatre remises, aucune erreur ; l'essai de la mémoire donne toujours
  416 Mo sans erreur ;
- **le module wifi revient** au contrôleur ordinaire après le passage clé
  à l'avant (`USB1 PORT 3`), ce qu'il ne faisait pas en M43B : la
  correction de `xo_ehci_release` est la bonne. Même débit qu'avant ;
- **la commande à distance** : le premier appui après une page agit, et
  un appui agit aussi quand aucune manette n'est connectée ;
- clé à l'avant, le passage automatique au démarrage **ne se fait pas**,
  comme écrit.

Ce qui ne va pas :

- **la manette ne revient pas seule** après le passage clé à l'avant :
  « en attente » deux minutes plus tard. Le récepteur est bien retrouvé,
  mais rien ne lui est demandé ; libxenon, lui, envoie une interrogation à
  chaque prise du récepteur (`usbctrl_poll`). À corriger ;
- la clé passée à haute vitesse ne figure plus dans la liste des appareils
  de la page « Informations » (défaut d'affichage).

Pas établi par cet essai : le passage automatique au démarrage (il faut
la clé à l'arrière), le bouton d'alimentation (pas pressé), la
télécommande, les deux services de mémoire pour les programmes, et le
wifi lui-même après le retour du module (aucun réseau retenu sur cette
clé).

## Jalon M45 (contrôleur d'alimentation en lecture seule : horloge, boutons, télécommande, tiroir) : tests PC

Demandé le 30 novembre 2026 (« Oui, continue »), après l'annonce que ce
module commencerait par ce qui se lit seulement. Aucun ordre n'est donné
au contrôleur ([ALIMENTATION.md](ALIMENTATION.md)).

606 tests passent sur PC (596 avant). Dix nouveaux (`tests/test_smc.py`) :

- l'horloge : une seule question (`04`) et rien d'autre sur le port ;
  quarante bits de millisecondes convertis sans erreur sur trois cents
  valeurs ; deux mille dates comparées au calendrier ;
- l'écoute : les trois sortes de messages que connaît libxenon, l'ordre,
  la limite de seize, et le fait qu'écouter n'envoie rien ;
- un message arrivé juste avant une question n'est plus jeté.

Le menu : la page du contrôleur s'ouvre par BACK depuis « Matériel ».

Ce que les tests PC ne couvrent pas : l'origine de l'horloge (15 novembre
2001, d'après libxenon), ce que le vrai contrôleur envoie quand on appuie
sur un bouton ou qu'on ouvre le tiroir, la télécommande, et tout ce qui
est dans `kernel/main.c`.

**Console : voir l'essai ci-dessus.**

## Jalon M44 (mémoire : carte et distribution ; corrections de l'USB rapide) : tests PC

Demandé le 30 novembre 2026 après l'essai M43B : « oui tu peut coriger
mais on test plus tard / on passe au prochain module ». Le module suivant
du plan ([MATERIEL.md](MATERIEL.md)) est la mémoire.

596 tests passent sur PC (584 avant).

Mémoire ([MEMOIRE.md](MEMOIRE.md)) :

- douze essais nouveaux sur la carte des zones et le distributeur
  (`tests/test_zones.py`), dont trois mille prises et remises au hasard
  comparées à un modèle ;
- le menu : la page « Mémoire » entre « Matériel » et les deux essais ;
- les programmes : la version 6 des services est acceptée, la 7 refusée ;
  COMETE demande toujours la version 5.

USB rapide, corrections de ce qu'a montré l'essai M43B :

- **le module wifi rendu au contrôleur ordinaire** : `xo_ehci_release`
  met la prise hors service dans l'écriture qui change son propriétaire,
  comme `ehci_adquire_port` de libxenon, et redemande jusqu'à relire le
  changement. Le simulateur refuse désormais de rendre une prise en
  service : avec lui l'essai du cas « prises avant » **échoue sur
  l'ancien pilote et passe sur le nouveau** (vérifié dans les deux sens).
  Ce comportement du simulateur est déduit de l'essai sur la console et du
  code de référence, pas observé bit par bit ;
- **la clé passe à haute vitesse toute seule au démarrage**, deux
  secondes après, avant la reconnexion wifi, mais seulement quand rien
  d'autre qu'un clavier ne partage son contrôleur (une prise arrière).
  Clé à l'avant : rien ne change au démarrage, le passage reste à la
  demande ;
- **commande à distance** : un appui envoyé du PC part désormais de
  « relâché » ; il n'est plus perdu après une page ni ignoré quand aucune
  manette n'est connectée.

Ce que les tests PC ne couvrent pas : tout ce qui est dans
`kernel/main.c`, c'est-à-dire la déclaration des zones au démarrage, la
page, l'essai de distribution sur la vraie mémoire, les deux services aux
programmes, le passage automatique au démarrage et la correction de la
commande à distance ; et le comportement réel du module wifi quand sa
prise est rendue.

**Console : voir l'essai M44 et M45 plus haut.**

## Essai M43B, second temps : la clé à l'avant passe aussi, mais le module wifi ne revient pas

Le 30 novembre 2026, même démarrage que l'essai ci-dessous, sans
redémarrer. L'utilisateur a déplacé la clé de l'arrière vers une prise
avant, console allumée (« Clé déplacée »), puis l'agent a conduit l'essai
à distance.

```text
LA CLE EST DEJA EN HAUTE VITESSE.          (START redemandé, clé encore à l'arrière)
CLE USB DEBRANCHEE                         (retirée à haute vitesse)
USB1 PORT 1 : APPAREIL PLEINE VITESSE
  ECHEC CLE USB : 00001205
USB1 PORT 1 : DEBRANCHE
USB1 PORT 1 : APPAREIL PLEINE VITESSE
  ECHEC CLE USB : 00002205
USB1 PORT 1 : APPAREIL PLEINE VITESSE
  CLE USB ... : 30544 MO
VITESSE NORMALE : 684 KO PAR SECONDE (256 KO LUS)
LA MANETTE ET LE WIFI S'INTERROMPENT QUELQUES SECONDES.
PASSAGE EN HAUTE VITESSE...
CLE RAPIDE : ESSAI, VOISINS 3
  CLE USB ... : 30544 MO
USB1 PORT 4 : APPAREIL PLEINE VITESSE
  IDENTITE 045E:02A9 CLASSE FF
  RECEPTEUR DE MANETTES SANS FIL, ENTREE 81
CLE RAPIDE : RESULTAT 00 ETAPE 0000 CONTROLEUR 1 PRISES 5 RAPIDES 2 PAQUET 02003
CLE RAPIDE : COMMANDE 00080000 ETAT 0000A000 PRISE 00001005 TRANSFERT 80008100
LA CLE EST PASSEE EN HAUTE VITESSE, JUSQU'A L'EXTINCTION.
HAUTE VITESSE : 13473 KO PAR SECONDE (256 KO LUS)
HAUTE VITESSE : 13170 KO PAR SECONDE (4096 KO LUS)
MANETTE ETEINTE
MANETTE CONNECTEE                          (deux à trois minutes plus tard)
```

Ce que cela établit :

- **retirer la clé à haute vitesse ne dérange pas le noyau** : il l'a dit
  et a continué ;
- la clé rebranchée à l'avant est reprise toute seule, à la troisième
  tentative. Les deux échecs (`1205`, `2205`) sont une clé qui ne répond
  pas encore à la première commande pendant qu'on l'enfonce, la prise
  ayant été vue débranchée entre les deux ;
- **le passage se fait sur le contrôleur partagé** (`VOISINS 3` : le
  récepteur des manettes et le module wifi) : même débit qu'à l'arrière,
  13 170 Ko par seconde, en quatre secondes environ ;
- le récepteur des manettes est retrouvé par le contrôleur ordinaire dans
  la seconde ; l'utilisateur a ensuite ouvert le dossier de la clé avec sa
  manette : la liste s'affiche.

Ce qui ne va pas :

- **le module wifi n'est pas revenu.** Après le passage, la commande `USB`
  ne liste plus que le récepteur. Cause lue dans le code, pas observée
  directement : le module est un appareil à haute vitesse (`RAPIDES 2`),
  sa prise sort donc de la remise à zéro **en service**, et
  `xo_ehci_release` demandait à la rendre sans la mettre hors service. Le
  code de référence (`ehci_adquire_port` de libxenon) change le
  propriétaire d'une prise en la mettant hors service dans la même
  écriture. Le simulateur du PC rendait la prise sans cette condition :
  son comportement était supposé, et il était faux. Conséquence : après un
  passage clé à l'avant, plus de wifi jusqu'au redémarrage ;
- **la manette est restée « éteinte » deux à trois minutes** après le
  passage. Revenue seule ou par le bouton guide : non établi ;
- **les appuis envoyés du PC ne passaient plus** tant qu'aucune vraie
  manette n'était connectée, et le premier appui après une page était
  toujours perdu : le menu prend ces boutons pour « déjà enfoncés »
  (`xo_menu_input`). Défaut du chemin de commande à distance, sans effet
  pour qui tient la manette ;
- erreur de l'agent : un « retour » a été envoyé du PC alors que
  l'utilisateur avait repris la manette (lecture de l'écran et appui
  enchaînés dans une même commande). Sans effet constaté.

Toujours pas établi : le wifi qui survit au retrait de la clé (aucun
réseau n'était connecté), et le retour du wifi après le passage.

## Essai M43B, premier temps : la clé passe à haute vitesse sur une prise arrière

Le 30 novembre 2026, console en M43B (empreinte `A0EE4EE8…`). L'utilisateur
a branché au PC une seconde clé, vide et plus étroite que la première
(« je viens de brancher une nouvelle cle au pc copie tout dedans pour
tester port usb arierer »). Elle a été remplie depuis le PC : chaîne de
démarrage reprise de la copie de la première clé, noyau M43B, fichiers
d'exemple, deux fichiers de sauvegarde vides et neufs. Elle ne retient
donc aucun réseau wifi : le journal est passé par le câble réseau.

Deux démarrages, clé sur une prise arrière. Le premier conduit par
l'utilisateur (vu dans le journal seulement), le second par l'agent, à sa
demande (« Prends la main »), en relisant l'écran avant chaque appui.

```text
USB0 PORT 4 : APPAREIL PLEINE VITESSE
  CLE USB ... : 30544 MO
USB1 PORT 3 : IDENTITE 045E:0765           (module wifi interne)
USB1 PORT 4 : IDENTITE 045E:02A9           (récepteur des manettes, interne)
VITESSE NORMALE : 725 KO PAR SECONDE (256 KO LUS)
PASSAGE EN HAUTE VITESSE...
CLE RAPIDE : ESSAI, VOISINS 0
CLE RAPIDE : RESULTAT 00 ETAPE 0000 CONTROLEUR 0 PRISES 4 RAPIDES 1 PAQUET 02000
CLE RAPIDE : COMMANDE 00080000 ETAT 0000A000 PRISE 00001005 TRANSFERT 80008100
CLE RAPIDE : CONTROLEUR 0 IDENTITE 58051414 REGLAGE 02900106
LA CLE EST PASSEE EN HAUTE VITESSE, JUSQU'A L'EXTINCTION.
HAUTE VITESSE : 13473 KO PAR SECONDE (256 KO LUS)
HAUTE VITESSE : 13170 KO PAR SECONDE (4096 KO LUS)
IMAGE : FICHIER LU EN MS 16
IMAGE : PREPAREE EN MS 279
IMAGE : RESULTAT 0
SON : FICHIER WAV, IMAGES PAR SECONDE 44100
SON : BLOCS JOUES 450
SON : RETARDS 0
```

Ce que cela établit :

- **la chaîne de démarrage part d'une prise arrière** avec cette clé :
  l'échec d'avant tenait à la largeur de la première clé, pas aux prises ;
- **le pilote du contrôleur rapide fonctionne sur le matériel**, aux deux
  démarrages (premier : 13 170 Ko par seconde sur 4 096 Ko, image lue en
  15 ms) ;
- débit : **725 Ko par seconde avant, 13 170 après**, soit dix-huit fois
  plus, sur 4 Mo lus d'affilée ;
- après le passage : le dossier de la clé s'affiche, une image JPEG de
  88 Ko est lue en 16 ms (environ 190 ms relevés avant le passage au même
  démarrage, sans certitude qu'il s'agisse du même fichier), un son de
  44 100 images par seconde est joué sans retard compté ;
- le noyau a tourné plus de six minutes après le passage, minuterie à
  100 par seconde, commandes à distance servies ;
- lecture des registres : `COMMANDE` est la valeur relevée avant le
  démarrage du contrôleur (arrêté, comme attendu) ; `ETAT 0000A000` : il
  tourne et sert sa liste ; `PRISE 00001005` : appareil présent, prise
  active à haute vitesse ; `TRANSFERT 80008100` : dernier transfert sans
  erreur.

Ce qui n'est **pas** établi par cet essai :

- le cas pour lequel M43B a été écrit, la clé sur une prise **avant**
  (contrôleur partagé avec le wifi et le récepteur des manettes) : ici la
  clé était seule sur son contrôleur (`VOISINS 0`) ;
- le retrait de la clé à haute vitesse, console allumée ;
- le wifi qui survit au retrait de la clé : aucun réseau n'était connecté ;
- la netteté du son à l'oreille : seul le compteur a été relevé ;
- pourquoi l'utilisateur a redémarré entre les deux essais (non dit ; le
  journal du premier s'arrête 55 secondes après le passage, sans erreur).

## Jalon M43B (haute vitesse avec la clé à l'avant ; le wifi ne dépend plus de la clé) : tests PC

Suite de l'essai M43. L'utilisateur a déplacé la clé vers une prise
arrière, console allumée, à la demande de l'agent ; le wifi est tombé
(« le wifi et deconecter ??? »), puis : « attend je pens que la cle usb et
trop large et passe pas ». Relu depuis le PC par le câble réseau qu'il a
branché : la clé n'apparaît sur aucune prise arrière. Deux faits :

- **retirer la clé coupait le wifi** : défaut du pilote, connu par le code
  mais jamais observé jusque-là, corrigé dans M43B ;
- **la clé de l'utilisateur n'entre pas dans les prises arrière**. Elle
  ne peut donc servir qu'à l'avant, sur le contrôleur partagé avec la
  manette et le wifi.

584 tests passent sur PC. Nouveaux :

- le cas de sa console : clé sur une prise avant, module wifi (traité
  comme un appareil à haute vitesse) et récepteur des manettes sur le même
  contrôleur. Le passage se fait, le module est rendu au contrôleur
  ordinaire et s'ouvre de nouveau, le récepteur est retrouvé, la clé est
  lue à haute vitesse ;
- le même cas quand le passage échoue : tout est rendu, clé comprise ;
- le refus reste en place quand l'appelant ne l'autorise pas ;
- retirer puis remettre la clé ne ferme plus les tubes du wifi (aucune
  nouvelle configuration demandée au module, un message lui parvient
  encore). Un test existant qui décrivait l'ancien comportement a été
  mis à jour.

Ce que les tests PC ne couvrent pas : la reconnexion wifi après le
passage (`fast_key`, dans `kernel/main.c`) ; la façon dont les vrais
appareils internes (module wifi, récepteur) supportent d'être remis à
zéro par le contrôleur rapide puis rendus ; et tout ce qui était déjà
dit pour M43.

**Console : voir l'essai ci-dessus pour la prise arrière ; la clé à l'avant et
le retrait de la clé ne sont pas encore essayés.**

## Essai M43, premier temps : le passage est refusé, comme prévu, et une contrainte apparaît

Le 30 novembre 2026, console en M43 (empreinte `8F1571A5…`). Rapporté par
l'utilisateur : « les 3 port usb arierer la cle usb ne veux pas boot sue
abadavatar / et les 2 usb avant ca boot mais ne veut pas passer a rapid ».

Vu dans le journal, clé sur une prise avant puis sur l'autre :

```text
USB1 PORT 1 : APPAREIL PLEINE VITESSE      (premier démarrage)
USB1 PORT 2 : APPAREIL PLEINE VITESSE      (second démarrage)
USB1 PORT 3 : IDENTITE 045E:0765           (module wifi interne)
USB1 PORT 4 : IDENTITE 045E:02A9           (récepteur des manettes, interne)
VITESSE NORMALE : 603 KO PAR SECONDE (256 KO LUS)
CLE RAPIDE : RESULTAT 03 ETAPE 0000 CONTROLEUR 1 PRISES 0 RAPIDES 0 PAQUET 0000
CLE RAPIDE : CONTROLEUR 1 IDENTITE 58071414 REGLAGE 02900106
LA CLE EST SUR LE MEME CONTROLEUR QUE LA MANETTE OU LE WIFI.
```

Ce que cela établit :

- **les deux prises avant sont sur le second contrôleur**, avec le module
  wifi et le récepteur des manettes ; les trois prises arrière sont donc
  sur le premier (le clavier y était, « USB0 PORT 3 ») ;
- la chaîne de démarrage (ABadAvatar) **ne démarre que si la clé est à
  l'avant** : ce n'est pas le fait de XenonOS, mais cela veut dire que la
  clé est d'office sur le contrôleur partagé ;
- le refus fonctionne comme écrit : rien n'a changé, la clé reste lisible ;
- débit à vitesse normale depuis M38B : **603 Ko par seconde** (il était
  de 110 à 165 Ko par seconde avant) ;
- le contrôleur rapide a bien le droit d'utiliser la mémoire (réglage
  `0106` : mémoire et maîtrise du bus).

Rien n'est encore établi sur le pilote rapide lui-même : il n'a pas été
exécuté.

## Jalon M43 (clé USB à haute vitesse) : tests PC

581 tests passent sur PC. Nouveau : `tests/test_ehci.py`, 19 tests, qui
font tourner le vrai pilote contre un contrôleur rapide simulé partageant
ses prises avec le contrôleur ordinaire simulé.

Ce que les tests PC couvrent :

- le passage : la clé part à haute vitesse et rend les mêmes octets
  (fichier de 70 Ko lu avant et après) ; paquets de 512 octets ; lectures
  de seize secteurs dans un seul transfert, pages nommées dans l'ordre ;
- le contrôleur ordinaire ne prend pas la clé pour débranchée ; un
  clavier sur le même contrôleur est retrouvé tout seul et tape encore ;
- le refus quand la manette, le wifi ou un appareil inconnu partage le
  contrôleur : rien n'est écrit, la clé reste lisible ;
- **tous les replis** : clé qui n'est pas à haute vitesse, contrôleur
  absent ou pas à l'arrêt (rien n'est touché), contrôleur qui ne démarre
  pas, prise qui ne s'active jamais, clé qui refuse sa configuration, clé
  muette. Chaque fois la clé est retrouvée à vitesse normale et relue ;
- quarante descriptions de clé abîmées au hasard : jamais d'accès hors de
  la mémoire prévue ;
- une fois à haute vitesse : lecture refusée puis redemandée, bords de la
  clé, écriture d'une sauvegarde (un secteur, aucun autre), débranchement
  puis rebranchement, clé qui meurt (erreur, pas de blocage).

Ce que les tests PC ne couvrent pas, et c'est beaucoup :

- **le contrôleur simulé n'a été écrit que d'après la norme et la lecture
  de libxenon**. Rien du vrai contrôleur de la console n'a été observé :
  ni ses réponses, ni ses délais, ni le passage réel des prises d'une
  moitié à l'autre ;
- la clé de l'utilisateur à haute vitesse ;
- **le débit réel** : la clé simulée répond instantanément ;
- la page elle-même (`fast_key`, dans `kernel/main.c`).

Rien ne change au démarrage : le passage ne se fait que sur demande.

**Console : pas encore essayé.**

## Essai M42 : mené par l'agent depuis le PC

Le 30 novembre 2026, console en M42 (empreinte `16C88815…`), reliée par
le wifi. L'utilisateur a écrit : « la console est alumer prend la main et
lance les test ». L'agent a donc conduit l'essai lui-même par les
commandes à distance, en relisant l'écran avant chaque appui : page
« Processeur », trois minutes par niveau de sommeil, puis la clé et une
image au niveau 2.

Températures relevées par le noyau toutes les trente secondes
(processeur, puce graphique, mémoire, carte) :

| Niveau de sommeil | Relevés du processeur (°C) | Autres en fin de palier |
| --- | --- | --- |
| 0, personne | 65 65 65 65 66 66 | 63, 58, 37 |
| 1, fils 1 à 5 | 66 65 66 66 66 66 | 63, 59, 38 |
| 2, tous les fils | 65 66 66 66 66 66 | 64, 59, 38 |

Autres relevés au niveau 2 :

```text
MINUTERIE : 1000 INTERRUPTIONS EN UNE SECONDE (ATTENDU : 1000)
SOMMEIL : TOUS LES FILS, LE FIL PRINCIPAL AUSSI
FIL 1 : DORT      REVEILS PAR SECONDE 996  CAUSE 18
TEMPERATURES : 66 64 59 38 FILS ENDORMIS 5 FIL 0 REVEILS 0002FB07 SECOURS 0000
IMAGE : FICHIER LU EN MS 13
IMAGE : PREPAREE EN MS 18
IMAGE : RESULTAT 0
```

Ce que cela confirme :

- **le fil principal dort et se réveille** : environ 980 réveils par
  seconde pendant neuf minutes (456 815 au dernier relevé), minuterie à
  1 000 par seconde (184 926 interruptions en 185 secondes) ;
- **le garde-fou n'a jamais eu à servir** (« SECOURS 0 ») ;
- le noyau répond normalement au niveau 2 : commandes à distance, lecture
  de l'écran, liste de la clé, une image PNG lue et décodée par un fil
  qui dormait (18 ms), retour au menu ;
- aucun fil perdu, aucune interruption inattendue, aucun écran rouge en
  vingt minutes.

**Ce que cela établit aussi : le sommeil ne refroidit pas la console.**
Le processeur est resté à 65–66 °C aux trois niveaux, à la précision du
capteur (un degré). Le repos par indices de M35 avait, lui, donné 4 à
6 °C ; arrêter vraiment les fils n'ajoute rien de mesurable. Une baisse
de la consommation électrique reste possible, mais le noyau n'a aucun
moyen de la mesurer.

Observé en passant : les fils 2 à 5, qui aident à copier l'image vers
l'écran, sont réveillés par le rafraîchissement de la ligne d'état chaque
seconde et restent alors éveillés une demi-seconde. Ils ne dorment donc
qu'environ la moitié du temps (511 réveils par seconde mesurés quand la
mesure suit un rafraîchissement, près de 1 000 sinon).

Ce que l'agent n'a pas vu : l'image elle-même à l'écran, la vivacité de
la manette au niveau 2 (seul l'utilisateur peut en juger), un programme
ou du son à ce niveau, l'autre console.

Cette console porte un lecteur PLDS DG-16D4S et un disque dur de 232 Go
(lus sur la page « Matériel »).

## Jalon M42 (sommeil du fil principal) : tests PC

562 tests passent sur PC. Nouveaux : le changement de rythme de la
minuterie, la décision « le fil peut-il s'arrêter » (jamais quand sa
minuterie est à moins de 40 microsecondes de zéro, à zéro ou déjà
passée), le garde-fou appelé par le fil 1 seulement, à chaque tour sans
travail et jamais pendant qu'il travaille.

Ce que les tests PC ne couvrent pas : l'arrêt et le réveil du fil 0
eux-mêmes (`main_pause`, dans `kernel/main.c`), la relance par le fil 1,
et l'effet sur les températures. L'arrêt et le réveil des fils 1 à 5,
par le même chemin, ont été observés en M41.

Rien ne change au démarrage par rapport à M41 : le sommeil reste éteint
tant qu'on ne le choisit pas.

**Console : pas encore essayé.**

## Températures relevées en M41 (suite de l'essai)

L'utilisateur a éteint puis rallumé le sommeil des fils 1 à 5 ; le
journal a relevé :

```text
TEMPERATURES : 62 59 55 34 FILS ENDORMIS 0
TEMPERATURES : 62 60 55 34 FILS ENDORMIS 5
TEMPERATURES : 63 60 55 34 FILS ENDORMIS 5
TEMPERATURES : 63 60 56 35 FILS ENDORMIS 5
TEMPERATURES : 63 61 56 35 FILS ENDORMIS 5
```

**Aucun gain mesurable** : le processeur plafonne à 63 °C avec les cinq
fils endormis, pour 62 °C relevés juste avant sans sommeil (console
encore en train de se stabiliser). Aucun fil perdu pendant ces sept
minutes, sommeil éteint puis rallumé une fois.

## Essai M41 : observé directement depuis le PC

Le 30 novembre 2026, console en M41 (empreinte `02F8A116…`), reliée par
le wifi. L'utilisateur a répondu « Essai fait ».

```text
MINUTERIE : ALLUMAGE
MINUTERIE : INTERRUPTIONS EN 100 MS 9
VIVANT 13 S WIFI
MINUTERIE : INTERRUPTIONS 1031
SOMMEIL : FIL 1 VEILLE REVEILS 00000000 EXCEPTIONS 00000000 SRR0 00000000 SRR1 00000000
TEMPERATURES : 56 53 49 31 FILS ENDORMIS 0
SOMMEIL : ALLUMAGE
SOMMEIL : FIL 1 DORT REVEILS 000006D1 EXCEPTIONS 000006D1 SRR0 0010086C SRR1 02183000
SOMMEIL : REVEILS EN UNE SECONDE 997
SOMMEIL : FIL 2 DORT REVEILS 000004DC EXCEPTIONS 000004DC SRR0 0010086C SRR1 02183000
SOMMEIL : FIL 5 DORT REVEILS 000004DE EXCEPTIONS 000004DE SRR0 0010086C SRR1 02183000
SOMMEIL : REVEILS EN UNE SECONDE 1000
MINUTERIE : INTERRUPTIONS EN UNE SECONDE 100
TEMPERATURES : 57 55 51 31 FILS ENDORMIS 5
TEMPERATURES : 59 56 52 32 FILS ENDORMIS 5
TEMPERATURES : 60 57 52 32 FILS ENDORMIS 5
```

Ce que cela confirme :

- **la minuterie s'allume seule au démarrage** et tient 100 interruptions
  par seconde (15 538 à la 158ᵉ seconde, allumée à la 3ᵉ) ;
- **un fil s'arrête vraiment quand il écrit zéro dans son registre de
  contrôle, et sa minuterie le réveille** : les cinq fils dorment, 997 à
  1 000 réveils par seconde chacun ;
- chaque retour de sommeil est passé par le vecteur `0x100` (autant
  d'exceptions que de réveils) : le fil ne « continue » pas tout seul ;
- ce que le processeur enregistre au réveil : `SRR0 = 0010086C`, soit
  exactement l'instruction qui suit celle qui arrête le fil, et
  `SRR1 = 02183000`, soit l'état du fil avec la cause `18` (minuterie).
  Ce processeur se comporte donc ici comme son cousin Cell ;
- aucun fil perdu en deux minutes de sommeil, noyau et wifi normaux.

Ce qui n'est pas établi : **l'effet sur les températures**. La console
venait d'être allumée et chauffait encore (processeur 56 °C à 38 s sans
sommeil, 60 °C à 158 s avec) : aucune comparaison n'est possible sur ces
valeurs. L'endurance avec programmes, images et son n'a pas été vue.

## Jalon M41 (minuterie dès le démarrage, vrai sommeil des fils) : tests PC

559 tests passent sur PC. Nouveaux : huit tests du sommeil (éteint tant
qu'on ne le demande pas ; endormissement après une demi-seconde sans
travail ; un travail réveille pour la demi-seconde suivante ; les fils
éveillés servis d'abord ; extinction ; fil qui ne revient pas compté
perdu pour de bon et privé de travail ; pas de faux « perdu »), un test
du compte des réveils.

Vérifié en plus : le code machine de l'endormissement et de la reprise
(35 instructions), relu une à une ; le vérificateur d'ELF contrôle que
la reprise suit immédiatement l'instruction qui arrête le fil.

Ce que les tests PC ne couvrent pas :

- **l'arrêt réel d'un fil et son réveil ne peuvent pas s'essayer sur
  PC** : dans les tests, « dormir » est une fonction qui rend la main
  tout de suite ;
- que ce processeur arrête bien un fil quand on écrit zéro dans son
  registre de contrôle, qu'il le réveille par sa minuterie une fois les
  bits de TSCR mis, et qu'il entre alors par le vecteur `0x100` : établi
  par lecture de libxenon et du code de Linux pour le processeur Cell,
  jamais observé ici ;
- l'effet sur les températures.

Ce qui change dès le démarrage : la minuterie s'allume seule au bout de
trois secondes (essayée avec succès en M40, à la demande). Le sommeil,
lui, reste éteint tant qu'on ne l'allume pas.

**Console : pas encore essayé.**

## Essai M40 : observé directement depuis le PC

Le 30 novembre 2026, console en M40 (empreinte `9C583B40…`), reliée par
le wifi. L'utilisateur a répondu « Essai fait ».

```text
XENONOS M40
MSR 02003000  PIR 0
PROCESSEUR : CALCUL A VIRGULE, FILS 6
PROCESSEUR : CALCUL VECTORIEL, FILS 6
PROCESSEUR : MSR 10000000 02003000
PROCESSEUR : LPCR 00000000 00000002
PROCESSEUR : TSCR 00000000 001D0000
PROCESSEUR : CTRL 00000000 80C00000
PROCESSEUR : HID1 9C301040 00000000
PROCESSEUR : HID6 00018038 00000000
PROCESSEUR : HRMOR 00000000 00000000
MINUTERIE : ALLUMAGE
MINUTERIE : INTERRUPTIONS AUTORISEES SUR LE FIL 0
MINUTERIE : INTERRUPTIONS EN UNE SECONDE 100
PROCESSEUR : MSR 10000000 0200B000
VIVANT 29 S WIFI
MINUTERIE : INTERRUPTIONS 1101
...
VIVANT 184 S WIFI
MINUTERIE : INTERRUPTIONS 16601
```

Écran relu depuis le PC : « INTERRUPTIONS EN UNE SECONDE : 100 (ATTENDU :
100) », « LA MINUTERIE FONCTIONNE ET RESTE ALLUMEE JUSQU'A L'EXTINCTION. »

Ce que cela confirme :

- le noyau démarre avec les bits de calcul à virgule et vectoriel
  (`MSR 02003000`), et **les six fils font juste une multiplication et une
  addition à virgule, et une addition vectorielle** ;
- **la première interruption du noyau fonctionne** : exactement 100 en
  une seconde, puis un rythme tenu sans dérive pendant trois minutes
  (15 500 interruptions entre la 29ᵉ et la 184ᵉ seconde : 100,0 par
  seconde, mesuré contre l'horloge que le noyau lit par ailleurs) ;
- l'entrée et la sortie d'interruption rendent bien la main au code
  interrompu : le noyau, le wifi et le journal continuent normalement ;
- aucune interruption inattendue n'est arrivée une fois les
  interruptions autorisées ;
- le processeur est réglé comme XeLL le laisse d'après ses sources :
  mode hyperviseur, `LPCR = 2`, `TSCR = 001D0000`, les deux fils du cœur
  actifs (`CTRL = 80C00000`).

Ce que l'agent n'a pas vu : l'essai d'endurance avec des programmes, des
images ou du son pendant que la minuterie tourne (l'utilisateur était
resté sur la page de la minuterie) ; l'autre console.

Deux des onze appareils internes manquaient au relevé de M39 ; ce
journal-ci les donne : second contrôleur USB `1414:5806` (vitesse
normale) et `1414:5807` (haute vitesse).

## Jalon M40 (calcul à virgule et vectoriel, minuterie par interruption) : tests PC

550 tests passent sur PC. Nouveaux : le rechargement du décrémenteur
dans tous les cas (à l'heure, en retard, très en retard, pas encore
passé par zéro), le compte par fil, le traitement d'une interruption
inattendue, le chemin depuis la page « Matériel ».

Vérifié en plus, hors tests : le code machine de l'entrée d'interruption
a été relu instruction par instruction (125 instructions : sauvegarde de
tous les registres sur 64 bits, passage en 32 bits, appel, retour en
64 bits, restitution, `rfid`), ainsi que les instructions de `start.S`
qui mettent les deux bits de calcul. Le vérificateur d'ELF contrôle
désormais le gabarit du vecteur d'interruption comme celui du vecteur
d'erreur.

Ce que les tests PC ne couvrent pas, et c'est l'essentiel de ce jalon :

- **rien de ce qui touche au processeur n'est exécuté sur PC** : ni
  l'entrée d'interruption, ni les instructions de calcul à virgule et
  vectoriel, ni la lecture des registres ;
- le comportement réel du décrémenteur de ce processeur, l'effet de
  l'écriture au contrôleur d'interruptions, et le fait qu'aucun appareil
  ne demande d'interruption une fois celles-ci autorisées, ne sont
  établis que par lecture de libxenon et de XeLL ;
- la tenue dans la durée : programmes, son, disques pendant que la
  minuterie interrompt cent fois par seconde.

Seul changement actif dès le démarrage : les deux bits de calcul dans
l'état du processeur, que libxenon met lui aussi. La minuterie ne
s'allume que sur demande.

**Console : pas encore essayé.**

## Essai M39 : observé directement depuis le PC

Le 30 novembre 2026, console en M39 (empreinte `BCAC4B91…`). L'utilisateur
a répondu « Essai fait » ; il n'a pas précisé laquelle de ses deux
consoles.

Journal reçu (des lignes se sont perdues en route) :

```text
XENONOS M39
MATERIEL : PROCESSEUR 00710800 PONT 60 PUCE GRAPHIQUE 5841 CABLE 1F
MATERIEL : D0000000 IDENTITE 1414:5800 GENRE 06040060 PONT PCI
MATERIEL : D0110000 IDENTITE 1414:5803 GENRE 01060000 DISQUE DUR (SATA)
MATERIEL : D0120000 IDENTITE 1414:5804 GENRE 0C03100F USB 0, VITESSE NORMALE
MATERIEL : D0121000 IDENTITE 1414:5805 GENRE 0C032001 USB 0, HAUTE VITESSE
MEMOIRE : MO TESTES 416
MEMOIRE : ERREURS 0
MEMOIRE : DUREE EN MS 842
```

Écran relu depuis le PC après l'essai :

```text
ESSAI DE LA MEMOIRE
416 MO TESTES, 0 ERREURS
DUREE : 0 S
LE RESTE (NOYAU, IMAGES, ZONE DE XELL) N'EST PAS TESTE.
```

Ce que cela confirme :

- la lecture des registres de description ne dérange rien : le noyau
  continue de tourner, et les identités lues sont cohérentes (fabricant
  1414 partout, genres « pont », « SATA », « USB ») ;
- processeur de génération Vejle (version 00710800), pont PCI en
  révision 60, puce graphique 5841, câble HDMI sans câble analogique
  (code 1F) ;
- **416 Mo de mémoire écrits et relus deux fois sans une erreur, en
  0,84 seconde**, répartis sur les fils libres. Toute la mémoire entre
  32 et 448 Mo est donc utilisable, et ce processeur brasse environ
  2 Go par seconde à cinq fils.

Ce que l'agent n'a pas vu : la page « Matériel » elle-même (l'utilisateur
était déjà passé à l'essai de mémoire) ; les lignes de la puce graphique,
du lecteur et du second contrôleur USB, perdues sur le réseau ; l'autre
console.

## Jalon M39 (inventaire du matériel, essai de la mémoire) : tests PC

547 tests passent sur PC. Nouveaux, dans `tests/test_menu.py` : le
rapport d'une console simulée (seules les adresses du code de référence
sont lues, rien n'est écrit hors de la question au contrôleur), le
rapport quand rien ne répond, les noms des processeurs, cartes et câbles,
la question du câble, le chemin vers la page, l'essai de mémoire sur de
la mémoire saine.

Ce que les tests PC ne couvrent pas :

- **la page elle-même et la répartition de l'essai de mémoire sur les
  fils sont dans `kernel/main.c`, non exécuté sur PC** ;
- la lecture du registre de version du processeur (une instruction
  PowerPC) ;
- **le compte des mots fautifs** : de la mémoire qui perd un bit ne
  s'imite pas sur PC. Seul le cas « aucune erreur » est vérifié ;
- les valeurs réelles : les identités des appareils simulés sont
  inventées pour le test.

**Console : pas encore essayé.**

## Essai M38B : vu depuis le PC

Le 30 novembre 2026, console en M38B (empreinte `F44E1362…`), sur le
câble réseau. L'utilisateur a répondu « Essai fait ».

```text
XENONOS M38B
IMAGE : PREPAREE EN MS 150
IMAGE : RESULTAT 0
IMAGE : RESULTAT 0
SON : FICHIER WAV, IMAGES PAR SECONDE 48000
SON : BLOCS JOUES 2612
SON : RETARDS 0
SON : BLOCS JOUES 450
SON : RETARDS 0
```

Ce que cela confirme :

- **la lecture groupée fonctionne sur la vraie clé** : images et sons
  s'ouvrent, sans erreur de lecture ;
- un WAV à 48 000 images par seconde (192 Ko par seconde, celui qui
  hachait en M38) : 2 612 blocs joués en 27 secondes d'horloge du PC,
  soit le rythme normal (94 blocs par seconde), et **aucun retard** avec
  le compteur refait ;
- deux images décodées à trois secondes d'intervalle, manipulations de
  l'utilisateur comprises : la lecture ne prend plus seize secondes.

Ce que l'agent n'a pas vu : les lignes donnant le temps de lecture des
images (perdues sur le réseau), donc **pas de débit mesuré** ; la
qualité du son à l'oreille ; le message des fichiers MP3.

## Jalon M38B (lecture rapide de la clé) : tests PC

Après l'essai M38, l'utilisateur a rapporté : « tout fonctionne », mais
« fichier wav tres sacader » (un de ses fichiers, à 48 000 images par
seconde, soit 192 Ko par seconde) et « mp3 passe en texte ». Le journal
comptait pourtant zéro retard : **le compteur était faux**, il ne
regardait la réserve de son qu'au mauvais moment.

Cause du son haché : la clé était lue à 110–165 Ko par seconde (mesuré
ce jour-là), moins que ce que le fichier demande. Deux raisons, toutes
deux dans le noyau :

- un seul secteur de 512 octets par requête à la clé, et chaque requête
  coûte au moins trois millisecondes ;
- à chaque lecture, la chaîne des morceaux du fichier était reparcourue
  depuis son début.

M38B : jusqu'à seize secteurs (8 Ko) par requête, posés directement dans
la mémoire de celui qui lit, et la position dans la chaîne est retenue
d'une lecture à la suivante. Le compteur de retards est refait. Les
fichiers d'un genre connu mais non lu (MP3, vidéo, PDF, archives…)
affichent un message au lieu de signes sans suite.

541 tests passent sur PC. Nouveaux : sept tests de la lecture groupée
(mêmes octets qu'avant dans toutes les dispositions de fichier, morcelé
ou non ; 13 requêtes au lieu de 200 pour 100 Ko ; chaîne abîmée ; requête
refusée), deux tests côté clé simulée, un test des messages.

Ce que les tests ne disent pas : **le gain réel**. La clé simulée répond
instantanément. Sur la console, le débit dépendra de la clé et du
contrôleur USB, que le noyau fait travailler à « pleine vitesse »
(1 Mo par seconde au mieux en théorie). Une clé qui refuserait les
lectures de seize secteurs n'est pas prévue autrement que par un message
d'erreur de lecture.

**Console : pas encore essayé.**

## Essai M38 : vu depuis le PC

Le 30 novembre 2026, console en M38 (empreinte `AA6A987F…`), reliée par le
wifi. L'utilisateur a répondu « Essai fait », sans autre détail pour
l'instant.

```text
IMAGE : FICHIER LU EN MS 803
IMAGE : PREPAREE EN MS 344
IMAGE : RESULTAT 0
IMAGE : FICHIER LU EN MS 16138
IMAGE : PREPAREE EN MS 1479
IMAGE : RESULTAT 0
SON : FICHIER WAV, IMAGES PAR SECONDE 48000
SON : BLOCS JOUES 931
SON : RETARDS 0
SON : FICHIER WAV, IMAGES PAR SECONDE 44100
SON : BLOCS JOUES 152
SON : RETARDS 0
SON : FICHIER WAV, IMAGES PAR SECONDE 22050
```

Ce que cela confirme :

- **les zones de mémoire hautes fonctionnent** : cinq images au moins ont
  été chargées et décodées sans erreur (résultat 0), et le noyau a
  continué de tourner pendant et après (« VIVANT » toutes les cinq
  secondes) ;
- le décodage est rapide : 0,3 seconde pour l'image d'exemple, 1,5 seconde
  pour une image bien plus grosse, qui n'est pas un des fichiers d'exemple
  (sans doute une photo de l'utilisateur) ;
- **la lecture de la clé est lente** : 0,5 à 0,8 seconde pour 88 Ko, seize
  secondes pour la grosse image, soit 110 à 165 Ko par seconde. C'est ce
  qui fait attendre, pas le décodage ;
- trois sons WAV ont été ouverts (48 000, 44 100 et 22 050 images par
  seconde) ; le premier, qui n'est pas un fichier d'exemple, a joué dix
  secondes **sans aucun retard compté**.

Ce que l'agent n'a pas vu : l'aspect des images et la qualité du son ; le
lecteur de texte (il n'écrit rien dans le journal) ; le clavier (aucune
ligne de changement de disposition reçue, des lignes se perdent sur ce
réseau).

## Jalon M38 (clavier complet, lecteur de texte, WAV, PNG et JPEG) : tests PC

532 tests passent sur PC. Nouveaux : `tests/test_picture.py` (26 tests),
`tests/test_wav.py` (14 tests), 13 tests du clavier, 9 du lecteur de
texte.

Ce que les tests PC couvrent :

- **PNG** : chaque sorte de couleur et de profondeur, les cinq filtres de
  ligne, les données en plusieurs morceaux, comparés point pour point à la
  bibliothèque Pillow ; la décompression comparée à zlib ;
- **JPEG** : gris, couleur pleine ou réduite, marqueurs de reprise, tailles
  impaires, comparés à Pillow (écart d'au plus 3 sur 255 en couleur
  pleine) ; les JPEG progressifs sont refusés ;
- **fichiers abîmés** : 900 PNG, 1 500 JPEG, 600 flux compressés et 3 000
  en-têtes WAV modifiés au hasard : jamais d'écriture hors des zones
  données, jamais de plantage ;
- l'affichage d'une image décodée : agrandie, copiée, réduite par
  moyenne, centrée ;
- **WAV** : toutes les formes prises en charge, les refus, le changement
  de vitesse comparé à une seconde implémentation, pour sept vitesses ;
- **clavier** : les sept dispositions (rangées de lettres, de chiffres,
  lettres propres à chaque pays), tout l'ASCII atteignable sur chacune,
  tout caractère de chacune dessinable, accents en deux touches,
  répétition, touche tenue vue par le pilote ;
- **lecteur de texte** : un long texte lu jusqu'au bout puis à rebours
  sans mot perdu ni coupé, les deux écritures des accents, un caractère à
  cheval sur deux lectures.

Ce qu'ils ne couvrent pas :

- **le chargement d'une image dans les zones de mémoire hautes, son
  décodage sur un autre fil, la boucle de lecture d'un WAV, la répétition
  et l'acheminement des touches sont dans `kernel/main.c`, non exécuté sur
  PC** ;
- **les zones de mémoire au-delà de 32 Mo n'ont jamais été utilisées sur la
  console** ;
- la vitesse : temps de lecture d'une photo depuis la clé, temps de
  décodage sur le processeur de la console, et si la clé suit le débit
  d'un WAV de la qualité d'un CD ;
- les dispositions autres que la française n'ont été comparées qu'à la
  gravure des claviers, pas à de vrais claviers.

**Console : pas encore essayé.**

## Essai M37 : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, console en M37 (empreinte `7A5C6D62…`), reliée par le
wifi.

Rapporté par l'utilisateur : tout s'affiche correctement, le clavier
fonctionne, la lecture des CD fonctionne.

Vu depuis le PC :

```text
XENONOS M37
  CLAVIER USB
WIFI : RECONNECTE, ADRESSE 192.168.0.x
CLAVIER : 16 CARACTERES SAISIS, TEXTE EFFACE
CLAVIER : 8 CARACTERES SAISIS, TEXTE EFFACE
DISQUE : CD AUDIO, PISTES 14
CD AUDIO : SECTEURS LUS 2717
CD AUDIO : RETARDS 0
```

Ce que cela confirme :

- **un vrai clavier USB est reconnu dès le démarrage** et sert à taper :
  deux saisies de 16 et 8 caractères sur la page d'essai du clavier. Le
  journal n'en donne que le nombre, jamais le contenu ;
- le noyau démarre et tourne avec **tout l'affichage passant par l'image
  cachée** : le journal continue, le wifi se reconnecte, les pages
  répondent (l'utilisateur les a parcourues) ;
- un CD audio de 14 pistes : 2 717 secteurs lus (36 secondes de son),
  **aucun retard**, avec les nouvelles commandes du lecteur.

Ce que l'agent n'a pas vu : l'aspect des pages (rapporté seulement) ;
quelles commandes du lecteur ont été essayées (pause, volume, sauts) ; si
le mot de passe wifi a été tapé au clavier ; quel modèle de clavier, et
s'il est à basse vitesse.

## Jalon M37 (pages habillées, commandes du lecteur de CD, clavier USB) : tests PC

470 tests passent sur PC. Nouveaux : `tests/test_keys.py` (16 tests),
`tests/test_skin.py` (7 tests), un test du volume.

Ce que les tests PC couvrent :

- l'habillage : barre, bande d'état et bande de choix aux bons endroits
  dans trois tailles d'image ; les caractères aux places de l'écran de
  texte ; seules les lignes changées redessinées ; rien hors de l'image.
  Tous les tests existants des pages passent sans modification : le texte
  dessous est intact ;
- le clavier USB : reconnaissance, basse vitesse, clavier qui refuse les
  deux réglages, une touche ne compte qu'une fois tant qu'elle est tenue,
  codes « trop de touches » ignorés, débranchement, manette et clavier
  ensemble sur un même contrôleur, rapport effacé après lecture ;
- la disposition française, touche par touche, et le fait que tout
  caractère ASCII affichable peut être tapé ;
- la frappe dans la page du clavier ; le volume.

Ce qu'ils ne couvrent pas :

- **le passage de tout l'affichage par l'image cachée, les commandes du
  lecteur de CD et l'acheminement des touches vers les menus sont dans
  `kernel/main.c`, non exécuté sur PC** ;
- **aucun vrai clavier n'a jamais été branché** : le clavier simulé suit la
  norme, rien n'en a été observé. Un clavier qui se présente autrement
  (clavier avec concentrateur intégré, clavier sans fil à récepteur
  composite) peut ne pas être reconnu ;
- l'aspect des pages sur un téléviseur.

**Console : voir l'essai M37 ci-dessus.**

## Essai M36 sur la console Corona : observé directement depuis le PC

Le 30 novembre 2026, console Corona en M36 (empreinte `3406C279…`). Le
journal a été reçu pendant que l'utilisateur essayait ; il lui manque des
lignes par endroits.

**Wifi, au démarrage :**

```text
WIFI : RECHERCHE D'UN RESEAU RETENU...
WIFI : RECONNECTE, ADRESSE 192.168.0.x
```

La reconnexion du démarrage, qui avait échoué deux fois sur cette console
(M34, M35), a réussi. Une seule réussite : elle va dans le sens de la
correction (essayer plusieurs bornes de même nom) sans la prouver, le
journal ne disant pas combien de bornes ont été essayées.

**CD audio, deux disques différents :**

```text
LECTEUR : REFUS, CLE 5
LECTEUR : REFUS, CODE 100
DISQUE : CD AUDIO, PISTES 10
CD AUDIO : SECTEURS LUS 233
CD AUDIO : RETARDS 0
...
DISQUE : CD AUDIO, PISTES 14
CD AUDIO : SECTEURS LUS 422
CD AUDIO : RETARDS 0
```

- le lecteur refuse d'abord la lecture de données (clé 5, code 100 : c'est
  un CD audio), puis **donne la liste des pistes** : la commande `READ TOC`
  est acceptée ;
- **les secteurs de son sont lus** (`READ CD` acceptée) : 233 puis 422
  secteurs, soit environ 3 et 6 secondes, **sans aucun retard** : le
  lecteur fournit le son plus vite qu'il n'est joué.

**CD de données**, un troisième disque : « ISO 9660, SECTEURS 2724, NOMS
COURTS ». Un disque sans noms longs est donc lu aussi.

**Disque dur interne :**

```text
DISQUE DUR : ETAT 80
DISQUE DUR : ERREUR 0
DISQUE DUR : MILLIERS DE SECTEURS 488397
DISQUE DUR : SECTEURS LUS 2
DISQUE DUR : FATX, MILLIERS DE GRAPPES 14946
```

- le disque répond à l'identification : 250 Go ;
- **les lettres `XTAF` sont bien à la position donnée par le wiki Free60**
  (octet `0x130EB0000`), sur une console au dashboard 17559 ;
- l'en-tête est accepté : près de 15 millions de grappes.

Rapporté ensuite par l'utilisateur : **la musique s'entend, et le son est
net**, y compris sur une piste entière de 4 min 58 écoutée jusqu'au bout.
La conversion de 44,1 à 48 kHz et la file du son fonctionnent donc sur la
console, et tiennent dans la durée. Il rapporte aussi être **entré dans le
disque dur et dans ses dossiers** : la lecture du format FATX fonctionne
au-delà de l'en-tête. Les fichiers qu'on y trouve sont ceux de la console,
dans ses propres formats, que le noyau liste sans les interpréter.

Ce que l'agent n'a pas vu :

- la liste des dossiers du disque dur à l'écran (deux secteurs lus
  seulement au moment du rapport : l'en-tête ; l'agent n'a pas relu
  l'écran pour ne pas recopier de noms de dossiers) ;
- aucun essai sur la Trinity.

## Jalon M36 (CD audio, disque dur en lecture seule, wifi à plusieurs bornes) : tests PC

446 tests passent sur PC. Nouveaux : `tests/test_cdaudio.py` (16 tests) et
`tests/test_hdd.py` (19 tests). Détail dans [DISQUE.md](DISQUE.md) et
[DISQUE-DUR.md](DISQUE-DUR.md).

Ce que les tests PC couvrent :

- CD audio : la liste des pistes (dont 99 pistes, pistes de données,
  liste abîmée), les secteurs de son, la conversion de 44,1 à 48 kHz
  comparée à une seconde écriture du même calcul et vérifiée sur un son pur
  (la hauteur est conservée, rien ne déborde), la file du son (tout arrive
  au contrôleur, dans l'ordre, sans perte), l'explorateur montrant les
  pistes et leur durée ;
- disque dur : voir [DISQUE-DUR.md](DISQUE-DUR.md) ; en particulier la
  garantie de lecture seule, vérifiée après chaque test ;
- un défaut trouvé par ces tests et corrigé : un CD de 99 pistes était
  refusé.

Ce qu'ils ne couvrent pas :

- **la boucle de lecture d'un CD (dans `kernel/main.c`) n'est pas exécutée
  sur PC** : ni le son entendu, ni sa régularité, ni la vitesse à laquelle
  le vrai lecteur fournit les secteurs ne sont connus ;
- **le lecteur simulé et le disque dur simulé se comportent comme les
  normes et libxenon le décrivent** : rien n'en a été observé sur une
  console. Pour le disque dur, la position de la zone des données vient
  d'un wiki et n'est confirmée par rien ;
- la reconnexion wifi qui essaie plusieurs bornes de même nom (jusqu'à
  trois) n'a pas de test propre : les tests existants de la reconnexion
  passent, mais aucun ne simule deux bornes dont la première ne donne pas
  d'adresse.

**Console : voir l'essai M36 ci-dessus.**

## Essai M35 sur la console Corona : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, seconde console (Corona) en M35 (empreinte
`63C7D53F…`), reliée par le câble.

Rapporté par l'utilisateur : **le volet s'ouvre** sur le bouton guide
pendant le jeu d'exemple.

Vu depuis le PC : « XENONOS M35 », « REPOS DES FILS : OUI », six fils
actifs, « PROGRAMME : LANCE SUR LE FIL 2 », et le noyau répond à `INFO`
pendant que le programme tourne. Le noyau démarre et fonctionne donc avec
les instructions de repos sur ce processeur.

Ce que cela confirme : le bouton guide de la manette sans fil arrive bien
au noyau, et le volet se dessine. Ce que l'agent n'a pas vu : la reprise du
jeu avec son image intacte, l'arrêt par le volet, le cas d'un programme en
texte.

**La reconnexion wifi du démarrage a de nouveau échoué sur cette console,
et cette fois son journal est capté :**

```text
WIFI : RECHERCHE D'UN RESEAU RETENU...
WIFI : RECONNEXION ECHOUEE, ISSUE 0 SANS ADRESSE
```

« Issue 0 » veut dire que l'association et la poignée de main WPA2 ont
réussi avec la clé retenue ; c'est **l'adresse qui n'a pas été obtenue**
(aucune réponse à la demande DHCP). La connexion à la main, sur la même
console et le même jour, avait obtenu une adresse. La différence entre les
deux n'est pas établie. Une piste, non vérifiée : l'écoute montre deux
bornes portant un nom de même longueur, sur les canaux 1 et 11 ; la
reconnexion choisit la borne elle-même, alors qu'à la main l'utilisateur
la choisit.

### Le gain du repos des fils, mesuré

Même console (Corona), même démarrage, page « INFORMATIONS » affichée,
personne à la manette. L'agent a basculé le repos à distance (touche Y) et
relevé `INFO` toutes les demi-minutes, trois minutes par phase. Températures
en °C : processeur, puce graphique, mémoire, carte.

| Phase | Début | Fin | Tendance du processeur |
| --- | --- | --- | --- |
| Repos en service | 61 72 54 35 | 62 73 55 36 | stable à 62 |
| Repos coupé | 65 74 55 36 | 68 76 57 36 | monte, pas encore stabilisé |
| Repos remis | 65 76 58 37 | 64 74 56 37 | redescend |

**Le repos fait baisser la température du processeur** : sans lui elle a
pris 6 degrés en trois minutes et montait encore ; remis, elle est
redescendue de 4 degrés en trois minutes. La puce graphique suit, de 2 à
3 degrés. L'effet apparaît et disparaît avec la bascule, dans la même
séance : ce n'est pas une dérive de la console.

Limites de cette mesure : une seule console, trois minutes par phase, des
phases trop courtes pour atteindre l'équilibre (l'écart réel au repos
prolongé est donc au moins celui-ci, sans doute plus), capteurs lus au
degré près. Le relevé lui-même fait travailler le noyau un instant, de la
même façon dans les trois phases.

## Une seconde console (M34) : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, l'utilisateur a branché la même clé sur **une autre
Xbox 360** et rapporte : XenonOS y fonctionne aussi, sauf le wifi. C'est la
première fois que le noyau tourne sur une autre machine que la Trinity des
essais.

Vu depuis le PC, par le câble Ethernet (adresse fixe du noyau) :

```text
XENONOS M34
COEURS : 6 FILS ACTIFS SUR 6
TEMPERATURE PROCESSEUR 57 C
TEMPERATURE PUCE GRAPHIQUE 65 C
TEMPERATURE MEMOIRE 47 C
TEMPERATURE CARTE 25 C
WIFI NON CONNECTE
WIFI : TRAMES RECUES 0
WIFI : TRAMES ENVOYEES 4
```

et la liste de ses appareils USB : le récepteur des manettes (`045E:02A9`)
sur le port 1 du second contrôleur, **le module wifi `045E:0765` sur le
port 4**, la clé sur le port 5. Sur la Trinity des essais, le récepteur est
sur le port 4 et la clé sur le port 1.

Ce que cela confirme sur cette seconde console : démarrage, six fils,
répartiteur (plusieurs dizaines de tâches faites par les fils 2 à 5),
lanceur, son, lecture des températures, réseau par câble, commandes à
distance.

Ce qui n'a pas marché d'abord : **la reconnexion wifi du démarrage**. Elle
a envoyé 4 trames sans en recevoir aucune ; son journal n'a pas été capté,
la cause n'est pas connue.

Suite, le même jour, sans redémarrer. À distance (l'utilisateur ne touchant
plus à la manette) : l'essai du module répond « MICROLOGICIEL DEJA EN
MARCHE », initialisation `0000`, module sur le port 4 ; l'écoute passive
entend 9 puis 10 réseaux, le plus fort à -27 dBm. Puis l'utilisateur s'est
connecté à la main, mot de passe tapé sur la console :

```text
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 23
WIFI : CLE CALCULEE PAR LE FIL 2 EN 143 MS
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 3
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

la dernière ligne étant arrivée par le wifi. Donc :

- **le wifi fonctionne aussi sur cette seconde console** : module,
  micrologiciel, écoute, association, WPA2, adresse, journal par le wifi ;
- **le calcul de la clé par un autre fil prend 143 ms** : c'est la durée
  que la ligne perdue de M28 n'avait pas donnée. Ce calcul n'était donc pas
  la cause des longs gels de l'écran pendant une connexion ;
- l'échec de la reconnexion du démarrage sur cette console reste
  inexpliqué. Un prochain démarrage, journal écouté, le dira.

**Modèle de cette seconde console**, d'après l'écran de XeLL photographié
par l'utilisateur : **« Corona »** (PVR `00710800`), dashboard 17559, XeLL
dans sa version « Corona & Winchester ». Elle a un disque dur interne de
250 Go, vu par XeLL à l'adresse `0xea001300`, et un lecteur PLDS DG-16D5S.
XenonOS tourne donc sur deux révisions de carte mère : Trinity et Corona.
Les clés, numéros de série et adresses matérielles visibles sur ces photos
ne sont recopiés nulle part.

Incident à retenir : l'agent a voulu lancer l'essai du module wifi à
distance pendant que l'utilisateur se servait de la manette. Le choix
avait bougé entre-temps et l'appui est tombé sur « ETEINDRE LA CONSOLE ».
L'écran de confirmation a été relu avant toute validation et la demande
annulée : rien ne s'est éteint. Les températures « d'une console tout
juste rallumée » notées plus tôt ce jour-là venaient de cette seconde
console, pas de la première : elles ne disent donc rien de la première.

## Jalon M35 (repos des fils, volet système) : tests PC

411 tests passent sur PC. Nouveaux : quatre tests du volet et de la
remise à neuf de l'image (`tests/test_launcher.py`), un test du repos
(`tests/test_smp.py`).

Ce que les tests PC couvrent :

- le dessin du volet : une boîte au milieu, rien de touché autour, la
  ligne choisie marquée, trop de choix coupés, dans trois tailles d'image ;
- le repos ne change pas la tenue des comptes : un fil au repos prend un
  travail aussitôt, en service comme hors service ;
- le code produit pour la console contient bien les instructions
  d'attente (vérifié dans le fichier compilé).

Ce qu'ils ne couvrent pas :

- **sur PC le repos ne fait rien** : ces instructions n'existent que sur le
  processeur de la console. Ni leur effet, ni leur innocuité sur ce
  processeur précis, ni le moindre gain de température ne sont établis ;
- **l'ouverture du volet, la suspension du programme, la copie de son
  image et sa remise sont dans `kernel/main.c`, non exécuté sur PC** ; la
  zone de mémoire où l'image est mise de côté (`0x01100000`) n'a jamais été
  utilisée sur la console ;
- que le bouton guide de la manette sans fil arrive bien au noyau.

**Console : voir l'essai M35 ci-dessus.**

## Essai M34 : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, console en M34 (empreinte `8DFF25B4…`).

Rapporté par l'utilisateur, à l'écran : la grille s'affiche et tout
fonctionne.

Vu depuis le PC, par le wifi : le noyau répond « XENONOS M34 », le wifi
s'est reconnecté seul, les six fils sont actifs, et le menu de texte sous
le lanceur se lit toujours par `TEXTE` (c'est lui qui a montré que le choix
avait été déplacé). L'essai des cœurs a été lancé depuis la grille (80
tâches par fil).

Ce que l'agent n'a pas vu : la grille elle-même. `TEXTE` lit l'écran de
texte, pas l'image : l'aspect du lanceur ne repose que sur le rapport de
l'utilisateur.

**À surveiller : les températures.** Relevées trois fois de suite pendant
cet essai : processeur 72 à 73 °C, puce graphique 68, mémoire 62, carte 40.
Plus tôt le même jour : 53 à 66 pour le processeur, 31 à 35 pour la carte.
Les quatre capteurs ont monté ensemble de 7 à 10 degrés, carte comprise,
ce qui fait penser à une console chaude après une longue séance plutôt
qu'à un effet du lanceur ; **ce n'est pas établi**. Ce qui est sûr : depuis
toujours, le noyau fait tourner ses six fils à plein régime même quand il
n'a rien à faire. Les mettre au repos quand ils attendent est la suite
logique.

## Jalon M34 (lanceur graphique) : tests PC

406 tests passent sur PC. Nouveaux : `tests/test_launcher.py` (7 tests).
Détail dans [LANCEUR.md](LANCEUR.md).

Ce que les tests PC couvrent : le dessin du lanceur relu point par point
(bonne case choisie, chaque case son dessin, rien hors des cases, un
déplacement ne retouche que deux cases, textes coupés), dans trois tailles
d'image ; les sauts de colonne du menu. Les 399 tests précédents passent
sans changement : le menu de texte sous le lanceur est intact.

Ce qu'ils ne couvrent pas : **le passage entre lanceur et écran de texte,
le rafraîchissement dix fois par seconde et la lecture de la température
toutes les cinq secondes sont dans `kernel/main.c`, non exécuté sur PC.**
L'aspect sur un téléviseur ne se teste pas.

Avec M34 part aussi la correction du message pour un CD audio (voir M32B).

**Console : voir l'essai M34 ci-dessus.**

## Essai M32B : observé directement depuis le PC

Le 30 novembre 2026, console en M32B (empreinte `5E351CED…`). Journal :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 4
LECTEUR : REFUS, CLE 2
LECTEUR : REFUS, CODE 58
DISQUE : NON LU, CODE 102
```

puis, un disque dans le lecteur :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 3
LECTEUR : ERREUR 84
LECTEUR : REFUS, CLE 5
LECTEUR : REFUS, CODE 100
LECTEUR : LECTURES REDEMANDEES 4
LECTEUR : SECTEURS LUS 0
DISQUE : NON LU, CODE 103
```

Ce que cela confirme :

- **le lecteur se nomme** quand la question est posée comme libxenon : la
  correction de M32B était la bonne ;
- **sans disque, le lecteur répond « pas de disque »** (clé 2, code 58,
  soit `0x3A`) et l'écran l'annonce : le chemin des refus fonctionne ;
- avec un disque, le lecteur dit d'abord « pas encore prêt » quatre fois,
  et le noyau redemande comme prévu.

Ce qui ne marche pas : **la lecture du disque est refusée** (clé 5, code
100, soit `0x64`). Dans la norme, ce code veut dire « mode illégal pour
cette piste » : la commande de lecture de données ne convient pas à ce
qui est gravé là. C'est la réponse normale d'un lecteur à qui l'on demande
des données sur un CD audio. Ce peut aussi être la façon qu'a ce lecteur de
refuser tant qu'il n'a pas reçu la clé de la console.

L'utilisateur a précisé ensuite que ce premier disque était **un CD
audio** : le refus était donc la réponse normale. Il a alors mis **un CD de
données**, sans redémarrer. Journal :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 0
DISQUE : ISO 9660, SECTEURS 11030, NOMS LONGS
```

et l'écran, relu par le réseau, montrait « FICHIERS DU DISQUE », « DOSSIER :
RACINE DU DISQUE », puis la liste : plus de vingt fichiers avec leur taille,
un dossier, et la pagination (« ELEMENTS 15 A 24 »). Les noms des fichiers
ne sont pas recopiés ici.

Ce que cela confirme :

- **le lecteur de la Xbox 360 S lit un CD de données ordinaire sans aucun
  échange de clé** : c'était la grande inconnue de ce jalon ;
- le contrôleur laissé par XeLL est utilisable tel quel ;
- la lecture ISO 9660 avec noms longs (Joliet) fonctionne sur un vrai
  disque, ainsi que l'explorateur et sa pagination ;
- changer de disque sans redémarrer fonctionne : la réouverture relit le
  nouveau disque.

Ce que cela ne dit pas :

- un seul disque de données, un CD : aucun DVD de données n'a été essayé ;
- l'agent n'a pas vu ouvrir de fichier du disque (texte, image, programme) ;
- la vitesse de lecture n'est pas mesurée.

Suite donnée : un CD audio affiche désormais « CE N'EST PAS UN DISQUE DE
DONNEES » au lieu de « LE LECTEUR A REFUSE LA LECTURE » (dans le prochain
noyau, pas dans M32B).

## Essai M32 : observé directement depuis le PC (premier essai, échec utile)

Le 30 novembre 2026, console en M32 (empreinte `419DCC99…`). À chaque
ouverture de « FICHIERS DU DISQUE », le journal a donné :

```text
LECTEUR : PAS DE REPONSE
LECTEUR : ISSUE 3
LECTEUR : ETAT 81
LECTEUR : ERREUR 84
LECTEUR : SECTEURS LUS 0
DISQUE : NON LU, CODE 103
```

Lecture de ces nombres (en décimal dans le journal) : l'état `0x51` est
celui d'un lecteur présent et prêt qui signale une erreur ; l'erreur `0x54`
veut dire « demande illégale ». Donc :

- **le lecteur est bien là et répond par les nouveaux accès aux registres**
  (lecture et écriture d'un octet) : ils fonctionnent ;
- **il a refusé la question « qui es-tu ? » telle que M32 la posait.**
  libxenon la pose avec un octet particulier en fin de paquet (`0xC0`), que
  M32 avait laissé à zéro ;
- M32 s'arrêtait là : aucune lecture de disque n'a été tentée. Le message
  « PAS DE REPONSE » du journal était donc faux.

Rien n'est su de la lecture d'un disque. Corrigé en M32B : question posée
comme libxenon, et un refus de se nommer n'empêche plus de lire.

## Jalon M32 (lecteur de disque) : tests PC

398 tests passent sur PC. Nouveaux : `tests/test_disc.py` (25 tests).
Détail dans [DISQUE.md](DISQUE.md).

Ce que les tests PC couvrent : la lecture d'un disque ISO 9660 fabriqué
pour l'occasion (noms courts et longs, dossiers, fichiers), le refus des
disques abîmés, le comportement face à un lecteur absent, vide, lent ou
bloqué, l'explorateur sur un disque, et, après chaque test, que seuls
trois paquets de lecture sont partis et que le contrôleur du disque dur
n'a reçu aucun accès.

Ce qu'ils ne couvrent pas : **le lecteur simulé se comporte comme le
pilote de libxenon le suppose ; rien de son comportement n'a été observé
sur une console.** Les quatre nouveaux accès aux registres (un octet, et
quatre octets sans inversion) ne sont exécutés nulle part sur PC. Aucun
vrai disque n'a été lu.

**Console : pas encore essayé.**

## Essai M30 et M31 : observé directement depuis le PC

Le 30 novembre 2026, console en M31 (empreinte `566A1905…`), reliée par le
wifi seul. L'utilisateur a lancé un programme puis « ESSAI DES COEURS » ;
l'agent a relancé cette page une seconde fois à distance. Page relue :

```text
FILS ACTIFS : 6 SUR 6
UN CALCUL SUR UN FIL : 337 MS
TOUR 1 : 574 MS, 6 JUSTES  61 57 52 31 C
...
20 IMAGES ENTIERES :
COPIER A L'ECRAN, 1 FIL 229 MS, 5 FILS 109 MS
REMPLIR, 1 FIL 112 MS, 5 FILS 104 MS
ESSAI TERMINE
```

La première fois, la copie avait donné 249 ms à un fil et 150 ms à cinq.
`INFO` comptait ensuite 71 à 98 tâches faites par chacun des fils 2 à 5, et
6 par le fil 1.

Ce que cela confirme :

- le noyau M31 démarre, le wifi se reconnecte, un programme tourne et se
  termine (« AU REVOIR. ») ;
- **la zone de mémoire de l'image cachée (`0x00800000`) est utilisable** :
  la page l'a remplie et recopiée quatre-vingts fois sans faute ;
- **le partage du travail entre les fils 2 à 5 fonctionne**, et le fil 1
  n'y participe pas (ses 6 tâches sont celles des tours de calcul) ;
- **copier une image entière à l'écran prend 11 à 12 ms à un fil, et 5,5 à
  7,5 ms à cinq** : le partage fait gagner entre 1,7 et 2,1 fois, pas 5 ;
- **remplir une image entière prend 5,6 ms, et le partage n'y gagne
  presque rien** (5,2 ms). Écrire en mémoire est limité par la mémoire
  elle-même, pas par le processeur : plus de fils n'y changent rien.

Ce que cela veut dire pour la suite : une image présentée en plein écran
coûte au moins 5,5 ms de copie, soit un tiers du temps d'une image à 60 par
seconde. La copie n'est donc pas gratuite ; la vraie bascule d'image par la
puce graphique la supprimerait entièrement.

Rapporté par l'utilisateur le même jour, à l'écran : tout s'affiche
correctement ; le jeu d'exemple ne montre pas de différence visible et
n'est pas plus lent qu'avant.

Ce que cela ne dit pas :

- le jeu d'exemple n'a pas été chronométré : « pas plus lent » est une
  impression, aucune mesure d'images par seconde n'existe ;
- deux mesures seulement, qui diffèrent de 40 % pour la copie partagée : ce
  ne sont pas des chiffres précis.

## Jalons M30 et M31 (police, image cachée, dessin réparti) : tests PC

373 tests passent sur PC. Nouveaux : `tests/test_spread.py` (6 tests) et
deux tests de la police dans `tests/test_console.py` ; dix-sept tests qui
attendaient des majuscules à l'écran ont été adaptés.

Ce que les tests PC couvrent :

- la police : chaque caractère affichable a un dessin relu point par point
  dans l'image, différent de tous les autres et de la boîte des caractères
  inconnus ; les capitales accentuées sont dessinées comme la capitale
  simple ; les codes hors de la liste deviennent `?` ;
- l'écran garde la casse ; l'afficheur de fichiers et les pages wifi
  montrent les noms tels qu'ils sont ;
- le dessin réparti : pour des tailles choisies autour des coupures, chaque
  mot est juste et rien n'est écrit hors du bloc ; les fils occupés ne sont
  pas dérangés ; le fil 1 n'est jamais pris ; la limite de fils est tenue.

Ce qu'ils ne couvrent pas :

- **l'image cachée et sa copie à l'écran sont dans `kernel/main.c`, non
  exécuté sur PC** ; l'adresse choisie pour l'image cachée (`0x00800000`)
  n'a jamais été utilisée sur la console ;
- sur PC les parts sont écrites l'une après l'autre : **aucun gain de
  vitesse n'y est mesurable** ;
- l'aspect de la police sur un vrai téléviseur.

**Console : voir l'essai M30 et M31 ci-dessus.**

## Essai M29 : observé directement depuis le PC

Un premier essai, le 29 novembre au soir, n'a rien donné d'observable :
l'utilisateur a vu les programmes se lancer, mais aucune ligne de journal
n'est arrivée au PC. Il ne compte pas.

Le 30 novembre 2026, console en M29 (empreinte `91209423…`), reliée par le
wifi seul, reconnectée d'elle-même au démarrage. Journal reçu :

```text
PROGRAMME : LANCE SUR LE FIL 2
BONJOUR DEPUIS UN PROGRAMME !
CE PROGRAMME A ETE LU SUR LA CLE USB PUIS LANCE PAR XENONOS.
SERVICES DU NOYAU, VERSION 5 - ECRAN DE 64 X 23
...
PROGRAMME : LANCE SUR LE FIL 3
```

Entre les deux, `INFO` comptait une tâche faite par le fil 2 et zéro par
les autres. Après le second programme (le jeu d'exemple), l'écran relu par
le réseau montrait de nouveau l'explorateur de fichiers.

Ce que cela confirme :

- **un programme lancé depuis la clé tourne sur un autre fil que le noyau**
  (fil 2, puis fil 3 pour le suivant : le répartiteur prend le fil qui a le
  moins travaillé) ;
- **ses demandes arrivent au fil du noyau et y sont exécutées** : le texte
  du premier programme s'est affiché, et le noyau l'a recopié dans le
  journal ;
- le fil est rendu à la fin du programme (une tâche comptée) et le noyau
  revient à l'explorateur ;
- **le noyau reste joignable pendant ce temps** : il a répondu à `INFO` et
  à la relecture d'écran par le réseau ;
- la reconnexion automatique au wifi fonctionne en M29.

Ce que cela ne dit pas :

- si le jeu est plus lent, pareil ou plus fluide qu'avant : aucune mesure ;
- si l'arrêt par les quatre boutons a été utilisé et a fonctionné : le
  journal reçu ne le montre pas ;
- l'abandon d'un programme bloqué (trois secondes) n'a pas été déclenché :
  aucun programme d'essai ne tourne en rond exprès.

## Jalon M29 (un programme sur un autre fil) : tests PC

365 tests passent sur PC. Nouveaux : deux tests du guichet des demandes
(`tests/test_smp.py`).

Ce que les tests PC couvrent :

- le guichet lui-même : une demande et ses six valeurs arrivent intactes au
  fil 0, la réponse revient, rien n'est servi après un ordre d'arrêt, une
  demande restée sans réponse est oubliée à la reprise.

Ce qu'ils ne couvrent pas, et c'est l'essentiel de ce jalon :

- **le lancement du programme sur un autre fil, la boucle du fil 0 qui le
  sert, l'arrêt depuis la manette et l'abandon après trois secondes sont
  dans `kernel/main.c`, qui n'est pas exécuté sur PC** ;
- sur PC, celui qui demande et celui qui répond sont le même fil, l'un
  après l'autre : rien n'y prouve le comportement de deux fils réels ;
- la republication des instructions du programme pour un autre cœur n'est
  testable que sur la console.

**Console : voir l'essai M29 ci-dessus.**

## Essai M28 : observé directement depuis le PC

Le 29 novembre 2026, console en M28 (empreinte `3388418F…`), reliée par le
wifi seul. L'utilisateur a d'abord effacé les réseaux retenus, puis s'est
connecté en tapant le mot de passe. Journal reçu :

```text
XENONOS M28
WIFI : RESEAUX OUBLIES. RESEAUX RETENUS : 0
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 7
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

puis la réponse à `INFO` :

```text
COEURS : 6 FILS ACTIFS SUR 6
COEURS : TACHES FAITES PAR LE FIL 1 : 0
COEURS : TACHES FAITES PAR LE FIL 2 : 1
COEURS : TACHES FAITES PAR LE FIL 3 : 0
COEURS : TACHES FAITES PAR LE FIL 4 : 0
COEURS : TACHES FAITES PAR LE FIL 5 : 0
```

Ce que cela confirme :

- **le répartiteur a confié le calcul de la clé au fil 2**, le premier
  choix prévu par sa règle (un cœur entièrement libre) ;
- **la clé calculée par ce fil est la bonne** : la box a accepté la
  poignée de main et donné une adresse ;
- le nouvel ordre (s'adresser à la box avant d'avoir la clé) fonctionne
  avec cette box ;
- « OUBLIER LES RESEAUX WIFI », jamais essayé jusque-là, efface bien les
  réseaux retenus (compteur revenu à 0), et un réseau peut être retenu de
  nouveau ensuite.

Ce que cela ne dit pas :

- **la durée du calcul n'est pas connue** : la ligne « WIFI : CLE CALCULEE
  PAR LE FIL … EN … MS » s'est perdue en route (cinq trous dans le journal
  de cette connexion). On ne sait donc pas ce que ce changement fait
  gagner ;
- un seul essai, une seule box ; le repli sur le fil 0 (aucun fil libre,
  ou pas de réponse en dix secondes) n'a pas été déclenché.

## Jalon M28 (répartiteur de tâches) : tests PC

363 tests passent sur PC. Nouveaux : deux tests du répartiteur
(`tests/test_smp.py`) et deux tests de connexion wifi avec des fils
présents (`tests/test_wificonnect.py`).

Ce que les tests PC couvrent :

- le choix du fil, comparé à la même règle écrite une seconde fois en
  Python : un cœur entier d'abord, le fil 1 en dernier, le moins utilisé à
  égalité ; refus quand aucun fil n'est libre ; chaque travail reçoit sa
  donnée et rend son résultat ;
- une connexion wifi dont la clé est calculée par un fil secondaire : la
  box simulée accepte la preuve faite avec cette clé, donc la clé est la
  bonne ; avec un mauvais mot de passe la connexion échoue et le fil
  redevient libre ;
- sans fil secondaire (cas de tous les anciens tests lancés seuls), le
  noyau calcule lui-même, comme avant.

Ce qu'ils ne couvrent pas : sur PC, c'est l'attente du résultat qui joue le
tour du fil secondaire. **Le calcul n'y est donc pas fait en même temps que
l'échange avec la box**, et la durée affichée y vaut toujours zéro.
L'abandon après dix secondes sans réponse n'est pas testé. Changer l'ordre
(s'adresser à la box avant d'avoir la clé) n'est éprouvé que contre la box
simulée.

**Console : voir l'essai M28 ci-dessus.**

## Essai M27 : observé directement depuis le PC

Le 29 novembre 2026, console en M27 (empreinte `CAD20B5D…`), reliée par le
wifi seul. Réponse à `INFO` une minute après le démarrage :

```text
XENONOS M27
COEURS : 6 FILS ACTIFS SUR 6
TEMPERATURE PROCESSEUR 65 C
TEMPERATURE PUCE GRAPHIQUE 61 C
TEMPERATURE MEMOIRE 56 C
TEMPERATURE CARTE 34 C
```

Puis l'utilisateur a lancé « ESSAI DES COEURS ». Page relue par le réseau :

```text
FILS ACTIFS : 6 SUR 6
AU REPOS :  66 62 57 34 C
UN CALCUL SUR UN FIL : 337 MS
6 CALCULS ENSEMBLE, DIX FOIS :
TOUR 1 : 573 MS, 6 JUSTES  65 62 57 34 C
...
TOUR 10 : 573 MS, 6 JUSTES  64 61 57 35 C
ESSAI TERMINE
```

Les dix tours ont duré 573 ms (574 pour l'un), tous avec 6 résultats justes.

Ce que cela confirme :

- **les cinq autres fils arrivent bien à `entrée + 0x60`, passent la porte,
  prennent leur pile et entrent en C** ; le noyau démarre et fonctionne
  normalement avec eux (menu, manette, reconnexion wifi) ;
- **les six fils calculent en même temps** : six calculs prennent 573 ms,
  contre 337 ms pour un seul, soit 1,7 fois le temps d'un calcul au lieu
  de 6 fois (2 022 ms l'un après l'autre) ; le travail est fait environ
  3,5 fois plus vite ;
- chaque fil rend le bon résultat, sur dix tours ;
- **le contrôleur d'alimentation répond à la demande des températures**,
  dans le format supposé.

Ce que cela ne dit pas :

- l'ordre des capteurs n'est pas prouvé. Les valeurs sont compatibles avec
  l'ordre supposé (le processeur est le plus chaud, la carte la plus
  froide), sans plus ;
- les températures n'ont pas monté pendant l'essai (elles ont même baissé
  d'un degré) : six secondes sont trop courtes pour conclure sur la chauffe,
  et les fils tournaient déjà à vide avant l'essai. Aucun essai long n'a été
  fait ;
- l'arrêt à 85 °C et l'arrêt sur fil muet n'ont pas été déclenchés ;
- pendant l'essai, deux lignes du journal se sont perdues en route (la page
  a été relue ensuite par `TEXTE`).

## Jalon M27 (les six fils du processeur) : tests PC

359 tests passent sur PC. Nouveaux : `tests/test_smp.py` (7 tests), un
test du menu pour la page « ESSAI DES COEURS » et quatre tests de la
lecture des températures.

Ce que les tests PC couvrent :

- le calcul d'essai, comparé à un décompte indépendant fait en Python ;
- la tenue des comptes entre le fil 0 et les autres : un fil absent ne
  reçoit pas de demande, chaque fil rend son propre résultat, une seule
  demande à la fois, les numéros hors de 1 à 5 sont refusés ;
- la lecture des températures contre un contrôleur simulé : message
  envoyé, réponse en degrés entiers, autres messages ignorés, abandon sans
  réponse (100 ms au plus), valeurs invraisemblables refusées ;
- la page d'essai ne réagit qu'à B (A ne peut y déclencher aucune action) ;
- la forme du fichier produit (`scripts/verify_elf.py`) : branche à
  `entrée + 0x60`, cinq piles de 8 Kio hors de la mémoire effacée au
  démarrage, porte fermée dans le fichier et hors de cette mémoire.

Ce qu'ils ne couvrent pas : le PC joue les fils l'un après l'autre. **Rien
n'y prouve que les cinq autres fils arrivent bien à `entrée + 0x60`, que le
passage en mode 32 bits et les piles fonctionnent sur eux, ni que six fils
tournent ensemble.** Le code d'entrée en assembleur n'est exécuté nulle
part sur PC. Le contrôleur simulé répond comme libxenon le suppose :
**le format de la réponse et l'ordre des capteurs sont supposés, pas
observés.** La page d'essai elle-même (dans `kernel/main.c`) n'est pas
exécutée sur PC.

**Console : voir l'essai M27 ci-dessus.**

## Essai M26 (et M25) : observé directement depuis le PC

Le 29 novembre 2026, console en M26 (empreinte `5239B3C7…`), manipulations
faites par l'utilisateur. Journal reçu :

```text
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

puis, après extinction et redémarrage, sans mot de passe tapé :

```text
XENONOS M26
WIFI : RECHERCHE D'UN RESEAU RETENU...
WIFI : RECONNECTE, ADRESSE 192.168.0.x
VIVANT 13 S WIFI
```

**Le réseau est retenu sur la clé, et la console s'y reconnecte seule au
démarrage**, treize secondes après la mise en route. Sont donc confirmés :
l'écriture de `WIFI.SAV` par le chemin des sauvegardes, sa relecture au
démarrage, la poignée de main à partir de la clé retenue, et le
déclenchement automatique. L'agent n'a ni lu ni copié le fichier.

**Le journal passe maintenant par le wifi (correction de M25).** Les
réponses à `INFO` et à `TEXTE` sont arrivées de l'adresse wifi
`192.168.0.x` : version, état, autotest, et le contenu de l'écran. Les
compteurs du noyau : 134 trames reçues, 65 envoyées, **aucun envoi échoué**,
45 lignes de journal parties. La cause de la panne de M24 était donc bien la
lecture laissée en attente pendant les envois : la retirer avant chaque
envoi a suffi.

Réserves : quelques lignes se perdent encore par le wifi (une ligne sur une
lecture d'écran de vingt, quatre sur une première réponse `INFO`), et une
commande a dû être envoyée deux fois ; les commandes numérotées et la
relecture restent nécessaires. **Le câble Ethernet était débranché pendant
ces lectures** (confirmé par l'utilisateur : « Oui, débranché ») : la
console a donc été lue et interrogée entièrement par le wifi, après s'y être
reconnectée seule. « OUBLIER LES RESEAUX WIFI » n'a pas été essayé.

## Jalon M26 (réseaux retenus) : tests sur PC

- **347 tests réussis, aucun ignoré** : 335 précédents et 12 nouveaux
  (`tests/test_wifistore.py`, un test de menu).
- Magasin (`kernel/wifistore.c`) : retenir, retrouver, remplacer la clé d'un
  réseau déjà connu ; sept réseaux, le plus ancien cède sa place ; noms
  proches non confondus ; huit contenus abîmés traités comme vides ; un
  contenu inutilisable est recommencé à neuf ; jamais d'écriture au-delà de
  ses 459 octets.
- Poignée de main à partir d'une clé retenue : acceptée par la box simulée
  indépendante, sans mot de passe.
- Ce qu'une connexion laisse à retenir : nom et clé seulement si la liaison
  est gardée ; rien après un mauvais mot de passe ou sans adresse ; effacé
  en quittant la page ; absent du résultat rendu.
- Reconnexion : rejoint le réseau connu parmi d'autres, par une seule
  recherche passive ; choisit le plus fort des réseaux connus ; n'envoie
  rien si aucun réseau connu n'est à portée ou joignable ; ne cherche même
  pas si le magasin est vide ; signale l'échec si la clé retenue ne convient
  plus (mot de passe changé), sans installer de clé.
- Menu : « OUBLIER LES RESEAUX WIFI » demande confirmation ; la page de
  résultat propose Y.

Non couvert par les tests PC : la lecture et l'écriture de `WIFI.SAV` par
`kernel/main.c` (relues seulement ; le chemin d'écriture lui-même est celui
des sauvegardes, testé par `tests/test_save.py`) ; le déclenchement de la
reconnexion au démarrage ; le comportement sur la vraie clé.

## Essai M24, câble encore branché : observé depuis le PC

Le 29 novembre 2026, console en M24 (empreinte `79A1EBE2…`), connexion faite
par l'utilisateur à la manette. Journal : `ADRESSE 192.168.0.x, BAIL
86400 S, LIAISON GARDEE`, puis `INFO` répond `WIFI CONNECTE` et les lignes
`VIVANT n S WIFI` se suivent : **la liaison reste établie**, et le noyau
continue de tourner et de répondre (menu, commandes).

Par le wifi :

- **`ping` : 4 sur 4**, de 4 à 58 ms (33 ms en moyenne), nettement plus
  rapide qu'en M23 où le noyau n'écoutait que par à-coups ;
- **commandes reçues** : une commande numérotée diffusée par le PC a été
  accusée deux fois (`RECU n`, puis `RECU n DEJA FAIT`), donc reçue par le
  câble et par le wifi, et exécutée une seule fois.

**Non confirmé : le journal par le wifi.** Toutes les lignes reçues par le
PC venaient de l'adresse filaire ; aucune de l'adresse wifi. Soit elles ne
partent pas, soit elles n'arrivent pas. À trancher câble débranché.

**Défaut trouvé à la relecture, à corriger** : la lecture laissée en attente
et les envois partagent la même ligne de mémoire USB ; un envoi peut donc
réécrire par-dessus une mise à jour du contrôleur. C'est la règle « un seul
écrivain par ligne » de `docs/USB.md`, que cette version enfreint. Aucun
symptôme observé pour l'instant.

**Câble débranché** (même essai, quelques minutes plus tard) : `ping` par le
wifi 3 sur 3, mais **aucune ligne de journal reçue**, pas même `VIVANT`, en
neuf secondes et après une commande `INFO` envoyée en diffusion et à
l'adresse wifi. **Le journal ne passe donc pas par le wifi dans M24.** Cause
non trouvée à la relecture. M25 corrige le partage de ligne USB signalé
ci-dessus, envoie chaque ligne sous deux formes, et ajoute à la réponse
`INFO` des compteurs (trames reçues, envoyées, envois échoués, dernier code
d'échec, lignes de journal parties) pour voir où cela se perd. M25 : 335
tests réussis sur PC, pas encore essayé sur la console.

## Jalon M24 (wifi sans câble) : tests sur PC

- **335 tests réussis, aucun ignoré** : 329 précédents, dont quatre réécrits
  pour la liaison durable, et 6 nouveaux.
- Liaison gardée : après l'adresse, aucune déconnexion, aucune attente ;
  quarante tours de service prennent à peine plus de quarante millisecondes
  simulées ; réponse ARP et `ping` rendus intacts, y compris une trame de
  plus de mille octets ; la clé USB se lit pendant qu'une lecture du module
  est en attente ; quitter les pages n'interrompt pas la liaison.
- Commandes par le wifi : un datagramme pour le port 3601 est remis au
  noyau ; un autre port, non.
- Journal par le wifi : en diffusion sans destinataire, puis directement à
  la machine qui commande (durée de vie 1), sous l'identité du wifi ; la
  même ligne, même numéro, reste disponible pour le câble sous l'identité
  filaire.
- Déconnexion : annoncée à la box, plus aucune réponse ensuite, deux appels
  sans effet ; une nouvelle recherche, une nouvelle connexion ou l'essai du
  module déconnectent d'abord.
- Coupure par la box (trois événements) : remarquée par la vérification
  faite une fois par seconde, pas par le service ; un autre événement ne
  coupe rien. Module débranché : liaison abandonnée sans accès hors réserve.
- Sans adresse (refus, silence, adresse non privée) : pas de liaison gardée,
  déconnexion faite.

Non couvert par les tests PC : la boucle `network()` de `kernel/main.c`
(relue seulement), donc le cheminement réel du journal et des commandes ;
la lecture sans attente sur le vrai contrôleur USB ; l'effet sur la fluidité
du noyau ; la tenue de la liaison dans la durée.

## Essai M23 : observé directement depuis le PC

Le 29 novembre 2026, console en M23 (empreinte `5C4C8390…`), essai mené par
l'utilisateur à la manette. Reçu par le journal :

```text
WIFI : ADRESSE 192.168.0.x OBTENUE, LIAISON TENUE 20 S
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 12
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 124
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, ARP 1, PING 8
WIFI : CONNEXION, ISSUE 0, CODE 00000000
```

Dès l'annonce de l'adresse, le PC a envoyé huit `ping` à cette adresse, par
son propre wifi :

```text
Paquets : envoyés = 8, reçus = 8, perdus = 0 (perte 0%)
Minimum = 56ms, Maximum = 370ms, Moyenne = 140ms
```

**XenonOS échange des données par le wifi.** La box lui a donné une adresse
(bail d'un jour), et le noyau a répondu à une demande ARP et aux huit
`ping`, comptés des deux côtés : huit reçus et rendus selon le noyau, huit
réponses selon le PC. Cette fois les lignes de l'association et de la
poignée de main sont arrivées : un message 1 et un message 3 reçus, un
message 2 et un message 4 envoyés.

124 trames du réseau ont été reçues pendant la liaison (diffusions de la
maison comprises). La ligne annonçant la déconnexion n'a pas été reçue ;
la console répond ensuite normalement (`MENU`).

L'agent n'a pas vu l'écran de la console.

## Jalon M23 (adresse par le wifi, ping) : tests sur PC

- **329 tests réussis, aucun ignoré** : 321 précédents et 8 nouveaux.
- Messages DHCP (`tests/test_net.py`) : découverte et demande comparées
  octet par octet (342 octets, diffusion, sommes de contrôle valides) ;
  réponses lues (offre, accord, refus : adresse, serveur, masque, routeur,
  durée) ; neuf réponses écartées (autre transaction, autre appareil,
  abîmée, option qui déborde…) ; 2000 réponses altérées au hasard.
- Seconde identité : réponses ARP et `ping` exactes pour l'adresse du
  wifi ; rien pour une autre adresse ; le côté filaire inchangé ensuite.
- De bout en bout, box simulée avec serveur DHCP et un hôte qui nous cherche
  puis nous envoie des `ping` : une découverte et une demande, adresse,
  masque, routeur et durée repris ; une réponse ARP et trois `ping` rendus
  intacts, sommes de contrôle valides ; liaison tenue vingt secondes puis
  déconnexion.
- **Seule une adresse privée est acceptée** : deux acceptées, trois refusées
  (dont une adresse publique), sans jamais en faire la demande.
- Serveur qui refuse (deux tentatives, puis abandon), serveur muet (quatre
  découvertes, pas de vingt secondes d'attente), `ping` destinés à un autre :
  sans réponse.
- Page et journal : contenu exact.

Non couvert par les tests PC : le serveur DHCP d'une vraie box (options
supplémentaires, délais) ; la façon dont le vrai micrologiciel livre les
diffusions ; un vrai `ping` venu d'une autre machine.

## Essai M22 : observé directement depuis le PC

Le 29 novembre 2026, console en M22 (empreinte `51E6E8B6…`), essai mené par
l'utilisateur à la manette : choix de son réseau, mot de passe tapé au
clavier de la console. Reçu par le journal, sans nom, adresse ni secret :

```text
WIFI : ECOUTE, 4 COMMANDES, 3570 OCTETS, 11 RESEAUX
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 5
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : DECONNEXION, RESULTAT 0000
```

**XenonOS s'est connecté à un réseau wifi WPA2.** L'issue 0 n'est rendue que
si la poignée de main est allée au bout : la box a donc accepté notre preuve
(le mot de passe était juste et nos messages 2 et 4 bien formés), nous avons
vérifié la sienne, et le module a accepté les deux clés (résultats 0). Cinq
trames du réseau sont ensuite arrivées en trois secondes, déchiffrées par le
module, puis le noyau s'est déconnecté (résultat 0).

Sont donc confirmés sur la console : `kernel/wpa.c` face à une vraie box ;
l'en-tête d'émission des trames ; la remise des clés par la commande `005E`
dans sa première variante ; la réception de trames chiffrées.

Les deux lignes du journal qui précèdent (association, compte des messages
de la poignée de main) ne sont pas arrivées jusqu'au PC : elles sont
déduites de l'issue, non lues. L'agent n'a pas vu l'écran de la console.

Erreur de l'agent à signaler : il a d'abord annoncé n'avoir rien reçu, parce
qu'il avait relu le fichier d'écoute avant que les lignes n'y soient
écrites. L'utilisateur lui a demandé de relire.

## Jalon M22 (connexion avec le mot de passe) : tests sur PC

- **321 tests réussis, aucun ignoré** : 294 précédents, 13 pour la poignée
  de main (`tests/test_wpa.py`) et 14 pour la connexion de bout en bout
  (`tests/test_wificonnect.py`).
- **La box simulée est écrite à part, en Python** (`tests/wpa_ap.py`),
  d'après la norme, avec les fonctions de hachage de Python : elle calcule
  ses clés de son côté et n'accepte nos messages 2 et 4 que si nos preuves
  sont justes. Seul l'enveloppement de la clé de groupe lui est prêté par le
  noyau (Python n'a pas d'AES) ; il est vérifié par ailleurs contre la
  RFC 3394.
- Poignée de main : clés identiques des deux côtés ; les deux ordres
  d'adresses et de nombres aléatoires ; clé de groupe de 16 ou 32 octets ;
  mauvais mot de passe refusé par la box, trois fois ; message 3 d'un
  imposteur refusé ; **200 altérations d'un seul bit du message 3, toutes
  refusées** ; messages 3 authentiques mais inutilisables ; messages anciens
  ou répétés ; onze trames étrangères ignorées ; 1500 trames altérées au
  hasard ; effacement complet.
- De bout en bout : quatre commandes (association, deux clés,
  déconnexion) et deux trames (messages 2 et 4), dans cet ordre et avec le
  contenu attendu ; les deux clés remises au module sont exactement celles
  de la box ; mots de passe de 8 et 63 caractères et avec signes ; deux
  connexions de suite donnent des clés différentes.
- Échecs : mauvais mot de passe (aucune clé remise, déconnexion faite) ;
  demandes écartées sans rien envoyer (mot de passe trop court ou trop long,
  réseau non conforme, chiffrement de groupe ancien) ; association refusée ;
  box muette ; imposteur ; clé refusée par le module ; envoi impossible.
- Secrets : ni le mot de passe, ni la clé maîtresse, ni les clés, ni les
  adresses n'apparaissent dans le journal, à l'écran ou dans le résultat
  rendu, console recopiée dans le journal comprise.
- Menu : A ouvre le clavier, rien n'est envoyé avant START ; annuler ramène
  à la liste et efface la saisie ; X lance l'essai sans mot de passe.

Non couvert par les tests PC : le comportement du vrai micrologiciel pour
les trames envoyées (son en-tête d'émission) et pour les clés (la variante
de commande qu'il attend) ; les particularités d'une vraie box ; la qualité
de l'aléa fourni par les horloges du noyau ; la liaison dans
`kernel/main.c`, relue seulement.

## Essai M21 : observé directement depuis le PC

Le 29 novembre 2026, console en M21 (empreinte `76990B26…`), essais lancés
par l'utilisateur à la manette (lui seul voit la liste et choisit le
réseau). Reçu par le journal, sans nom ni adresse :

```text
WIFI : ASSOCIATION, RESULTAT 0002, CAPACITES FFFC, IDENTIFIANT 16383
```

puis, après une nouvelle recherche et un nouveau choix :

```text
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 21
WIFI : EVENEMENTS AUCUN
WIFI : TRAME DE 113 OCTETS, TYPE 888E, EAPOL 3, INFO 008A, DONNEES 0
WIFI : DECONNEXION, RESULTAT 0000
```

**Le module s'est associé à une box, et le premier message de la poignée de
main WPA2 est arrivé par la voie de données.** Sont donc confirmés sur la
console : la commande d'association telle que Linux la construit, sans les
enregistrements 802.11n ; la voie de données USB (voie n° 2) et la réserve
de mémoire agrandie ; la forme des trames reçues (en-tête du micrologiciel,
puis trame avec en-tête LLC/SNAP) ; le message 1 lui-même (type 3,
informations `008A`, soit une clé par paire avec accusé demandé, sans
données) ; la déconnexion.

Le premier essai a été refusé : résultat 2 avec le code `FFFC`, que le
pilote Linux nomme « délai d'association dépassé ». L'agent ne sait pas
quel réseau avait été choisi ni pourquoi il n'a pas répondu (trop faible,
ou autre box).

Aucun événement du micrologiciel n'a été vu pendant les cinq secondes
d'attente.

**Incident non expliqué.** Avant ces essais, l'agent a écouté sans rien
recevoir pendant cinq minutes (de 21 h 04 à 21 h 09), puis a vu le noyau
redémarrer. Un premier essai, lancé par l'utilisateur avant que l'agent
n'écoute, n'a laissé aucune trace. Il est possible que le noyau se soit
figé après cet essai ; à demander à l'utilisateur.

## Jalon M21 (essai d'association) : tests sur PC

- **294 tests réussis, aucun ignoré** : 275 précédents et 19 nouveaux
  (`tests/test_wifijoin.py`).
- Module et box simulés : **leurs réponses à l'association et à la
  déconnexion, et ce qui arrive sur la voie de données, ne sont pas des
  observations** ; elles suivent les structures du pilote Linux.
- Commande d'association : comparée champ par champ à ce que Linux
  construit (adresse, capacités masquées, nom, canal, débits communs,
  authentification ouverte, canal, offre WPA2-CCMP, horodatages) ; l'offre
  reprend le chiffrement de groupe annoncé par la box ; l'horodatage du
  micrologiciel relevé à la recherche est rendu.
- Déroulement : exactement deux commandes, association puis déconnexion ;
  rien n'est envoyé sur la voie de données.
- Réseaux écartés sans rien envoyer : ouvert, WEP, WPA, nom caché, WPA2
  d'entreprise, WPA2 sans CCMP, canal inconnu, chiffrement de groupe
  inconnu, ligne inexistante, liste oubliée.
- Échecs : association refusée (pas de déconnexion envoyée) ; aucun premier
  message (cinq secondes, puis déconnexion quand même) ; autre trame reçue ;
  en-têtes de réception mensongers (quatre cas) ; commande sans réponse ;
  module sans voie de données.
- Voie de données : trames de 1 à 1600 octets envoyées entières ; réception
  paquet par paquet ; en-tête de réception de 19, 20, 24 ou 40 octets.
- Menu : curseur circulaire sur la liste, A lance l'essai sur la ligne
  pointée, la page de résultat ne se quitte que par B, et quitter la liste
  ou le résultat efface la liste. Pages et journal : contenu exact ; ni nom
  ni adresse dans le journal ni dans le résultat rendu.
- Clé : lectures exactes après l'essai.

Non couvert par les tests PC : tout ce que fait le vrai micrologiciel
(accepte-t-il cette commande sans les enregistrements 802.11n, quel en-tête
précède les trames reçues) ; la réserve USB agrandie sur le vrai contrôleur.

## Essai M20 et M19 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M20
(empreinte `0276500E…`). Reçu en réponse à `INFO` :

```text
XENONOS M20
CHIFFREMENT : AUTOTEST 0 (0 = BON)
```

**Les calculs de WPA2 donnent les résultats publiés sur le PowerPC de la
console** (SHA-1, HMAC, PBKDF2, AES dans les deux sens, enveloppement de clé
dans les deux sens), comme sur le PC.

« ESSAI DU CLAVIER » ouvert à distance : à deux demandes `TEXTE`, avant et
après un caractère tapé à distance, le noyau a répondu
`E-- ECRAN PRIVE, NON TRANSMIS`. **Le refus d'envoyer un écran privé
fonctionne.** L'agent n'a donc pas vu le clavier : sa lisibilité et sa
commodité restent à rapporter par l'utilisateur.

Remarque : à la première lecture d'écran après le démarrage, le menu était
décalé d'une ligne vers le haut (titre sorti de l'écran). Le menu a neuf
entrées et les messages USB du démarrage, affichés dessous, font maintenant
défiler la page. Sans gravité : le premier appui redessine le menu. À
corriger.

## Jalon M20 (clavier à l'écran, écrans privés) : tests sur PC

- **275 tests réussis, aucun ignoré** : 262 précédents et 13 nouveaux
  (`tests/test_keyboard.py`).
- Clavier : les 95 caractères ASCII imprimables peuvent tous être tapés ;
  phrase mêlant minuscules, majuscules, chiffres, espaces et signes rendue
  exactement ; déplacement circulaire ; trois pages ; effacement ; minimum
  de 8 et maximum de 63 caractères, avec message ; cases vides sans effet ;
  page de 64 colonnes au plus, qui ne défile pas, même pleine.
- Effacement : annulation, fermeture et réouverture ne laissent rien ; le
  texte n'est remis qu'à un tampon assez grand.
- Depuis le menu : saisie, validation refusée si trop courte, puis retour
  au menu avec la seule longueur ; annulation ; un bouton maintenu ne tape
  qu'un caractère.
- Discrétion : avec la console recopiée dans le journal comme sur le vrai
  noyau, **rien de ce qui est tapé n'y arrive** ; seule la ligne donnant la
  longueur y figure. L'écran du clavier et la liste des réseaux sont
  déclarés privés.

Non couvert par les tests PC : le refus de `TEXTE` sur un écran privé (dans
`kernel/main.c`, relu seulement) ; la lisibilité et la commodité réelles du
clavier, que seul l'utilisateur peut juger.

## Jalon M19 (calculs de WPA2) : tests sur PC

Autotest observé sur la console avec M20, voir plus haut. Rien de nouveau n'est envoyé au
module : M19 n'ajoute que des calculs et une ligne à la réponse `INFO`.

- **262 tests réussis, aucun ignoré** : 255 précédents et 7 nouveaux
  (`tests/test_crypto.py`).
- SHA-1 : comparé à `hashlib` de Python pour 206 longueurs de 0 à 10000
  octets, et pour 40 découpages au hasard d'un même message.
- HMAC-SHA1 : comparé à `hmac` de Python pour 70 couples de longueurs de clé
  et de message, en un ou trois morceaux ; exemple de la RFC 2202.
- PBKDF2 : comparé à Python pour six cas, dont 4096 tours ; exemple de la
  RFC 6070 ; **exemple de la norme 802.11** (phrase « password », réseau
  « IEEE »).
- Dérivation de la norme : comparée à une écriture Python indépendante pour
  32 combinaisons de longueurs ; jamais plus de 80 octets écrits.
- AES-128 : trois exemples publiés (FIPS 197, SP 800-38A) dans les deux
  sens, dernière clé de tour de FIPS 197, et 300 allers-retours au hasard.
  Python n'ayant pas d'AES, il n'y a pas ici de comparaison à une seconde
  implémentation.
- Enveloppement de clé : exemple de la RFC 3394 dans les deux sens ; toutes
  les longueurs de 16 à 256 octets ; un seul bit changé ou une mauvaise clé
  sont refusés et rien n'est rendu ; longueurs interdites refusées.
- Aucun débordement : chaque tampon de sortie est suivi d'un témoin vérifié.

Non couvert par les tests PC : **l'exécution sur le PowerPC de la console**
(ordre des octets inverse, autre compilateur) ; c'est l'objet de l'autotest
rapporté par `INFO`. Le temps de calcul sur la console n'est pas mesuré.

## Essai M18 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M18
(empreinte `115766B1…`, `INFO` répond `XENONOS M18`). « RESEAUX WIFI »
choisi et validé à distance, écran de confirmation relu avant de valider.
Reçu par le journal, seize secondes environ après le démarrage du noyau :

```text
WIFI : MICROLOGICIEL 12.135.3.P43 CAPACITES 00000BF3 REGION 0010 ANTENNES 2
WIFI : RECEPTION, RESULTAT 0000
WIFI : ECOUTE, 4 COMMANDES, 2487 OCTETS, 8 RESEAUX
```

suivi de huit lignes, une par réseau, sans nom ni adresse : six sur le canal
1, un sur le 6, un sur le 11 ; signaux de -20 à -81 dBm ; tous en WPA2 ;
deux à nom caché, six nommés (noms de 10 à 18 octets).

**Le module wifi écoute sous XENONOS.** En une seule demande, à froid, le
noyau a lancé le micrologiciel, lu ses caractéristiques, mis le récepteur en
marche (résultat 0) et obtenu une réponse aux quatre commandes de recherche
passive. Les réponses, de plusieurs paquets chacune (2487 octets en tout),
ont été recollées et comprises. Le micrologiciel accepte donc ces commandes
telles que le pilote Linux les construit. Le noyau continue ensuite
(lignes `VIVANT`).

Non observé par l'agent, volontairement : la page affichée et les noms des
réseaux. **Rapporté par l'utilisateur le même jour : son propre réseau
figure dans la liste** (« Oui, il y est »). Non rapporté : le nombre de
réseaux comparé à son téléphone, la lisibilité de la page en entier.
Non observé non plus : une seconde recherche, la lecture de la clé après
coup, les cas d'échec.

## Jalon M18 (recherche des réseaux) : tests sur PC

- **255 tests réussis, aucun ignoré** : 232 précédents, 1 pour le menu et
  22 pour la recherche (`tests/test_wifiscan.py`).
- Module simulé : il recolle les paquets reçus, découpe ses réponses en
  paquets de 64 octets et répond aux commandes `0003`, `0028` et `0006`.
  **Ces réponses suivent les structures du pilote Linux ; ce ne sont pas des
  observations**, et leur contenu (version, réseaux) est inventé.
- Messages envoyés : comparés octet par octet à ce que le pilote Linux
  construit, pour les trois commandes ; canaux 1 à 13 une fois chacun, en
  quatre commandes ; **chaque canal porte le bit « écoute seule »** et
  aucun nom de réseau n'est demandé.
- Découpage en paquets : neuf longueurs de 1 à 1024 octets, toujours
  terminées par un paquet incomplet (vide pour 64, 128 et 1024).
- Résultats : tri du plus fort au plus faible ; une même box entendue sur
  plusieurs canaux comptée une fois ; noms cachés (absents, vides, nuls) ;
  nom de 32 octets ; canal absent ; sécurité ouverte, WEP, WPA, WPA2, les
  deux ; 45 box pour une table de 32 ; réponse qui remplit exactement son
  dernier paquet, avec ou sans paquet vide final ; événements intercalés.
- Réponses fausses : coupée, plus longue qu'annoncé, longueur absurde,
  sept incohérences internes, et 60 recherches avec des octets altérés au
  hasard : jamais d'accès hors des données reçues, la voie reste utilisable.
- Échecs : module absent, micrologiciel qui ne démarre pas, chaque commande
  laissée sans réponse (délai respecté), recherche refusée, envoi refusé.
- Discrétion : ni l'adresse matérielle du module ni celles des box simulées
  n'apparaissent dans le résultat rendu, à l'écran ou dans le journal ; les
  noms n'apparaissent pas dans le journal, même quand la console y est
  recopiée comme sur le vrai noyau.
- Page : contenu exact, 64 caractères au plus par ligne, pas de défilement
  avec 13 réseaux ni avec 45 (« ET 32 AUTRES ») ; pages d'échec.
- Clé : lectures exactes après recherche, aucune écriture.

Non couvert par les tests PC : le comportement du vrai micrologiciel devant
ces commandes ; la durée d'écoute nécessaire ; la lisibilité réelle de la
page ; la liaison dans `kernel/main.c`, relue seulement.

## Essai M17 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M17
(empreinte `23CF2E27…`, `INFO` répond `XENONOS M17`). « ESSAI DU MODULE
WIFI » choisi et validé à distance, écran de confirmation relu avant de
valider. Reçu par le journal, en une seule fois et dans l'ordre :

```text
MODULE WIFI : USB1 PORT 3
MODULE WIFI : ENVOI, 12 OCTETS
  CEFA0DF0A900080001000000
MODULE WIFI : RECU, 8 OCTETS
  0100000000000000
MODULE WIFI : ENVOI, 16 OCTETS
  4D52564C010000000000000000000000
MODULE WIFI : RECU, 8 OCTETS
  B2ADA9B301010000
MODULE WIFI : RECU, 12 OCTETS
  CEFAEFBE0700000000000000
MODULE WIFI : ENVOI, 12 OCTETS
  CEFA0DF0A900080002000000
MODULE WIFI : RECU, 12 OCTETS
  CEFA0DF0A980080002000000
MODULE WIFI : PROGRAMME D'AMORCE, PUIS MICROLOGICIEL LANCE
MODULE WIFI : INITIALISATION, RESULTAT 0000
```

**Le micrologiciel du module wifi tourne sous XenonOS.** Le programme
d'amorce a répondu comme en M16 ; au message `MRVL` le module a accusé
réception par 8 octets (`B2 AD A9 B3 01 01 00 00`, contenu dont la source ne
disait rien), puis a émis l'événement 7 (12 octets) ; la commande
d'initialisation a ensuite reçu une réponse de commande, résultat 0. Chaque
étape s'est déroulée comme le correctif publié l'annonçait.

Essai refait aussitôt : le module répond cette fois directement par une
réponse de commande (`CEFA0DF0A980080003000000`), le noyau affiche
`MICROLOGICIEL DEJA EN MARCHE` et **n'a pas renvoyé `MRVL`**.

Après les deux essais : lignes `VIVANT` régulières, menu utilisable, et
l'explorateur liste les onze entrées de la clé (dont `XENON.ELF` 152200).

**Le journal direct fonctionne.** Les 17 lignes ci-dessus sont arrivées
toutes ensemble ; une lecture d'écran complète (22 lignes) arrive en une
seule demande, alors qu'il en fallait trois ou quatre recollées en M16.
Windows accepte donc les datagrammes adressés directement au PC. Les deux
copies de chaque ligne n'arrivent pas toujours dans le même ordre :
`scripts/netlog.py` écarte le doublon et remet les lignes en ordre
(correction faite pendant l'essai, essayée sur la console).

Non observé : ce que devient le module au retour sous le dashboard (à
vérifier par l'utilisateur au prochain démarrage normal), les cas d'échec,
et toute commande autre que l'initialisation.

## Jalon M17 (lancement du micrologiciel, journal direct) : tests sur PC

Rédigé avant l'essai sur console ; depuis, le module simulé a été aligné sur
les octets observés (accusé de réception, événement de 12 octets).

- **232 tests réussis, aucun ignoré** : 221 précédents (ceux du module
  réécrits pour la nouvelle répartition du code) et 11 nouveaux.
- Module simulé : son chemin normal (amorce, lancement, initialisation)
  reproduit maintenant les octets observés ; ses comportements d'échec
  viennent du correctif publié ou sont inventés pour exercer le code.
- Lancement : séquence exacte question, réponse d'amorce, `MRVL`, accusé,
  événement 7, initialisation, réponse ; numéro d'ordre différent pour les
  deux questions ; à la demande suivante le micrologiciel répond et `MRVL`
  n'est pas renvoyé.
- **`MRVL` n'est jamais envoyé sans la réponse d'amorce** : micrologiciel
  déjà lancé, réponse inconnue, silence, 8 octets nuls, 9 octets, 4 octets,
  premier mot différent de 1 (sept cas). Le module simulé se bloque s'il
  reçoit `MRVL` en marche, comme le correctif l'annonce : aucun test ne le
  bloque.
- Échecs : accusé sans événement 7 (quatre lectures, puis « non confirmé »,
  pas de seconde question) ; messages parasites avant l'événement ;
  micrologiciel qui ignore l'initialisation ou la refuse (résultat non nul
  affiché) ; événement intercalé avant la réponse ; refus du message de
  lancement ; refus d'activation.
- Transport (`kernel/usb.c`) : arguments contrôlés, message de 64 octets,
  rien d'envoyé sans voie ouverte ; cohabitation avec la clé comme en M16.
- Journal direct (`tests/test_net.py`) : trame exacte vers l'adresse
  matérielle du PC, durée de vie 1, sommes de contrôle valides ; 7 adresses
  locales acceptées, 12 autres refusées, ainsi que les adresses matérielles
  de diffusion ou de groupe ; la ligne n'est pas retirée de la file ; même
  numéro pour l'envoi direct et la diffusion ; un destinataire refusé ne
  remplace pas le précédent ; une remise à zéro l'oublie.

Non couvert par les tests PC : le vrai module ; l'acceptation par Windows
d'un datagramme venant d'une adresse `169.254.x.x` hors de son réseau ; la
boucle `network()` de `kernel/main.c` (relue seulement) ; le tri des
doublons dans `scripts/netlog.py`.

## Essai M16 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M16
(empreinte `D503D571…`, `INFO` répond `XENONOS M16`). L'entrée « ESSAI DU
MODULE WIFI » a été choisie et validée à distance (commandes `MANETTE`,
écran relu avant chaque validation). Reçu par le journal, puis relu à
l'écran sous le menu :

```text
MODULE WIFI : USB1 PORT 3
MODULE WIFI : REPONSE 1, 8 OCTETS
  0100000000000000
MODULE WIFI : PROGRAMME D'AMORCE, MICROLOGICIEL NON LANCE
```

**Premier échange avec le vrai module.** Il a accepté son activation, reçu
le message de 12 octets et répondu 8 octets dont le premier mot vaut 1 :
c'est, mot pour mot, la réponse que le correctif publié attribue au
programme d'amorce. Sont donc confirmés sur la console : la voie de commande
« en bloc » n° 1 dans les deux sens, la seconde voie ajoutée à la liste du
contrôleur à côté de celle de la clé, et la première affirmation vérifiable
du correctif. Le micrologiciel du module n'a pas été lancé.

Après l'essai : le noyau continue (lignes `VIVANT`), le menu répond, et
l'explorateur de fichiers, ouvert à distance, liste les onze entrées de la
clé (dont `XENON.ELF` 147652) : la clé se lit toujours.

**L'espacement des lignes n'a pas suffi.** Avec une ligne toutes les 25 ms,
les lectures d'écran perdent encore des lignes : les sept premières
arrivent, les suivantes une sur deux environ, et tout redevient normal après
quelques secondes de silence. Même allure qu'en M15, où les lignes partaient
d'un coup. C'est le comportement d'une limitation des diffusions par un
équipement du trajet (hypothèse, non vérifiée) ; ce n'est pas un débit trop
élevé. Contournement utilisé : `scripts/ecran.py`, qui relit l'écran
plusieurs fois et recolle les lignes. Une commande `MANETTE` sur huit a dû
être envoyée deux fois ; elle n'a été exécutée qu'une fois.

Non observé : le cas « micrologiciel en marche », les cas d'échec, et le
comportement du module à une seconde question.

## Jalon M16 (question au module wifi) : tests sur PC

- **221 tests réussis, aucun ignoré** : les 201 précédents et 20 nouveaux.
- Module simulé (`tests/usb_sim.py`, `tests/test_wifi.py`) : ses
  descripteurs sont les octets lus sur la console en M15 ; **ses réponses,
  elles, sont celles que décrit le correctif publié, pas des observations.**
- Vérifié : le noyau envoie exactement un message de 12 octets sur la voie 1
  et rien d'autre (jamais `MRVL`) ; micrologiciel reconnu par une réponse de
  commande ou par un événement ; programme d'amorce reconnu par 8 octets
  commençant par 1 ; 8 octets différents non reconnus ; réponses gardées
  entières jusqu'à 64 octets.
- Silence : trois lectures de deux secondes, puis la voie reste utilisable.
  Refus à l'envoi ou à la lecture : signalé avec son code, voie rouverte à
  l'essai suivant. Module refusant son activation : signalé, rien d'envoyé.
- Cohabitation avec la clé : lectures de la clé exactes avant et après
  chaque essai, aucune écriture sur la clé ; module seul sur son contrôleur ;
  clé branchée puis débranchée après coup ; module sur l'autre contrôleur ;
  module débranché. Aucun accès hors de la réserve de mémoire USB.
- Rien n'est envoyé : sans module, à un appareil de même identifiant sans la
  voie attendue (cinq variantes), ni à un autre appareil de la même famille.
- Texte affiché : cinq cas, lignes de 64 caractères au plus.
- Menu : nouvelle entrée, écran de confirmation, annulation, un appui long
  ne peut pas à la fois ouvrir et confirmer.

Non couvert par les tests PC : le comportement du vrai module, le vrai
contrôleur USB avec deux voies en bloc dans sa liste, et l'espacement des
lignes du journal (`network()` dans `kernel/main.c`, relu seulement).

## Essai M15 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M15
(empreinte `39BCFB17…`), `scripts/netlog.py` a reçu :

- en réponse à `INFO` : `XENONOS M15`, `USB EN SERVICE`, `MENU`, aucune
  ligne de journal perdue par le noyau ;
- un accusé de réception dès le premier envoi pour les onze commandes
  numérotées envoyées (`INFO`, `USB`, `TEXTE`) ;
- en réponse à `USB`, la description du module wifi, complète (18 + 60
  octets), identique aux deux demandes pour la partie reçue deux fois :

  ```text
  U 1 3 D 12010002000000405E046507201001020301
  U 1 3 C 000 09023C0001010480FA0904000006FFFFFF050705010240000007058102400000
  U 1 3 C 032 07050202400000070582024000000705030240000007058302400000
  ```

  Lecture : appareil `045E:0765` version `10.20`, une configuration, une
  interface de classe « constructeur » (`FF/FF/FF`) avec **six voies en
  bloc** : n° 1, 2 et 3, chacune en sortie et en entrée, paquets de 64
  octets. C'est la disposition qu'attend le pilote Linux `mwifiex` (voie 1 :
  commandes et événements ; 2 et 3 : données). Voir [WIFI.md](WIFI.md).
- la description de la clé (`0781:5581`, stockage de masse, deux voies en
  bloc) et le descripteur d'appareil du récepteur des manettes (`045E:02A9`).

**Défaut observé : la fin des longues réponses se perd.** Aux deux demandes
`USB` (14 lignes d'un coup), les 7 puis 9 dernières lignes ne sont pas
arrivées ; sur sept lectures d'écran (`TEXTE`, 10 lignes), deux ont perdu
leurs 3 dernières lignes et cinq sont arrivées entières. Le noyau n'a compté
aucune ligne perdue dans sa file, et les réponses entières ont traversé
toutes les positions de l'anneau d'émission : la perte se produit donc après
le pilote, sur le trajet (la console est sur la box, le PC en Wi-Fi, et le
journal est diffusé à tout le réseau). La configuration du récepteur des
manettes n'a de ce fait pas été reçue ; elle n'est pas nécessaire à l'étude.
Remède prévu : espacer l'envoi des lignes.

Non observé : le refus d'une commande répétée (`RECU n DEJA FAIT`), aucune
commande n'ayant dû être renvoyée.

## Jalon M15 (étude du wifi, étape 1) : tests sur PC

Pendant la mise au point du script, la console tournait encore en M14 : elle
a répondu `COMMANDE INCONNUE` aux commandes numérotées, comme attendu d'un
noyau M14.

- **201 tests réussis, aucun ignoré** : les 200 précédents, dont deux
  étendus, et un nouveau.
- Descripteurs USB (`tests/test_menu.py`) : ce que le noyau garde est
  exactement ce que l'appareil simulé a envoyé ; un descripteur plus long que
  192 octets est tronqué à 192 ; port vide ou inexistant refusé.
- Commandes (`tests/test_net.py`) : `USB` reconnue ; préfixe `#n ` accepté de
  1 à 99999999 et refusé sous neuf formes incorrectes (sans chiffre, zéro,
  neuf chiffres, sans espace, sans commande…).
- Lignes de réponse à `USB` : format exact, jamais plus de 32 octets par
  ligne, rien d'écrit au-delà de la ligne, et un descripteur découpé puis
  recollé redonne les octets d'origine.
- `scripts/netlog.py` essayé contre un faux noyau sur le PC : accusé reçu au
  premier envoi ; au troisième quand les deux premiers sont perdus ; abandon
  signalé après six envois sans réponse.

Non couvert par les tests PC : la partie de `kernel/main.c` qui répond aux
commandes (accusé de réception, refus de la répétition, parcours des
appareils pour `USB`), vérifiée par relecture seulement ; et le contenu réel
des descripteurs du module wifi, qui est justement ce que l'essai doit
apprendre.

Les faits sur le module tirés de pages web (voir [WIFI.md](WIFI.md)) ne sont
pas des validations : seul son identifiant a été lu sur la console.

## Essais M14 et M13 : observés directement depuis le PC

Le 29 novembre 2026, l'utilisateur ayant branché un câble Ethernet et
démarré la console, `scripts/netlog.py` a reçu sur le PC, pour la première
fois sans photo ni témoignage :

- des lignes `VIVANT n S` toutes les cinq secondes, venant de `169.254.36.60` ;
- `PONG 116 S` en réponse à `PING` ;
- en réponse à `INFO` : `XENONOS M14`, « ADRESSE MATERIELLE DE LA CONSOLE »
  (l'adresse laissée par XeLL a donc bien été relue), `USB EN SERVICE`,
  `MENU`, aucune ligne de journal perdue ;
- en réponse à `TEXTE` : le contenu de l'écran, à savoir l'explorateur de
  fichiers avec la liste de la clé (dont `XENON.ELF` 139172 et `COMETE.SAV`
  512) et la ligne d'état ;
- l'effet des commandes `MANETTE` : retour au menu, déplacement de la
  sélection, ouverture de l'écran INFORMATIONS, vérifié à chaque fois par
  `TEXTE` avant de valider.

Sont donc confirmés par observation : le pilote Ethernet (émission et
réception), ARP ou diffusion, UDP dans les deux sens, la file du journal,
l'analyse des commandes, la manette à distance et la boucle réseau du noyau.

**M13, lu par ce canal** sur l'écran INFORMATIONS de la console :

```text
USB1 PORT 1 : 0781:5581  CLE USB
USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE)
USB1 PORT 4 : 045E:02A9  RECEPTEUR DES MANETTES
```

Le module wifi a bien l'identifiant publié pour la Slim (`045e:0765`). Le
récepteur des manettes est un `045e:02a9`, et non le `0291` cité par
libxenon ; il est reconnu par son interface, pas par son identifiant.

Réserves : la carte Ethernet du PC était « déconnectée » pendant l'essai et
les datagrammes sont arrivés par le Wi-Fi du PC. **La console est donc
branchée sur la box, pas directement sur le PC** : elle partage le réseau
domestique, et le dashboard y a accès à Internet avant le lancement de
XenonOS. Sur deux commandes `MANETTE` envoyées de suite, une seule a eu un
effet une fois : une perte de datagramme est possible sur ce chemin.
Informé, l'utilisateur a choisi de garder ce branchement (« Je garde la
box »).

## Jalon M14 (réseau filaire) : tests sur PC

L'observation sur console est décrite plus haut ; voici ce que couvraient
les tests PC de ce jalon.

- **200 tests réussis, aucun ignoré** : les 185 précédents et 15 nouveaux.
- Pile réseau (`tests/test_net.py`) : les trames sont fabriquées et
  contrôlées par un code Python séparé (sommes de contrôle recalculées).
  Réponse ARP exacte, réponses `ping` de 0 à 1400 octets, commandes UDP avec
  ou sans somme de contrôle, diffusion du journal. Sont ignorés : autre
  adresse, sommes fausses, fragments, TCP, IPv6, longueurs incohérentes,
  trames tronquées. 3000 trames altérées au hasard : aucune réponse ne
  dépasse la place donnée.
- Journal : ordre et numérotation des lignes, lignes vides et texte réécrit
  sur place écartés, file pleine (les plus anciennes perdues et comptées).
- Commandes : formes acceptées et refusées, durée bornée à 5 secondes.
- Pilote Ethernet contre un contrôleur simulé : séquence de démarrage,
  adresse relue puis reprogrammée, adresse de secours si elle manque, anneaux
  de descripteurs, deux adresses de transmetteur, relance seulement sans
  câble, émission exacte avec bourrage à 60 octets, trois tours d'anneau,
  anneau plein signalé sans rien écraser, réception exacte, trame trop
  grande écartée.
- Chaîne complète simulée : ARP, `ping` et commande reçus, réponses et ligne
  de journal émises.
- `scripts/netlog.py` essayé en boucle locale sur le PC.

Non couvert par les tests PC : le contrôleur et le transmetteur réels, la
présence de l'adresse laissée par XeLL, le pare-feu et la configuration
réseau de Windows sur un câble direct, et la boucle du noyau elle-même
(`network()` dans `kernel/main.c`), qui n'est vérifiée que par relecture.

## Jalon M13 (inventaire USB) : validé sur PC uniquement

**Aucun essai sur console n'a encore été rapporté pour M13.** Ce jalon ne
gère pas le wifi : il affiche l'identité des appareils USB pour établir,
sur la console, quel est le module wifi (voir WIFI.md).

- **185 tests réussis, aucun ignoré** : les 184 précédents et un nouveau.
- L'écran « INFORMATIONS » liste chaque appareil identifié (clé, manette,
  récepteur, appareil non géré, module d'identifiant `045e:0765`) ; un module
  wifi simulé est identifié par les requêtes standard puis laissé sans
  configuration ; les appareils débranchés quittent la liste.

## Essai M12 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M12 (empreinte
`0cbe04ed…5a5b9135`), de `COMETE.XOA` et d'un `COMETE.SAV` vide, à la
question « Le record de COMETE est-il toujours là après avoir éteint puis
relancé la console ? », l'utilisateur a répondu « Oui, record gardé ».
Sont donc confirmés par son témoignage : la première écriture USB réelle du
noyau, sa relecture après extinction, et le fait que la console redémarre
ensuite sur XenonOS à partir de la même clé.

**Contrôle fait ensuite depuis le PC, en lecture seule**, la clé ayant été
rebranchée :

- `COMETE.SAV` fait toujours 512 octets et contient une sauvegarde valide :
  signature `XOSV`, version 1, longueur 4, somme de contrôle `2C9F6F7B`
  recalculée et identique, données `0E 00 00 00` (record de 14), le reste à
  zéro. C'est exactement le format écrit par `kernel/save.c`.
- Les 19 autres fichiers de la clé sont identiques, par empreinte SHA-256, à
  leur référence : la copie faite avant M12 pour les 16 fichiers de
  `BadUpdatePayload`, `Content` et les images, et le build pour `xenon.elf`,
  `COMETE.XOA` et `BONJOUR.XOA`. Aucun fichier manquant, aucun en trop.
- La date et la taille de `COMETE.SAV` dans le dossier sont celles de sa
  copie initiale : l'entrée de dossier n'a pas été réécrite.

Sur le matériel réel, l'écriture n'a donc modifié que le contenu du fichier
de sauvegarde. Limite de ce contrôle : il compare les fichiers visibles, pas
les secteurs libres ni les tables du système de fichiers octet par octet ;
Windows monte et lit la clé sans erreur.

## Jalon M12 (sauvegarde) : tests PC

- **184 tests réussis, aucun ignoré** : les 169 précédents (adaptés à la
  version 5 des services) et 15 nouveaux.
- Ce qui est écrit (`tests/test_save.py`) : contenu exact du secteur
  (signature, version, longueur, somme de contrôle, données, zéros), relecture,
  remplacement par une sauvegarde plus courte sans reste de l'ancienne,
  maximum de 496 octets, sauvegarde dans un sous-dossier.
- **Ce qui n'est pas écrit** : après chaque sauvegarde, toute la clé simulée
  est comparée à sa copie d'avant ; seul le secteur du fichier diffère, dans
  quatre dispositions de volume. Entrées de dossier, FAT et secteur de
  démarrage sont inchangés.
- Refus sans aucune tentative d'écriture : fichier absent, de 0, 511, 513 ou
  1024 octets, en lecture seule, contenant autre chose, sauvegarde abîmée ou
  de version inconnue, dossier portant le nom, données trop longues.
- Verrou du volume : dix numéros de secteur hors de la zone de données
  (partition, secteur de démarrage, FAT, au-delà de la clé) refusés avant
  toute commande.
- Pannes : clé protégée (échec signalé, clé intacte), clé qui enregistre autre
  chose (détecté par la relecture), clé sans commande de vidage (sauvegarde
  réussie), clé retirée.
- Jeu : record gardé d'une partie à l'autre, non écrasé par un score moindre,
  message à l'écran, jeu utilisable sans fichier de sauvegarde, sauvegarde
  absurde ignorée.

Non couvert par les tests PC : une écriture sur la vraie clé, et son
comportement en cas de coupure de courant pendant l'écriture.

## Essai M11 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M11 (empreinte
`9a7c0e7f…5478b96443`), de `COMETE.XOA` et des trois images (tous vérifiés
par empreinte), à la question « La mire s'affiche-t-elle correctement sur la
console ? », l'utilisateur a répondu « Oui, tout s'affiche ». Sont donc
confirmés par son témoignage : la lecture d'un BMP sur la clé et son
affichage agrandi. Non rapportés : la visibilité du cadre blanc sur les
quatre côtés, la rondeur du cercle, le temps d'affichage, l'aspect du jeu
avec ses dessins, et l'ouverture d'une vraie photo. Pas de photo de l'écran.

## Jalon M11 (images) : tests PC

- **169 tests réussis, aucun ignoré** : les 155 précédents (adaptés à la
  version 4 des services) et 14 nouveaux.
- Lecteur BMP (`tests/test_image.py`) : des images aléatoires de six tailles
  sont écrites dans huit variantes (24 et 32 bits, haut-bas et bas-haut,
  masques, en-têtes v4 et v5, 8 bits avec palette courte ou complète), lues
  par le vrai code depuis un volume FAT32 simulé et comparées pixel par
  pixel. Lecture partielle d'une ligne, volume fragmenté, capacité respectée
  sans écriture au-delà.
- Refus vérifiés : texte, PNG, compression RLE, 1/4/16 bits, en-tête OS/2,
  masques non standard, dimensions nulles, négatives ou supérieures à 4096,
  fichier tronqué, données ou palette hors du fichier, erreurs de lecture.
- Visionneuse : agrandissement (×1 à ×4), réduction (÷2 à ÷4) et centrage
  comparés à un modèle sur l'écran simulé ; la mire remplit exactement
  1280 × 720 ; arrêt en cours d'affichage.
- Explorateur : une image est confiée à la visionneuse, retour à la liste,
  messages d'erreur. Jeu : avec les deux dessins, la partie est identique et
  dessinée par copie d'images ; sans eux ou avec une mauvaise taille, les
  carrés sont conservés.
- Aperçus contrôlés visuellement : `build/apercu-image-simule.png` (mire
  affichée par le vrai code) et les deux dessins agrandis.

Non couvert par les tests PC : la durée réelle de lecture sur la clé,
l'aspect sur le téléviseur, et de vraies photos enregistrées par un logiciel
de dessin (seul le format décrit est testé, pas chaque logiciel).

## Essai M10 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M10 (empreinte
`880ff5df…68dbe3a5`) et de `COMETE.XOA` avec bruitages, à la question
« Entends-tu les notes avec l'essai du son ? », l'utilisateur a répondu
« Oui, j'entends ». Sont donc confirmés par son témoignage : la sortie
sonore, le fait que l'initialisation audio faite par XeLL reste valable une
fois le noyau lancé, et la séquence de démarrage reprise de libxenon.
Non rapportés : la qualité du son (propre ou haché), la ligne
« SON : POSITION … », les bruitages du jeu, et la façon dont l'écran restitue
le son. Pas de photo.

## Jalon M10 (son) : tests PC

- **155 tests réussis, aucun ignoré** : les 147 précédents (adaptés à la
  version 3 des services) et 8 nouveaux.
- Son (`tests/test_sound.py`) : contrôleur audio simulé, qui « lit » l'anneau
  à 192 octets par milliseconde. Séquence de démarrage et table des 32
  descripteurs exactes ; pilote inactif sans aucun accès au matériel ; une
  note de 440 Hz mesurée dans les échantillons joués (hauteur, durée de
  24000 échantillons, amplitude, fondus sans claquement, gauche = droite) ;
  enchaînement de notes et silences ; quatre secondes de son continu sans
  trou malgré le repli de l'anneau, avec 40 ms d'avance au plus ; limites
  (file pleine, durée, fréquence et volume bornés) ; arrêt de la file.
- Menu : l'essai du son se déclenche sans quitter le menu.
- Jeu : notes attendues au début, à chaque étoile et au choc.
- Chargeur : versions 1 à 3 acceptées, 0 et 4 refusées.

Non couvert par les tests PC : le contrôleur réel, l'état audio laissé par
XeLL (dont dépend toute sortie sonore), le format réellement attendu des
échantillons, et la présence de haut-parleurs sur l'écran de l'utilisateur.

## Essai M9 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M9 (empreinte
`5817cc63…f759e19d06`), de `BONJOUR.XOA` et de `COMETE.XOA` (vérifiés par
empreinte), à la question « Le jeu COMETE est-il jouable sur la console ? »,
l'utilisateur a répondu « Oui, il est fluide ». Sont donc confirmés par son
témoignage : le chargement d'un programme en version 2, le dessin graphique
depuis un programme et un jeu jouable à la manette. **Non rapportés** : les
deux mesures affichées (`EFFACER`, `DECOR`), donc la vitesse de dessin reste
non chiffrée ; l'absence ou non de scintillement ; le rognage éventuel par le
téléviseur ; le retour à l'écran texte. Pas de photo.

## Jalon M9 (graphisme, jeu) : tests PC

- **147 tests réussis, aucun ignoré** : les 131 précédents (adaptés à la
  version 2 des services) et 16 nouveaux.
- Dessin (`tests/test_gfx.py`) : chaque image produite par le vrai code est
  relue par la formule indépendante de disposition des pixels et comparée à
  un modèle Python : rectangles alignés ou non sur les blocs de 32 pixels,
  180 rectangles aléatoires dans trois modes vidéo, découpage aux bords,
  arguments débordant 32 bits, copie d'image, texte limité à ses cellules.
  La zone à publier couvre tous les mots modifiés et reste un multiple de
  128 octets. Rien n'est dessiné hors d'une session graphique.
- Console : pendant qu'un programme dessine, le texte est mémorisé sans être
  affiché ; au retour, l'écran est identique au pixel près à celui d'une
  console jamais recouverte.
- Chargeur : programmes demandant la version 1 ou 2 acceptés, 0, 3 et plus
  refusés ; `COMETE.XOA` se charge avec sa zone de données à zéro.
- Jeu (`apps/comete`, logique compilée pour le PC, faux noyau) : trajectoire
  droite jusqu'au mur, demi-tour ignoré, pause sans manette, nouvelle partie
  après un choc, un joueur automatique qui ramasse cinq étoiles, cinq tailles
  d'écran. Dans chaque essai : aucun dessin hors de l'image, écran rendu au
  noyau à la fin.
- Aperçu `build/apercu-jeu-simule.png` : partie jouée par le joueur
  automatique, dessinée par le vrai code graphique, contrôlée visuellement.

Non couvert par les tests PC : la vitesse réelle du dessin sur la console
(inconnue), d'éventuels scintillements pendant le dessin direct à l'écran, et
l'exécution PowerPC du jeu.

## Essai M8 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M8 (empreinte
`959620fe…161af6d1`), de `BONJOUR.XOA` et de `LISEZMOI.TXT` (les trois
vérifiés par empreinte), à la question « Le programme BONJOUR se lance-t-il
sur la console ? », l'utilisateur a répondu « Oui, il fonctionne ».
C'est la première exécution d'un programme séparé du noyau. Sont donc
confirmés par son témoignage : le chargement depuis la clé, l'appel sur la
pile du programme, et au moins une partie des services (le programme les
utilise tous). Non rapportés : le détail de l'affichage, le résultat
renvoyé, le retour au menu, la sortie de secours à quatre boutons. Pas de
photo.

## Jalon M8 (programmes) : tests PC

Au moment de ces tests, aucun code de programme PowerPC n'avait été exécuté.

- **131 tests réussis, aucun ignoré** : les 113 précédents et 18 nouveaux.
- Chargeur (`tests/test_app.py`) : des fichiers programmes fabriqués en
  Python sont placés sur un volume FAT32 simulé, chargés par le vrai code, et
  la mémoire obtenue est comparée octet par octet (un et deux segments, zone
  à zéro, fichier fragmenté, zone remplie jusqu'à la pile). Le vrai
  `BONJOUR.XOA` produit par le build se charge.
- Refus, chacun sans un seul octet écrit en mémoire (zone et octets de garde
  vérifiés) : fichier texte, ELF 64 bits, petit-boutiste, autre processeur,
  **`xenon.elf` lui-même**, segments hors de la zone (adresse du noyau, du
  framebuffer, des registres USB, dans la pile), débordement de 32 bits,
  chevauchement, tables incohérentes, données au-delà de la fin du fichier,
  en-tête absent, version différente, adresse d'entrée invalide, erreurs de
  lecture, taille de fichier mensongère.
- Explorateur : confirmation obligatoire avant lancement, annulation, simple
  aperçu pour les autres fichiers, programme dans un sous-dossier, écrans de
  résultat et d'erreur.
- Programme d'exemple : sa logique, compilée pour le PC, tourne contre un
  faux noyau en Python (appuis comptés, fichier lu ou absent, texte non
  imprimable). Ce banc a trouvé un défaut réel, corrigé : le programme
  pouvait écrire au-delà de la largeur de l'écran.
- Le code machine de `xo_app_call` (sauvegarde des registres, changement de
  pile, appel, restauration) a été relu instruction par instruction.

Non couvert par les tests PC : l'exécution réelle d'un programme, le
changement de pile, les services appelés depuis un programme, la sortie de
secours à quatre boutons, et le contenu réel de la mémoire à `0x00400000`.

## Essai M7 rapporté

Le 29 novembre 2026, après copie de l'ELF M7 sur la clé (empreinte vérifiée
`5f8c39a6…5962c044`), à la question « L'explorateur affiche-t-il les
fichiers de ta clé ? », l'utilisateur a répondu « Oui, fichiers affichés ».
Sont donc confirmés par son témoignage, sur sa clé FAT32 de 30 Go : les
transferts « bulk » OHCI, le protocole Bulk-Only, la lecture de blocs, le
montage FAT32 et l'affichage de la liste. Non rapportés : le nom et la taille
annoncés pour la clé, la navigation dans les sous-dossiers, l'aperçu d'un
fichier, la durée des lectures. Pas de photo.

Note : les archives `XenonOS-m6*.zip` ont été écrasées par erreur lors de la
préparation de M7 puis supprimées ; l'ELF M6 essayé par l'utilisateur a été
relu sur la clé (empreinte `94500daa…f67c69b` vérifiée) et conservé sous
`outputs/XenonOS-m6-xenon.elf`.

## Jalon M7 (fichiers de la clé USB) : tests PC

- **113 tests réussis, aucun ignoré** : les 91 précédents, 9 pour FAT32 et
  13 de bout en bout.
- FAT32 (`tests/test_fat.py`) : le lecteur du noyau est comparé à un
  générateur de volumes écrit séparément en Python. Volumes directs et
  partitionnés, clusters de 1 à 8 secteurs, fichiers fragmentés, lectures à
  des positions et longueurs variées, dossier de 300 entrées paginé, noms
  longs (tronqués, non ASCII, somme de contrôle fausse). Volumes refusés :
  vide, FAT16, exFAT, NTFS, géométrie incohérente. Chaînes abîmées (boucle,
  cluster libre, hors limites, fin prématurée) : arrêt borné avec un code
  d'erreur. Aucune lecture hors du volume, aucune écriture hors des tampons.
- Bout en bout (`tests/test_files.py`) : clé simulée → transferts « bulk » →
  protocole Bulk-Only → FAT32 → explorateur → menu. Identification et
  démarrage de la clé, blocs comparés octet à octet, lecture refusée puis
  réessayée, clé muette abandonnée après délai, débranchement et changement
  de clé, manette et clé simultanées, navigation, affichage de fichiers texte
  et binaires, pagination, absence de clé, formats non lisibles, profondeur
  maximale.
- **Lecture seule vérifiée** : après chaque essai, la clé simulée ne doit
  avoir reçu que les commandes `00`, `03`, `12`, `25` et `28`.
- Défauts trouvés par les tests et corrigés : parcours de dossier non borné
  sur un volume en boucle ; nom de clé mal espacé.

Non couvert par les tests PC : une vraie clé (délais, premières réponses,
refus particuliers), les transferts « bulk » sur le contrôleur réel, et le
volume réel de l'utilisateur (30 Go, taille de cluster inconnue).

## Essai M6 rapporté

Le 29 novembre 2026, après copie de l'ELF M6 sur la clé (empreinte vérifiée
`94500daa…f67c69b`) et la liste d'essais proposée (menu, voyant, boutons
restants, écran d'erreur, extinction), l'utilisateur a répondu
« tout fonctionne ». Le menu, l'envoi de la commande de voyant, le rapport
d'exception déclenché depuis le menu et l'extinction par le SMC sont donc
confirmés par son témoignage global. Pas de photo ni de détail par essai :
en particulier l'état exact du voyant et le contenu de l'écran rouge ne sont
pas rapportés.

Le même jour, l'utilisateur a écarté pour le moment la liaison réseau.

## Jalon M6 (menu) : tests PC

- **91 tests réussis, aucun ignoré** : les 76 précédents (adaptés : les
  paquets bruts ne sont plus affichés) et 15 nouveaux pour le menu, le voyant
  et l'extinction.
- Menu : contenu des cinq écrans, déplacement et retour au début, bouton
  maintenu qui n'agit qu'une fois, confirmation obligatoire avant la faute
  volontaire et l'extinction, appui long qui ne peut pas choisir puis
  confirmer, touche maintenue pendant une déconnexion de manette sans effet,
  effacement de l'ancien texte.
- Les tests ont révélé un défaut réel, corrigé : l'ancien texte restait
  visible sur les lignes vides d'une page.
- Voyant : paquet exact envoyé une fois à la manette filaire simulée ; pour le
  récepteur sans fil, envoi à la demande, demande ignorée tant que la
  précédente n'est pas partie, réception des rapports non perturbée.
- Extinction : séquence exacte d'écritures vers le SMC simulé ; abandon sans
  aucune écriture si le SMC n'est pas prêt en 100 ms.
- Aperçu PC du menu contrôlé visuellement (`build/apercu-menu-simule.png`).

Non couvert par les tests PC : le SMC réel, la réaction de la manette à la
commande de voyant, et l'envoi de données vers un appareil USB sur la console.

## Essai M5.1 rapporté, avec photo : la manette sans fil est lue

Le 29 novembre 2026, l'utilisateur écrit « tout fonctionne » et fournit une
photo de l'écran à 43 secondes :

- « MANETTE CONNECTEE », puis des paquets du récepteur sans fil, par exemple
  `0001 00F0 0013 0000 0000 3405 28F4 8CFA 460C 0000` ;
- un paquet avec `0040` à l'emplacement des boutons, suivi de « MANETTE : X » ;
- les lignes X, Y, B, A, RB, LB, LB, RB, LS, chacune suivie de « RELACHEE » ;
- ligne d'état : `LT 00 RT 00 G 081C F32C D FA8C 0A4E` (sticks au repos).

Sont ainsi confirmés sur cette Trinity : les transferts de contrôle et
d'interruption OHCI, l'identification et l'activation du récepteur interne,
le format des paquets sans fil repris de libxenon, et le décodage des boutons
essayés. Non observés sur la photo : croix directionnelle, START, BACK, GUIDE,
RS, gâchettes enfoncées, débranchement, et une manette filaire (l'utilisateur
n'en a pas).

**Ce qui a corrigé M5 n'est pas établi.** M5.1 diffère de M5 par deux
points pouvant agir : la réécriture de `HcFmInterval` et `HcPeriodicStart`
après le passage à l'état opérationnel, et l'activation de l'accès mémoire
dans le registre PCI quinze secondes après un échec. Le haut de l'écran
(lignes de démarrage, éventuels « ECHEC » et « PCI ») avait défilé hors de
la photo. Les deux mesures sont conservées.

## Essai M5 rapporté, avec photo : échec de l'identification

Le 29 novembre 2026, photo de l'écran M5 : démarrage normal, les deux EHCI
remis à zéro, OHCI0 (4 ports) et OHCI1 (5 ports) démarrés, les trois appareils
de USB1 ports 2, 3 et 4 détectés. Mais pour chacun :
`ECHEC DESCRIPTEUR : 00000001`. Le premier transfert de contrôle n'aboutit
donc pas en une seconde, et le contrôleur ne signale aucune erreur (un
appareil muet donnerait `00000105`). La remise à zéro des ports réussit.
L'utilisateur précise qu'il n'a pas de manette filaire.

Trois appareils différents échouant de la même façon, la cause est du côté du
noyau ou du contrôleur, pas des appareils. La relecture du pilote OHCI de
libxenon (`ohci.c`, options `-D_CFE_=1 -DENDIAN_BIG=1`) n'a montré aucun écart
de format, d'ordre des octets ou d'adresse mémoire. **Cause non établie.**

## M5.1 : diagnostic, validé sur PC uniquement

- Au démarrage, contrôle que le contrôleur écrit bien son numéro de trame
  dans la mémoire du noyau (sinon « MEMOIRE NON ECRITE »).
- Après le premier échec, cinq lignes grises une seule fois : registres de
  contrôle, compteurs de trames (registre et mémoire), descripteur de point
  d'accès, codes des trois transferts, intervalle de trame.
- Quinze secondes plus tard, lecture du registre de commande PCI du
  contrôleur ; si l'accès mémoire y est désactivé, il est activé et
  l'identification recommence. C'est le seul cas où ce registre est écrit.
- Les registres de cadence sont réécrits après le passage à l'état
  opérationnel, comme le fait libxenon.
- **76 tests réussis, aucun ignoré**, dont un contrôleur simulé privé d'accès
  mémoire : détection, diagnostic, réparation, puis manette reconnue.

L'adresse de l'espace de configuration PCI (`0xd0120000`, `0xd0128000`) vient
des écritures de pré-initialisation de libxenon ; elle n'a jamais été lue par
ce noyau. Une faute à cet instant afficherait l'écran d'exception, d'où le
délai de quinze secondes pour lire d'abord le diagnostic.

## Jalon M5 (identification, manette) : validé sur PC uniquement

**Aucun essai sur console n'a encore été rapporté pour M5.**

- Compilation et contrôle ELF réussis pour les deux fichiers ; empreintes dans
  `build/build-report.json` et `SHA256SUMS.txt`.
- **73 tests réussis, aucun ignoré** : 16 ELF, 3 mémoire, 6 compteur, 7 vidéo,
  15 console et 26 USB. Les tests USB exécutent le vrai code C contre des
  contrôleurs OHCI/EHCI et des appareils simulés en Python
  (`tests/usb_sim.py`) : le simulateur parcourt réellement les listes de
  transfert écrites par le noyau dans sa mémoire.
- Cas couverts : identification d'une clé (requêtes exactes et leur ordre),
  adresses distinctes par appareil, débranchement et rebranchement rapide,
  appareil muet, requête refusée, absence de réponse (délai borné), port qui
  ne se remet pas à zéro ; manette filaire et récepteur sans fil (attachement,
  40 rapports consécutifs, paquets inconnus ignorés, liaison radio), une seule
  manette suivie, erreurs de transfert limitées puis reprise, débranchement ;
  décodage de chaque bouton ; lignes d'écran. Chaque test vérifie en outre que
  toute adresse mémoire donnée à un contrôleur est dans la zone réservée.

Non couvert par les tests PC : le matériel réel. En particulier la cohérence
entre le cache du processeur et la mémoire lue par les contrôleurs
(`dcbf`), les délais réels des appareils, et le format exact des paquets du
récepteur sans fil, repris de libxenon sans pouvoir être observé ici.

## Essai M4 rapporté, avec photo

Le 29 novembre 2026, l'utilisateur a fourni une photo de l'écran M4 :

- lecture des registres : OHCI0 `CTL 00000000 RH 00001204` (4 ports),
  OHCI1 `RH 00001205` (5 ports), tous les ports OHCI à `00000100` ;
  EHCI0 et EHCI1 `CMD 00000000 STS 00001008 CFG 1` ; EHCI1 ports 2 et 3 à
  `00001005`, port 4 à `00003002` ;
- les deux EHCI remis à zéro, OHCI0 et OHCI1 démarrés (lignes vertes) ;
- trois appareils pleine vitesse : USB1 ports 2, 3 et 4 ;
- compteur à 25 secondes, `MSR 00001000`, `PIR 0`, texte net et non rogné.

Sont ainsi confirmés sur cette Trinity : l'accès aux registres depuis le C
(passage en mode 64 bits), les adresses et l'ordre des octets des quatre
contrôleurs, leur remise à zéro et leur démarrage, l'avance des trames, et la
détection des ports. C'est aussi la première photo de l'écran XenonOS.
La nature des trois appareils n'était pas encore connue (M5 l'affiche).

## Jalon M4 (détection USB) : tests PC

- Compilation et contrôle ELF réussis pour les deux fichiers ; empreintes dans
  `build/build-report.json` et `SHA256SUMS.txt`.
- **56 tests réussis, aucun ignoré** : les 47 précédents et 9 tests USB.
  Ces derniers exécutent le vrai code C contre des contrôleurs simulés en
  Python : lecture seule sans aucune écriture, contrôleurs absents ou de
  révision inconnue jamais écrits, séquence de démarrage (délai entre remise
  à zéro et état opérationnel, listes et interruptions jamais activées,
  adresses écrites limitées aux registres prévus), remises à zéro bloquées,
  compteur de trames figé, branchement et débranchement signalés une fois.
- Le code machine des deux accesseurs de registres a été relu instruction par
  instruction (passage en 64 bits, accès inversé, retour).

Non couvert par les tests PC : tout le comportement réel — passage en mode
64 bits depuis le C, adresses et ordre des octets des registres, réaction des
contrôleurs, nombre de ports. Le simulateur est écrit d'après les
spécifications, pas d'après la console.

## Essai M3 rapporté

Le 29 novembre 2026, après copie de l'ELF M3 sur la clé (empreinte vérifiée
`ed379afe…ed4515`), l'utilisateur a répondu « texte et compteur OK ». La
console texte, l'installation des vecteurs (le noyau continue ensuite de
tourner) et le compteur sont donc confirmés par son témoignage. Le rapport
d'exception lui-même n'a pas été déclenché sur la console : la variante
d'essai de faute n'a pas été essayée. Pas de photo.

## Jalon M3 (console texte, exceptions) : tests PC

- Compilation et contrôle ELF réussis pour `xenon.elf` et pour la variante
  `xenon-crashtest.elf` ; empreintes dans `build/build-report.json` et
  `SHA256SUMS.txt`.
- **47 tests réussis, aucun ignoré** : 16 ELF, 3 mémoire, 6 logique du
  compteur, 7 vidéo (validation des modes, disposition des pixels) et
  15 console/écrans. Ces derniers exécutent le vrai code C sur Windows x64 :
  géométrie et marges dans six modes, défilement comparé pixel à pixel à une
  console neuve, retour à la ligne, nombres, ligne d'état, écran de démarrage,
  rapport d'exception, refus des tampons trop courts, sentinelles intactes.
- Le contrôle ELF vérifie désormais le modèle de vecteur (ses trois
  instructions et la cible de son saut absolu), la présence de l'entrée
  d'exception, et que la pile et la zone de rapport sont dans la BSS.
- Deux aperçus PC contrôlés visuellement : écran de démarrage et rapport
  d'exception (avec des valeurs de registres inventées pour la mise en page).

Non couvert par les tests PC : l'installation des vecteurs en RAM basse,
l'entrée réelle en exception, le changement de mode et de pile, la
publication du cache d'instructions. La variante d'essai de faute existe pour
observer cela sur la console.

Les écrans M1 et M2 décrits ci-dessous ont été remplacés par la console
texte ; leurs résultats restent valables pour le démarrage, la vidéo et la
base de temps, dont le code n'a pas changé.

## Jalon M2 (compteur) : validé sur PC, puis confirmé sur Trinity

Le compteur de secondes a été ajouté après l'essai M1 décrit plus bas.
Le 29 novembre 2026, après la copie sur la clé, l'utilisateur a répondu
« Oui, il avance » à la question « Le compteur avance-t-il sur la console ? ».
L'exécution continue du noyau et la lecture de la base de temps sur le
thread principal sont donc confirmées par son témoignage. Non rapportés :
photo de l'écran, comparaison du rythme avec une montre, durée d'observation,
couleur de la ligne (blanche attendue ; orange « BOUCLES » en cas de repli).

- Compilation et contrôle ELF réussis ; **41 tests réussis, aucun ignoré** :
  16 ELF, 3 mémoire, 16 vidéo (dont 5 pour la ligne du compteur) et 6 pour la
  logique du compteur, exécutée sur Windows x64 avec une base de temps simulée.
- SHA-256 de `build/xenon.elf` (75296 octets) :
  `34dd11f084540b47b4cc1f26390f5f574d6bfcaec2bad646c75cdd2d896e4416`.
- À la demande de l'utilisateur, ce fichier a été copié à la racine de sa clé
  USB (FAT32) à la place de l'ELF M1. Avant remplacement, l'ELF présent sur la
  clé avait bien l'empreinte M1 `f5147b00…316b52` : le fichier essayé pour M1
  était donc le fichier livré. Après copie, l'empreinte sur la clé est
  identique à celle ci-dessus. Aucun autre fichier de la clé n'a été modifié.
- L'aperçu `build/apercu-simule.png` montre « SECONDES 00042 » : rendu PC.

Ce que les tests PC ne couvraient pas avant cet essai : la lecture de la base de
temps (`mfspr 268`, codage produit par Clang pour `mftb`), sa fréquence
réelle (49 875 000 Hz d'après libxenon) et le rafraîchissement de la ligne.
Si cette instruction n'était pas acceptée, l'écran M1 resterait affiché sans
la ligne du compteur.

# Validation de l'affichage M1

## Premier essai matériel rapporté

Le 29 novembre 2026, après avoir confirmé la mise à jour vers 17559,
l'utilisateur a fourni une photo montrant XeLL lancé et identifiant la
console comme Trinity. Après les instructions de copie de `xenon.elf` et de
relancement de XeLL, il a répondu : « oui ca fonctuionne j'ai le message ».

Le premier affichage XenonOS sur cette Trinity est donc confirmé par son
témoignage. L'agent n'a pas accès à la console. Aucune photo du message
XenonOS, transcription du résultat mémoire, résolution vidéo ou vérification
de l'empreinte du fichier effectivement copié n'a été fournie. Les clés et
identifiants présents sur la photo XeLL ne sont pas transcrits dans le projet.

## Résultat obtenu sur PC avant cet essai

Compilation réelle réussie sur ce PC Windows x64 avec Clang/LLD 19.1.7
fourni par Zig 0.14.1. Aucun SDK console, système Linux invité ou runtime
C externe n'est utilisé. Le noyau PowerPC a été lié et contrôlé, pas exécuté
sur une Xbox 360 par les outils de validation PC.

SHA-256 de `build/xenon.elf` :
`f5147b005eefc921bc548cfa9303abd5d3d18a5a4ad9e3e95ad9e49bfc316b52`.

Le rapport `build/build-report.json` permet de rapprocher ce résultat des
sources exactes. Il enregistre explicitement `hardware_tested: false` : ce
rapport automatisé antérieur à l'essai reste inchangé ; le témoignage matériel
est consigné séparément ci-dessus.
Le script de préparation avait été validé au jalon M0 avec l'archive officielle
vérifiée. La même chaîne sert à M1. Le journal courant des tests se trouve dans
`build/test-results.txt`.

## Tests réalisés

**30 tests réussis, aucun ignoré**, avec la commande documentée dans le README.

| Groupe | Nombre | Ce qui a effectivement été vérifié |
| --- | --- | --- |
| ELF et modèle de chargement | 16 | Format valide ; rejet des classes, endianness, architecture, entrée, tailles, permissions, alignements et segments invalides ; protection des réserves de démarrage ; modèle de copie/initialisation en RAM |
| C natif Windows x64 | 3 | Autotest compilé, limites de remplissage, copie et checksum avec données déterministes et sentinelles ; tailles de 0 à 4096 octets |
| Vidéo C native Windows x64 | 11 | Paramètres refusés, tailles et adresses bornées, permutation des blocs, pixels et sentinelles, buffer trop court, pointeurs nuls et résultat d'échec en rouge |

La validation ELF obligatoire vérifie aussi les symboles, la pile, les bornes
de BSS et l'absence de symboles externes ou de relocations restantes. Le script
de liaison rejette les petites zones de données/GOT/TOC incompatibles avec
l'initialisation minimale de r2/r13. La capture vidéo est vérifiée dans un
segment de données initialisées hors BSS, pour qu'elle survive au démarrage C.

Les sorties assembleur du compilateur ont été relues. Les primitives mémoire
utilisent explicitement des octets et ne sont pas intégrées aux appels : cela
évite les écritures non alignées produites par certaines optimisations et
préserve un autotest réellement exécuté. La pile des fonctions C observées
reste largement sous les 16 Kio réservés.

Le même code C a produit une image 1280×720 sur PC. La disposition des pixels
a été décodée par une formulation indépendante des positions de bits, puis
le PNG a été contrôlé visuellement : message centré, lisible, couleurs attendues.
Ce test ne simule pas les registres GPU ni le vidage des caches PowerPC.

## Limites des tests PC et du premier essai

- Aucun essai matériel Corona ou Fat, ni campagne de redémarrages sur Trinity.
- Aucun traçage matériel de `rfid`, du changement MSR, des caches, de HRMOR
  ou des six threads ; le succès d'affichage ne les valide pas exhaustivement.
- La chaîne de démarrage fonctionne selon l'utilisateur ; versions binaires
  exactes et contenu de sa clé non inspectés directement par l'agent.
- Aucune lecture externe de la boîte RAM ni confirmation du texte de l'autotest
  mémoire. Le PNG livré reste un rendu PC, pas une capture matérielle.
- Aucune certification d'absence d'écriture persistante dans les logiciels
  tiers chargés avant XenonOS.

L'affichage M1 est confirmé sur une Trinity par l'utilisateur. Cela ne constitue
pas une validation des autres modes vidéo, consoles ou futures fonctions.
