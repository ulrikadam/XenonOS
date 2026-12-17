# L'écran de démarrage animé (V1.55.0)

Demandé par l'utilisateur le 12 décembre 2026 : « au démarrage de XenonOS
on n'exploite pas le plein potentiel de la Xbox 360 comme le fait l'OS
d'origine ; dis-moi ce que tu en penses et ton plan », puis « Oui,
étape 1 ».

## Ce qui a été relevé

Le journal des deux démarrages du 11 décembre 2026 :

- le menu arrive à 13,6 s, puis à 23,7 s ;
- le fil principal fait tout, l'un après l'autre, et attend : le Wi-Fi
  (4 s, puis 14 s, avec un tour de boucle de près de 17 s), la découverte
  des appareils USB (environ 1 s), l'identité du téléviseur (environ
  3,7 s) ; la clé est prête à 6,8 s, dont 2,8 s d'attentes fixes ;
- les cinq autres fils ne font presque rien ;
- l'écran de démarrage est dessiné une fois, et sa barre n'avance qu'entre
  deux étapes : pendant les attentes, rien ne bouge ;
- la puce graphique et le 1080p n'arrivent qu'à la fin.

L'image de l'interface reste en 1 280 × 720 : en 1080p, c'est la puce qui
l'agrandit (`kernel/main.c`, `hd_boot`).

## Le plan, en quatre étapes

1. **L'écran de démarrage vivant (V1.55.0, ce document).**
2. Le 1080p et la puce dès le début (les réglages lus plus tôt sur la clé).
3. Un démarrage en parallèle : le Wi-Fi sans bloquer le fil principal,
   l'identité du téléviseur limitée dans le temps, les attentes fixes de la
   clé raccourcies, les jeux, logos et thèmes préparés par les autres fils.
4. Plus tard : le menu entièrement dessiné par la puce.

## Ce que fait la V1.55.0

- **Un fil d'aide dessine l'écran de démarrage environ trente fois par
  seconde** (`kernel/bootanim.c`, `boot_motion_job` dans `kernel/main.c`) :
  - la barre rejoint les étapes faites sans sauter, et une lumière court le
    long de la partie faite ;
  - un halo respire autour du cadre arrondi du logo (une respiration toutes
    les 2,6 s) ;
  - des lumières montent lentement derrière, sans jamais passer sur le
    logo, la barre ou les mots ;
  - trois points s'allument l'un après l'autre après les mots.
- **Le fil principal ne dessine plus** : il donne seulement les étapes et
  les mots. L'écran ne s'arrête donc plus pendant qu'il attend la clé, le
  Wi-Fi ou l'écran.
- **Le fil d'aide** est le 5, sinon le 4, le 3 ou le 2 ; jamais le 1, qui
  surveille le fil principal. Il n'écrit que dans la mémoire de l'image :
  aucun registre, aucun appareil.
- **Il est arrêté** (prié de s'arrêter, puis attendu un dixième de seconde
  au plus) avant que quelqu'un d'autre ne touche l'image ou l'écran : le
  passage en 1080p, le départ de la puce graphique, l'arrivée du menu. Une
  faute du fil principal l'arrête avant que l'écran d'erreur ne soit
  dessiné. Pendant un arrêt, l'écran est dessiné comme avant, immobile.
- **Sans fil libre**, ou si le fil ne répond pas, l'écran reste celui
  d'avant, immobile.
- **Le petit chargeur ne change pas** : son écran « CHARGEMENT »
  (`kernel/logo.c`) est le même, et il reste `8dbc7e5a`.
- **Le journal** dit à la fin : « DEMARRAGE : ECRAN ANIME, N IMAGES ».

## Outils

- `work/apercu_demarrage.py` dessine sur le PC, avec le code du noyau,
  quelques images et une animation GIF de trois secondes.
- `tests/test_v1550.py` vérifie la barre, le halo, les lumières, les arrêts
  et le chargeur.

## Ce que l'étape 1 ne change pas

La durée du démarrage : le menu arrive au même moment. C'est l'étape 3 qui
la raccourcira ; l'étape 1 fait seulement que l'attente n'est plus figée.

## L'étape 2 mise de côté

La console de l'utilisateur démarre en 720p : aucun journal ne montre « 1080P :
AU DEMARRAGE », le 1080p n'est pas gardé dans Réglages. Faire passer le 1080p
plus tôt ne lui changerait rien. À reprendre s'il garde un jour le 1080p.

## Le Wi-Fi derrière le menu (V1.56.0, étape 3)

Décidé par l'utilisateur le 12 décembre 2026 : « Oui, derrière le menu ».
C'est une exception, voulue, à sa demande du 8 décembre (rien sous le menu au
démarrage) : la console ne se fige plus pendant la reconnexion.

- **Le logo n'attend plus le Wi-Fi.** La protection de la mémoire, le service
  du contrôleur système, le 1080p (s'il est gardé) et la puce graphique
  suivent tout de suite la clé et les réglages ; le menu vient avec eux.
- **Le Wi-Fi est rejoint une fois le menu là**, comme avant (même fonction,
  même ordre : la liste des réseaux, puis la connexion et l'adresse).
- **Le menu vit pendant ce temps.** Quand le pilote attend le module Wi-Fi à
  haute vitesse (`kernel/usb.c`, `xo_usb_on_wait`), le noyau fait, environ
  trente fois par seconde, un petit tour (`wifi_menu_turn`) : l'horloge, la
  manette du joueur 1, les mouvements du menu, le dessin. Jamais le Wi-Fi, la
  clé, le réseau ou un autre appareil.
- **Ce qu'un bouton demande au noyau** (ouvrir une page, un programme, la
  liste des jeux de la clé) attend que le Wi-Fi ait fini, une demande à la
  fois. Le menu, lui, bouge tout de suite.
- **Le signe Wi-Fi de la barre du haut clignote** (une demi-seconde allumé,
  une demi-seconde éteint) tant que la connexion se fait, puis reste allumé.
- **Le journal dit** : « DEMARRAGE : WIFI DERRIERE LE MENU, RETROUVE EN MS …,
  MENU VIVANT … FOIS ».
- **À vitesse normale** (module Wi-Fi resté sur le contrôleur lent), le menu
  est là mais ne bouge pas pendant la connexion, comme avant.

Ce qui reste de l'étape 3 : la reconnexion plus rapide (le dernier canal et
la même adresse d'abord), les attentes fixes de la clé (2,8 s), les jeux et
les logos préparés par les autres fils pendant le démarrage.

## La connexion ralentie par le dessin (V1.56.1)

À l'essai de la V1.56.0, la connexion a été très longue (« ça a mis 8 ans à
se connecter »). Le petit tour du menu redessinait toute l'interface trente
fois par seconde pendant les attentes du Wi-Fi. Il ne redessine plus que ce
qui change (`ui_quiet`) : un bouton puis 0,4 s de mouvement, et le signe
Wi-Fi deux fois par seconde. Le journal dit maintenant le moment où la
liste des réseaux est prête, celui où chaque essai de connexion finit, et le
temps pris par le menu.

## L'identité de l'écran lue une fois (V1.57.0)

Le journal de l'essai de la V1.56.1 : avec le 1080p gardé dans Réglages, le
menu arrive à 13,2 s, dont 6,3 s pour le 1080p, arrêté 3,7 s à relire
l'identité de l'écran (son EDID, octet par octet par le contrôleur système)
pour le son HDMI. Elle a déjà été lue à l'allumage : le son préparé après le
1080p la reprend maintenant au lieu de la relire. Le menu est attendu vers
9,5 s.

Pistes suivantes, mesurées : l'attente fixe de 2,5 s après le passage de la
clé en haute vitesse (attendre plutôt que les appareils du contrôleur lent
soient revenus) ; la lecture de l'identité à l'allumage (3,7 s avant même
que le compte du démarrage ne commence) ; la connexion Wi-Fi elle-même
(8 s après la liste des réseaux).

## L'identité de l'écran lue plus vite (V1.62.0)

Restait la lecture de l'allumage : 3,7 s avant même que le compte du
démarrage ne commence, pour 3 103 messages au contrôleur système. Deux
changements, sans message nouveau : la réponse du contrôleur est redemandée
tout de suite au lieu d'une fois par milliseconde, et l'identité est lue en
une passe au lieu de deux. Le journal dit le temps pris (`SON HDMI : EN n
MS`).

Mesuré le 15 décembre 2026 (V1.62.0) : 1 816 messages, 2,8 s. La passe
unique a gagné ; la réponse redemandée sans pause, elle, ralentit le
contrôleur (1,56 ms par message au lieu de moins d'une). Depuis V1.62.1 le
port est relu tous les huitièmes de milliseconde : 2,1 s. Depuis V1.63.1
l'attente avant l'envoi aussi : **1,6 s**, et le menu prend l'écran à 5,8 s.
Ce qui reste est le temps de réponse du contrôleur (environ 0,7 ms par
message qui passe par sa ligne vers l'écran).

## Où en est le démarrage (12 décembre 2026, V1.58.0)

| Version | Le menu prend l'écran |
|---|---|
| V1.51 (11 décembre, 720p) | 13,6 s et 23,7 s |
| V1.56.1 (le Wi-Fi derrière le menu, 1080p) | 13,2 s |
| V1.57.0 (l'identité de l'écran lue une fois) | 9,6 s |
| V1.58.0 (la clé rapide sans attente fixe) | **6,3 s** |

Le Wi-Fi se connecte ensuite derrière le menu : au dernier essai, un premier
point d'accès n'a pas donné d'adresse, et le second a été joint à 21 s.

## Le démarrage de l'ébauche « Arc » (V1.77.0)

Demandé le 16 décembre 2026 (« le démarrage animé », parmi ce qui manquait
encore à l'ébauche). Ce que le fil d'aide fait et quand il est retenu n'a pas
changé (V1.55.0, plus haut) : seule l'animation elle-même est nouvelle
(`kernel/bootanim.c`, refait).

Sur le noir :

1. un **filament** de lumière grandit depuis le milieu (0,6 s), s'embrase,
   puis s'éteint ;
2. les **raies de lumière du xénon** se lèvent de lui, la plus proche du
   milieu d'abord (de 0,7 à 1,6 s) : la marque de l'interface, les dix-neuf
   raies les plus vives du bleu au rouge ;
3. elles redescendent en une **marque** de 13 points de haut, et le nom
   **XenonOS** apparaît dessous en grandes lettres fines, ses lettres se
   resserrant (de 1,7 à 2,6 s) ;
4. puis ce que fait le démarrage (« CLE USB », « ECRAN EN 1080P »...) en
   petites lettres espacées, et une **fine ligne** qui se remplit avec les
   étapes, une lueur courant dessus. Les raies scintillent tant que ça dure.

C'est la lumière du xénon, dessinée en formes : l'animation de personne
d'autre. Le petit chargeur garde son écran à lui (`kernel/logo.c`, inchangé :
son empreinte reste `8dbc7e5a`) : on voit donc son logo une fraction de
seconde, puis le noir et le filament.

Chaque image est faite en entier, à part, dans deux mégaoctets empruntés
pour le temps du démarrage, puis copiée à l'écran tuile par tuile (les deux
mémoires ont la même disposition) : rien ne clignote. Sans cette mémoire,
elle est dessinée droit sur l'écran. Quand le fil d'aide est retenu (le
1080p, la mise en route de la puce) ou n'existe pas, le fil principal
dessine une image de la même animation, là où elle en est ; si le fil
d'aide n'a jamais dessiné, l'image est celle de l'animation posée (la
marque, le nom, les mots, la ligne).

Aperçu sur le PC : `work/planche_demarrage.py` (six moments). Essais :
`tests/test_v1550.py` (refaits). **Sur la console : pas encore vu.**

## L'écran du petit chargeur et l'extinction (V1.81.0)

Le petit chargeur (`xenon.elf` sur la clé) montrait la tuile du xénon,
« CHARGEMENT » et une barre, puis le noir, puis l'animation du noyau. Il
montre maintenant **le début de cette animation** : le noir, et le
filament de lumière qui s'allonge du milieu à chaque étape du chargement.
Entier, c'est l'image du noyau à sa 620e milliseconde ; le chargeur le dit
au noyau par une marque en mémoire (`XO_BOOT_MARK_BASE`, à côté du relevé
du départ), et le noyau reprend son animation à cet instant-là : le
filament s'embrase, les raies en montent, le nom vient. Sans la marque, ou
sur une image d'une autre taille, l'animation part du noir comme avant.

À l'**extinction**, après le fondu du menu vers le noir : la même
animation **à l'envers**, une fois et demie plus vite (le nom et ses raies,
« À bientôt » dessous qui s'efface, les raies qui redescendent dans le
filament, le filament qui se resserre et s'éteint), puis la console
s'éteint. Dessinée par le noyau seul, dans de la mémoire prêtée le temps de
l'animation ; trois secondes au plus quoi qu'il arrive.

Aperçu : `outputs/interface-arc/images/v1810-chargeur-extinction.png`.
Sur la console : pas encore essayé.

