# Les thèmes de l'interface (V1.52.0)

Demandé par l'utilisateur le 12 décembre 2026 : « les thèmes, ce serait pas
mieux de les dissocier du noyau pour en créer autant que l'on veut ? »,
puis « Oui, commence ».

## Ce que c'est

- **Un thème est un dossier sur la clé**, dans `XENONOS\Themes` : on en ajoute,
  on en change ou on en partage sans toucher au noyau. Le noyau en montre
  16 au plus, dont le nom de dossier fait 12 signes au plus.
- **Il ne contient jamais de code** : seulement un fichier de couleurs,
  `THEME.TXT`, et s'il le veut une image de fond, `FOND.JPG` ou
  `FOND.PNG`. La façon de dessiner reste celle du noyau.
- **Arc est le thème de départ** depuis la V1.86.0 (« mettre le thème Arc en
  principal de base ») : une clé neuve, ou dont `REGLAGES.SAV` est vide ou
  plus ancien que les thèmes, démarre avec Arc si son dossier est là. Un
  choix déjà fait est gardé, Classique compris.
- **Classique**, l'interface d'avant, reste dans le noyau. C'est le repli
  quand le dossier choisi manque ou que son fichier ne se lit pas. Une
  couleur qu'un thème ne donne pas reste celle de Classique.
- **Le choix** se fait dans Réglages › Personnalisation › Thème (le bouton A
  passe au suivant, Classique d'abord). Il est gardé dans `REGLAGES.SAV`
  (version 9), par le nom du dossier.

## Les thèmes écrits

Dans `themes/` du projet, copiés dans `XENONOS\Themes` de la clé. Depuis la
V1.71.0 (« je souhaite que tu dessines tout le thème […] un système 100 %
fini »), chacun a **son image de fond, dessinée de zéro** (aucune image prise
ailleurs, rien qui reprenne une console du commerce), une palette accordée à
l'image et le verre dépoli :

| Dossier | Nom | Ce qu'il montre |
|---|---|---|
| (dans le noyau) | Classique | L'interface d'avant, sans fichier : le repli quand le thème choisi manque |
| `Horizon` | Horizon | Un ciel au crépuscule et des collines (V1.64.0 ; le choix de l'utilisateur, gardé tel quel) |
| `Couchant` | Coucher de soleil | Le soleil qui se couche sur une mer calme, son chemin de lumière sur l'eau |
| `Neon` | Néon | Un soleil rayé sur l'horizon, un sol de lignes qui y court, les titres en capitales |
| `Douce` | Évolution douce | De larges lumières violettes, bleues et roses, comme de la soie ; **une couleur par section**, des pastilles derrière les pictogrammes |
| `Vitrine` | Vitrine | L'Accueil en vitrine ; les lumières d'une ville, la nuit, floues derrière une vitre |
| `Tuiles` | Tuiles vivantes | L'Accueil en tuiles, une couleur par section ; des facettes de bleu profond, comme du papier plié |
| `Aurore` | Aurore | Des rideaux de lumière verte et violette sur des montagnes enneigées |
| `Abysses` | Abysses | L'eau profonde : la lumière tombe de la surface, des poussières dérivent |
| `Foret` | Forêt | Des sapins dans la brume, rang derrière rang, la lumière du matin |
| `Minuit` | Minuit | Presque rien : la courbe d'un monde dans le noir, un fil de lumière bleue |
| `Braise` | Braise | La fin d'un feu : des étincelles qui montent, la lueur des braises |
| `Cosmos` | Nébuleuse | Des nuages de gaz roses et bleus, et les étoiles au travers |
| `Clair` | Clair | **Un thème clair** : des textes sombres sur des collines pâles |
| `Arc` | Arc | Le bord d'un monde à l'aube ; **sa propre disposition** : les sections sur un arc (V1.74.0, plus bas) |

**Comment ils sont faits.** `work/fonds_themes.py` dessine les images (numpy
et Pillow : dégradés, nuages de bruit, lueurs, silhouettes ; un grain d'un
niveau pour qu'un dégradé gardé en JPEG ne montre pas de bandes), en
1280 × 720, JPEG simple (pas de balayage progressif), 55 à 190 Ko chacune.
`work/themes_ecrits.py` écrit les `THEME.TXT` depuis une seule table. Les
relancer refait les mêmes fichiers.

**La règle de chaque image** : calme et sombre sous la barre du haut, le
titre et la ligne des touches (les textes y sont posés à même l'image), sa
lumière au milieu, là où le verre dépoli des cartes la montre. Le thème Clair
suit la même règle à l'envers : pâle partout, des textes sombres.

**La lisibilité est mesurée** (`work/lisibilite_themes.py`, et
`tests/test_v1710.py` qui la garde) : le rapport de contraste des textes avec
ce qu'il y a dessous vaut au moins 4,5 sous la barre, le titre, les touches et
sur une plaque de verre dépoli posée n'importe où sur l'image.

**Un thème à soi** : un dossier de huit signes au plus dans `XENONOS\Themes`,
un `THEME.TXT`, et si l'on veut un `FOND.JPG` ou `FOND.PNG`. Seize thèmes au
plus sont listés.

## Le fichier d'un thème

`THEME.TXT`, en Latin-1, une couleur par ligne :

```
nom=Coucher de soleil
; une note
fond_haut=#1A0F2E
carte=#2B1636
jeux=#FFB347
```

- **`nom=`** donne le nom montré dans Réglages ; sans lui, le nom du dossier.
- **Une couleur** s'écrit `#RRVVBB` ou `RRVVBB` (hexadécimal). Une valeur
  qui n'est pas une couleur est ignorée, comme une clé inconnue.
- **Les clés** s'écrivent en minuscules ou en majuscules ; les espaces
  autour de `=` sont permis. Une ligne commençant par `;` est une note.
- **Taille** : 16 Ko au plus.

| Clé | Ce qu'elle colore | Classique |
|---|---|---|
| `fond_haut`, `fond_bas` | Le dégradé du fond, en haut et en bas | `#0B1026`, `#17143C` |
| `voile1`, `voile2`, `voile3` | Les vagues ou les bandes de lumière du fond animé | `#4F5CFF`, `#8F7BFF`, `#36B8FF` (aurore : `#6E5AFF`, `#36B8FF`, `#A078FF`) |
| `texte` | Le texte | `#E8ECF8` |
| `texte_vif` | Le texte en avant (titre, onglet choisi) | `#FFFFFF` |
| `texte_doux` | Le texte discret | `#8090B0` |
| `sombre` | Le voile des fondus | `#05060D` |
| `carte` | Les cartes | `#17183F` |
| `bord` | Le bord des cartes et des cadres | `#2A2F55` |
| `pastille` | Les pastilles (LB, RB…) | `#2A2F55` |
| `panneau` | Les panneaux des pages | `#0E1230` |
| `accent` | L'accent : cadre de la carte choisie, onglet, jauges | La couleur de Réglages (violet : `#8F7BFF`) |
| `accent_clair` | Sa forme claire (les pictogrammes) | Selon la couleur de Réglages |
| `carte_choisie` | Le fond de la carte choisie | Selon la couleur de Réglages |
| `ligne_choisie` | Le fond de la ligne choisie d'une page | Selon la couleur de Réglages |
| `accueil`, `programmes`, `jeux`, `multimedia`, `fichiers`, `reglages`, `systeme` | L'accent de cette section et de ses pages | Aucune : l'accent |

**Une couleur par section** : quand un thème la donne, elle remplace
l'accent dans cette section ; sa forme claire et les fonds choisis en sont
tirés. **Sans `accent` ni couleur de section**, la couleur choisie dans
Réglages › Personnalisation › Couleur de l'interface reste celle du menu.

Les couleurs d'alerte (orange, rouge, vert, or) ne changent pas : elles
disent quelque chose.

## Le relief (V1.53.0)

Demandé par l'utilisateur le 12 décembre 2026 : « écris-les », à propos
des quatre brouillons de `work/maquettes/interface-brouillons.html`. Les
brouillons A (Néon) et D (Évolution douce) sont devenus des thèmes grâce à
ces clés de plus :

| Clé | Ce qu'elle fait | Classique |
|---|---|---|
| `halo` | La lumière autour de la carte choisie, de 0 (aucune) à 255 | 0 |
| `grossir` | Combien la carte choisie grandit, en points de l'écran 720p, de 0 à 12 (V1.54.1 : 32 avant) | 8 |
| `animation` | `douce` : les cartes arrivent l'une après l'autre quand on change de section ; `vive` : en plus, le halo de la carte choisie respire ; `non` (V1.54.1) | `non` |
| `glissement` | `oui` : quand la section ou la page change, la puce fait sortir l'ancien contenu d'un côté et entrer le nouveau de l'autre, une image à chaque rafraîchissement de l'écran ; `non` : comme avant, le processeur décale les cartes (V1.63.0) ; `fondu` : l'ancien contenu se fond sur place pendant que le nouveau apparaît (V1.65.0) | `oui` |
| `fond_mouvement` | `lent` : l'image de fond du thème, posée par la puce, bouge lentement ; `non` : elle reste immobile (V1.64.0) | `lent` |
| `ombre` | L'ombre sous les cartes, de 0 à 255 | 0 |
| `verre` | Combien les cartes sont pleines, de 0 à 255 ; donné, un filet clair en haut de chaque carte | 200 |
| `pastilles` | Un disque de la couleur de la section derrière chaque pictogramme : `oui`, `non`, ou de 0 à 255 | `non` |
| `titres` | `capitales` : le titre de la section en capitales espacées ; `normaux` | `normaux` |
| `fond_anime` | Le style du fond que le thème veut : `les_deux`, `vagues`, `lumieres`, `aurore`, `fixe` | Celui de Réglages |

Quand un thème donne `fond_anime`, il passe avant le réglage Fond animé.
Le petit son à chaque déplacement du brouillon A viendra avec les sons
des thèmes.

### Revu après l'essai (V1.54.1)

L'utilisateur, le 12 décembre 2026 : « c'est pas mal mais il faut
nettement les améliorer : design, animation, texte et icône qui
dépasse ». Ce qui a changé :

- **Rien ne déborde** : la carte choisie grandit de 12 points au plus et
  son halo fait 9 points, dans l'espace entre deux cartes ; les pastilles
  sont des carrés arrondis, le pictogramme remonte et le texte descend
  pour leur laisser la place ; le filet du verre est à l'intérieur du
  bord ; le bouton Reprendre a la hauteur de son texte et un petit
  pictogramme ; les pictogrammes des tuiles sont petits, dans leur coin.
- **Le mouvement** : la clé `animation` (entrée des cartes, halo qui
  respire) ; les lumières du fond prennent les couleurs des voiles du
  thème.
- **Le dessin** : la Vitrine montre à droite la console du dernier jeu
  (son logo, sinon une manette) ; les tuiles disent la température et la
  charge par deux jauges, et le dernier jeu a son bouton Reprendre.

## Le menu par la puce : les glissements (V1.63.0)

Demandé le 15 décembre 2026 (« Thèmes par la puce », puis « Oui, étape 1 »).
Jusque-là, tout ce qui bouge dans le menu est redessiné par le processeur à
chaque image : 16 à 21 ms de dessin, puis 7 à 10 ms pour montrer l'image,
soit environ 30 images par seconde sur un écran qui en montre 60.

**Ce que fait la V1.63.0.** Quand on change de section ou qu'on ouvre ou
quitte une page, la nouvelle face est dessinée une seule fois, telle
qu'elle sera au repos, sur un second calque. La puce pose alors l'ancienne
face et la nouvelle côte à côte et les déplace, une image à chaque
rafraîchissement de l'écran ; le processeur ne redessine aucune face
pendant ce temps. Le haut de la face ne bouge pas : la barre du haut, et
entre deux sections les onglets aussi.

- La face est coupée le long d'une ligne où rien n'est dessiné : la ligne
  136 (sur 720) entre deux sections, la ligne 74 vers ou depuis une page.
  Le noyau le vérifie à chaque fois sur la liste de ses ordres de dessin ;
  si quelque chose traverse la coupe (une question posée sur toute l'image),
  la face change comme avant.
- Rien de nouveau ne va à la puce : le code de libxenon, ses deux
  programmes de dessin, des objets placés par leur pose.
- **Vérifié à chaque démarrage** : des points connus sont dessinés
  déplacés, puis relus ; la puce ne fait glisser que s'ils reviennent au bon
  endroit (`INTERFACE PAR LA PUCE : GLISSEMENTS VERIFIES`). Sinon, tout
  reste comme avant.
- Pas de glissement : pendant le repos, pendant la reconnexion Wi-Fi du
  démarrage, si « Animations des pages » est sur Non, ou si le thème dit
  `glissement=non`.
- **Avec une souris** (V1.63.1) : son pointeur est une petite image posée
  par la puce, vérifiée au démarrage elle aussi ; la face glisse sous lui.
  Si cette vérification échoue, le pointeur reste dessiné sur la face et il
  n'y a pas de glissement tant qu'il est à l'écran.
- Le journal dit, toutes les 10 s où il y en a eu : `GLISSEMENTS : n SUR n,
  IMAGES n, AU PLUS n MS, SANS : SOURIS n, COUPE n, AUTRE n`.

Un aperçu se fabrique sur PC avec le vrai dessin du noyau :
`work/apercu_glissement.py`.

**La suite prévue**, une version par étape, chacune essayée sur la console :

1. les glissements par la puce (V1.63.0) ;
2. le fond par la puce (V1.64.0) : l'image du thème à la taille de l'écran,
   en mouvement lent, au rythme du fond animé ;
3. un programme de dessin « image × poids », vérifié au démarrage (V1.65.0) :
   le fondu pendant les glissements ; les teintes viendront avec l'étape 4 ;
4. la carte choisie posée par la puce (V1.66.0) : elle grossit et l'ancienne
   s'efface sans que la face soit redessinée ; chaque carte à part, plus
   tard ;
5. la ligne choisie des pages (V1.67.0) et la tuile choisie de l'accueil en
   tuiles (V1.68.0) posées par la puce ; le verre dépoli (V1.69.0 :
   `verre_depoli=oui` dans THEME.TXT, avec une image de fond : les cartes, les
   tuiles et les panneaux la laissent voir, floue). Les textes et les
   pictogrammes par la puce ne sont pas faits : mesurés le 15 décembre 2026,
   ils ne sont que 3 à 7 % du dessin d'une face ; la V1.70.0 accélère à la
   place ce qui coûtait (effacer le calque, les plaques, les cadres).

## Les dispositions de l'accueil (V1.54.0)

Demandé par l'utilisateur le 12 décembre 2026 (« Oui, continue ») : les
brouillons B et C. Une clé de plus, `disposition`, change l'organisation
de l'Accueil (les autres sections restent comme avant) :

- **`disposition=vitrine`** (brouillon B) : le dernier jeu lancé en grand,
  sa console, « Reprendre là où vous en étiez. » et un bouton
  **Reprendre** ; dessous, les autres cartes en une rangée, avec leur
  reflet. Haut et bas vont du bouton à la rangée.
- **`disposition=tuiles`** (brouillon C) : « Bonjour » ou « Bonsoir »
  selon l'heure, la date, une grande horloge ; puis les cartes en tuiles
  de la couleur de leur section, qui disent ce qui se passe : le dernier
  jeu (tuile double), la clé branchée ou non, le nombre de programmes, le
  Wi-Fi connecté ou non, la température et la charge du processeur. Les
  tuiles suivent les rangées de la croix.
- **`disposition=classique`**, ou rien : l'Accueil d'avant.
- **`disposition=arc`** (V1.74.0, l'ébauche « Arc » choisie par l'utilisateur
  le 16 décembre 2026) : **toutes** les sections, pas seulement l'Accueil.
  Plus de rangée d'onglets : les sept sections sont des disques posés sur un
  arc qui fait le tour, le bord d'un monde que montre l'image du thème (son
  sommet à 548 points sur 720, son rayon 1 400 : `ARC_APEX` et `ARC_RADIUS`
  de `kernel/shell.c` ; l'image doit montrer ce bord-là). La section choisie
  est au sommet, plus grande, dans sa couleur, son nom dessous. Au-dessus :
  sa place dans la ronde (« 2 / 7 »), son nom, les raies de lumière du xénon
  (la marque de l'interface), et ses entrées en cartes basses et larges, le
  pictogramme à gauche (au-dessus du nom quand elles sont étroites), sur une
  ou deux rangées comme la croix les parcourt. Changer de section fait
  tourner l'arc. LB et RB, la croix et A font ce qu'ils faisaient. Le thème
  met `glissement=fondu` et la carte choisie n'est pas posée à part.

  **V1.76.0, l'accueil de l'ébauche** : le nom de la section est écrit en
  **grandes lettres fines** (87 points de haut), sa place au-dessus en
  petites capitales espacées. Ses entrées sont **une seule rangée de cinq
  cartes** de 200 sur 128 (marges de 96 points) ; une section qui en a plus
  fait glisser la rangée sous la carte choisie. Chaque carte est une
  **image dessinée par le noyau** (`kernel/art.c` : douze motifs en formes
  entre deux couleurs, le bas assombri pour le nom et ce qui est dit
  dessous) : la couleur de la section, ou l'une de ses deux teintes
  voisines, pour une carte reconnue à son pictogramme ; des couleurs à lui
  pour un jeu ou un programme, tirées de son nom. L'**Accueil commence par
  les cinq derniers jeux** lancés (« Reprendre »). Un thème n'a rien à
  fournir pour ces images : elles ne sont pas des fichiers.

  **V1.77.0** : « Reprendre » garde aussi les **films et la musique** (la
  clé, le disque dur, le lecteur réseau ; pas un disque du lecteur), et un
  film montre sous sa carte **où il a été laissé** (lu dans la sauvegarde de
  Cinéma, qui propose de reprendre là). Les **jeux d'une console sont en
  tuiles**, quatre de large et trois rangées par page, avec à gauche les
  **onglets** (Favoris et chaque console) : gauche depuis la première
  colonne y mène, haut et bas choisissent, A ouvre. Avant qu'un programme
  démarre, **l'image de ce qui est lancé prend tout l'écran** (par la puce),
  puis son nom s'affiche. Les pages de Multimédia et de Fichiers restent des
  listes.

  **V1.78.0** : les **sous-menus de Réglages** sont des pages de l'ébauche,
  avec à gauche les **onglets** des six sous-menus ; LB et RB passent de l'un
  à l'autre. Le **panneau du bouton guide** est une feuille à droite (ce qui
  est ouvert avec son image, les choix, les jauges de la console). La barre
  du haut montre la **météo** du lieu choisi dans Réglages › Langue et
  région (le ciel et la température ; rien sans lieu), et peut aller **sans
  ses mesures** (Réglages › Personnalisation). L'interface a ses **sons**
  (Réglages › Son) : ils ne sont pas des fichiers et un thème n'en fournit
  pas.

  **V1.75.0, par la puce** (quand elle sait affaiblir une image, vérifié au
  démarrage) : la **lumière du monde** est une petite image blanche
  (`xo_shell_arc_light`, un quart de la taille de l'écran) que la puce pose
  sur l'image du thème dans la couleur de la section choisie, et qui passe
  d'une couleur à l'autre en 450 ms ; elle reste sur les pages. Les
  **disques** sont des objets de la puce : deux petites images par section
  (ordinaire, choisie : `xo_shell_arc_disc`), posées où
  `xo_shell_arc_place` le dit, tournées en 320 ms sans que la face soit
  redessinée ; ils s'effacent quand une page s'ouvre. Les faces passent
  l'une dans l'autre en fondu, coupées juste sous la barre du haut. Sans la
  puce, la face dessine ses disques elle-même et l'image garde un fin bord
  clair. Les **cartes** sont de petites affiches : une lumière qui va de la
  couleur de la section au sombre (chaque carte sa nuance, prise dans
  `voile1` à `voile3`), le pictogramme en grand et pâle derrière, le nom en
  bas. Sous le nom de la section : à quoi elle sert (dans les 21 langues).
  Dans la barre du haut : les raies du xénon à la place du carré « Xe ».

**Le dernier jeu** : chaque jeu donné à son émulateur est retenu dans
`Games\DERNIER.TXT` sur la clé (écrit comme les favoris, seulement quand
c'est un autre jeu), et relu au démarrage. Avec une disposition, la
première carte de l'Accueil est alors **Reprendre** : elle ouvre la fiche
du jeu, où A le lance et reprend la partie gardée s'il y en a une.

**Pas encore fait** : l'image du jeu en grand dans la Vitrine (elle prend
pour l'instant l'image de fond du thème), et la musique en cours dans les
tuiles (Pulsar ne la dit pas encore au noyau).

## L'image de fond

- **`FOND.JPG`** (JPEG de base, pas progressif) ou **`FOND.PNG`**, à côté
  de `THEME.TXT`. 8 Mo au plus, 1 920 × 1 080 points au plus.
- **Elle remplace le dégradé et ses vagues**, étirée à la taille de
  l'écran. Les lumières du fond animé passent toujours dessus.
- **Depuis V1.64.0, la puce la pose elle-même**, à la taille de l'écran (le
  processeur l'étirait depuis une image de moitié), un peu agrandie, et la
  fait bouger lentement. `fond_mouvement=non` la laisse immobile.
- **La meilleure taille** est celle de l'écran : 1 280 × 720 ou
  1 920 × 1 080. Une image plus petite est agrandie point par point et
  paraît en escalier.
- **La mémoire** : l'image décodée reste en mémoire (8 Mo au plus), le
  fichier et le travail du décodage sont rendus aussitôt.

## Ce qui reste dans le noyau

La façon de dessiner : les cartes, leur cadre, les onglets, les vagues.
Un thème choisit seulement les couleurs et l'image. Un effet vraiment
nouveau (halo, ombre, sons, autre disposition) demande du code une seule
fois ; ensuite chaque thème peut s'en servir par une clé de plus. C'est la
suite prévue : le relief, puis les sons, puis d'autres dispositions.

Un thème qui serait un programme dessinant tout le menu a été écarté : il
faudrait refaire toute l'interface, et un thème cassé pourrait rendre la
console inutilisable.

## Le journal

« THEME : 2 SUR 2, COULEURS : 17, SANS IMAGE », ou « IMAGE : 1280 X 720 »,
ou « THEME : CLASSIQUE ». Il dit le numéro du thème, jamais son nom.

## Outils

- `work/apercu_themes.py` dessine sur le PC, avec le code du noyau, l'accueil,
  Jeux et Personnalisation dans chaque thème, et un thème d'essai avec image.
- `work/planche_themes.py` (V1.71.0) : chaque thème tel que le noyau le
  dessine, son image dessous (l'accueil, une section, une page), et la
  galerie de tous ; `work/fonds_themes.py`, `work/themes_ecrits.py`,
  `work/lisibilite_themes.py` (voir plus haut).
- `tests/test_v1520.py` vérifie la lecture des fichiers, Classique à
  l'identique, la couleur par section, l'image, le choix et sa sauvegarde.

## Dans le noyau

- **`kernel/theme.c`** lit un `THEME.TXT` et garde le thème en usage.
- **`kernel/shell.c`** prend ses couleurs du thème, et l'accent de la
  section quand le thème le donne.
- **`kernel/paint.c`** prend le dégradé et les voiles du thème, et dessine
  l'image à la place quand il y en a une.
- **`kernel/main.c`** lit `XENONOS\Themes`, charge le thème choisi et son image,
  et garde le choix dans `REGLAGES.SAV`.
- **`kernel/menu.c`** a la carte Thème dans Personnalisation.
- **La place** : la réserve du noyau passe de 1 129,2 Ko à 1 117,0 Ko ; le relief
  (V1.53.0) tient dans la même page.
