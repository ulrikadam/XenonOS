# L'onglet Jeux (V1.26.0, M158 ; les images : V1.27.0, M159 ; plateformes, favoris, parties gardées : V1.32.0, M164 ; tuiles et logos : V1.33.0, M165 ; pages et recherche : V1.34.0, M166)

**La demande** (8 décembre 2026) : « pour le dossier Games il faudra un
nouvel onglet Jeux », puis « si dans un dossier Games\Emulator il y a des
ROM, elles s'affichent dans le nouvel onglet Jeux, à côté d'Applications »,
avec les images et les fiches du scrap ; « Oui, commence ».

## Sur la clé

```text
Games\
  <un jeu XenonOS>\          son programme .XOA (et sa sauvegarde à côté)
  Emulator\
    <marque>\                logo.png : le logo de la plateforme (V1.33.0, facultatif)
    <marque>\<console>\      les jeux de la console (.nes, ... ou .zip)
      logo.png               le logo de la console (V1.33.0, facultatif)
      gamelist.xml           les fiches (facultatif)
      images\                les images des fiches (étape 2)
      Saves\                 les parties gardées (V1.32.0, écrit par le noyau)
  HomeBrew\                  logo.png : le logo de la carte HomeBrew (V1.33.0)
    <un jeu XenonOS>\        son programme .XOA (V1.33.0 : dans la carte HomeBrew)
    <marque>\<console>\      de même (V1.32.0)
  FAVORIS.TXT                les favoris (V1.32.0, écrit par le noyau)
XENONOS\Emulateurs\NES\XNES.XOA    l'émulateur de la NES (V1.32.0 : aussi dans
XENONOS\Emulateurs\SNES\XSNES.XOA  le dossier de la console) ; celui de la Super Nintendo
```

- Une console apparaît dès que son dossier contient au moins un jeu : un
  fichier de ses extensions, ou un `.zip`. Les noms de dossiers connus
  (n'importe quelle casse) : `Nes`, `Snes`, `N64`, `Gamecube`, `Wii`,
  `WiiU`, `Mastersystem`, `Megadrive`, `Saturn`, `Dreamcast`, `PS1`, `PS2`,
  `XBOX Original`, `XBOX360` ; un autre nom apparaît aussi, sous son nom de
  dossier, avec ses seuls `.zip`. Une console peut aussi être directement
  dans `Emulator` (sans dossier de marque).
- Les fiches sont lues dans `gamelist.xml`, la forme d'EmulationStation
  (celle que remplissent les outils de scrap à partir de ScreenScraper) :
  le nom, le résumé, l'année, le genre, le nombre de joueurs, le
  développeur et l'éditeur. Chaque fiche est reliée à son fichier par son
  chemin (`./nom.zip`), comme la clé écrit les noms longs : coupés à 63
  lettres, une lettre hors de l'ASCII lue comme « ? ».
- L'émulateur d'une console est cherché à côté de ses jeux, puis (depuis
  V1.32.0, l'arborescence de l'utilisateur) dans `XENONOS\Emulateurs\<console>`
  (`NES`, `SNES`...), puis dans `XENONOS\Emulateurs`, puis dans `XENONOS\Programmes` et à la
  racine. La NES a XNES.XOA, la Super Nintendo XSNES.XOA (V1.32.0), la
  Nintendo 64 N64.XOA (V1.48.0 : le portage de mupen64-360, en cours), la
  Master System SMS.XOA (V1.49.1), la Mega Drive MD.XOA (V1.49.2), la Game
  Boy et la Game Boy Color GB.XOA (V1.49.3, un seul programme pour les
  deux), tous trois écrits à part pour XenonOS ; une
  autre console se montre mais dit qu'elle n'en a pas encore.

## Dans le menu

- **L'onglet Jeux**, après Programmes : les consoles d'abord (sur leur
  carte, le nom de la console, et dessous le nombre de jeux, « 12 jeux » ;
  jusqu'en V1.26.0 les deux sur une ligne, que « Super Nintendo » coupait),
  puis les jeux XenonOS du dossier `Games` (un dossier par jeu, comme
  Programmes), puis « Tous les fichiers de la clé » ; onze lignes au plus
  (huit consoles au plus).
- **A sur une console** : la liste de ses jeux, par ordre alphabétique
  (accents et casse mis de côté), sous le nom de leur fiche, sinon celui de
  leur fichier sans extension ni parenthèses. Quatorze par page ; la croix
  un par un, gauche et droite (ou LB et RB) une page ; A la fiche ; START
  jouer ; B l'onglet.
- **Depuis V1.27.0, l'image du jeu choisi** (« pas de photo du jeu ? ») :
  la liste à gauche, à droite l'image de sa fiche (`<image>`, souvent
  `./images/....png`, 800 x 600) et dessous deux lignes : l'année et le
  genre, puis les joueurs et le studio. L'image n'est lue que lorsque le
  curseur s'arrête (150 ms) : on peut descendre la liste vite sans attendre.
  « Image en chargement... » pendant qu'elle vient ; « Pas d'image » quand
  la fiche n'en nomme pas, que le fichier manque ou ne se lit pas.
- **La fiche** : l'image à gauche, à droite l'année, les joueurs, le genre,
  le développeur et l'éditeur, puis le résumé ; A ou START jouer, B la
  liste à la même place. Depuis la V1.50.0 : sous le titre, la console d'où
  vient le jeu (« Nintendo · Super Nintendo ») ; sous l'image, un bandeau
  avec le logo de la console (son `logo.png`, sinon celui de sa plateforme),
  son nom et « Favori » ; à droite, un tableau (Année, Joueurs, Genre,
  Développeur, Éditeur ou Studio, Fichier), puis le résumé en un
  paragraphe coupé par « ... » ; « Partie sauvegardée » en vert, en bas.
- **Jouer** : un `.zip` est ouvert par le noyau (le premier jeu de la
  console qu'il contient, décompressé, son contrôle CRC-32 vérifié) et le
  jeu est donné à l'émulateur comme document, comme un son à Pulsar ou un
  film à Cinéma. L'émulateur fini normalement, on revient à la liste.

## Plateformes, HomeBrew, favoris, parties gardées (V1.32.0, M164)

**La demande** (8 décembre 2026) : « dans l'onglet Jeux ne mets pas NES et SNES
mais d'abord la plateforme puis le modèle de console, pareil pour homebrew »,
« il faut pouvoir enregistrer l'état du jeu quand on le quitte et aussi mettre
des jeux en favoris », et les émulateurs rangés dans `XENONOS\Emulateurs\NES` et
`XENONOS\Emulateurs\SNES`.

- **L'onglet** montre une carte par plateforme (le dossier de marque de
  `Games\Emulator` : « Nintendo », dessous « 2 consoles ») ; A ouvre sa page,
  ses consoles et leurs nombres de jeux ; A sur une console, sa liste ; B
  revient par le même chemin. Une console posée directement dans `Emulator`
  garde sa propre carte. Puis les jeux XenonOS, puis **une carte HomeBrew**
  (`Games\HomeBrew`, rangé de la même façon) : ses plateformes, puis leurs
  consoles. **Les favoris** ont la première carte dès qu'il y en a.
- **Y** sur un jeu (dans une liste ou sur sa fiche) : favori, ou plus favori ;
  une étoile (`*` sur l'écran texte) le marque dans les listes. La carte
  Favoris réunit ceux de toutes les consoles (64 au plus, ceux qui ne sont plus
  sur la clé sont omis ; leurs fiches et images ne sont pas lues dans cette
  liste). Depuis la V1.50.0, chaque ligne des favoris dit sa console à
  droite, le haut dit « 5 jeux · 3 consoles », et la console du jeu choisi
  est écrite en doré sous son image. Le fichier `Games\FAVORIS.TXT` est réécrit en entier à chaque
  changement : une ligne par jeu, `dossier de sa console|fichier|nom`.
- **Une partie gardée** : quand on quitte un jeu (bouton Guide › Arrêter, ou
  LB + RB dans l'émulateur, puis A), l'émulateur garde l'état de toute la
  machine et la mémoire de la cartouche ; le noyau les écrit dans
  `Saves\<nom du fichier du jeu>.sta` et `.srm`, dans le dossier de sa
  console. La fiche dit alors « Partie sauvegardée » : **A la reprend, X
  recommence** ; START dans la liste la reprend aussi.
- **Comment** : les services de la version 16 (`include/xo_app.h`,
  `game_store`, `game_fetch`, l'ordre `XO_ORDER_QUIT`), donnés au seul
  émulateur du jeu lancé par l'onglet ; c'est le noyau qui nomme les
  fichiers, jamais le programme ; 1 Mo au plus ; l'état n'est rendu que si
  l'on a choisi de reprendre. Arrêter depuis le bouton Guide envoie
  l'ordre, et le noyau attend que le jeu ait fini seul (15 s au plus, puis il
  l'arrête comme avant). Chaque fichier est écrit en entier par l'écrivain de
  la clé (`xo_disk_key_replace`) : le nouveau à côté (`.new`), l'ancien effacé,
  le nouveau renommé : une coupure laisse l'ancien ou le nouveau, jamais aucun
  des deux (`tests/test_v1320.py`). Depuis la V1.42.0 la suite est dans
  l'écrivain lui-même (`xo_fatw_replace`), coupée à chaque écriture par les
  essais, deux fois de suite : un nouveau fichier resté seul prend d'abord
  son nom, et deux noms restés sur les mêmes grappes ne s'abîment plus
  (`tests/test_v1420.py`).
- **Les émulateurs** (programmes à part, `outputs/XNES-v1.1.zip` et
  `outputs/XSNES-v0.6.zip`, tirés des versions 1.0 bêta et 0.5 de
  l'utilisateur, GPL-2.0) : l'image agrandie par la puce graphique (comme XNES
  0.3), l'état gardé et repris, la mémoire de cartouche gardée par jeu (plus
  la limite de 496 octets), une question avant de quitter par LB + RB (Back +
  LB + RB pour XSNES), les textes en français. Leurs essais sur PC : 120 images
  jouées, l'état gardé, 60 de plus, l'état repris et les 60 rejouées : la même
  image, octet pour octet ; un état d'un autre jeu ou tronqué est refusé.

## Tuiles, HomeBrew, logos, fiches des favoris (V1.33.0, M165)

**La demande** (8 décembre 2026, après l'essai de V1.32.0) : « une fois entré
dans Nintendo je n'aime pas le mode liste, je préfère des tuiles », « à côté
de Nintendo il n'y a pas HomeBrew, [son jeu] doit se trouver dedans »,
« dans Favoris pas d'image ni de description », « j'ai aussi ajouté à chaque
fois logo.png, qui doit s'afficher sur la tuile ».

- **Des tuiles** : la page d'une plateforme (et celle de HomeBrew) montre ses
  consoles en tuiles, comme les cartes de l'onglet : une rangée jusqu'à cinq,
  deux jusqu'à dix, trois au-delà (16 au plus) ; la croix va de tuile en
  tuile (gauche, droite, haut, bas), A ouvre, B revient ; la souris
  montre et choisit une tuile. L'écran texte (pour le PC) garde ses lignes.
- **HomeBrew à côté des plateformes** : les jeux XenonOS (`Games\<un jeu>` et
  maintenant aussi `Games\HomeBrew\<un jeu>`) ne sont plus des cartes à part :
  ils sont dans la carte HomeBrew (« 1 jeu, 1 console »), en premières tuiles
  de sa page, sous leur propre nom (celui de leur pictogramme, sinon celui de
  leur dossier, sans « HomeBrew/ »), puis ses plateformes. La carte est là dès
  qu'il y a un jeu XenonOS ou une console dans `Games\HomeBrew`.
- **Les logos** : un `logo.png` dans le dossier d'une plateforme, d'une
  console ou de HomeBrew s'affiche sur sa carte et sur sa tuile, au-dessus de
  son nom. Le noyau le lit **une fois par clé**, sans jamais l'écrire ; sa
  transparence est gardée (le canal alpha, ou la transparence d'une palette)
  et le fond de la carte se voit au travers ; il est mis à la taille de la plus
  petite tuile (120 x 74 points en 720 lignes, 180 x 110 en 1080) en faisant la
  moyenne des points qu'il couvre, chaque couleur comptée selon ce qu'on en
  voit (`xo_games_scale_clear`). Refusé sans bruit : plus de 1 Mo, plus de
  1 024 x 1 024 points, pas un PNG. Ce sont **les fichiers de l'utilisateur** :
  le noyau ne dessine ni ne copie aucun vrai logo (ce sont des marques).
- **Les favoris ont leur image et leur fiche** : la liste des favoris est
  rangée console par console, et la fiche (`gamelist.xml`) de la console du
  favori choisi est lue quand le curseur s'y arrête ; l'image vient du dossier
  de sa console, comme dans sa propre liste.
- **Comment** : `xo_png_transparency` (`kernel/png.c`) n'est mis qu'autour du
  décodage d'un logo ; les autres images restent comme avant, posées sur du
  noir. L'octet du haut de chaque point dit sa transparence (255 : invisible),
  `xo_paint_picture` en tient compte ; les images d'avant ont cet octet à 0
  (`tests/test_v1330.py`).

## Pages et recherche dans une liste (V1.34.0, M166)

**La demande** (9 décembre 2026) : « dans les listes des ROM c'est difficile de
naviguer : ajoute les boutons RB/LB pour changer de page, et une touche pour
ouvrir le clavier et lancer une recherche (on réutilisera ça quand on
implémentera les connexions serveur/réseau) ».

- **LB et RB** : la page d'avant, la page d'après (14 jeux par page), le
  curseur sur son premier jeu ; après la dernière page on revient à la
  première, et l'inverse. La ligne sous le titre dit « 40 jeux · page 2 sur
  3 ». Gauche et droite avancent toujours de 14 lignes.
- **X : chercher** : le clavier de l'écran s'ouvre (la manette ou un clavier
  USB) ; START cherche, B renonce. Sont gardés les jeux dont le nom contient
  **chaque mot** tapé, n'importe où, sans compter les majuscules ni les
  accents (« ete course » trouve « Course de l'été »). La ligne sous le titre
  dit ce qui a été tapé et « 3 jeux sur 40 » ; les pages, la fiche, START,
  Y et les images marchent comme dans la liste entière. X encore : une autre
  recherche, la précédente déjà écrite ; rien de tapé : toute la liste.
  **B** rend d'abord toute la liste, le curseur sur le jeu où il était ; B
  encore : retour.
- **Pour plus tard** : le clavier est demandé par une question de texte
  générale (`XO_MENU_ASK_TEXT`, `XO_TEXT_*` dans `include/menu.h`) ; une
  connexion à un serveur demandera son nom ou son adresse de la même façon.
  Ce qui est tapé pour une recherche n'est jamais écrit au journal ni sur la
  clé, et la copie est effacée aussitôt.

## Ce qui est refusé, et ce qui est dit

Sur la fiche, en orange : pas encore d'émulateur pour cette console ;
l'émulateur absent de la clé ; un lecteur (Pulsar, Cinéma) qui attend
derrière le menu avec son document ; une archive trop grande (8 Mo) ou dont
le jeu dépasse 4 Mo, une archive sans jeu de la console, abîmée (contrôle
faux), protégée ou ZIP64. Un jeu en fichier simple n'a pas de limite depuis
V1.48.1 : le noyau ne le lit pas, l'émulateur le lit lui-même sur la clé
(avant, tout jeu de plus de 4 Mo était refusé, « Jeu trop grand. » : les
jeux N64 font 8 à 64 Mo). Depuis V1.27.0, au journal, une image refusée
(« JEUX : IMAGE REFUSEE, CODE .. », trois fois au plus), jamais son nom.

## L'image, comment elle vient (V1.27.0)

- Le chemin de `<image>` est suivi depuis le dossier de la console : ses
  dossiers (quatre morceaux au plus, `.` et les morceaux vides ignorés), puis
  le fichier, écrits comme la clé écrit les noms longs ; `..` est refusé :
  jamais au-dessus du dossier de la console (`xo_cards_image`). Le dossier des
  images est listé une fois par console (2 048 fichiers au plus).
- Un PNG ou un JPEG de 2 Mo au plus, lu par morceaux (1 Mo depuis V1.27.1),
  un à chaque tour de la boucle du noyau (le menu reste vif), puis décodé et mis à la
  taille du cadre par un fil d'aide (`game_picture_job`) : 1 024 x 1 024
  points au plus une fois décodée ; plus grande, elle est réduite en faisant
  la moyenne des points qu'elle couvre ; plus petite, agrandie d'un nombre
  entier de fois (`xo_games_fit`, `xo_games_scale`). Le cadre : 452 x 320
  points en 720 lignes, 678 x 480 en 1080.
- Le noyau emprunte une seule fois environ 16 Mo pour tout cela, rendus quand
  on quitte la liste et avant de lancer un jeu ; deux images en alternance :
  celle qui est montrée n'est jamais réécrite. Une image demandée pour une
  autre ligne ou une autre console, entre-temps, est jetée.
- **V1.27.1** (« elle s'affiche mais pas rapide ») : le dossier des images trouvé
  une fois par liste, ses noms lus d'un coup (et la clé ne relit plus un dossier
  depuis son début à chaque morceau, `kernel/fat.c`) ; les **six dernières
  images gardées**, redonnées tout de suite ; pendant que le curseur reste sur
  un jeu, **les images des jeux voisins préparées d'avance** (en dessous,
  au-dessus, deux en dessous), lues par morceaux de 256 Ko ; l'arrêt du
  curseur ramené à 90 ms. Le journal dit le temps des huit premières.

## Sûreté

Tout ce qui vient de la clé est lu sans confiance (`kernel/games.c`) : la
fiche, l'archive et les noms ; rien n'est lu ni écrit au-delà de ce qui a
été donné, quoi que dise le fichier (`tests/test_v1260.py` lit 1 500 fiches
et 1 500 archives abîmées). Depuis V1.32.0 le noyau écrit sur la clé les
favoris et les parties gardées, rien d'autre, par l'écrivain de la clé (rien
de protégé). Le journal ne nomme jamais un jeu. L'émulateur ne reçoit que son jeu, lu seulement par
lui (`api_doc_read`), rendu à sa fin.

## Pas encore fait

Nos pictogrammes de consoles pour les cartes sans `logo.png` (jamais les vrais
logos, qui sont des marques). Des vignettes pour chaque ligne de la liste
(aujourd'hui, seule l'image du jeu choisi). Plusieurs emplacements de partie
par jeu.

**Les jeux qui ne démarrent pas ou restent noirs** (essai sur PC le
8 décembre 2026) : les causes trouvées sont dans les cœurs des émulateurs
(des « mappers » que XNES ne connaissait pas, le processeur du son de
XSNES), pas dans le noyau : à corriger dans XNES et XSNES, des programmes à
part qui ne sont pas dans ce dépôt.

## Les images des jeux sur leurs tuiles (V1.80.0)

Dans la disposition « arc », les jeux d'une console sont des tuiles
(V1.77.0). Chaque tuile montre maintenant **l'image du jeu**, celle que sa
fiche nomme (la même que la page montre en grand pour le jeu choisi),
coupée à la forme de la tuile (190 × 102 points), ses coins arrondis.

Chaque image lue et décodée pour un jeu donne aussi sa tuile, par le même
travail, sur un fil d'aide. L'ordre : le jeu choisi, ses voisins, puis les
autres tuiles de la page, une à la fois pendant que le curseur se repose.
Une tuile dont l'image n'est pas encore prête garde son image dessinée ; un
jeu sans image la garde toujours. 48 tuiles sont gardées, dans la mémoire
déjà prêtée aux images des jeux (3,7 Mo de plus), rendue en quittant Jeux.

Limite : dans les Favoris, seules les tuiles des jeux de la console du jeu
choisi ont leur image (les fiches d'une seule console sont lues à la fois).

Sur la console : pas encore essayé ; le temps pour remplir une page est à
lire dans le journal (`JEUX : IMAGE LUE EN ... MS, PREPAREE EN ... MS`).

## Un vrai CD PlayStation dans le lecteur (V1.82.0)

Le disque mis dans le lecteur est annoncé (V1.79.0) ; si c'est un disque
PlayStation, A le lance dans `PS1.XOA` (cherché comme pour les jeux de la
console PlayStation : à côté des jeux, dans `XENONOS\Emulateurs\PS1`, dans
`XENONOS\Emulateurs`, puis dans `XENONOS\Programmes`), avec ses réglages de Réglages ›
Émulateurs. Il n'entre pas dans « Reprendre » (il peut ne plus être dans le
lecteur) et n'a pas de partie gardée. Détails : [DISQUE.md](DISQUE.md).

Depuis la V1.82.1, l'émulateur lit son BIOS et ses autres fichiers sur la clé
d'où il a été lancé, même quand le navigateur montre le disque du lecteur
(avant, il ne trouvait plus son BIOS dès qu'un CD avait été ouvert).

