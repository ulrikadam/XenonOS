# Le lanceur graphique (M34)

> **Depuis M124, ce lanceur est remplacé par l'interface décrite dans
> [INTERFACE.md](INTERFACE.md)** (sept sections, LB et RB, fond animé). Ce
> qui suit est l'histoire de M34 à M123. **Depuis V1.18.0** le panneau du
> bouton guide est dessiné par l'interface elle-même (plus bas), et le code
> du lanceur de M34 (`kernel/launcher.c`, `kernel/skin.c`) est retiré : il
> n'était plus appelé. Les images de cette page sont celles de l'époque.

Depuis M34 le menu principal n'est plus une liste de texte mais une grille
de cases, avec une barre d'état en haut et une bande de messages en bas.

![Le lanceur (simulation sur PC)](images/lanceur.png)

*Image produite par le vrai code du noyau compilé pour un PC. Ce n'est pas
une photo d'une console ; l'adresse et la température y sont inventées.*

## Ce qu'on voit

- **En haut** : le nom du système, puis la version, l'état du wifi et la
  température du processeur (relevée toutes les cinq secondes).
- **Au milieu** : treize cases depuis M36 (douze en M34), une par entrée du menu, chacune avec un
  pictogramme et son nom. La case choisie est en bleu vif, bordée de blanc.
- **En bas** : le dernier message du noyau (« WIFI : RECONNECTE… »,
  « MANETTE CONNECTEE »…), et le rappel des boutons.

## Se déplacer

Les cases sont rangées **par colonnes de trois** (cinq colonnes depuis M36) :

- **haut / bas** (croix ou stick gauche) : case précédente ou suivante,
  dans l'ordre du menu ; en bas d'une colonne, on passe en haut de la
  suivante ;
- **gauche / droite** : colonne voisine, soit trois cases d'un coup ;
- **A** : ouvrir.

Les écrans ouverts depuis une case (explorateur, pages wifi, clavier,
essais) restent des pages de texte, comme avant.

## Comment c'est fait

Le plus léger possible :

- **Le lanceur n'est qu'un dessin** (`kernel/launcher.c`, environ
  170 lignes). Le choix, les confirmations et les actions restent dans
  `kernel/menu.c`, inchangés.
- **Le menu de texte existe toujours dessous.** Tant que le menu principal
  est à l'écran, l'écran de texte est gelé et le lanceur est dessiné à sa
  place, dans l'image cachée de M30. Dès qu'on ouvre une case, l'écran de
  texte revient. Conséquence utile : la lecture de l'écran par le réseau
  (`TEXTE`) et les tests du menu fonctionnent comme avant.
- **Rien n'est redessiné sans raison** : un déplacement redessine deux
  cases ; un changement d'état, la barre ; un nouveau message, la bande.
- **Les pictogrammes** sont des dessins de 8 × 8 points, un octet par
  ligne : 96 octets pour les douze.
- **La mise en page se calcule** d'après la taille de l'image : la même
  grille en 640 × 480, 1280 × 720 et 1920 × 1080, avec des lettres une,
  deux ou trois fois plus grandes.

Coût total : environ 4 Ko dans le noyau.

## Le panneau du bouton guide (V1.18.0)

Demandé par l'utilisateur le 6 décembre 2026 : « il faut refaire tout le
menu du bouton guide, il a encore l'ancienne interface », puis, sur la
maquette : « Oui, écris le panneau ».

![Le panneau sur le lecteur (simulation sur PC)](images/panneau-guide.png)

![Le panneau depuis le menu, un programme en attente (simulation sur PC)](images/panneau-attente.png)

*Images produites par le vrai code de l'interface (`kernel/shell.c`,
`kernel/paint.c`) compilé pour un PC (`tests/test_v1180.py`), sur l'écran du
lecteur et sur celui du menu simulés : ce ne sont pas des photos de la
console.*

Le panneau a l'allure des fenêtres de l'interface (comme « Éteindre la
console ») : l'image d'en dessous assombrie, une carte arrondie au bord de
la couleur de l'interface, et dedans :

- **en haut**, XenonOS, puis la température, le Wi-Fi et l'heure, comme la
  barre du menu ;
- **ce qui est ouvert** : la note et « En lecture · 3 / 12 » au-dessus du
  titre du morceau pour le lecteur ; pour un autre programme, « Programme
  ouvert · fil 2 » (« · un autre attend » s'il y en a un derrière) ou « En
  attente derrière le menu », au-dessus de son nom ;
- **une ligne par choix**, chacune avec son pictogramme (lecture, pause,
  suivant, précédent, maison, programmes, arrêt), la ligne choisie de la
  couleur de l'interface, « Arrêter » en rouge ;
- **en bas**, A Valider, B Fermer, la croix pour choisir.

Les choix ne changent pas : haut et bas, A, B ou le bouton guide pour
fermer. Le panneau est redessiné sur l'image remise telle qu'elle était à
chaque changement (`panel` dans `kernel/main.c`, `xo_shell_panel` dans
`kernel/shell.c`) ; quand la puce dessine le menu, l'image cachée la suit
d'abord. Trois pictogrammes nouveaux (pause, suivant, précédent) ne sont
faits qu'en petite taille, pour la réserve du noyau.

### Quitter : la question, puis le retour direct (V1.27.0)

La demande (8 décembre 2026) : « la fenêtre de fermeture d'une app ne me
plaît pas, il faudrait plutôt une fenêtre style popup avec : souhaitez-vous
vraiment quitter cette application, jeux, etc. ».

- **« Arrêter le programme »** (ou le lecteur), dans le panneau d'un
  programme au premier plan comme dans celui d'un programme qui attend
  derrière le menu, ne l'arrête plus tout de suite : la même fenêtre pose
  la question, « Souhaitez-vous vraiment quitter cette application ? »
  (« ce jeu ? » pour un jeu lancé depuis l'onglet Jeux, « arrêter le
  lecteur ? » pour Pulsar et Cinéma). **« Non »** est choisi d'abord : A
  sur « Non », B ou le bouton guide reprennent le programme ; seul A sur
  « Oui, quitter » l'arrête (`quit_confirmed` dans `kernel/main.c`).
- **La page « Programme terminé, résultat N » a disparu** : un programme
  qui finit de lui-même, ou que l'utilisateur a arrêté, ramène tout de
  suite là où il avait été lancé : sa section (Programmes, Jeux), la liste
  des jeux de sa console, ou son dossier dans Fichiers ; une petite note
  dit « Application fermée » ou « Jeu fermé ». Son résultat va au journal
  (« PROGRAMME FINI, RESULTAT ... »). Une page ne reste que pour ce qui
  s'est mal passé : un programme arrêté pour une faute, un programme qui ne
  répond plus.
- Un programme qui se ferme lui-même par ses propres touches (XNES : LB et
  RB ensemble) ne passe pas par le panneau : il ne pose pas la question.

## Le volet système (M35)

![Le volet système (simulation sur PC)](images/volet.png)

*Simulation sur PC, sur un fond de démonstration.*

Pendant qu'un programme tourne, **le bouton guide** ouvre un volet au
milieu de l'écran : sur quel fil tourne le programme, l'état du wifi, la
température, et deux choix.

- **Reprendre le programme** (ou B, ou guide de nouveau) ;
- **Arrêter le programme** : retour à l'explorateur, comme avec les quatre
  boutons BACK + START + LB + RB, qui restent valables.

Comment c'est fait :

- le programme tourne sur un autre fil (M29) et demande tout au fil du
  noyau. Pour le suspendre, **il suffit que le noyau cesse de lui
  répondre** : le programme attend à sa prochaine demande. Rien n'est
  arraché ;
- avant de dessiner le volet, le noyau **met de côté une copie de l'image**
  du programme (dans la mémoire libre qui suit l'image cachée) et la
  remet à la fermeture : le programme retrouve son image intacte ;
- pour un programme en mode texte, l'écran de texte est gelé le temps du
  volet et revient tel quel ;
- le bouton qui ferme le volet n'est pas transmis au programme : le noyau
  attend qu'il soit relâché.

Limites : le volet n'existe que pour un programme lancé sur un autre fil
(le cas normal), et dans le menu seulement quand un programme attend
(ci-dessous). Un
programme qui ne demande jamais rien au noyau continue de calculer derrière
le volet ; « Arrêter » retombe alors sur l'abandon après trois secondes
décrit dans [COEURS.md](COEURS.md).

## Garder un programme ouvert, en lancer un autre (M67)

Demandé par l'utilisateur le 2 décembre 2026 (« Oui, partie 2 ») : la
deuxième partie de l'étape 7 de [PROTECTION.md](PROTECTION.md).

- Le volet a un choix de plus : **Garder ouvert, revenir au menu**. Le
  programme attend à sa prochaine demande. Le noyau met de côté son image
  et son texte, coupe son son, et l'explorateur affiche « LE PROGRAMME
  RESTE OUVERT ET ATTEND ».
- Dans le menu, le **bouton guide** ouvre alors un volet : **Revenir au
  programme**, qui le retrouve tel qu'il l'avait laissé, ou **Arrêter le
  programme**. B ou guide ferme le volet. Il ne s'ouvre pas pendant que
  l'on tape au clavier.
- Pendant qu'il attend, un **deuxième programme** peut être lancé. Son
  volet propose **Passer à l'autre programme** : celui-ci attend à son
  tour, et l'autre revient tel qu'il était.

Seul le programme **devant** a l'écran, la manette et le son. En M67 et
M68, le noyau ne répondait qu'à lui : celui de derrière s'arrêtait à sa
prochaine demande. Depuis M69, il continue tant qu'il ne demande que ce qui
ne touche ni l'écran, ni la manette, ni le son (ci-dessous).

Limites :

- deux programmes au plus, un seul en attente ;
- un programme **à tous les droits** ne peut ni attendre ni tourner à côté
  d'un autre. S'il est choisi pendant qu'un autre est ouvert, il n'est pas
  lancé, et l'explorateur dit pourquoi ;
- un programme qui fait dessiner la **3D** par la puce ne peut pas attendre
  (le choix n'apparaît pas) : rien ne saurait mettre ce dessin de côté ;
- il ne lit ses fichiers que sur le **support d'où il a été lancé**, et sa
  sauvegarde que sur la clé d'où il vient. Si l'on change de support, ou
  si la clé est débranchée puis rebranchée, ses lectures échouent et sa
  sauvegarde est refusée. C'est le cas aussi quand la clé passe en haute
  vitesse ;
- deux programmes ne partagent jamais un cœur. Un programme qui occupe les
  quatre fils (TACHES avec trois tâches) n'en laisse aucun : le deuxième
  n'est pas lancé, faute de fil libre ;
- s'il ne reste pas assez de mémoire pour garder son écran, il reste devant
  (une ligne part dans le journal) ;
- un programme en attente qui finit tout seul : son résultat s'affiche
  quand on y revient.

## Le programme de derrière continue (M69)

Demandé par l'utilisateur le 2 décembre 2026 : la troisième partie de
l'étape 7 de [PROTECTION.md](PROTECTION.md).

Celui qui attend derrière le menu, ou derrière l'autre programme, reçoit
encore une réponse pour l'heure, une attente, ses fichiers, sa sauvegarde
et sa mémoire. Il ne voit rien et ne touche à rien de ce qui se voit ou
s'entend : pour le texte, le dessin, la manette, le son, la 3D ou une image
à décoder, il attend d'être revenu devant. Le noyau lui répond une fois par
tour, après celui de devant.

Le programme **CHRONO** le montre : A lance soixante secondes de travail ;
garde-le ouvert pendant ce temps, reviens après une minute, et le résultat
est déjà là ([PROGRAMMES.md](PROGRAMMES.md)).

## Le lecteur derrière le menu (V1.17.0)

Le lecteur de sons ([LECTEUR.md](LECTEUR.md)) gardé ouvert **continue de
jouer** : le noyau lui répond aussi pour son son et son document. Le
panneau du bouton GUIDE change pour lui :

- ouvert depuis le menu pendant qu'il joue derrière : « En lecture : »
  et le nom du morceau, puis « Revenir au lecteur », « Pause ou reprise »,
  « Morceau suivant », « Morceau précédent », « Arrêter le lecteur » ;
- ouvert dans le lecteur : les choix habituels, plus « Pause ou reprise »,
  « Morceau suivant », « Morceau précédent ».

Le panneau a maintenant six lignes au plus (`XO_SHELL_PANEL_CHOICES` depuis V1.18.0). Un son
choisi dans Fichiers pendant que le lecteur attend lui est donné, et il
revient devant.

## Toutes les pages dans le même style (M37)

![Une page habillée (simulation sur PC)](images/page.png)

*Simulation sur PC.*

Jusqu'à M36 seul le menu principal était graphique ; l'explorateur, les
pages wifi, le clavier, les essais et le texte des programmes restaient du
texte blanc sur fond bleu. Depuis M37 **toutes les pages ont le style du
lanceur** : une barre derrière le titre, une bande derrière la ligne
d'état, et la ligne choisie (celle qui commence par « > ») sur une bande
bleu vif.

Le moyen est volontairement modeste. Réécrire chaque page en graphique
aurait coûté des centaines de lignes par page et autant de risques. À la
place, un seul module, `kernel/skin.c` (environ 70 lignes), **redessine le
texte de l'écran de texte, caractère par caractère, aux mêmes places, avec
les couleurs et les bandes du lanceur**. Les pages ne savent pas qu'elles
sont habillées :

- leur contenu et leurs boutons ne changent pas ;
- l'écran de texte existe toujours dessous : c'est lui que lit `TEXTE`, et
  les tests des pages passent sans modification ;
- seules les lignes qui ont changé sont redessinées.

En conséquence, une fois le menu affiché, l'écran de texte n'est plus
jamais montré tel quel : tout ce qui se voit passe par l'image cachée de
M30. Un programme qui demande l'image pour dessiner (`gfx_start`) en
devient le propriétaire ; le noyau redessine sa page quand il la rend.

Limite assumée : c'est du texte habillé, pas une interface dessinée. Pas
d'icônes dans l'explorateur, pas d'animation.

## Ce que ce n'est pas encore

- Les pages ouvertes depuis les cases sont du texte habillé (M37), pas des
  pages dessinées une à une.
- Un essai qui écrivait plusieurs lignes sous l'ancien menu (« ESSAI DU
  MODULE WIFI », « ESSAI DU SON ») n'en montre plus que la dernière dans la
  bande du bas. Le journal réseau les garde toutes.
- Pas d'icônes en image, pas de fond d'écran, pas de réglages.
- Le noyau d'essai à faute volontaire garde l'écran de texte.

## Tests

`tests/test_launcher.py` (11 tests, retirés avec le lanceur en V1.18.0) dessinait le
lanceur et le volet sur PC et relisait l'image : une seule case choisie et la bonne, dans trois tailles d'image ;
chaque case a un dessin qui lui est propre et qui tient dans la case ; un
déplacement ne modifie que deux cases ; la barre et la bande ont chacune
leur place ; les textes trop longs sont coupés ; gauche et droite sautent
bien une colonne. L'aspect sur un téléviseur ne se teste pas : il se
regarde. Depuis V1.18.0, `tests/test_v1180.py` dessine le nouveau panneau
(l'image assombrie, la carte au milieu, la ligne choisie qui descend d'une
ligne à chaque fois, en 720 et en 480 lignes, un nom trop long coupé) et
`tests/test_panel.py` fait tourner le vrai `panel`.
