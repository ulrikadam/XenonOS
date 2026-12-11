# La puce graphique pour les programmes (plan, 10 décembre 2026)

Décidé par l'utilisateur le 10 décembre 2026 (« A, par la puce ») pour le
dessin de N64.XOA, l'émulateur Nintendo 64 porté de mupen64-360. C'est un
service **général** : tout programme de la clé pourra s'en servir, comme
les programmes de libxenon s'en servent sur XeLL. Plan confirmé par
l'utilisateur (« Oui, commence ») ; **l'étape 1 est faite : V1.49.0**,
réussie sur la console le 10 décembre 2026 : PUCE.XOA y dessine son cube
environ 60 fois par seconde, sans aucun refus, et les deux programmes de
dessin compilés de mupen64-360 passent la vérification (voir « Ce qui est
fait » plus bas).

## Pourquoi un nouveau service

Le service 3D de la version 7 (`g3d_*`, [3D.md](3D.md), étape 7) suffit au
cube : au plus 8 objets de 340 coins, les deux programmes de dessin de
l'exemple de libxenon, une seule image en habillage. Un jeu N64 envoie des
milliers de triangles par image, des dizaines de textures, et change de
réglages (mélange, profondeur, transparence) entre chaque groupe.

Le greffon vidéo de mupen64-360 (Rice_GX_Xenos) parle à la puce par
environ 35 fonctions de libxenon (`Xe_*`). Le noyau les contient déjà
(`kernel/xe_draw.c`, entre ses marques LIBXENON), pour l'interface, le cube
et les films. Le service les offre aux programmes, **derrière des
vérifications** : le code de libxenon croit tout ce qu'on lui donne.

## Ce que le programme donne

| Service | Ce qu'il fait |
| --- | --- |
| `chip_start` | prend la puce et l'écran, comme `g3d_start` |
| `chip_shader` | donne un programme de dessin de la puce (« shader ») ; le noyau le recopie chez lui, le vérifie, le garde et rend son numéro |
| `chip_run` | donne une **liste d'ordres** : textures, sommets, programmes de dessin, constantes, réglages, effacer, dessiner, montrer l'image |
| `chip_end` | rend l'écran |

Une seule demande par image (`chip_run`) : chaque demande d'un programme
attend le fil principal du noyau, et un jeu change de réglages des
centaines de fois par image.

Les textures, les sommets et les indices restent **dans la mémoire du
programme** (ses morceaux pris par `memory_take`) ; la puce les lit là,
comme elle lit déjà l'image d'un film (`film_show`).

## Ce que le noyau vérifie

1. **Les adresses** : tout ce que la puce lit (texture, sommets, indices)
   est en entier dans **un** morceau de la mémoire du programme, aligné
   comme la puce le demande. Le noyau seul calcule l'adresse que la puce
   reçoit. Rien d'autre n'est lisible : les emplacements de lecture de la
   puce (« fetch constants ») que le programme n'a pas remplis sont mis
   sur une page vide du noyau avant chaque liste.
2. **La liste d'ordres** est recopiée chez le noyau, puis vérifiée ordre
   par ordre (bornes, nombres, choix connus) avant que le code de libxenon
   ne la voie. Un ordre faux arrête la liste : rien n'est envoyé.
3. **Les programmes de dessin**, le point délicat. Ce sont de petits
   programmes que la puce exécute ; certains peuvent **écrire en
   mémoire** (« memory export »). Le noyau lit chaque instruction et
   refuse : toute écriture en mémoire, tout emplacement de lecture hors de
   ceux que le noyau remplit, toute instruction qu'il ne connaît pas.
   L'en-tête du programme (le format de libxenon) est vérifié avant que
   libxenon ne le lise.
4. **Ce que la puce écrit** : seulement dans sa mémoire d'image interne,
   puis dans l'image de l'écran du noyau, ou dans une texture du programme
   (copie d'image du jeu), dans sa propre mémoire.

## Les risques, honnêtement

- La vérification des programmes de dessin repose sur la description
  publique du jeu d'instructions de la puce (celle de l'émulateur Xenia,
  licence BSD : lue pour le format, aucun code recopié). Si elle oublie un
  cas, un programme malveillant pourrait faire lire ou écrire la mémoire
  par la puce. Les programmes viennent de la clé de l'utilisateur, qui
  choisit ce qu'il lance ; mais la protection des programmes « sans
  droits » ne vaudrait plus que ce que vaut cette vérification.
- Une liste mal formée peut figer la puce : le noyau abandonne alors au
  bout de deux ou trois secondes, comme pour la 3D, et le programme
  retrouve l'image ordinaire.
- Rien ne garantit que chaque étape passe du premier coup sur la console.

## Les étapes

| Étape | Quoi | Où |
| --- | --- | --- |
| 1 | Le service : textures, sommets, programmes de dessin vérifiés, liste d'ordres, image montrée ; un programme d'exemple (un triangle texturé dont le programme de dessin est fabriqué par le programme) ; essais sur PC qui comparent les mots envoyés à la puce avec ceux de libxenon | noyau, V1.49.0 |
| 2 | Le greffon vidéo de N64.XOA porté dessus (sa partie Xenos, environ 1 900 lignes) | N64.XOA |
| 3 | Le limiteur à 50 ou 60 images par seconde, le son calé sur l'image | N64.XOA |

## Ce qui est fait (V1.49.0, étape 1)

**Les services** (version 18 de `include/xo_app.h`) : `chip_start`,
`chip_shader`, `chip_run`, `chip_end`. Les ordres d'une liste
(`XO_CHIP_*`) : une texture (emplacement 0 à 15, 32 bits par point, rangée
multiple de 32 points, sur une page de la puce), les sommets, les deux
programmes de dessin, leurs constantes (nombres, et booléens), le mélange,
la profondeur, la transparence, les faces cachées, le remplissage, la
découpe, effacer, dessiner (sans indices), montrer l'image (le dernier
ordre). Chaque ordre est un appel de libxenon.

**Ce que le noyau vérifie** (`kernel/chip_check.c`, pur, essayé sur PC) :

- l'en-tête du programme de dessin, dans le format de libxenon : chaque
  décalage, la table de ses constantes (ce que libxenon recopie à chaque
  usage), les lectures de sommets que libxenon réécrit et le format qu'elles
  demandent (libxenon arrêterait tout s'il en manquait un) ;
- ses instructions **telles que la puce les exécutera**, c'est-à-dire après
  les retouches de libxenon : aucune écriture en mémoire (réservation de
  type mémoire, sorties vers eA et eM0 à eM4), ni boucle, ni appel, ni
  retour ; des sauts conditionnels seulement vers un mot de déroulement
  relu (les programmes de dessin de mupen64-360 en ont un) ; le dernier mot
  qui fait quelque chose est une fin sans condition ; des lectures
  seulement par les textures 0 à 15 et l'emplacement de sommets 95 ; des
  sorties de sa sorte seulement ;
- chaque ordre d'une liste, **recopiée d'abord chez le noyau** : les
  bornes, et chaque adresse dans un seul morceau de la mémoire du
  programme (la même vérification que pour les films) ; un dessin ne lit
  aucun sommet hors des sommets donnés.

Avant chaque liste, les 16 textures et les sommets sont remis : ceux du
programme, ou une page vide du noyau. Chaque liste se termine puce
arrêtée : la puce ne lit plus la mémoire du programme quand `chip_run`
répond.

**Les vrais programmes de dessin passent** : les deux de l'exemple du cube
de libxenon, et les deux de mupen64-360 déjà compilés (vérifiés sur PC le
10 décembre 2026).

**Ailleurs dans le noyau** :

- douze fonctions de réglage de libxenon et `Xe_Clear` sont reprises,
  toujours par le script (`scripts/xe_draw_from_libxenon.py`), qui redonne
  aussi désormais à l'identique ce que la V1.8.0 avait ajouté à la main ;
- la réserve de libxenon passe de 256 Ko à 4 Mo (dont 256 Ko pour ses
  petits enregistrements) : la place des programmes de dessin ;
- libxenon marque mal, pour les emplacements 3, 6, 9, 12 et 15, la texture
  à renvoyer à la puce : le noyau marque aussi le bon groupe ;
- le seuil de l'essai de la réserve du noyau passe de 1 150 à 1 140 Ko :
  le service prend environ 11 Ko de code (sa table, 4,8 Ko, est prise dans
  la réserve de libxenon, seulement quand un programme démarre la puce).

**Le programme d'exemple : PUCE.XOA.** Le cube de l'exemple de libxenon,
comme CUBE3D, mais tout est au programme : les deux programmes de dessin
de l'exemple donnés au noyau, l'image des faces et les sommets dans sa
propre mémoire, une liste d'ordres par image. Le stick gauche tourne le
cube, A le laisse tourner seul, B quitte. Ce qui est refusé est dit à
l'écran à la fin (et pourquoi, dans le journal : lignes « PUCE : »).

## Les risques qui restent

- La vérification repose sur la description publique des instructions
  (Xenia) : un cas oublié resterait possible.
- Deux mots de l'en-tête d'un programme de dessin (`program_control`,
  `context_misc`) partent vers la puce tels quels, comme libxenon le fait.
  Leur sens exact n'est pas documenté.
- Pas encore : les indices, le dessin dans une texture, la copie de l'image
  dans une texture du programme.

## Ce qui manque encore

Le greffon fabrique ses programmes de dessin avec une bibliothèque,
**xemit** (de l'auteur de mupen64-360), qui n'est pas dans le paquet
téléchargé ; son code et sa licence n'ont pas été trouvés. À l'étape 2, un
petit assembleur sera écrit pour les quelques instructions dont le greffon a
besoin, à partir de la même description publique.
