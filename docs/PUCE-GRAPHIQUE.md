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

## Le 1080 : des essais qui ne changent jamais l'écran (V1.10.0)

Demandé par l'utilisateur le 6 décembre 2026 (« écris déjà dans l'os une
batterie de test pour la 1080 »). Aucune source ne donne les réglages d'un
mode de 1080 lignes : les modes de libxenon s'arrêtent à 720 lignes (HDMI
et composantes) et à 1440×900 (VGA), XeLL est libxenon, et Linux 7.3 garde
le mode qu'il trouve (son pilote de la puce vidéo ne fait que lire et
écrire des registres, sans tableau). Écrire ces réglages voudrait dire les
deviner : un écran noir jusqu'au redémarrage dans le meilleur cas. La
batterie ne le fait donc jamais ; elle dit ce qui est prêt et ce qui manque.

**Réglages › Atelier › « Le 1080 (essais, l'écran ne change pas) »**, puis
X pour refaire, B pour revenir (`hd_trial` dans `kernel/main.c`) :

1. **le téléviseur** : la description (EDID) que libxenon lit à chaque
   démarrage pour le son HDMI (`xo_xenos_edid`), lue par `kernel/edid.c`
   (normes VESA E-EDID et CEA-861) : le mode préféré, 1080p à 60, 50 ou
   24 Hz, 1080i, 720p, l'horloge la plus haute. Rien qui nomme le
   téléviseur n'est gardé ni dit ;
2. **la mémoire** : une image 1080 à l'adresse de l'écran (celle de
   libxenon) prend 8 Mo, dont 5 au-dessus de l'image d'aujourd'hui ; la
   page dit s'ils n'ont jamais changé depuis l'allumage ;
3. **le processeur** : le fond animé dessiné par un seul fil en 1280×720,
   en 1920×1080 et en 960×540 (ce que la puce agrandirait), chronométré,
   dans un morceau du distributeur rendu aussitôt ;
4. **la puce** : une image 1080 (8,3 Mo) tient dans ses 10 Mo de mémoire
   interne, en une fois ;
5. **ce qui manque** : les réglages de l'écran en 1080, sans source.

Rien n'est écrit dans un appareil ; le journal dit tout (lignes « 1080 : »).

## Le relevé du 1080 (V1.11.0)

Aucune source publique ne donne un réglage complet du 1080 (recherché le
6 décembre 2026 : la page « Modesetting » de Free60 n'a que des valeurs
incohérentes de la puce graphique et rien de la puce vidéo). Free60 avait
un outil, Dumpana, pour **relever** la puce vidéo d'une console dont le
système de Microsoft avait réglé un mode. V1.11.0 fait de même, en
lecture seule, au seul moment où ces réglages sont encore là : quand le
petit chargeur trouve l'écran du tableau de bord, juste avant de régler le
sien (`xo_xenos_survey` dans `kernel/xenos_init.c`, appelé par
`loader/loader.c`) :

- les 98 registres de la puce vidéo que libxenon écrit ou lit
  (`xenos_init_ana_new`), chacun par la lecture de libxenon ;
- les 85 registres de la puce graphique que le réglage d'un mode de
  libxenon écrit ;
- l'écran tel qu'il était à l'entrée (dix registres).

Le relevé est laissé à `010F0000` (au-dessus du petit chargeur), scellé par
une somme ; le noyau le prend au démarrage avant toute chose, efface sa
marque et l'écrit dans le journal. Pour qu'il porte sur le 1080, le tableau
de bord doit être réglé en 1080p (Paramètres › Système › Paramètres de la
console › Affichage › Paramètres TVHD). S'en servir pour passer XenonOS en
1080 sera une étape à part, sur décision : écrire ces valeurs reste un
risque d'écran noir jusqu'au redémarrage.

## L'essai du 1080p (V1.12.0)

Le relevé de V1.11.0 a montré ce que fait le tableau de bord en 1080p : un
balayage 1080p à 60 Hz (2200×1125 en tout, 1920×1080 montrés) et une image
de 1280×720 agrandie par le redimensionneur de la puce. V1.12.0 le refait à
la façon de libxenon (`xo_xenos_hd`) : les étapes de `xenos_init`, son mode
fait de ces nombres, la table HDMI 720p de la puce vidéo avec six valeurs du
tableau de bord, puis seize registres de la puce graphique avec les valeurs
du tableau de bord (le redimensionneur et la synchronisation). L'image reste
celle que XenonOS dessine déjà (1280×720), avec ses couleurs.

**Réglages › Atelier › « Le 1080 »**, A, puis A sur la question. L'écran
s'éteint un instant ; une page demande « Garder ce mode ? » : A sur la
manette dans les 15 secondes le garde jusqu'à l'extinction ; B, ou rien, et
le 720p revient tout seul. Seulement sur la carte et le câble du relevé
(une Trinity en HDMI) ; jamais au démarrage.

**Essayé sur la console le 6 décembre 2026** : le 1080p passe, l'image est
bonne, gardée par A ; mais pas de son. La cause : la préparation de l'écran
efface les réglages du son de la puce HDMI, et XenonOS ne les refaisait pas
(libxenon, lui, prépare toujours le son après l'écran). **V1.13.0** les
refait tout seul après le passage en 1080p et après le retour au 720p.

**V1.14.0** : Réglages › Résolution garde le 1080p pour les démarrages
suivants (le téléviseur doit dire qu'il le prend) ; secours : LB + RB + B
tenus 3 secondes.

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
