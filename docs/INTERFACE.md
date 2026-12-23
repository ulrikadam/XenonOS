# L'interface graphique (M124, V1.0.0)

Demandée par l'utilisateur le 5 décembre 2026 : « on va faire une
magnifique interface graphique pour xenonos », avec un fond animé, des
menus qu'on parcourt avec LB et RB, des animations de changement de page
et des pictogrammes dessinés plutôt qu'en gros points. Ses choix : le fond
« Les deux » (vagues et lumières), les essais rangés dans un **Atelier**,
les réglages gardés **sur la clé** (`REGLAGES.SAV`), et sept sections.
Elle remplace le lanceur de M34 ([LANCEUR.md](LANCEUR.md)), dont la grille
et les pictogrammes de 8 × 8 points ne servent plus.

Après l'essai de M124 sur la console (« un peu saccadée », les accents
« bien dessinés »), l'utilisateur a demandé la suite, devenue **M125**, la
première version publique numérotée, **V1.0.0** (« pour les build public on
va passer à des ex. V1.2.5 » : un exemple ; V1.0.0 a été retenu ensuite) :

- Multimédia : les trois dossiers du disque dur, le CD et la clé USB,
  sans l'essai du son ;
- la mémoire utilisée et la charge du processeur dans le bandeau du haut ;
- B qui ramène tout de suite au menu (« avant de lancer un programme »,
  « idem pour réseau et d'autres aussi ») ;
- le lien GitHub dans À propos ;
- « pour tous les écrans secondaires […] refaire le design intérieur, ça
  doit être vraiment comme un système propre et fini » ;
- « réfléchis à toutes les améliorations possibles ».

![L'accueil (simulation sur PC)](images/interface-accueil.png)

*Images produites par le vrai code du noyau compilé pour un PC
(`scripts/preview_ui.py`), dessinées en six bandes comme sur la console. Ce
ne sont pas des photos d'une console ; l'heure, la date, la température, la
charge et les noms de fichiers y sont inventés.*

## Ce qu'on voit

- **En haut, partout** : la case « Xe » du logo, « XenonOS » et la version
  (V1.0.0) ; à droite, la **mémoire utilisée** et la **charge du
  processeur** (en %, voir plus bas), la température du processeur (lue
  toutes les cinq secondes), le wifi (allumé quand il est connecté), la
  **date** (« sam. 5 déc. ») et l'heure de Paris (heure d'été comprise,
  lues à l'horloge de la console une fois par minute). Depuis V1.34.0, à
  gauche de la mémoire, **ce qui est branché** : une manette et leur
  nombre (« 2 » : les manettes qui ont une lumière de joueur, 4 au plus),
  une souris, un clavier USB ; rien quand rien n'est branché.
- **Les onglets** : LB à gauche, RB à droite, et entre les deux les sept
  sections. La section ouverte est soulignée ; la marque **glisse** d'un
  onglet à l'autre.
- **Le titre de la section**, en grandes lettres, puis ses **cartes** :
  un grand pictogramme et un nom. La carte choisie est bordée de la
  couleur de l'interface et **grandit un peu**. Quand on change de section,
  titre et cartes arrivent en glissant du côté d'où l'on vient.
- **En bas** : les boutons dessinés dans leurs couleurs (A vert, B rouge,
  X bleu, Y jaune ; LB, RB, START et BACK en pastilles ; la croix) avec ce
  qu'ils font.
- **Les petites bulles** (en bas à droite, quelques secondes) : « Réglages
  gardés sur la clé », « Clé USB branchée », « Clé USB retirée »,
  « Wi-Fi connecté », « Manette connectée »… Tout message que le noyau
  écrit sous le menu devient une bulle.
- **Derrière** : le fond animé.

## Les sections (sept depuis V1.28.0)

| Section | Cartes |
| --- | --- |
| Accueil | Clé USB, Programmes, Wi-Fi, Système, Éteindre |
| Programmes | les programmes `.XOA` de la clé (« Lancer » puis leur nom), puis Tous les fichiers |
| Jeux (V1.26.0) | les consoles, les jeux du dossier `Games`, Tous les fichiers ([JEUX.md](JEUX.md)) |
| Multimédia | Images, Musique, Vidéos (le disque dur et la clé), CD et DVD (V1.40.0 : les DVD vidéo non protégés), Clé USB, Lecteur réseau (V1.36.0) |
| Fichiers | Clé USB, Disque dur, Disque, Lecteur réseau (V1.36.0 ; V1.39.0 : LB et RB changent de page, X cherche dans le dossier) |
| Réglages | Réseau, Affichage, Personnalisation, Langue et région, Manette (clavier, souris), Avancé (V1.35.0 : plus d'Atelier ni de Son) |
| Système | Matériel, À propos, Éteindre |

### Réglages en sous-menus (V1.28.0)

La demande (8 décembre 2026) : « l'onglet Réseau me dérange : ses
paramètres devraient se trouver dans Réglages › Réseau », « il faut revoir
tout l'onglet Réglages avec des sous-menus (Réseau, Affichage, Son,
Paramètres linguistiques, Personnalisation, etc.) ». La section Réseau a
disparu ; Réglages ouvre des sous-menus, chacun une liste avec la valeur de
chaque réglage à droite :

| Sous-menu | Lignes |
| --- | --- |
| Réseau | État du réseau, Internet au démarrage (V1.29.0), Réseaux Wi-Fi, Oublier les réseaux Wi-Fi, Lecteur réseau (NAS) (V1.36.0 ; l'essai du module Wi-Fi est parti en V1.35.0) |
| Lecteur réseau (V1.36.0, ouvert depuis Réseau) | Serveur (V1.38.0 : 1 à 4, gauche et droite), Adresse du NAS, Dossier partagé (vide : tous ses partages), Utilisateur, Mot de passe, Ouvrir le lecteur réseau, Oublier le lecteur réseau ([LECTEUR-RESEAU.md](LECTEUR-RESEAU.md)) |
| Affichage | Résolution, Veille |
| Personnalisation | Fond animé, Animations des pages, Couleur de l'interface |
| Son | Essai du son, Son sans XeLL (essai) |
| Langue et région (V1.30.0) | Langue de l'interface (Français, et depuis la V1.51.0 les langues de `XENONOS\Langues` : [LANGUES.md](LANGUES.md)), Fuseau horaire, Langue du clavier |
| Manette, clavier et souris (V1.30.0) | Essai de la manette, Essai du clavier, Vitesse de la souris, Bouton principal de la souris |

**Depuis V1.30.0** (« changer Langue en Langue et région, avec langue de
l'interface, fuseau horaire, langue du clavier ; Manette en
Manette/clavier/souris ; pour la souris, la vitesse et le clic droit ou
gauche ») : dans un sous-menu, **gauche et droite** changent la valeur d'un
réglage (A la fait avancer, comme avant) ; tout est gardé dans
`REGLAGES.SAV` (version 7).

- **Fuseau horaire** : Paris, Bruxelles (UTC+1) au départ ; Londres et
  Lisbonne, Athènes et Helsinki, temps universel, Montréal et New York,
  Guadeloupe et Martinique, Guyane, Mayotte, La Réunion,
  Nouvelle-Calédonie, Polynésie. L'heure d'été de l'Europe (derniers
  dimanches de mars et d'octobre) et de l'Amérique du Nord (deuxième
  dimanche de mars, premier de novembre) ; aucune ailleurs. La barre du
  haut montre l'heure de ce fuseau.
- **Langue du clavier** : les sept dispositions du clavier USB (AZERTY
  France et Belgique, QWERTY États-Unis, Royaume-Uni, Espagne, Italie,
  QWERTZ Allemagne), gardées d'un démarrage à l'autre (F2 la change encore
  le temps d'une session).
- **Vitesse de la souris** : lente (moitié), normale, rapide (une fois et
  demie), très rapide (deux fois). **Bouton principal** : gauche, ou droit
  pour les gauchers (les deux boutons échangés, dans le menu comme dans les
  programmes).

L'Atelier et Avancé restent des cartes de Réglages, comme avant. Une page
ouverte depuis un sous-menu revient à ce sous-menu (B), le sous-menu à sa
carte. La carte Wi-Fi de l'Accueil reste, et revient à l'Accueil. Rien
d'autre ne change : les mêmes pages, les mêmes réglages, le même
`REGLAGES.SAV`.

![Multimédia (simulation sur PC)](images/interface-multimedia.png)

**Multimédia** (V1.0.0) : Images, Musique et Vidéos ouvrent l'explorateur
directement dans `XENONOS/IMAGES`, `XENONOS/MUSIQUE` et `XENONOS/VIDEOS`
sur le disque dur (en majuscules ou non). Si le dossier n'existe pas
encore, une page le dit et explique comment le créer (Fichiers › Disque
dur : Y à la racine crée `XENONOS`, puis X dans `XENONOS` crée ses quatre
dossiers). XenonOS **ne lit pas encore les vidéos** : le dossier s'ouvre,
et un fichier vidéo dit qu'il n'est pas encore lu. L'essai du son est parti
dans l'Atelier : rien n'est supprimé.

**Depuis V1.28.0** (« il faudrait noter Disque dur, ou alors que ça scanne le
hdd et les usb, puis le dossier correspondant ») : sous Images, Musique et
Vidéos, la carte dit « Disque dur et clé ». A cherche le dossier sur le
disque dur (`XENONOS/IMAGES`, `MUSIQUE`, `VIDEOS`) **et** sur la clé, à sa
racine, sous les noms qu'on y trouve d'habitude (n'importe quelle casse) :
`Pictures`, `Images` ou `Photos` ; `Audio`, `Music` ou `Musique` ; `Video`,
`Videos` ou `Films`. Présent des deux côtés : un petit choix, « Disque dur »
ou « Clé USB » ; d'un seul côté : il s'ouvre tout de suite ; nulle part : la
page qui explique comment créer le dossier du disque dur dit aussi ce qui a
été cherché sur la clé. Rien n'est écrit, ni sur le disque ni sur la clé.
(Depuis V1.26.0 les sources de cette page décrivent aussi Jeux et Cinéma.)

## Se déplacer

- **LB / RB** : section précédente ou suivante (en boucle).
- **La croix** (ou le stick gauche) : la carte précédente ou suivante de la
  section.
- **A** : ouvrir. **B** : revenir.

**B ramène tout de suite** (V1.0.0) : depuis une page ouverte par une
carte, un seul B ramène à la section, sur la même carte. Avant, la question
« Lancer ce programme ? » ramenait à la liste de la clé, et la page Réseau
à la page du matériel. Dans un dossier, B remonte d'un dossier à la fois,
jusqu'au dossier que la carte a ouvert ; depuis les pages de l'Atelier, B
revient une page à la fois, comme avant. Un essai sur PC ouvre **chaque
carte** et vérifie qu'un seul B ramène à la section.

Un **programme** de la section Programmes s'ouvre sur sa question
(« Lancer COMETE.XOA ? ») : rien ne se lance sans un second A.

## Les pages

Chaque page a maintenant le même habit, celui d'un système fini : le
bandeau du haut, un **titre** avec son pictogramme, une ligne qui dit où
l'on est, une **fenêtre** avec le contenu, et les boutons en bas.

![Le disque dur, dans XENONOS/IMAGES (simulation sur PC)](images/interface-fichiers-disque.png)

- **L'explorateur** (clé, disque dur, disque) : le chemin, un pictogramme
  par sorte de fichier (dossier, image, musique, vidéo, texte, programme),
  la taille en o, Ko, Mo ou Go, la ligne choisie en couleur, « Éléments 1 à
  14 · la suite plus bas » quand il y en a d'autres.
- **Les questions** (Éteindre, Lancer un programme, écrire sur le disque
  dur, préparer l'écran…) : une fenêtre au milieu, l'écran derrière
  assombri, un pictogramme dans un rond (orange quand il y a un risque), le
  titre, les phrases, les boutons.
- **Les textes** (un `.TXT` de la clé) : en lettres de lecture, page par
  page.
- **Matériel et températures** : des lignes et des **jauges** (les quatre
  températures, la charge du processeur, la mémoire utilisée).
- **À propos** : la version, le lien du code
  (**github.com/ulrikadam/XenonOS**), la licence, le logo et les emprunts.
- **Les réseaux Wi-Fi** : un cadenas pour les réseaux protégés, le canal,
  le signal et la sécurité ; les noms tels qu'ils sont.
- **Le clavier à l'écran** : le texte dans un champ, de vraies touches,
  la touche choisie en couleur.
- **Les pages de l'Atelier** (les essais et mesures des jalons passés) :
  la même fenêtre ; leur contenu reste technique, en colonnes comme sur
  l'écran de texte, mais en lettres de lecture, non espacées.

![Une question (simulation sur PC)](images/interface-eteindre.png)
![Matériel et températures (simulation sur PC)](images/interface-materiel.png)
![Une page de l'Atelier (simulation sur PC)](images/interface-technique.png)

### Comment une page est dessinée

L'écran de texte (64 colonnes, en capitales sans accents) reste tenu à
jour exactement comme avant : c'est lui que le PC lit (`TEXTE`), que les
essais du PC et les essais à distance regardent. Le dessin, lui :

- **les pages principales se décrivent** (`include/view.h`,
  `kernel/view.c`) : après leur texte, elles disent leur titre, leurs
  lignes, leurs jauges et leurs boutons, en français écrit (accents,
  minuscules). Cette description ne vaut que tant que l'écran de texte
  montre la même page ; elle est effacée avec la liste des réseaux wifi ;
- **les autres pages sont lues sur l'écran de texte** : leurs mots sont
  remis en français écrit par une table de 477 mots (`kernel/french.c` :
  « ETEINDRE » → « éteindre », « WIFI » → « Wi-Fi », « XELL » → « XeLL » ;
  un nom de fichier, un chemin, un nombre restent tels quels), leurs
  lignes de boutons deviennent des boutons, une liste avec « > » devient
  une liste, une question courte (A et B, ou B pour annuler, sans colonnes)
  devient une fenêtre de question, et le reste est posé en colonnes, là où
  l'écran de texte le met.

## L'Atelier (retiré en V1.35.0)

**V1.35.0 (M167, 9 décembre 2026)** : à la question « a-t-on encore besoin
dans l'Atelier de tous les tests ? », l'utilisateur a choisi « Tout
l'Atelier ». La carte Atelier, le sous-menu Son (ses deux essais) et l'essai
du module Wi-Fi (Réseau) sont retirés, avec tout le code de leurs pages et de
leurs essais : 152 Ko de moins dans le noyau, la réserve passée de 1 202 à
1 374 Ko (de la place pour la suite : le Wi-Fi au démarrage). Ce que ces essais
mettaient au point est fait à chaque démarrage (l'écran, le son HDMI, le
disque et le lecteur, la puce pour l'interface, la traduction d'adresses, les
copies, le service du contrôleur et des appareils) ou par l'usage normal (la
puce pour la vidéo, le Wi-Fi). Les pages État du réseau, Résolution,
Matériel et températures, Avancé restent. Ce qui suit décrit l'Atelier tel
qu'il était.

La question de l'utilisateur en M124 : « est-ce qu'on a encore besoin,
dans Information, de toutes les touches de test ? » Réponse retenue :
**rien n'est supprimé**, mais les essais des jalons passés ne sont plus en
vitrine. Ils sont rangés dans **Réglages › Atelier** :

- Informations et essais (toutes les pages d'information et leurs touches
  d'essai, comme avant) ;
- Essai des cœurs ;
- Essai de l'écran d'erreur ;
- Essai du son (V1.0.0 : venu de Multimédia) ;
- Son sans XeLL (essai) ;
- Essai du module Wi-Fi ;
- La puce pour l'interface (essai) : V1.2.0 (M127), [3D.md](3D.md) ;
- Le lecteur par interruption (essai) : V1.3.0 (M128),
  [EXCEPTIONS.md](EXCEPTIONS.md) ;
- Le 1080 (essais, l'écran ne change pas) : V1.10.0,
  [PUCE-GRAPHIQUE.md](PUCE-GRAPHIQUE.md) ;
- La puce pour la vidéo (essai) : V1.24.0 (M156),
  [LECTEUR-VIDEO.md](LECTEUR-VIDEO.md).

![L'Atelier (simulation sur PC)](images/interface-atelier.png)

Une question posée depuis l'Atelier (l'écran d'erreur, le son) y revient
quand on y répond.

## Les réglages

- **Fond animé** : chaque A passe au suivant : Les deux (vagues et
  lumières), Vagues, Lumières, Aurore, Arrêté.
- **Animations** : Oui ou Non. Sans animations, tout change d'un coup
  (rien ne glisse, rien ne grandit, pas de fondu, les bulles apparaissent
  et disparaissent d'un coup).
- **Couleur** (V1.0.0) : violet, bleu, vert, orange ou rose : la couleur
  des bordures, des marques, des lignes choisies, des jauges.
- **Veille** (V1.0.0) : après 5 minutes, 15 minutes, ou jamais, sans
  bouton : l'écran s'assombrit en deux secondes, il ne reste que l'heure et
  la date au milieu, le fond s'arrête et l'image n'est plus redessinée
  qu'une fois par seconde (la console chauffe moins : pendant l'essai de
  M124, le processeur est passé de 48 à 68 °C en 36 minutes d'interface).
  **N'importe quel bouton réveille l'écran, et ne fait que ça** : ce
  premier appui n'ouvre rien.
- **La charge du processeur** (question du 5 décembre 2026 : « pourquoi le
  cpu est à 40-50 % sans rien faire ? ») : c'est le fond animé, redessiné
  par le processeur (environ 15 ms par image). Depuis V1.5.1, quand seul le
  fond bouge, 15 images par seconde au lieu de 30 : la moitié de la charge.
  « Fond animé : Arrêté » la ramène presque à zéro. Mais sur la console
  V1.5.1 restait à 30 images par seconde : chaque message de la manette
  sans fil (le moindre mouvement d'un stick) forçait une image entière.
  Depuis V1.5.2, seul ce qui change à l'écran demande une image (une page
  écrite de nouveau, le menu qui bouge), et la manette est lue plus
  souvent. Mais la vraie cause, trouvée par la ligne « INTERFACE :
  POURQUOI » de V1.5.3, était ailleurs : le tour de l'USB demandait une
  image 20 fois par seconde. Corrigé en V1.5.4. La puce graphique ne
  dessine pas encore l'interface (l'essai M127 en est le premier pas).
- **Avancé** (V1.4.0, M129 ; l'utilisateur proposait « tweets », sauf
  meilleure idée) : les réglages de la console elle-même. Pour l'instant
  **Voyants (essai)** : les quatre lumières et la lumière centrale de la
  façade ([ALIMENTATION.md](ALIMENTATION.md)) ; depuis V1.5.0 (M130),
  **Sauvegarde des clés et de la NAND**, avec son avertissement
  ([SAUVEGARDE.md](SAUVEGARDE.md)). Le ventilateur viendra ensuite.

![La couleur verte (simulation sur PC)](images/interface-vert.png)
![La veille (simulation sur PC)](images/interface-veille.png)

Ils sont gardés sur la clé, dans **`REGLAGES.SAV`**, de la même façon que
les sauvegardes des programmes ([SAUVEGARDE.md](SAUVEGARDE.md)) : le noyau
ne fait que **réécrire en place** le secteur de 512 octets d'un fichier qui
existe déjà ; il ne crée jamais de fichier. Le contenu : « XOUI », la
version 2, le fond, les animations, la couleur, la veille (9 octets). Un
fichier de M124 (version 1, 7 octets) est encore lu (couleur et veille à
leurs valeurs de départ). Le fichier vide est livré avec la clé ; sans lui,
les réglages valent pour la session et le journal le dit (« REGLAGES : PAS
DE REGLAGES.SAV, GARDES POUR CETTE SESSION »). Ils sont lus une fois, dès
que la clé est lisible. Une bulle dit s'ils ont été gardés.

## Tous les cas prévus

- **640 × 480 à 1920 × 1080** : tout est placé d'après la hauteur de
  l'image (les mesures sont celles d'un écran 1280 × 720, mises à
  l'échelle). Sous 720 lignes, des lettres et des pictogrammes plus petits.
- **Pas de manette, pas de clé** : le menu s'affiche quand même. **Sans
  clé**, les cartes qui ouvrent la clé (Clé USB, Tous les fichiers, les
  programmes) sont **grisées**, avec « Pas de clé » dessous ; elles
  s'ouvrent quand même (l'explorateur dit qu'il n'y a pas de clé). Elles se
  rallument dès que la clé est lue, avec une bulle « Clé USB branchée ».

  ![Sans clé (simulation sur PC)](images/interface-sans-cle.png)
- **Pas de disque dur** : Images, Musique et Vidéos ouvrent l'explorateur
  sur son message (« Pas de disque dur interne ») ; B ramène au menu.
- **Un nom trop long** est coupé et finit par un point.
- **Un programme qui dessine lui-même** (entre `gfx_start` et `gfx_end`) :
  l'interface ne touche pas à l'image tant qu'il l'a.
- **L'écran d'erreur rouge** ne change pas : il reste le même, en texte.
- **Le passage depuis l'écran de démarrage** se fait par un fondu (400 ms)
  depuis le noir ; **l'extinction** par un fondu vers le noir, la case
  « Xe » et « À bientôt » au milieu, avant que la console s'éteigne.
- **Ce qu'on tape** (mot de passe du wifi, nom d'un fichier) : dessiné
  dans le champ du clavier, jamais envoyé au PC ; les ordres de dessin qui
  le portaient sont effacés aussitôt l'image dessinée.
- **Les fils aidants** (voir plus bas) : s'il y en a un qui ne rend pas son
  travail à temps (200 ms), l'image n'est pas montrée, et l'interface ne
  leur demande plus rien jusqu'au prochain démarrage (« FILS AIDANTS
  ARRETES » dans le journal) : thread 0 dessine alors tout seul.
- **Trop d'ordres de dessin pour une image** (plus de 1 024) : ceux de trop
  ne sont pas dessinés, et le journal le dit (« ORDRES PERDUS »).

## Comment c'est fait

### Dessiné en code, à partir de formes

Rien n'est une photo : tout est dessiné par le noyau, image par image,
avec des bords lissés.

- **Le dessin** (`kernel/paint.c`) : rectangles arrondis, contours,
  disques, masques de 16 niveaux de couverture, lettres et pictogrammes,
  mélangés à l'image avec une transparence. Calcul en entiers seulement (le
  noyau n'a pas de virgule flottante).
- **Les lettres** : la police **Aileron** (domaine public,
  [THIRD_PARTY.md](../THIRD_PARTY.md)), préparée sur le PC par
  `scripts/make_ui_assets.py` à trois tailles (titres, texte, petit
  texte ; V1.76.0 : une quatrième, grande et fine, pour le nom des sections
  de la disposition « arc »), chaque lettre avec sa propre largeur (V1.0.0 a retiré les deux
  tailles « à cases » de M124 : plus rien n'est dessiné dans les cases de
  l'écran de texte). La copie d'Aileron de Pillow n'a pas de lettres
  accentuées : le script les compose (la lettre simple et un accent dessiné
  en formes : aigu, grave, circonflexe, tréma, tilde, rond, cédille).
- **Les pictogrammes** : 36, dessinés en formes (traits, arcs, disques,
  polygones) par le même script, à trois tailles (40 et 28 points pour
  tous ; 96 points pour les 22 des cartes seulement, un essai vérifie que
  chaque carte a le sien), lissés. V1.0.0 en ajoute neuf : vidéo, palette, lune, fichier, texte,
  cadenas, question, coche, lien. `kernel/ui_assets.c` est **produit par
  ce script** : ne jamais le modifier à la main (`tests/test_interface.py`
  le compare au script).
- **Les faces** (`kernel/shell.c`) : le bandeau du haut, les onglets, les
  cartes, les pages, les bulles, la veille, et les mouvements. Ce n'est
  **que du dessin** : ce que font les boutons reste dans `kernel/menu.c`.

### Le fond animé

`xo_backdrop_prepare` calcule, pour l'instant où l'image sera montrée,
trois vagues (une hauteur par colonne, d'après une table de sinus), puis
`xo_backdrop_rows` peint le dégradé et les vagues ligne par ligne, et
`xo_backdrop_lights` ajoute les lumières qui montent (46 petits disques).
L'aurore remplace les vagues par trois bandes ondulantes.

### Six fils pour une image (V1.0.0)

En M124, thread 0 dessinait seul tout ce qui est devant le fond : environ
**23 ms par image** sur la console (40 ms sur une page). Maintenant :

1. thread 0 prépare le fond, puis **note** les lumières et toute la face
   comme une liste d'**ordres de dessin** (`xo_paint_list`, au plus 1 024
   ordres et 16 Ko de texte), sans rien dessiner ;
2. l'image est coupée en **six bandes** de lignes ; thread 0 dessine la
   première, chacun des cinq fils aidants une autre (`xo_smp_run`,
   [COEURS.md](COEURS.md)) : sa part du fond, puis **tous les ordres, sur
   ses lignes seulement**. Un fil n'écrit que ses propres lignes de l'image
   cachée et ne fait que lire la liste, les lettres et les pictogrammes ;
3. l'image est montrée au début du prochain balayage de l'écran.

Chaque point sort exactement comme s'il avait été dessiné d'un coup : un
essai du PC compare les deux, point par point.

### Le rythme

En M124, une image était dessinée au plus toutes les 33 ms, puis montrée
au balayage suivant : tantôt deux balayages (33 ms), tantôt trois (50 ms),
d'où les petits à-coups. Maintenant les images sont **calées sur
l'écran** :

- **à chaque balayage** (60 images par seconde à 60 Hz) quand quelque chose
  bouge : un glissement, un fondu, une bulle, la mise en veille ;
- **un balayage sur deux** (30 images par seconde, régulières) quand seul
  le fond bouge ;
- **une image par seconde** quand rien ne bouge (fond « Arrêté », ou la
  veille) : l'heure reste juste.

Le dessin commence juste assez tôt pour être prêt au balayage visé (le
temps d'une image est mesuré et suivi), et chaque image est dessinée **pour
l'instant où elle sera vue** : les mouvements restent réguliers même si
une image prend plus de temps. La durée d'un balayage est mesurée (16,7 ms
à 60 Hz, 20 ms à 50 Hz). En attendant, thread 0 continue son tour (la
manette, le réseau, le son).

Toutes les dix secondes, le journal dit : « INTERFACE : N IMAGES EN 10 S,
DESSIN X MS, MONTRE EN Y MS, FILS AIDANTS OUI » puis « INTERFACE : IMAGE
DE L'ECRAN EN Z CENTIEMES DE MS, CHARGE C % ».

### La charge et la mémoire (V1.0.0)

- **La charge du processeur**, sur la dernière seconde : le temps de
  thread 0 hors de son repos et de ses attentes de l'écran, plus le temps
  des cinq fils aidants sur leurs travaux (`xo_smp_worked`), sur le temps
  des six fils. Une mesure de temps seulement : rien n'est réglé.
- **La mémoire utilisée** : 512 Mo moins ce que le distributeur de mémoire
  a encore à donner ([MEMOIRE.md](MEMOIRE.md)). Depuis M126 (V1.1.0), les
  zones des images en font partie (empruntées le temps d'une image) : au
  repos, environ 18 %. (Un premier calcul comptait ces 224 Mo comme
  utilisés : environ 63 % sans rien d'ouvert ; corrigé avant toute copie.)

## Ce qui est vérifié sur PC

`tests/test_interface.py` compile le vrai code et le compare à un
**modèle écrit à part en Python** : remplissages, arrondis, disques,
masques, lettres (avec leurs largeurs), pictogrammes, découpe aux bords,
fond animé, et les faces. V1.0.0 ajoute : une image notée en ordres puis
dessinée en six bandes est **la même, point par point**, qu'une image
dessinée d'un coup (les sections, une page décrite, une découpe) ; une
bande ne touche que ses lignes ; les ordres de trop sont comptés, jamais
dessinés ; quinze phrases remises en français écrit ; la table des mots
dans l'ordre, chaque forme étant son mot avec des accents ; une
description ne vaut que pour sa page ; une question lue comme une
question, une liste comme une liste, une page de mesures en colonnes. Puis
il **casse exprès** le code une règle à la fois (`FAULTS`, `BAND_FAULTS`,
`FRENCH_FAULTS`, `SHELL_FAULTS` : dix-sept fautes) et vérifie que chaque
faute est vue.

`tests/test_menu.py` ouvre **chaque carte** et vérifie qu'un seul B ramène
à la section ; il vérifie Multimédia, la couleur, la veille et l'appui qui
ne fait que réveiller. `tests/test_hdd_write.py` ouvre Images, Musique et
Vidéos sur un disque dur simulé (un dossier en minuscules, un absent), sans
rien écrire. `tests/test_files.py` vérifie B depuis « Lancer COMETE.XOA ? ».

Ce que le PC ne prouve pas : la vitesse réelle sur la console (le journal
la donne), la régularité vue sur un vrai téléviseur, la charge mesurée
pendant que la console travaille vraiment.

## Dessinée par la puce (V1.8.0)

Depuis V1.8.0 (l'accord exprès de l'utilisateur), la puce graphique dessine
l'interface quand sa vérification au démarrage est bonne : le fond en
demi-taille agrandi par elle, la face sur un calque transparent posé par
elle, l'image écrite par elle dans l'image affichée ([3D.md](3D.md),
étape 9). Le journal le dit toutes les dix secondes (« ..., PAR LA PUCE »).
Réglages › Avancé › « Dessin par la puce : OUI / NON » ; « OUI (LE
PROCESSEUR DESSINE) » quand la puce n'a pas été prise ou s'est arrêtée.
REGLAGES.SAV passe en version 3 (dix octets ; le dixième : la puce, 1 ou 0).

Depuis V1.9.0 (M138), une ligne de plus dans Réglages › Avancé :
« Interruptions des appareils » (oui par défaut ; « OUI (N RELIES) » dit
combien d'appareils sont servis par interruption, [EXCEPTIONS.md](EXCEPTIONS.md),
étape 8). A la bascule ; jamais par un appui venu du PC. REGLAGES.SAV passe
en version 4 (onze octets ; le onzième : ce réglage, 1 ou 0) ; les
versions 1 à 3 sont toujours lues.

## Le panneau du bouton guide (V1.18.0)

Le panneau du bouton guide (un programme devant, ou un programme qui attend
derrière le menu) est dessiné par l'interface elle-même depuis V1.18.0
(`xo_shell_panel`), dans le style de ses fenêtres : voir
[LANCEUR.md](LANCEUR.md). Le lanceur de M34 et son habillage des pages
(`kernel/launcher.c`, `kernel/skin.c`) sont retirés.

## La souris et la résolution (V1.14.0)

**La souris** (le choix de l'utilisateur : « Pointeur et clic ») : une
flèche, dessinée en dernier sur la face. Chaque face note où elle a dessiné
les noms des sections, les cartes, les lignes des listes et les boutons de
la barre du bas (`xo_shell_hit`) ; un clic gauche devient les appuis qui
amènent au bon endroit, puis A (ou le bouton cliqué) ; le clic droit est B,
celui du milieu A, la molette haut et bas. Bouger la souris réveille
l'écran au repos, comme un bouton.

**Réglages › Résolution** : une neuvième carte (« 720p » ou « 1080p »
dessous). Sa page : les deux modes, l'actuel et celui du démarrage. A sur
1080p : l'essai du 1080p (« Garder ce mode ? ») ; gardé, il revient à chaque
démarrage (`REGLAGES.SAV` version 5). A sur 720p : le 720p, gardé aussi.
Secours : LB + RB + B tenus 3 secondes. Jamais par un appui venu du PC.

**V1.14.1** : la flèche est le pointeur classique (12 sur 19 points, contour
sombre, intérieur blanc), et les appuis d'un clic sont tous donnés avant
l'image suivante : la ligne cliquée s'ouvre d'un coup.
