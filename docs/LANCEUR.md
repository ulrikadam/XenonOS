# Le lanceur graphique (M34)

Depuis M34 le menu principal n'est plus une liste de texte mais une grille
de cases, avec une barre d'état en haut et une bande de messages en bas.

![Le lanceur (simulation sur PC)](images/lanceur.png)

*Image produite par le vrai code du noyau compilé pour un PC. Ce n'est pas
une photo d'une console ; l'adresse et la température y sont inventées.*

## Ce qu'on voit

- **En haut** : le nom du système, puis la version, l'état du wifi et la
  température du processeur (relevée toutes les cinq secondes).
- **Au milieu** : douze cases, une par entrée du menu, chacune avec un
  pictogramme et son nom. La case choisie est en bleu vif, bordée de blanc.
- **En bas** : le dernier message du noyau (« WIFI : RECONNECTE… »,
  « MANETTE CONNECTEE »…), et le rappel des boutons.

## Se déplacer

Les cases sont rangées **par colonnes de trois** :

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
(le cas normal) ; pas depuis le lanceur ni depuis les pages de texte. Un
programme qui ne demande jamais rien au noyau continue de calculer derrière
le volet ; « Arrêter » retombe alors sur l'abandon après trois secondes
décrit dans [COEURS.md](COEURS.md).

## Ce que ce n'est pas encore

- Les pages ouvertes depuis les cases restent en texte.
- Un essai qui écrivait plusieurs lignes sous l'ancien menu (« ESSAI DU
  MODULE WIFI », « ESSAI DU SON ») n'en montre plus que la dernière dans la
  bande du bas. Le journal réseau les garde toutes.
- Pas d'icônes en image, pas de fond d'écran, pas de réglages.
- Le noyau d'essai à faute volontaire garde l'écran de texte.

## Tests

`tests/test_launcher.py` (11 tests) dessine le lanceur et le volet sur PC et relit
l'image : une seule case choisie et la bonne, dans trois tailles d'image ;
chaque case a un dessin qui lui est propre et qui tient dans la case ; un
déplacement ne modifie que deux cases ; la barre et la bande ont chacune
leur place ; les textes trop longs sont coupés ; gauche et droite sautent
bien une colonne. L'aspect sur un téléviseur ne se teste pas : il se
regarde.
