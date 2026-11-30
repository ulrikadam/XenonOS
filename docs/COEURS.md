# Les six fils du processeur (M27)

Le processeur de la Xbox 360 a trois cœurs, et chaque cœur exécute deux fils
à la fois : six fils matériels, numérotés de 0 à 5. Jusqu'à M26, XenonOS
n'en utilisait qu'un. Les cinq autres tournaient en rond dans une boucle
vide, dès le démarrage.

M27 est la première étape : **les cinq autres fils entrent dans le noyau, se
signalent, et savent faire un calcul qu'on leur confie.** Ce n'est pas encore
du multitâche : le noyau reste sur le fil 0, et rien de ce qui existait
(écran, USB, réseau, wifi, programmes) ne change de fil.

## Base vérifiée dans les sources

libxenon (`drivers/elf/elf.c`, `elf_run.S`), même version que dans
[BOOT.md](BOOT.md) ; lu, pas lié.

- Avant de lancer le noyau, XeLL met les cinq autres fils en attente, puis
  les envoie tous à l'adresse `entrée + 0x60`.
- Ils y arrivent comme le fil 0 : mode réel 64 bits, mêmes réglages du
  processeur, et leur numéro dans le registre PIR.
- **Rien ne dit dans quel ordre.** Un fil secondaire peut arriver avant que
  le fil 0 ait fini de remettre sa mémoire à zéro.

## Ce que fait le noyau

Dans `arch/powerpc/start.S`, à `entrée + 0x60` :

1. masquer les interruptions, lire son numéro ; tout numéro hors de 1 à 5
   retourne à la boucle vide ;
2. **attendre la porte** : un mot en mémoire (`xo_smp_gate`), que le fil 0
   ouvre une fois sa mémoire prête et les vecteurs d'exception installés.
   Pendant cette attente le fil ne lit que ce mot et n'écrit rien ;
3. passer en mode 32 bits, exactement comme le fil 0 ;
4. prendre **sa propre pile** : 8 Kio par fil, cinq piles rangées après
   celle du fil 0 ;
5. appeler `xo_smp_entry(numéro)` en C (`kernel/smp.c`).

Deux précautions tiennent à l'ordre d'arrivée inconnu :

- la porte est dans les données chargées depuis le fichier (elle vaut zéro
  dans le fichier), pas dans la mémoire que le fil 0 efface ;
- les piles ne font pas partie non plus de cette mémoire effacée.

`scripts/verify_elf.py` refuse un noyau où l'une de ces deux conditions
n'est pas remplie.

## Ce que fait un fil secondaire

Chaque fil a une case de 128 octets rien qu'à lui (une ligne de cache :
un fil qui écrit dans sa case ne ralentit pas les autres). Il y inscrit
qu'il est arrivé, puis tourne dans une boucle :

- compter ses tours (le compteur avance tant que le fil vit) ;
- si le fil 0 a déposé une demande dans la case, faire le calcul et y
  ranger le résultat.

Le calcul d'essai compte les nombres premiers en dessous d'une limite. Il
n'utilise que la pile du fil : les six fils peuvent le faire en même temps.

**Un fil secondaire ne touche à rien d'autre que sa pile et sa case** : ni
l'écran, ni l'USB, ni le réseau, ni la clé. Aucune des règles de sûreté du
projet n'est donc concernée par ce jalon.

Le partage de mémoire entre fils repose sur deux choses simples : un mot de
32 bits est écrit d'un seul coup, et l'instruction `sync` met en ordre les
écritures d'un fil avant que les autres ne les lisent. Une seule demande à
la fois par fil : le fil 0 n'en dépose pas tant que la précédente n'est pas
finie.

## L'essai : « ESSAI DES COEURS »

Nouvelle ligne du menu, sans confirmation (rien n'est modifié). Elle ouvre
une page qui se remplit en une dizaine de secondes :

```text
ESSAI DES COEURS

FILS ACTIFS : 6 SUR 6
TEMPERATURES (C) : PROCESSEUR, PUCE GRAPHIQUE, MEMOIRE, CARTE
AU REPOS :  55 50 48 38 C
UN CALCUL SUR UN FIL : 400 MS
6 CALCULS ENSEMBLE, DIX FOIS :
TOUR 1 : 600 MS, 6 JUSTES  56 50 48 38 C
TOUR 2 : 600 MS, 6 JUSTES  57 50 48 38 C
...
ESSAI TERMINE

B : RETOUR AU MENU
```

(les durées et températures de cet exemple sont inventées.)

- « FILS ACTIFS » : combien de fils sont arrivés jusqu'au C.
- « UN CALCUL SUR UN FIL » : le temps du calcul fait une fois, par le fil 0.
- Chaque « TOUR » : le même calcul fait une fois par chaque fil, tous en
  même temps ; sa durée, le nombre de résultats justes, puis les quatre
  températures relevées à la fin du tour.

**Comment lire les durées.** Si les fils ne travaillaient pas vraiment côte
à côte, six calculs prendraient six fois le temps d'un seul. Deux fils d'un
même cœur se partagent ce cœur : on s'attend donc à une durée entre une et
deux fois celle d'un calcul seul, pas à l'égalité.

La commande à distance `INFO` donne aussi le nombre de fils actifs et les
quatre températures.

## Températures, ventilateur, tension

Ce que le noyau sait faire, et ce qu'il ne fait pas :

| | État |
| --- | --- |
| Températures | **Lues** : le noyau pose la question au contrôleur d'alimentation de la console (message `0x07`, d'après libxenon `xenon_smc.c`). Quatre capteurs : processeur, puce graphique, mémoire vidéo, carte mère. Lecture seule. |
| Ventilateur | **Ni lu ni commandé.** C'est le contrôleur d'alimentation qui règle le ventilateur lui-même, d'après ces mêmes températures, comme sous le système d'origine. XenonOS ne lui envoie aucun ordre de vitesse. Les sources étudiées ne montrent pas de message pour lire la vitesse. |
| Tension | **Ni lue ni réglée.** Les sources étudiées ne montrent aucun capteur de tension lisible. XeLL règle la vitesse et la tension du processeur avant de lancer le noyau ; XenonOS n'y touche pas. |

L'essai s'arrête de lui-même :

- si le processeur atteint 85 °C (« ARRET : PROCESSEUR A 85 C OU PLUS ») ;
- après trois tours seulement si les températures ne peuvent pas être lues ;
- si un fil ne répond pas en dix secondes.

Le seuil de 85 °C est un choix prudent de ce projet, pas une valeur du
constructeur. Indépendamment de XenonOS, le contrôleur d'alimentation garde
sa propre protection et coupe la console si elle surchauffe.

L'ordre des quatre capteurs (processeur, puce graphique, mémoire, carte)
est celui qu'utilisent les programmes libxenon. Sur la console, les valeurs
lues sont compatibles avec cet ordre (processeur le plus chaud, carte la
plus froide), ce qui ne le prouve pas.

## Résultat sur la console

Le 29 novembre 2026, sur une Xbox 360 S « Trinity » : 6 fils actifs sur 6 ;
un calcul seul en 337 ms ; six calculs ensemble en 573 ms, dix fois de
suite, tous justes. Six calculs coûtent donc 1,7 fois le temps d'un seul, au
lieu de 6 fois : le travail est fait environ 3,5 fois plus vite. On
n'atteint pas 6, parce que deux fils d'un même cœur se partagent ce cœur.
Températures pendant l'essai : 64 à 66 °C au processeur, sans hausse sur
six secondes. Détail dans [VALIDATION.md](VALIDATION.md).

## Le répartiteur de tâches (M28)

M27 ne savait confier qu'un calcul d'essai, à un fil désigné. M28 en fait
un service du noyau : **on lui donne un travail, il choisit le fil.**

Un travail est une fonction et une adresse de données. Le noyau (fil 0)
appelle `xo_smp_run` ; le répartiteur choisit un fil libre et lui confie le
travail ; plus tard le noyau demande si c'est fini et récupère le résultat.

Comment le fil est choisi, dans l'ordre :

1. un fil libre **dont le voisin de cœur est libre aussi** : deux fils d'un
   même cœur se partagent ce cœur, un cœur entier vaut donc mieux ;
2. le fil 1 en dernier : son voisin est le fil 0, celui du noyau, qu'il
   ralentirait ;
3. à égalité, le fil qui a le moins travaillé jusque-là.

Si aucun fil n'est libre, le répartiteur le dit et le noyau fait le travail
lui-même : rien n'attend dans une file. Un travail à la fois par fil.

**Ce qu'un travail a le droit de faire** : utiliser sa pile et les données
qu'on lui a désignées, rien d'autre. Pas d'écran, d'USB, de réseau ni de
clé. Celui qui confie un travail ne touche plus à ces données tant que le
travail n'est pas fini.

### Premier vrai travail : la clé du wifi

Se connecter avec un mot de passe demande de le transformer en clé : quatre
mille tours d'un calcul, le seul calcul long d'une connexion. Jusqu'à M27,
le noyau le faisait avant de s'adresser à la box. Depuis M28, il le confie
à un autre fil **et s'adresse à la box pendant ce temps** ; il reprend la
clé quand il en a besoin. Le journal dit quel fil a calculé et en combien
de temps :

```text
WIFI : CLE CALCULEE PAR LE FIL 2 EN 150 MS
```

(durée inventée.) Si aucun fil n'est libre, ou si le fil ne répond pas en
dix secondes, le noyau fait le calcul lui-même, comme avant. Le mot de
passe et la clé restent dans la mémoire du noyau ; la copie de travail de
la clé est effacée dès qu'elle a servi. La reconnexion à un réseau retenu
ne fait pas ce calcul (la clé est déjà là) : elle ne change pas.

## Un programme sur un autre fil (M29)

Jusqu'à M28, un programme lancé depuis la clé tournait sur le fil du noyau :
tant qu'il calculait sans rien demander, plus rien d'autre ne vivait (ni
manette, ni réseau, ni son). Depuis M29, **le programme tourne sur un autre
fil, choisi par le répartiteur, et le noyau reste sur le sien.**

Un programme a besoin du noyau pour tout ce qui se voit ou s'entend :
écrire, dessiner, lire la manette, jouer une note, lire un fichier. Or un
fil secondaire n'a pas le droit de toucher à l'écran ni au matériel. La
solution est un guichet :

1. le programme appelle un service, exactement comme avant ;
2. sur son fil, ce service ne fait qu'écrire une demande (un numéro et six
   valeurs au plus) et attendre ;
3. le fil 0 voit la demande, l'exécute avec le vrai service, range la
   réponse ;
4. le programme reprend.

**Le fil 0 reste donc le seul à toucher à l'écran, à l'USB, au son et à la
clé.** Les règles d'écriture sur la clé sont inchangées : une sauvegarde
passe par le même chemin qu'avant, exécuté par le fil 0.

Pendant qu'un programme tourne, le fil 0 fait deux choses en boucle :
répondre aux demandes, et faire vivre le noyau (manette, USB, réseau, son),
que le programme demande quelque chose ou non.

Rien ne change pour les programmes : même interface (`include/xo_app.h`,
toujours version 5), mêmes fichiers `.XOA`, pas de recompilation.

### Arrêter un programme

BACK + START + LB + RB, comme avant. Le fil 0 ne peut pas arracher un
programme à un autre fil (le noyau n'a pas d'interruptions). Il lui fait
donc dire « arrête » à sa prochaine demande : le programme est alors quitté
sur son propre fil.

- Un programme qui demande régulièrement quelque chose (tous ceux qui
  affichent ou lisent la manette) s'arrête aussitôt.
- Un programme qui tourne en rond sans jamais rien demander ne peut pas
  être arrêté. **Mais le noyau, lui, reste vivant** : après trois secondes
  il revient à l'explorateur de fichiers et l'annonce. Le fil du programme
  reste occupé jusqu'à l'extinction, et aucun autre programme ne peut être
  lancé d'ici là (le code bloqué occupe toujours la mémoire des
  programmes). Avant M29, ce cas figeait toute la console.

### Si aucun fil n'est libre

Le programme tourne sur le fil du noyau, comme avant M29. Le journal dit
dans tous les cas où il a été lancé : « PROGRAMME : LANCE SUR LE FIL 2 » ou
« PROGRAMME : LANCE SUR LE FIL DU NOYAU ».

### Ce que ce n'est pas encore

Un seul programme à la fois. Lancer plusieurs programmes ensemble demande
de décider qui dessine à l'écran, de donner à chacun sa zone de mémoire, et
de pouvoir arrêter de force celui qui se bloque : c'est l'étape suivante,
la plus grosse.

## Dessin réparti sur les fils (M31)

Remplir ou copier une image entière, c'est écrire 3,5 Mo en 1280 × 720.
`kernel/spread.c` coupe ce travail en parts égales et en confie une à
chaque fil libre :

- le fil 0 garde la première part ; les autres vont aux fils 2 à 5 libres
  à cet instant (celui qui fait tourner le programme est occupé, il n'est
  pas pris) ;
- le fil 1 n'est jamais utilisé : il partage son cœur avec le fil 0, qui
  travaille aussi ;
- les parts sont coupées sur des lignes de cache entières : deux fils
  n'écrivent jamais la même ;
- en dessous de 256 Ko, le fil 0 fait tout seul : partager coûterait plus
  que le travail.

Deux opérations en profitent : effacer l'image (`gfx_start`) et recopier
l'image cachée à l'écran (`gfx_present`). Les rectangles et le texte restent
sur le fil 0.

La page « ESSAI DES COEURS » mesure le gain : six tours de calcul (au lieu
de dix), puis vingt images copiées à l'écran et vingt images remplies, par
un fil puis par les fils disponibles :

```text
20 IMAGES ENTIERES :
COPIER A L'ECRAN, 1 FIL 180 MS, 5 FILS 60 MS
REMPLIR, 1 FIL 90 MS, 5 FILS 30 MS
```

(durées inventées.) La copie ne montre rien de neuf : l'image cachée est
d'abord chargée avec ce que l'écran affiche déjà.

Mesuré sur la console le 30 novembre 2026, en 1280 × 720 : copier une
image prend 11 à 12 ms à un fil et 5,5 à 7,5 ms à cinq ; la remplir prend
5,6 ms à un fil et 5,2 ms à cinq. **Le partage aide la copie (environ deux
fois), pas le remplissage** : ces travaux sont limités par la mémoire, que
les fils se partagent, et non par le calcul. La leçon pour la suite est
que répartir du dessin ne vaut que s'il y a du calcul dedans (mise à
l'échelle, décodage d'image, texte), pas pour de simples écritures.

## Le repos des fils (M35)

Jusqu'à M34, les six fils tournaient à plein régime en permanence : chacun
regardait sans arrêt, le plus vite possible, s'il avait du travail. Depuis
M35, **un fil qui n'a rien à faire le dit au processeur**.

Ce qui est fait, et seulement cela :

- un fil en attente **baisse sa propre priorité** et laisse passer des
  instructions d'attente, puis regarde de nouveau s'il a du travail ;
- dès qu'un travail arrive, il **reprend sa priorité normale** avant de le
  faire ;
- le fil du noyau fait de même environ un dixième de milliseconde à chaque
  tour de sa boucle où rien ne lui a été demandé (menu, lanceur) ; pas
  pendant qu'un programme tourne, pour ne pas le ralentir ;
- un programme qui attend une réponse du noyau laisse lui aussi la place.

Ces instructions sont des « indices » : des formes de l'instruction `or`
qui ne modifient aucun registre (`or 1,1,1`, `or 2,2,2`, `or 31,31,31`).
Sur les processeurs de cette famille, elles règlent la priorité d'un fil et
le retiennent quelques cycles au profit de l'autre fil du même cœur. Sur un
processeur qui ne les connaîtrait pas, elles ne font rien du tout.

**Ce qui n'est pas fait : le vrai sommeil.** Arrêter un fil ou un cœur
demande de savoir le réveiller par une interruption, que le noyau n'a pas.
Un fil endormi sans réveil possible serait perdu jusqu'à l'extinction. Ici
aucun fil n'est jamais arrêté : chacun continue de regarder s'il a du
travail, seulement moins souvent.

**Le gain n'est pas connu d'avance.** Il se mesure : la page
« INFORMATIONS » a une touche **Y** qui met le repos en service ou hors
service, et `INFO` donne les températures. Il suffit de comparer, dans la
même séance, quelques minutes avec et quelques minutes sans. Les
températures de cette console varient de vingt degrés entre une console
qu'on vient d'allumer et une console chaude : comparer deux séances
différentes ne prouverait rien.

Mesuré le 30 novembre 2026 sur une console « Corona », en basculant le
repos dans la même séance : repos coupé, le processeur passe de 62 à 68 °C
en trois minutes et monte encore ; repos remis, il redescend à 64 °C en
trois minutes. **Ces simples indices valent donc au moins 4 à 6 degrés.**
Détail et limites dans [VALIDATION.md](VALIDATION.md).

Le vrai remède à la chauffe au repos reste le sommeil des cœurs, qui
viendra avec les interruptions.

## Limites

- Pas de multitâche. Le répartiteur ne sert encore qu'à deux choses : le
  calcul d'essai et la clé du wifi. Pas de file d'attente, pas de moyen
  d'arrêter un travail en cours.
- Les fils secondaires tournent sans s'arrêter, même sans travail, comme
  avant M27 où ils tournaient déjà à vide : la console ne chauffe donc pas
  plus au repos qu'avant. Le fil 1 partage son cœur avec le fil 0.
- Si un fil secondaire fait une faute, l'écran d'erreur s'affiche (il
  indique le numéro du fil), mais le fil 0 continue et peut redessiner par
  dessus.
- Dans le code cryptographique, seule la partie utilisée pour la clé du
  wifi (SHA-1, HMAC, PBKDF2) est confiée à un autre fil : elle ne garde
  aucun état. Le chiffrement AES prépare ses tables au premier usage et
  reste sur le fil 0.
- Un programme chargé depuis la clé tourne sur un autre fil, mais ne peut
  pas lui-même confier du travail aux autres fils.
- Chaque demande d'un programme traverse deux fils : un programme qui
  dessine par milliers de petits appels peut être plus lent qu'avant. Non
  mesuré.
- Un programme garde tous les droits (pas de protection mémoire) : il peut
  toujours écrire où il veut, y compris sur le matériel, sans passer par le
  guichet. Le guichet protège le noyau des programmes honnêtes, pas des
  autres.

## Tests

`tests/test_smp.py` : le PC n'a pas de second fil Xenon. Le test joue
chaque fil à tour de rôle en appelant lui-même un tour de sa boucle. Il
prouve la tenue des comptes (qui est arrivé, quelle demande est finie, quel
résultat est à qui, refus des numéros invalides) et le calcul, comparé à un
décompte fait en Python. **Il ne prouve pas que six fils PowerPC tournent
ensemble** : seul l'essai sur la console le montre.
