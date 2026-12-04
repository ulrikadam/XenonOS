# La puce graphique, premier pas : la lire (M46)

La puce graphique est le plus gros morceau du matériel. Jusqu'à M45 le
noyau ne lui parle pas du tout : il dessine avec le processeur dans
l'image que XeLL a réglée, et la puce l'affiche.

M46 ne change rien à cela. Il ajoute seulement **cinq lectures**, celles
que fait le pilote de libxenon (`drivers/xenos/xe.c`), dans
`kernel/gpu.c`. Jusqu'à M46B aucun registre de la puce n'est écrit ; M47
en écrit quatre, à l'essai (voir plus bas).

| Registre | Ce qu'il dit | Dans libxenon |
| --- | --- | --- |
| `6110` | adresse de l'image affichée | `r32(0x6110)` |
| `6120` | points par ligne de mémoire | `r32(0x6120)` |
| `6134` | largeur | `r32(0x6134)` |
| `6138` | hauteur | `r32(0x6138)` |
| `6534`, bit `1000` | l'écran est entre deux images | `Xe_IsVBlank` |

## À quoi sert le retour d'image

Un écran redessine l'image cinquante ou soixante fois par seconde. Entre
deux images il y a un court instant où rien n'est tracé : le retour
d'image. Changer l'image à ce moment-là ne se voit pas ; la changer au
milieu d'un tracé donne une image coupée en deux.

Le noyau ne savait pas quand ce moment arrive. Savoir le lire est la
condition de tout le reste : montrer un dessin sans coupure, changer
d'image d'un seul coup, mesurer la cadence réelle de l'écran.

## Ce que fait la page

« Informations », **X** (Matériel), puis **LB**.

- L'image affichée d'après la puce, comparée à celle dans laquelle le
  noyau dessine. Elles doivent être les mêmes.
- Le retour d'image, observé pendant une seconde, en lisant le registre
  aussi vite que possible : nombre d'images par seconde au dixième près,
  part du temps passée entre deux images, nombre de lectures faites.

**X** mesure encore, **B** revient. La page occupe le noyau pendant une
seconde : manette, réseau et son attendent ce temps-là.

La cadence est calculée entre le premier et le dernier retour vus, pas
sur le nombre de retours dans la seconde : c'est ce qui permet de
distinguer 59,9 de 60.

## Attendre le retour pour montrer un dessin

Allumée d'office depuis M46B, après l'essai du 30 novembre 2026 (image
nette, rien de plus lent). Sur la même page, **Y** éteint ou rallume
l'attente : avant de copier un
dessin vers l'écran (`api_gfx_present`, `kernel/main.c`), le noyau attend
alors que l'écran soit entre deux images. Cela vaut pour les programmes
de la clé comme pour les pages du noyau. La puce n'est toujours que lue.

- En M46 elle était éteinte au démarrage et s'allumait par Y.
- Si l'écran est déjà entre deux images, le dessin part tout de suite ;
  sinon l'attente dure au plus le temps d'une image.
- Garde-fou : une attente ne dépasse jamais un vingt-cinquième de
  seconde, et trois attentes de suite sans retour l'éteignent d'elles-mêmes
  (« SIGNAL PERDU »). Rien ne peut rester bloqué sur un signal qui ne
  bouge pas.
- La page refuse de l'allumer si la mesure n'a vu aucun retour.

Ce qu'il faut regarder à l'essai : avec l'attente, un programme qui
dessine vite (COMETE) doit perdre ses coupures d'image, s'il en avait ;
il peut aussi ralentir un peu, puisque chaque dessin attend.

## Montrer une autre image : la première écriture (M47, à l'essai)

Décidée par l'utilisateur le 30 novembre 2026. Aujourd'hui un dessin est
fait dans une image cachée, puis **recopié** vers l'image que la puce
affiche. L'autre façon est de dire à la puce d'afficher directement
l'image cachée : plus de copie.

M47 n'en fait pas encore un usage : il **essaie** seulement que la puce
obéit, sur la page, par **START**.

1. Le journal annonce l'essai, puis part.
2. Une bande verte portant « IMAGE CACHEE, MONTREE PAR LA PUCE » est
   dessinée dans l'image cachée. Rien ne la copie vers l'écran : si on la
   voit, c'est que la puce affiche bien cette image.
3. Au retour d'image, la puce reçoit l'adresse de l'image cachée
   (`xo_gpu_show` : registres `6110`, `6120`, `6134`, `6138`, comme
   `Xe_SetFrameBufferSurface` de libxenon).
4. Trois secondes plus tard, elle reçoit de nouveau l'adresse habituelle,
   quoi qu'il se soit passé, et la page est redessinée.

La page affiche l'adresse que la puce a relue pendant et après.

Garde-fous : rien n'est écrit si la puce n'affiche pas l'image que le
noyau croit ; l'écriture refuse une image sans taille ou qui sort de la
mémoire ; jamais au démarrage.

**Essayé le 1er décembre 2026 : la bande verte est apparue**, la puce a
relu `00800000` pendant l'essai et `1E000000` après, et l'affichage est
revenu comme avant. La puce affiche donc l'image qu'on lui désigne.

## Montrer les dessins en échangeant deux images : étudié, pas fait

L'utilisateur a donné son accord le 1er décembre 2026 (« Oui, vas-y »).
En regardant de près, **le gain annoncé n'existe pas** avec la façon de
dessiner d'aujourd'hui, et rien n'a été écrit.

Les programmes ne redessinent que ce qui change (`gfx_present` montre « ce
qui a été dessiné depuis le dernier appel »). Si l'on échange deux images
au lieu de recopier, l'image qui redevient cachée est en retard d'un
dessin : il faut y recopier ce qui vient de changer avant de pouvoir
continuer. La quantité recopiée est exactement la même qu'avant. Seul
l'instant change, et l'image coupée en deux est déjà évitée par l'attente
du retour d'image.

En face, le changement toucherait tout ce qui dessine (lanceur, pages,
volet du bouton guide, programmes), dans une partie du noyau que le PC
n'essaie pas, avec une écriture dans la puce à chaque dessin.

L'échange d'images garde un vrai intérêt pour un programme qui redessine
**toute** l'image à chaque fois (un jeu en mouvement continu) : là, plus
aucune copie. Il faudra alors un service à part pour les programmes, qui
dise clairement que l'image rendue ne contient pas le dessin précédent.
À faire quand un tel programme existera.

## Ce qui n'est pas lu

Les horloges de la puce : libxenon ne les lit que sur les puces plus
anciennes que celle des consoles essayées (numéro `5841`). Tout le reste
de la puce : rien dans la référence ne dit de le lire sans l'écrire.

## Ce que les essais sur PC couvrent, et ce qu'ils ne couvrent pas

Couvert (`tests/test_gpu.py`, dix essais) : les quatre registres de
l'image et eux seuls, le bit du retour parmi d'autres bits, le fait que
rien n'est jamais écrit, le calcul de la cadence pour 25, 30, 50, 59,94,
60 et 75 images par seconde, la part du retour, le passage de l'horloge
par zéro, peu de lectures, un signal qui ne bouge pas, et l'attente du
retour avec sa limite.

Pas couvert par le PC, mais **vérifié sur la console** le 30 novembre
2026 : la vraie puce lève bien ce bit pendant le retour d'image (60
retours en une seconde, 59,9 images par seconde, 4,1 % du temps entre
deux images, 1,6 million de lectures par seconde).

La suite est dans [3D.md](3D.md) : l'utilisateur a décidé le 1er décembre
2026 de faire la 3D, par étapes.

## La suite, par ordre de risque

1. **Attendre le retour d'image avant de montrer un dessin** : fait,
   confirmé sur la console, allumé d'office depuis M46B.
2. Changer d'image d'un seul coup en donnant à la puce une autre adresse :
   décidé, essayé avec succès en M47. S'en servir pour montrer les
   dessins sans copie est l'étape suivante : un autre usage de la même
   écriture, à faire décider par l'utilisateur.
3. Changer de définition, puis l'accélération : beaucoup d'écritures,
   d'après le pilote de libxenon. **Sur décision expresse**, étape par
   étape. Un mauvais réglage donne un écran noir jusqu'au redémarrage.
