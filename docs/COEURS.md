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

**Depuis V1.82.5** (18 décembre 2026) : les fils secondaires qui attendent
se reposent toujours ainsi, que le repos du fil 0 soit en service ou non.
La page qui mettait le repos en service a été retirée en V1.35.0 ; depuis,
il restait coupé, et une tâche de programme sans travail attendait en
tournant à plein régime sur le cœur de son programme, qu'elle ralentissait
(l'émulateur PlayStation calcule sur le fil 2, et la deuxième tâche est
sur le fil 3, le même cœur). Le fil 0 garde son propre réglage, coupé.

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

- Deux programmes ouverts au plus depuis M67, un seul devant
  ([LANCEUR.md](LANCEUR.md)) ; ils ne partagent jamais un cœur
  ([PROTECTION.md](PROTECTION.md), étape 7).
  Le répartiteur sert au calcul d'essai, à
  la clé du wifi, au dessin, au programme et à ses tâches. Pas de file
  d'attente. Seuls un programme **sans droits** et ses tâches peuvent
  être arrêtés de force ([PROTECTION.md](PROTECTION.md)).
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
- Un programme sans droits peut confier des tâches à d'autres fils
  depuis M63 ([PROGRAMMES.md](PROGRAMMES.md)), mais pas un programme à
  tous les droits.
- Chaque demande d'un programme traverse deux fils : un programme qui
  dessine par milliers de petits appels peut être plus lent qu'avant. Non
  mesuré.
- Depuis M59, un programme est sans droits par défaut. Celui qui demande
  **tous les droits** peut encore écrire où il veut, y compris sur le
  matériel ; le noyau demande alors une confirmation.

## Tests

`tests/test_smp.py` : le PC n'a pas de second fil Xenon. Le test joue
chaque fil à tour de rôle en appelant lui-même un tour de sa boucle. Il
prouve la tenue des comptes (qui est arrivé, quelle demande est finie, quel
résultat est à qui, refus des numéros invalides) et le calcul, comparé à un
décompte fait en Python. **Il ne prouve pas que six fils PowerPC tournent
ensemble** : seul l'essai sur la console le montre.

## Vrai sommeil des fils (M41, à l'essai)

Le « repos » de M35 ne fait que ralentir un fil qui attend : il continue
de tourner. M41 ajoute le vrai sommeil : le fil **s'arrête**, et c'est sa
propre minuterie qui le réveille. Éteint par défaut ; on l'allume depuis
la page « Matériel », Y (minuterie et sommeil), puis Y.

### Le principe

- Un fil qui n'a rien eu à faire depuis une demi-seconde entre en
  sommeil. Il charge sa minuterie pour un millième de seconde, puis
  s'arrête.
- La minuterie le réveille ; il regarde s'il y a du travail. S'il n'y en
  a pas, il se rendort aussitôt. Il passe ainsi presque tout son temps
  arrêté.
- Un travail donné à un fil endormi commence donc avec un millième de
  seconde de retard au plus ; le fil reste ensuite éveillé une
  demi-seconde, si bien qu'une suite de travaux (le dessin d'une image)
  n'est retardée qu'une fois.
- Le répartiteur donne d'abord le travail aux fils éveillés.
- Le fil 0, qui porte le noyau, ne dort pas.
- Depuis M70, le fil 0 traduit les adresses dès le démarrage
  ([PROTECTION.md](PROTECTION.md)) : le niveau 2, où il dort aussi, est
  refusé tant que la traduction est allumée (la page Protection l'éteint).

### Ce qui se passe dans le processeur (`arch/powerpc/cpu.S`)

D'après libxenon (`cpusleep.S`, `xenon_power.c`) et le code de Linux
pour le processeur Cell, cousin de celui-ci (`cbe_power_save`) :

1. la première fois, le fil dit au contrôleur d'interruptions de retenir
   toutes les interruptions des appareils (pour qu'aucune ne le réveille
   sans fin), et autorise sa minuterie à le réveiller (deux bits du
   registre TSCR, les mêmes pour les deux fils d'un cœur) ;
2. il note dans un cadre à lui ce qu'il lui faudra pour repartir (pile,
   registres à conserver, adresse de retour, état du processeur), pose
   une marque, puis écrit zéro dans le registre de contrôle : le fil
   s'arrête ;
3. au réveil, le processeur n'enchaîne pas à l'instruction suivante : il
   entre par le vecteur `0x100`. L'entrée commune des interruptions
   trouve la marque et renvoie le fil à l'adresse et dans l'état qu'il
   avait notés lui-même, **sans se fier à ce que le processeur a
   enregistré ni au contenu des registres** ;
4. si le processeur n'arrête pas le fil, l'exécution continue simplement
   et le fil repart tout de suite : il ne dort pas, mais rien ne casse.

### Si un fil ne se réveille pas

Chaque réveil est daté. Un fil endormi qui ne s'est pas manifesté depuis
un dixième de seconde est compté **perdu** : il ne reçoit plus aucun
travail, le noyau continue avec les autres, la page et le journal le
disent. Il ne revient qu'au redémarrage de la console.

### Ce qui est mesuré

La page « Processeur » donne, pour chaque fil : son état (dort, veille,
travaille, perdu), ses réveils par seconde (1 000 attendus quand il
dort), et la cause du dernier réveil telle que le processeur la donne
(`18` : sa minuterie). Le journal ajoute toutes les trente secondes les
températures et le nombre de fils endormis, pour comparer avec et sans.

## Le fil principal dort aussi (M42, à l'essai)

M41 a montré que les fils 1 à 5 s'arrêtent et se réveillent comme prévu,
mais sans gain mesurable sur les températures (processeur à 63 °C avec
les cinq fils endormis, 62 °C juste avant sans sommeil) : le fil 0, qui
porte le noyau, tournait toujours sans arrêt. M42 ajoute un troisième
niveau de sommeil, choisi sur la même page par Y :

| Niveau | Qui dort |
| --- | --- |
| 0 | personne (au démarrage) |
| 1 | les fils 1 à 5 quand ils n'ont rien à faire |
| 2 | les fils 1 à 5, et le fil 0 entre deux tours de sa boucle |

### Comment le fil 0 dort

Sa boucle fait un tour (manette, réseau, son, écran), puis, si rien n'a
été demandé, **s'arrête jusqu'à la prochaine interruption de sa
minuterie**. Celle-ci passe alors de 100 à 1 000 par seconde, pour que la
manette soit toujours lue chaque millième de seconde. Pendant qu'un
programme tourne, qu'un son joue ou qu'une image se charge, le fil 0 ne
dort pas : ces boucles-là ne passent pas par ce repos.

Trois précautions, toutes dans `main_pause` et `xo_interrupt`
(`kernel/main.c`) :

- le fil ne s'arrête que si sa minuterie est encore **nettement au-dessus
  de zéro** (40 microsecondes au moins). Une minuterie déjà passée par
  zéro ne réveillerait personne avant d'avoir fait tout le tour, soit
  près d'une minute et demie ;
- il masque ses interruptions le temps du sommeil, pour être réveillé
  exactement comme les autres fils, par le vecteur `0x100` : c'est le
  chemin éprouvé en M41 ;
- au réveil, la minuterie est réglée pour repasser par zéro tout de
  suite, afin que son interruption ordinaire suive dès que les
  interruptions sont de nouveau permises (ce que fait Linux sur le
  processeur Cell).

### Le garde-fou : le fil 1 veille sur le fil 0

Un fil 0 qui ne se réveillerait pas, c'est une console figée. Le fil 1
partage son cœur avec le fil 0, et c'est le seul qui puisse le relancer :
à chaque tour où il n'a pas de travail (mille fois par seconde quand il
dort), il regarde si le fil 0 est arrêté depuis plus d'un vingtième de
seconde, au lieu d'un millième. Si oui, il le relance en remettant les
deux bits « fil actif » du registre de contrôle, comme le fait libxenon
(`wakeup_secondary`), et le compte (« SECOURS » sur la page et dans le
journal). Limite : pendant que le fil 1 travaille lui-même (il est le
dernier servi par le répartiteur), il ne veille pas.

### Bilan du sommeil (essais M41 et M42)

Le mécanisme fonctionne entièrement : les six fils s'arrêtent et se
réveillent, sans perte, garde-fou jamais sollicité. Mais **il ne refroidit
pas la console** : 65–66 °C au processeur aux trois niveaux, relevés
trois minutes chacun. Le repos par indices de M35 reste ce qui compte
(4 à 6 °C mesurés à l'époque).

Décision : le sommeil reste **éteint par défaut**. Il reste disponible sur
la page « Processeur », et la minuterie par interruption, elle, est
acquise : elle servira aux interruptions des appareils. Le sommeil
pourrait retrouver un intérêt le jour où la vitesse ou la tension du
processeur seront réglables, ce qui demande une décision expresse de
l'utilisateur.

## Copies et remplissages en 64 bits (M61, puis M62)

Demandé par l'utilisateur le 1er décembre 2026. Le noyau est du code
32 bits, mais les registres du processeur font 64 bits, et les
instructions `ld` et `std` lisent et écrivent 8 octets dans ce mode aussi.
Les grandes copies (image à l'écran, volet système) et les grands
remplissages (effacer l'image, vider la zone d'un programme) se faisaient
4 octets à la fois.

- `arch/powerpc/wide.S` : deux petites routines qui copient ou remplissent
  des **blocs de 128 octets**, à des adresses multiples de 8. Elles
  n'utilisent que des registres qu'une fonction a le droit de changer.
- `kernel/words.c` : les mots qui restent au début et à la fin, un par un.
  Quand la source et la destination ne sont pas alignées de la même façon,
  la copie reste faite 4 octets à la fois. Les petits bouts (moins de
  128 octets) aussi.
- `kernel/spread.c` partage le travail entre les fils comme avant, avec
  l'une ou l'autre méthode.

Une interruption ou une traduction d'adresse manquante peut tomber au
milieu d'une copie. Les deux entrées (`cpu.S` et `vm_entry.S`) gardent
bien les registres **entiers** ; un essai le vérifie désormais.

### Au démarrage (M62)

M61 n'allumait la nouvelle méthode que par la page d'essai. L'essai ayant
réussi sur la console, l'utilisateur a choisi (« Oui, active-les ») de
l'allumer à chaque démarrage. Le noyau le fait dans `copies_start`
(`kernel/main.c`), une fois l'écran, la page d'erreur, le menu et le
distributeur prêts :

1. elle vérifie toutes les tailles de 0 à 100 mots, avec plusieurs
   départs, et les mots autour, dans un morceau pris au distributeur puis
   rendu (64 Ko réservés, 2 Ko utilisés) ;
2. si tout est exact, la nouvelle méthode s'allume ; **au premier mot
   faux, ou sans mémoire libre, l'ancienne reste**. Le journal le dit ;
   Sur la console, cette vérification dure environ **4,5 millisecondes**
   (4 507 et 4 508 microsecondes) ;
3. elle ne mesure aucune vitesse, et n'essaie ni les grands blocs ni le
   partage entre les fils : c'est l'essai de la page qui le fait.

Sur la page, **Y** revient à l'ancienne méthode jusqu'à l'arrêt, ou refait
cette vérification pour rallumer la nouvelle. Si l'essai complet a trouvé
un mot faux, Y ne la rallume plus, tant qu'un autre essai complet n'a pas
été exact. Au démarrage suivant, seule la vérification rapide est refaite :
le résultat de l'essai n'est pas gardé.

### L'essai complet de la page

Par la page « Processeur » → BACK, puis X, pour les copies et les
remplissages séparément :

1. elle prend 8 Mo et 128 Ko (en unités de 1 024) au distributeur, et les
   rend à la fin ;
2. elle essaie toutes les tailles de 0 à 100 mots, avec plusieurs départs,
   et regarde aussi les mots autour ; puis un bloc de 4 Mo, entier et
   décalé, sur un fil puis partagé ;
3. **au premier mot faux, rien n'est mesuré** et l'ancienne méthode reste ;
4. sinon, elle mesure les deux méthodes sur 4 Mo, six fois chacune, en
   alternant celle qui commence. Le meilleur temps compte ;
5. la nouvelle est gardée si elle gagne au moins 5 % sur un fil ou en
   partage, et ne perd jamais plus de 2 % sur l'autre, **jusqu'à l'arrêt
   de la console**.

Une copie deux fois plus large n'est pas forcément deux fois plus rapide :
la mémoire elle-même peut être la limite.

### Mesures sur la console (1er décembre 2026)

Deux passages à la suite, sans un seul mot faux. Chaque case donne
l'ancienne méthode, puis la nouvelle :

| Essai (Mo par seconde) | Premier passage | Second passage | Gain |
| --- | --- | --- | --- |
| Copier, 1 fil | 396 puis 536 | 397 puis 535 | environ 35 % |
| Copier, 5 fils | 1891 puis 1923 | 1539 puis 1937 | entre 2 et 26 % : l'ancienne méthode varie beaucoup |
| Remplir, 1 fil | 1050 puis 2067 | 1052 puis 2069 | environ 97 % |
| Remplir, 5 fils | 2383 puis 2939 | 2372 puis 2916 | environ 23 % |

Le gain est net pour un seul fil. Quand cinq fils travaillent ensemble, il
est plus faible. La nouvelle méthode donne alors presque le même
chiffre aux deux passages (1923 et 1937 Mo/s en copie), ce qui fait
penser que la mémoire devient la limite ; ces mesures ne le prouvent pas.
Les grandes images passent d'habitude par les cinq fils : c'est le gain en
partage qui compte surtout pour elles.

## Copies et remplissages par le calcul vectoriel (V1.9.0, M138)

Décidé par l'utilisateur le 5 décembre 2026 (« on termine le CPU en
1 fois »). L'unité vectorielle du processeur lit et écrit 16 octets à la
fois ; `start.S` l'allume sur les six fils depuis M40, comme libxenon.

- `arch/powerpc/vmx.S` : `xo_vmx_copy` et `xo_vmx_fill`, des blocs de
  128 octets à des adresses multiples de 16, avec les registres vectoriels
  `v0` à `v7` (ceux qu'une fonction peut changer) ; le remplissage passe
  sa valeur par quatre mots de son propre cadre de pile. Un fil dont
  l'unité vectorielle n'est pas allumée prend la voie 64 bits (`wide.S`),
  avec les mêmes arguments. C'est le seul fichier construit avec les
  vecteurs (`-maltivec`) ; il n'entre pas dans le petit chargeur.
- `kernel/words.c` : la voie 2 (vecteurs) quand la source et la
  destination sont alignées de la même façon sur 16 octets (jusqu'à trois
  mots un par un d'abord), sinon la voie 64 bits si elles le sont sur 8.
- Au démarrage (`copies_vector`, à la suite de la vérification de M62) :
  la même vérification pour les vecteurs ; puis 4 Mo copiés et remplis
  par les deux voies sur un fil, six fois chacune, en alternant ; les
  vecteurs ne sont gardés, pour les copies et pour les remplissages chacun,
  que s'ils gagnent 5 % sans perdre plus de 2 % (`xo_wide_better`). Le
  journal donne les vitesses (« COPIES : VECTEURS EXACTS, ... ») ; la page
  des copies aussi.
- Le dessin en profite par les copies de l'image et ses effacements
  (`kernel/spread.c` partage toujours le travail entre les fils).

## Le fil 0 au repos jusqu'à la prochaine interruption (V1.9.0, M138)

Quand des appareils sont servis par interruption
([EXCEPTIONS.md](EXCEPTIONS.md), étape 8), le fil 0, quand il n'a rien à
faire, se met à la priorité la plus basse jusqu'à ce qu'une interruption
soit comptée (un appareil, le gestionnaire d'alimentation, le disque, la
minuterie), une milliseconde au plus (le rythme de la manette)
(`xo_smp_rest_main_until`). Avant, il se reposait quelques microsecondes à
chaque tour. Une image attend de même le retour de balayage compté.

## Le fil principal surveillé (V1.45.0, M177)

Jusqu'ici personne ne regardait le fil principal : ses tours de boucle
étaient comptés, jamais lus. Une boucle sans fin, ou un appareil qui faisait
attendre, figeait la console sans une ligne.

- **Qui surveille** : le fil 1, à chaque tour de sa boucle où il n'a pas de
  travail (`watch_guard`, branché par `xo_smp_guard_set` au début de la
  boucle principale). Il ne voit rien pendant qu'il travaille lui-même.
- **Ce qu'il regarde** : le compteur de tours (`heartbeat`, augmenté dans
  `step`). Inchangé depuis une seconde : il demande où en est le fil
  principal.
- **Qui répond** : l'interruption de la minuterie du fil 0
  (`xo_watch_sample`) : l'instruction interrompue, l'endroit où elle
  retournerait, et les appelants trouvés dans la pile du noyau. Chaque
  adresse de pile est vérifiée (sur un mot, dans la pile, au-dessus de la
  précédente) ; rien n'est lu ailleurs. Si la minuterie est éteinte ou les
  interruptions masquées, l'endroit reste inconnu, et c'est dit.
- **Ce qui est dit** : quand la boucle repart, deux lignes au journal :

  ```
  FIL PRINCIPAL : ARRETE 3400 MS
  FIL PRINCIPAL : ETAIT EN 00101A44 0018C5F0 0018CB90 0014D2A0
  ```

  `python scripts/ou.py --journal build/journal.txt` nomme les fonctions (il
  lui faut le noyau de la même version dans `build/xenon.elf`).
- **Après 30 secondes** sans un tour, le fil 1 écrit quatre lignes en haut de
  l'écran, sans passer par la console de texte : `NOYAU OCCUPE OU BLOQUE
  DEPUIS 30 S.`, les adresses, `S'IL ECRIT SUR UN DISQUE : ATTENDRE.`. Il ne
  dit jamais d'éteindre : il ne sait pas distinguer un noyau occupé d'un noyau
  bloqué, et une longue écriture sur la clé arrête la boucle elle aussi. Quand
  la boucle repart, l'écran est redessiné et le journal ajoute `, DIT A
  L'ECRAN`.
- **Pas surveillé** : le démarrage, et un programme lancé sur le fil du noyau
  (`xo_watch_hold`).

Chaque mot partagé est écrit par un seul fil, en entier, comme dans
`kernel/smp.c`.

Sur la console (V1.45.0, le 10 décembre 2026) : il marche. Trois arrêts
localisés dès le premier essai : 3,7 s au démarrage dans la lecture de
l'identité de l'écran, 1,4 s à l'ouverture du NAS, 5,4 s dans l'attente d'une
lecture du NAS. Les arrêts du tout début du démarrage (jusqu'à 11 s) restent
sans endroit : la minuterie n'est allumée qu'une fois le menu affiché.