# Validation — 29 et 30 novembre 2026

## Essai M35 sur la console Corona : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, seconde console (Corona) en M35 (empreinte
`63C7D53F…`), reliée par le câble.

Rapporté par l'utilisateur : **le volet s'ouvre** sur le bouton guide
pendant le jeu d'exemple.

Vu depuis le PC : « XENONOS M35 », « REPOS DES FILS : OUI », six fils
actifs, « PROGRAMME : LANCE SUR LE FIL 2 », et le noyau répond à `INFO`
pendant que le programme tourne. Le noyau démarre et fonctionne donc avec
les instructions de repos sur ce processeur.

Ce que cela confirme : le bouton guide de la manette sans fil arrive bien
au noyau, et le volet se dessine. Ce que l'agent n'a pas vu : la reprise du
jeu avec son image intacte, l'arrêt par le volet, le cas d'un programme en
texte.

**La reconnexion wifi du démarrage a de nouveau échoué sur cette console,
et cette fois son journal est capté :**

```text
WIFI : RECHERCHE D'UN RESEAU RETENU...
WIFI : RECONNEXION ECHOUEE, ISSUE 0 SANS ADRESSE
```

« Issue 0 » veut dire que l'association et la poignée de main WPA2 ont
réussi avec la clé retenue ; c'est **l'adresse qui n'a pas été obtenue**
(aucune réponse à la demande DHCP). La connexion à la main, sur la même
console et le même jour, avait obtenu une adresse. La différence entre les
deux n'est pas établie. Une piste, non vérifiée : l'écoute montre deux
bornes portant un nom de même longueur, sur les canaux 1 et 11 ; la
reconnexion choisit la borne elle-même, alors qu'à la main l'utilisateur
la choisit.

### Le gain du repos des fils, mesuré

Même console (Corona), même démarrage, page « INFORMATIONS » affichée,
personne à la manette. L'agent a basculé le repos à distance (touche Y) et
relevé `INFO` toutes les demi-minutes, trois minutes par phase. Températures
en °C : processeur, puce graphique, mémoire, carte.

| Phase | Début | Fin | Tendance du processeur |
| --- | --- | --- | --- |
| Repos en service | 61 72 54 35 | 62 73 55 36 | stable à 62 |
| Repos coupé | 65 74 55 36 | 68 76 57 36 | monte, pas encore stabilisé |
| Repos remis | 65 76 58 37 | 64 74 56 37 | redescend |

**Le repos fait baisser la température du processeur** : sans lui elle a
pris 6 degrés en trois minutes et montait encore ; remis, elle est
redescendue de 4 degrés en trois minutes. La puce graphique suit, de 2 à
3 degrés. L'effet apparaît et disparaît avec la bascule, dans la même
séance : ce n'est pas une dérive de la console.

Limites de cette mesure : une seule console, trois minutes par phase, des
phases trop courtes pour atteindre l'équilibre (l'écart réel au repos
prolongé est donc au moins celui-ci, sans doute plus), capteurs lus au
degré près. Le relevé lui-même fait travailler le noyau un instant, de la
même façon dans les trois phases.

## Une seconde console (M34) : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, l'utilisateur a branché la même clé sur **une autre
Xbox 360** et rapporte : XenonOS y fonctionne aussi, sauf le wifi. C'est la
première fois que le noyau tourne sur une autre machine que la Trinity des
essais.

Vu depuis le PC, par le câble Ethernet (adresse fixe du noyau) :

```text
XENONOS M34
COEURS : 6 FILS ACTIFS SUR 6
TEMPERATURE PROCESSEUR 57 C
TEMPERATURE PUCE GRAPHIQUE 65 C
TEMPERATURE MEMOIRE 47 C
TEMPERATURE CARTE 25 C
WIFI NON CONNECTE
WIFI : TRAMES RECUES 0
WIFI : TRAMES ENVOYEES 4
```

et la liste de ses appareils USB : le récepteur des manettes (`045E:02A9`)
sur le port 1 du second contrôleur, **le module wifi `045E:0765` sur le
port 4**, la clé sur le port 5. Sur la Trinity des essais, le récepteur est
sur le port 4 et la clé sur le port 1.

Ce que cela confirme sur cette seconde console : démarrage, six fils,
répartiteur (plusieurs dizaines de tâches faites par les fils 2 à 5),
lanceur, son, lecture des températures, réseau par câble, commandes à
distance.

Ce qui n'a pas marché d'abord : **la reconnexion wifi du démarrage**. Elle
a envoyé 4 trames sans en recevoir aucune ; son journal n'a pas été capté,
la cause n'est pas connue.

Suite, le même jour, sans redémarrer. À distance (l'utilisateur ne touchant
plus à la manette) : l'essai du module répond « MICROLOGICIEL DEJA EN
MARCHE », initialisation `0000`, module sur le port 4 ; l'écoute passive
entend 9 puis 10 réseaux, le plus fort à -27 dBm. Puis l'utilisateur s'est
connecté à la main, mot de passe tapé sur la console :

```text
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 23
WIFI : CLE CALCULEE PAR LE FIL 2 EN 143 MS
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 3
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

la dernière ligne étant arrivée par le wifi. Donc :

- **le wifi fonctionne aussi sur cette seconde console** : module,
  micrologiciel, écoute, association, WPA2, adresse, journal par le wifi ;
- **le calcul de la clé par un autre fil prend 143 ms** : c'est la durée
  que la ligne perdue de M28 n'avait pas donnée. Ce calcul n'était donc pas
  la cause des longs gels de l'écran pendant une connexion ;
- l'échec de la reconnexion du démarrage sur cette console reste
  inexpliqué. Un prochain démarrage, journal écouté, le dira.

**Modèle de cette seconde console**, d'après l'écran de XeLL photographié
par l'utilisateur : **« Corona »** (PVR `00710800`), dashboard 17559, XeLL
dans sa version « Corona & Winchester ». Elle a un disque dur interne de
250 Go, vu par XeLL à l'adresse `0xea001300`, et un lecteur PLDS DG-16D5S.
XenonOS tourne donc sur deux révisions de carte mère : Trinity et Corona.
Les clés, numéros de série et adresses matérielles visibles sur ces photos
ne sont recopiés nulle part.

Incident à retenir : l'agent a voulu lancer l'essai du module wifi à
distance pendant que l'utilisateur se servait de la manette. Le choix
avait bougé entre-temps et l'appui est tombé sur « ETEINDRE LA CONSOLE ».
L'écran de confirmation a été relu avant toute validation et la demande
annulée : rien ne s'est éteint. Les températures « d'une console tout
juste rallumée » notées plus tôt ce jour-là venaient de cette seconde
console, pas de la première : elles ne disent donc rien de la première.

## Jalon M35 (repos des fils, volet système) : tests PC

411 tests passent sur PC. Nouveaux : quatre tests du volet et de la
remise à neuf de l'image (`tests/test_launcher.py`), un test du repos
(`tests/test_smp.py`).

Ce que les tests PC couvrent :

- le dessin du volet : une boîte au milieu, rien de touché autour, la
  ligne choisie marquée, trop de choix coupés, dans trois tailles d'image ;
- le repos ne change pas la tenue des comptes : un fil au repos prend un
  travail aussitôt, en service comme hors service ;
- le code produit pour la console contient bien les instructions
  d'attente (vérifié dans le fichier compilé).

Ce qu'ils ne couvrent pas :

- **sur PC le repos ne fait rien** : ces instructions n'existent que sur le
  processeur de la console. Ni leur effet, ni leur innocuité sur ce
  processeur précis, ni le moindre gain de température ne sont établis ;
- **l'ouverture du volet, la suspension du programme, la copie de son
  image et sa remise sont dans `kernel/main.c`, non exécuté sur PC** ; la
  zone de mémoire où l'image est mise de côté (`0x01100000`) n'a jamais été
  utilisée sur la console ;
- que le bouton guide de la manette sans fil arrive bien au noyau.

**Console : voir l'essai M35 ci-dessus.**

## Essai M34 : rapporté par l'utilisateur, et vu depuis le PC

Le 30 novembre 2026, console en M34 (empreinte `8DFF25B4…`).

Rapporté par l'utilisateur, à l'écran : la grille s'affiche et tout
fonctionne.

Vu depuis le PC, par le wifi : le noyau répond « XENONOS M34 », le wifi
s'est reconnecté seul, les six fils sont actifs, et le menu de texte sous
le lanceur se lit toujours par `TEXTE` (c'est lui qui a montré que le choix
avait été déplacé). L'essai des cœurs a été lancé depuis la grille (80
tâches par fil).

Ce que l'agent n'a pas vu : la grille elle-même. `TEXTE` lit l'écran de
texte, pas l'image : l'aspect du lanceur ne repose que sur le rapport de
l'utilisateur.

**À surveiller : les températures.** Relevées trois fois de suite pendant
cet essai : processeur 72 à 73 °C, puce graphique 68, mémoire 62, carte 40.
Plus tôt le même jour : 53 à 66 pour le processeur, 31 à 35 pour la carte.
Les quatre capteurs ont monté ensemble de 7 à 10 degrés, carte comprise,
ce qui fait penser à une console chaude après une longue séance plutôt
qu'à un effet du lanceur ; **ce n'est pas établi**. Ce qui est sûr : depuis
toujours, le noyau fait tourner ses six fils à plein régime même quand il
n'a rien à faire. Les mettre au repos quand ils attendent est la suite
logique.

## Jalon M34 (lanceur graphique) : tests PC

406 tests passent sur PC. Nouveaux : `tests/test_launcher.py` (7 tests).
Détail dans [LANCEUR.md](LANCEUR.md).

Ce que les tests PC couvrent : le dessin du lanceur relu point par point
(bonne case choisie, chaque case son dessin, rien hors des cases, un
déplacement ne retouche que deux cases, textes coupés), dans trois tailles
d'image ; les sauts de colonne du menu. Les 399 tests précédents passent
sans changement : le menu de texte sous le lanceur est intact.

Ce qu'ils ne couvrent pas : **le passage entre lanceur et écran de texte,
le rafraîchissement dix fois par seconde et la lecture de la température
toutes les cinq secondes sont dans `kernel/main.c`, non exécuté sur PC.**
L'aspect sur un téléviseur ne se teste pas.

Avec M34 part aussi la correction du message pour un CD audio (voir M32B).

**Console : voir l'essai M34 ci-dessus.**

## Essai M32B : observé directement depuis le PC

Le 30 novembre 2026, console en M32B (empreinte `5E351CED…`). Journal :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 4
LECTEUR : REFUS, CLE 2
LECTEUR : REFUS, CODE 58
DISQUE : NON LU, CODE 102
```

puis, un disque dans le lecteur :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 3
LECTEUR : ERREUR 84
LECTEUR : REFUS, CLE 5
LECTEUR : REFUS, CODE 100
LECTEUR : LECTURES REDEMANDEES 4
LECTEUR : SECTEURS LUS 0
DISQUE : NON LU, CODE 103
```

Ce que cela confirme :

- **le lecteur se nomme** quand la question est posée comme libxenon : la
  correction de M32B était la bonne ;
- **sans disque, le lecteur répond « pas de disque »** (clé 2, code 58,
  soit `0x3A`) et l'écran l'annonce : le chemin des refus fonctionne ;
- avec un disque, le lecteur dit d'abord « pas encore prêt » quatre fois,
  et le noyau redemande comme prévu.

Ce qui ne marche pas : **la lecture du disque est refusée** (clé 5, code
100, soit `0x64`). Dans la norme, ce code veut dire « mode illégal pour
cette piste » : la commande de lecture de données ne convient pas à ce
qui est gravé là. C'est la réponse normale d'un lecteur à qui l'on demande
des données sur un CD audio. Ce peut aussi être la façon qu'a ce lecteur de
refuser tant qu'il n'a pas reçu la clé de la console.

L'utilisateur a précisé ensuite que ce premier disque était **un CD
audio** : le refus était donc la réponse normale. Il a alors mis **un CD de
données**, sans redémarrer. Journal :

```text
LECTEUR : PLDS    DG-16D4S
LECTEUR : ISSUE 0
DISQUE : ISO 9660, SECTEURS 11030, NOMS LONGS
```

et l'écran, relu par le réseau, montrait « FICHIERS DU DISQUE », « DOSSIER :
RACINE DU DISQUE », puis la liste : plus de vingt fichiers avec leur taille,
un dossier, et la pagination (« ELEMENTS 15 A 24 »). Les noms des fichiers
ne sont pas recopiés ici.

Ce que cela confirme :

- **le lecteur de la Xbox 360 S lit un CD de données ordinaire sans aucun
  échange de clé** : c'était la grande inconnue de ce jalon ;
- le contrôleur laissé par XeLL est utilisable tel quel ;
- la lecture ISO 9660 avec noms longs (Joliet) fonctionne sur un vrai
  disque, ainsi que l'explorateur et sa pagination ;
- changer de disque sans redémarrer fonctionne : la réouverture relit le
  nouveau disque.

Ce que cela ne dit pas :

- un seul disque de données, un CD : aucun DVD de données n'a été essayé ;
- l'agent n'a pas vu ouvrir de fichier du disque (texte, image, programme) ;
- la vitesse de lecture n'est pas mesurée.

Suite donnée : un CD audio affiche désormais « CE N'EST PAS UN DISQUE DE
DONNEES » au lieu de « LE LECTEUR A REFUSE LA LECTURE » (dans le prochain
noyau, pas dans M32B).

## Essai M32 : observé directement depuis le PC (premier essai, échec utile)

Le 30 novembre 2026, console en M32 (empreinte `419DCC99…`). À chaque
ouverture de « FICHIERS DU DISQUE », le journal a donné :

```text
LECTEUR : PAS DE REPONSE
LECTEUR : ISSUE 3
LECTEUR : ETAT 81
LECTEUR : ERREUR 84
LECTEUR : SECTEURS LUS 0
DISQUE : NON LU, CODE 103
```

Lecture de ces nombres (en décimal dans le journal) : l'état `0x51` est
celui d'un lecteur présent et prêt qui signale une erreur ; l'erreur `0x54`
veut dire « demande illégale ». Donc :

- **le lecteur est bien là et répond par les nouveaux accès aux registres**
  (lecture et écriture d'un octet) : ils fonctionnent ;
- **il a refusé la question « qui es-tu ? » telle que M32 la posait.**
  libxenon la pose avec un octet particulier en fin de paquet (`0xC0`), que
  M32 avait laissé à zéro ;
- M32 s'arrêtait là : aucune lecture de disque n'a été tentée. Le message
  « PAS DE REPONSE » du journal était donc faux.

Rien n'est su de la lecture d'un disque. Corrigé en M32B : question posée
comme libxenon, et un refus de se nommer n'empêche plus de lire.

## Jalon M32 (lecteur de disque) : tests PC

398 tests passent sur PC. Nouveaux : `tests/test_disc.py` (25 tests).
Détail dans [DISQUE.md](DISQUE.md).

Ce que les tests PC couvrent : la lecture d'un disque ISO 9660 fabriqué
pour l'occasion (noms courts et longs, dossiers, fichiers), le refus des
disques abîmés, le comportement face à un lecteur absent, vide, lent ou
bloqué, l'explorateur sur un disque, et, après chaque test, que seuls
trois paquets de lecture sont partis et que le contrôleur du disque dur
n'a reçu aucun accès.

Ce qu'ils ne couvrent pas : **le lecteur simulé se comporte comme le
pilote de libxenon le suppose ; rien de son comportement n'a été observé
sur une console.** Les quatre nouveaux accès aux registres (un octet, et
quatre octets sans inversion) ne sont exécutés nulle part sur PC. Aucun
vrai disque n'a été lu.

**Console : pas encore essayé.**

## Essai M30 et M31 : observé directement depuis le PC

Le 30 novembre 2026, console en M31 (empreinte `566A1905…`), reliée par le
wifi seul. L'utilisateur a lancé un programme puis « ESSAI DES COEURS » ;
l'agent a relancé cette page une seconde fois à distance. Page relue :

```text
FILS ACTIFS : 6 SUR 6
UN CALCUL SUR UN FIL : 337 MS
TOUR 1 : 574 MS, 6 JUSTES  61 57 52 31 C
...
20 IMAGES ENTIERES :
COPIER A L'ECRAN, 1 FIL 229 MS, 5 FILS 109 MS
REMPLIR, 1 FIL 112 MS, 5 FILS 104 MS
ESSAI TERMINE
```

La première fois, la copie avait donné 249 ms à un fil et 150 ms à cinq.
`INFO` comptait ensuite 71 à 98 tâches faites par chacun des fils 2 à 5, et
6 par le fil 1.

Ce que cela confirme :

- le noyau M31 démarre, le wifi se reconnecte, un programme tourne et se
  termine (« AU REVOIR. ») ;
- **la zone de mémoire de l'image cachée (`0x00800000`) est utilisable** :
  la page l'a remplie et recopiée quatre-vingts fois sans faute ;
- **le partage du travail entre les fils 2 à 5 fonctionne**, et le fil 1
  n'y participe pas (ses 6 tâches sont celles des tours de calcul) ;
- **copier une image entière à l'écran prend 11 à 12 ms à un fil, et 5,5 à
  7,5 ms à cinq** : le partage fait gagner entre 1,7 et 2,1 fois, pas 5 ;
- **remplir une image entière prend 5,6 ms, et le partage n'y gagne
  presque rien** (5,2 ms). Écrire en mémoire est limité par la mémoire
  elle-même, pas par le processeur : plus de fils n'y changent rien.

Ce que cela veut dire pour la suite : une image présentée en plein écran
coûte au moins 5,5 ms de copie, soit un tiers du temps d'une image à 60 par
seconde. La copie n'est donc pas gratuite ; la vraie bascule d'image par la
puce graphique la supprimerait entièrement.

Rapporté par l'utilisateur le même jour, à l'écran : tout s'affiche
correctement ; le jeu d'exemple ne montre pas de différence visible et
n'est pas plus lent qu'avant.

Ce que cela ne dit pas :

- le jeu d'exemple n'a pas été chronométré : « pas plus lent » est une
  impression, aucune mesure d'images par seconde n'existe ;
- deux mesures seulement, qui diffèrent de 40 % pour la copie partagée : ce
  ne sont pas des chiffres précis.

## Jalons M30 et M31 (police, image cachée, dessin réparti) : tests PC

373 tests passent sur PC. Nouveaux : `tests/test_spread.py` (6 tests) et
deux tests de la police dans `tests/test_console.py` ; dix-sept tests qui
attendaient des majuscules à l'écran ont été adaptés.

Ce que les tests PC couvrent :

- la police : chaque caractère affichable a un dessin relu point par point
  dans l'image, différent de tous les autres et de la boîte des caractères
  inconnus ; les capitales accentuées sont dessinées comme la capitale
  simple ; les codes hors de la liste deviennent `?` ;
- l'écran garde la casse ; l'afficheur de fichiers et les pages wifi
  montrent les noms tels qu'ils sont ;
- le dessin réparti : pour des tailles choisies autour des coupures, chaque
  mot est juste et rien n'est écrit hors du bloc ; les fils occupés ne sont
  pas dérangés ; le fil 1 n'est jamais pris ; la limite de fils est tenue.

Ce qu'ils ne couvrent pas :

- **l'image cachée et sa copie à l'écran sont dans `kernel/main.c`, non
  exécuté sur PC** ; l'adresse choisie pour l'image cachée (`0x00800000`)
  n'a jamais été utilisée sur la console ;
- sur PC les parts sont écrites l'une après l'autre : **aucun gain de
  vitesse n'y est mesurable** ;
- l'aspect de la police sur un vrai téléviseur.

**Console : voir l'essai M30 et M31 ci-dessus.**

## Essai M29 : observé directement depuis le PC

Un premier essai, le 29 novembre au soir, n'a rien donné d'observable :
l'utilisateur a vu les programmes se lancer, mais aucune ligne de journal
n'est arrivée au PC. Il ne compte pas.

Le 30 novembre 2026, console en M29 (empreinte `91209423…`), reliée par le
wifi seul, reconnectée d'elle-même au démarrage. Journal reçu :

```text
PROGRAMME : LANCE SUR LE FIL 2
BONJOUR DEPUIS UN PROGRAMME !
CE PROGRAMME A ETE LU SUR LA CLE USB PUIS LANCE PAR XENONOS.
SERVICES DU NOYAU, VERSION 5 - ECRAN DE 64 X 23
...
PROGRAMME : LANCE SUR LE FIL 3
```

Entre les deux, `INFO` comptait une tâche faite par le fil 2 et zéro par
les autres. Après le second programme (le jeu d'exemple), l'écran relu par
le réseau montrait de nouveau l'explorateur de fichiers.

Ce que cela confirme :

- **un programme lancé depuis la clé tourne sur un autre fil que le noyau**
  (fil 2, puis fil 3 pour le suivant : le répartiteur prend le fil qui a le
  moins travaillé) ;
- **ses demandes arrivent au fil du noyau et y sont exécutées** : le texte
  du premier programme s'est affiché, et le noyau l'a recopié dans le
  journal ;
- le fil est rendu à la fin du programme (une tâche comptée) et le noyau
  revient à l'explorateur ;
- **le noyau reste joignable pendant ce temps** : il a répondu à `INFO` et
  à la relecture d'écran par le réseau ;
- la reconnexion automatique au wifi fonctionne en M29.

Ce que cela ne dit pas :

- si le jeu est plus lent, pareil ou plus fluide qu'avant : aucune mesure ;
- si l'arrêt par les quatre boutons a été utilisé et a fonctionné : le
  journal reçu ne le montre pas ;
- l'abandon d'un programme bloqué (trois secondes) n'a pas été déclenché :
  aucun programme d'essai ne tourne en rond exprès.

## Jalon M29 (un programme sur un autre fil) : tests PC

365 tests passent sur PC. Nouveaux : deux tests du guichet des demandes
(`tests/test_smp.py`).

Ce que les tests PC couvrent :

- le guichet lui-même : une demande et ses six valeurs arrivent intactes au
  fil 0, la réponse revient, rien n'est servi après un ordre d'arrêt, une
  demande restée sans réponse est oubliée à la reprise.

Ce qu'ils ne couvrent pas, et c'est l'essentiel de ce jalon :

- **le lancement du programme sur un autre fil, la boucle du fil 0 qui le
  sert, l'arrêt depuis la manette et l'abandon après trois secondes sont
  dans `kernel/main.c`, qui n'est pas exécuté sur PC** ;
- sur PC, celui qui demande et celui qui répond sont le même fil, l'un
  après l'autre : rien n'y prouve le comportement de deux fils réels ;
- la republication des instructions du programme pour un autre cœur n'est
  testable que sur la console.

**Console : voir l'essai M29 ci-dessus.**

## Essai M28 : observé directement depuis le PC

Le 29 novembre 2026, console en M28 (empreinte `3388418F…`), reliée par le
wifi seul. L'utilisateur a d'abord effacé les réseaux retenus, puis s'est
connecté en tapant le mot de passe. Journal reçu :

```text
XENONOS M28
WIFI : RESEAUX OUBLIES. RESEAUX RETENUS : 0
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 7
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

puis la réponse à `INFO` :

```text
COEURS : 6 FILS ACTIFS SUR 6
COEURS : TACHES FAITES PAR LE FIL 1 : 0
COEURS : TACHES FAITES PAR LE FIL 2 : 1
COEURS : TACHES FAITES PAR LE FIL 3 : 0
COEURS : TACHES FAITES PAR LE FIL 4 : 0
COEURS : TACHES FAITES PAR LE FIL 5 : 0
```

Ce que cela confirme :

- **le répartiteur a confié le calcul de la clé au fil 2**, le premier
  choix prévu par sa règle (un cœur entièrement libre) ;
- **la clé calculée par ce fil est la bonne** : la box a accepté la
  poignée de main et donné une adresse ;
- le nouvel ordre (s'adresser à la box avant d'avoir la clé) fonctionne
  avec cette box ;
- « OUBLIER LES RESEAUX WIFI », jamais essayé jusque-là, efface bien les
  réseaux retenus (compteur revenu à 0), et un réseau peut être retenu de
  nouveau ensuite.

Ce que cela ne dit pas :

- **la durée du calcul n'est pas connue** : la ligne « WIFI : CLE CALCULEE
  PAR LE FIL … EN … MS » s'est perdue en route (cinq trous dans le journal
  de cette connexion). On ne sait donc pas ce que ce changement fait
  gagner ;
- un seul essai, une seule box ; le repli sur le fil 0 (aucun fil libre,
  ou pas de réponse en dix secondes) n'a pas été déclenché.

## Jalon M28 (répartiteur de tâches) : tests PC

363 tests passent sur PC. Nouveaux : deux tests du répartiteur
(`tests/test_smp.py`) et deux tests de connexion wifi avec des fils
présents (`tests/test_wificonnect.py`).

Ce que les tests PC couvrent :

- le choix du fil, comparé à la même règle écrite une seconde fois en
  Python : un cœur entier d'abord, le fil 1 en dernier, le moins utilisé à
  égalité ; refus quand aucun fil n'est libre ; chaque travail reçoit sa
  donnée et rend son résultat ;
- une connexion wifi dont la clé est calculée par un fil secondaire : la
  box simulée accepte la preuve faite avec cette clé, donc la clé est la
  bonne ; avec un mauvais mot de passe la connexion échoue et le fil
  redevient libre ;
- sans fil secondaire (cas de tous les anciens tests lancés seuls), le
  noyau calcule lui-même, comme avant.

Ce qu'ils ne couvrent pas : sur PC, c'est l'attente du résultat qui joue le
tour du fil secondaire. **Le calcul n'y est donc pas fait en même temps que
l'échange avec la box**, et la durée affichée y vaut toujours zéro.
L'abandon après dix secondes sans réponse n'est pas testé. Changer l'ordre
(s'adresser à la box avant d'avoir la clé) n'est éprouvé que contre la box
simulée.

**Console : voir l'essai M28 ci-dessus.**

## Essai M27 : observé directement depuis le PC

Le 29 novembre 2026, console en M27 (empreinte `CAD20B5D…`), reliée par le
wifi seul. Réponse à `INFO` une minute après le démarrage :

```text
XENONOS M27
COEURS : 6 FILS ACTIFS SUR 6
TEMPERATURE PROCESSEUR 65 C
TEMPERATURE PUCE GRAPHIQUE 61 C
TEMPERATURE MEMOIRE 56 C
TEMPERATURE CARTE 34 C
```

Puis l'utilisateur a lancé « ESSAI DES COEURS ». Page relue par le réseau :

```text
FILS ACTIFS : 6 SUR 6
AU REPOS :  66 62 57 34 C
UN CALCUL SUR UN FIL : 337 MS
6 CALCULS ENSEMBLE, DIX FOIS :
TOUR 1 : 573 MS, 6 JUSTES  65 62 57 34 C
...
TOUR 10 : 573 MS, 6 JUSTES  64 61 57 35 C
ESSAI TERMINE
```

Les dix tours ont duré 573 ms (574 pour l'un), tous avec 6 résultats justes.

Ce que cela confirme :

- **les cinq autres fils arrivent bien à `entrée + 0x60`, passent la porte,
  prennent leur pile et entrent en C** ; le noyau démarre et fonctionne
  normalement avec eux (menu, manette, reconnexion wifi) ;
- **les six fils calculent en même temps** : six calculs prennent 573 ms,
  contre 337 ms pour un seul, soit 1,7 fois le temps d'un calcul au lieu
  de 6 fois (2 022 ms l'un après l'autre) ; le travail est fait environ
  3,5 fois plus vite ;
- chaque fil rend le bon résultat, sur dix tours ;
- **le contrôleur d'alimentation répond à la demande des températures**,
  dans le format supposé.

Ce que cela ne dit pas :

- l'ordre des capteurs n'est pas prouvé. Les valeurs sont compatibles avec
  l'ordre supposé (le processeur est le plus chaud, la carte la plus
  froide), sans plus ;
- les températures n'ont pas monté pendant l'essai (elles ont même baissé
  d'un degré) : six secondes sont trop courtes pour conclure sur la chauffe,
  et les fils tournaient déjà à vide avant l'essai. Aucun essai long n'a été
  fait ;
- l'arrêt à 85 °C et l'arrêt sur fil muet n'ont pas été déclenchés ;
- pendant l'essai, deux lignes du journal se sont perdues en route (la page
  a été relue ensuite par `TEXTE`).

## Jalon M27 (les six fils du processeur) : tests PC

359 tests passent sur PC. Nouveaux : `tests/test_smp.py` (7 tests), un
test du menu pour la page « ESSAI DES COEURS » et quatre tests de la
lecture des températures.

Ce que les tests PC couvrent :

- le calcul d'essai, comparé à un décompte indépendant fait en Python ;
- la tenue des comptes entre le fil 0 et les autres : un fil absent ne
  reçoit pas de demande, chaque fil rend son propre résultat, une seule
  demande à la fois, les numéros hors de 1 à 5 sont refusés ;
- la lecture des températures contre un contrôleur simulé : message
  envoyé, réponse en degrés entiers, autres messages ignorés, abandon sans
  réponse (100 ms au plus), valeurs invraisemblables refusées ;
- la page d'essai ne réagit qu'à B (A ne peut y déclencher aucune action) ;
- la forme du fichier produit (`scripts/verify_elf.py`) : branche à
  `entrée + 0x60`, cinq piles de 8 Kio hors de la mémoire effacée au
  démarrage, porte fermée dans le fichier et hors de cette mémoire.

Ce qu'ils ne couvrent pas : le PC joue les fils l'un après l'autre. **Rien
n'y prouve que les cinq autres fils arrivent bien à `entrée + 0x60`, que le
passage en mode 32 bits et les piles fonctionnent sur eux, ni que six fils
tournent ensemble.** Le code d'entrée en assembleur n'est exécuté nulle
part sur PC. Le contrôleur simulé répond comme libxenon le suppose :
**le format de la réponse et l'ordre des capteurs sont supposés, pas
observés.** La page d'essai elle-même (dans `kernel/main.c`) n'est pas
exécutée sur PC.

**Console : voir l'essai M27 ci-dessus.**

## Essai M26 (et M25) : observé directement depuis le PC

Le 29 novembre 2026, console en M26 (empreinte `5239B3C7…`), manipulations
faites par l'utilisateur. Journal reçu :

```text
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, LIAISON GARDEE
WIFI : RESEAU RETENU SUR LA CLE. RESEAUX RETENUS : 1
```

puis, après extinction et redémarrage, sans mot de passe tapé :

```text
XENONOS M26
WIFI : RECHERCHE D'UN RESEAU RETENU...
WIFI : RECONNECTE, ADRESSE 192.168.0.x
VIVANT 13 S WIFI
```

**Le réseau est retenu sur la clé, et la console s'y reconnecte seule au
démarrage**, treize secondes après la mise en route. Sont donc confirmés :
l'écriture de `WIFI.SAV` par le chemin des sauvegardes, sa relecture au
démarrage, la poignée de main à partir de la clé retenue, et le
déclenchement automatique. L'agent n'a ni lu ni copié le fichier.

**Le journal passe maintenant par le wifi (correction de M25).** Les
réponses à `INFO` et à `TEXTE` sont arrivées de l'adresse wifi
`192.168.0.x` : version, état, autotest, et le contenu de l'écran. Les
compteurs du noyau : 134 trames reçues, 65 envoyées, **aucun envoi échoué**,
45 lignes de journal parties. La cause de la panne de M24 était donc bien la
lecture laissée en attente pendant les envois : la retirer avant chaque
envoi a suffi.

Réserves : quelques lignes se perdent encore par le wifi (une ligne sur une
lecture d'écran de vingt, quatre sur une première réponse `INFO`), et une
commande a dû être envoyée deux fois ; les commandes numérotées et la
relecture restent nécessaires. **Le câble Ethernet était débranché pendant
ces lectures** (confirmé par l'utilisateur : « Oui, débranché ») : la
console a donc été lue et interrogée entièrement par le wifi, après s'y être
reconnectée seule. « OUBLIER LES RESEAUX WIFI » n'a pas été essayé.

## Jalon M26 (réseaux retenus) : tests sur PC

- **347 tests réussis, aucun ignoré** : 335 précédents et 12 nouveaux
  (`tests/test_wifistore.py`, un test de menu).
- Magasin (`kernel/wifistore.c`) : retenir, retrouver, remplacer la clé d'un
  réseau déjà connu ; sept réseaux, le plus ancien cède sa place ; noms
  proches non confondus ; huit contenus abîmés traités comme vides ; un
  contenu inutilisable est recommencé à neuf ; jamais d'écriture au-delà de
  ses 459 octets.
- Poignée de main à partir d'une clé retenue : acceptée par la box simulée
  indépendante, sans mot de passe.
- Ce qu'une connexion laisse à retenir : nom et clé seulement si la liaison
  est gardée ; rien après un mauvais mot de passe ou sans adresse ; effacé
  en quittant la page ; absent du résultat rendu.
- Reconnexion : rejoint le réseau connu parmi d'autres, par une seule
  recherche passive ; choisit le plus fort des réseaux connus ; n'envoie
  rien si aucun réseau connu n'est à portée ou joignable ; ne cherche même
  pas si le magasin est vide ; signale l'échec si la clé retenue ne convient
  plus (mot de passe changé), sans installer de clé.
- Menu : « OUBLIER LES RESEAUX WIFI » demande confirmation ; la page de
  résultat propose Y.

Non couvert par les tests PC : la lecture et l'écriture de `WIFI.SAV` par
`kernel/main.c` (relues seulement ; le chemin d'écriture lui-même est celui
des sauvegardes, testé par `tests/test_save.py`) ; le déclenchement de la
reconnexion au démarrage ; le comportement sur la vraie clé.

## Essai M24, câble encore branché : observé depuis le PC

Le 29 novembre 2026, console en M24 (empreinte `79A1EBE2…`), connexion faite
par l'utilisateur à la manette. Journal : `ADRESSE 192.168.0.x, BAIL
86400 S, LIAISON GARDEE`, puis `INFO` répond `WIFI CONNECTE` et les lignes
`VIVANT n S WIFI` se suivent : **la liaison reste établie**, et le noyau
continue de tourner et de répondre (menu, commandes).

Par le wifi :

- **`ping` : 4 sur 4**, de 4 à 58 ms (33 ms en moyenne), nettement plus
  rapide qu'en M23 où le noyau n'écoutait que par à-coups ;
- **commandes reçues** : une commande numérotée diffusée par le PC a été
  accusée deux fois (`RECU n`, puis `RECU n DEJA FAIT`), donc reçue par le
  câble et par le wifi, et exécutée une seule fois.

**Non confirmé : le journal par le wifi.** Toutes les lignes reçues par le
PC venaient de l'adresse filaire ; aucune de l'adresse wifi. Soit elles ne
partent pas, soit elles n'arrivent pas. À trancher câble débranché.

**Défaut trouvé à la relecture, à corriger** : la lecture laissée en attente
et les envois partagent la même ligne de mémoire USB ; un envoi peut donc
réécrire par-dessus une mise à jour du contrôleur. C'est la règle « un seul
écrivain par ligne » de `docs/USB.md`, que cette version enfreint. Aucun
symptôme observé pour l'instant.

**Câble débranché** (même essai, quelques minutes plus tard) : `ping` par le
wifi 3 sur 3, mais **aucune ligne de journal reçue**, pas même `VIVANT`, en
neuf secondes et après une commande `INFO` envoyée en diffusion et à
l'adresse wifi. **Le journal ne passe donc pas par le wifi dans M24.** Cause
non trouvée à la relecture. M25 corrige le partage de ligne USB signalé
ci-dessus, envoie chaque ligne sous deux formes, et ajoute à la réponse
`INFO` des compteurs (trames reçues, envoyées, envois échoués, dernier code
d'échec, lignes de journal parties) pour voir où cela se perd. M25 : 335
tests réussis sur PC, pas encore essayé sur la console.

## Jalon M24 (wifi sans câble) : tests sur PC

- **335 tests réussis, aucun ignoré** : 329 précédents, dont quatre réécrits
  pour la liaison durable, et 6 nouveaux.
- Liaison gardée : après l'adresse, aucune déconnexion, aucune attente ;
  quarante tours de service prennent à peine plus de quarante millisecondes
  simulées ; réponse ARP et `ping` rendus intacts, y compris une trame de
  plus de mille octets ; la clé USB se lit pendant qu'une lecture du module
  est en attente ; quitter les pages n'interrompt pas la liaison.
- Commandes par le wifi : un datagramme pour le port 3601 est remis au
  noyau ; un autre port, non.
- Journal par le wifi : en diffusion sans destinataire, puis directement à
  la machine qui commande (durée de vie 1), sous l'identité du wifi ; la
  même ligne, même numéro, reste disponible pour le câble sous l'identité
  filaire.
- Déconnexion : annoncée à la box, plus aucune réponse ensuite, deux appels
  sans effet ; une nouvelle recherche, une nouvelle connexion ou l'essai du
  module déconnectent d'abord.
- Coupure par la box (trois événements) : remarquée par la vérification
  faite une fois par seconde, pas par le service ; un autre événement ne
  coupe rien. Module débranché : liaison abandonnée sans accès hors réserve.
- Sans adresse (refus, silence, adresse non privée) : pas de liaison gardée,
  déconnexion faite.

Non couvert par les tests PC : la boucle `network()` de `kernel/main.c`
(relue seulement), donc le cheminement réel du journal et des commandes ;
la lecture sans attente sur le vrai contrôleur USB ; l'effet sur la fluidité
du noyau ; la tenue de la liaison dans la durée.

## Essai M23 : observé directement depuis le PC

Le 29 novembre 2026, console en M23 (empreinte `5C4C8390…`), essai mené par
l'utilisateur à la manette. Reçu par le journal :

```text
WIFI : ADRESSE 192.168.0.x OBTENUE, LIAISON TENUE 20 S
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 12
WIFI : POIGNEE DE MAIN, RECUS 1 ET 1, ENVOYES 1 ET 1
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 124
WIFI : ADRESSE 192.168.0.x, BAIL 86400 S, ARP 1, PING 8
WIFI : CONNEXION, ISSUE 0, CODE 00000000
```

Dès l'annonce de l'adresse, le PC a envoyé huit `ping` à cette adresse, par
son propre wifi :

```text
Paquets : envoyés = 8, reçus = 8, perdus = 0 (perte 0%)
Minimum = 56ms, Maximum = 370ms, Moyenne = 140ms
```

**XenonOS échange des données par le wifi.** La box lui a donné une adresse
(bail d'un jour), et le noyau a répondu à une demande ARP et aux huit
`ping`, comptés des deux côtés : huit reçus et rendus selon le noyau, huit
réponses selon le PC. Cette fois les lignes de l'association et de la
poignée de main sont arrivées : un message 1 et un message 3 reçus, un
message 2 et un message 4 envoyés.

124 trames du réseau ont été reçues pendant la liaison (diffusions de la
maison comprises). La ligne annonçant la déconnexion n'a pas été reçue ;
la console répond ensuite normalement (`MENU`).

L'agent n'a pas vu l'écran de la console.

## Jalon M23 (adresse par le wifi, ping) : tests sur PC

- **329 tests réussis, aucun ignoré** : 321 précédents et 8 nouveaux.
- Messages DHCP (`tests/test_net.py`) : découverte et demande comparées
  octet par octet (342 octets, diffusion, sommes de contrôle valides) ;
  réponses lues (offre, accord, refus : adresse, serveur, masque, routeur,
  durée) ; neuf réponses écartées (autre transaction, autre appareil,
  abîmée, option qui déborde…) ; 2000 réponses altérées au hasard.
- Seconde identité : réponses ARP et `ping` exactes pour l'adresse du
  wifi ; rien pour une autre adresse ; le côté filaire inchangé ensuite.
- De bout en bout, box simulée avec serveur DHCP et un hôte qui nous cherche
  puis nous envoie des `ping` : une découverte et une demande, adresse,
  masque, routeur et durée repris ; une réponse ARP et trois `ping` rendus
  intacts, sommes de contrôle valides ; liaison tenue vingt secondes puis
  déconnexion.
- **Seule une adresse privée est acceptée** : deux acceptées, trois refusées
  (dont une adresse publique), sans jamais en faire la demande.
- Serveur qui refuse (deux tentatives, puis abandon), serveur muet (quatre
  découvertes, pas de vingt secondes d'attente), `ping` destinés à un autre :
  sans réponse.
- Page et journal : contenu exact.

Non couvert par les tests PC : le serveur DHCP d'une vraie box (options
supplémentaires, délais) ; la façon dont le vrai micrologiciel livre les
diffusions ; un vrai `ping` venu d'une autre machine.

## Essai M22 : observé directement depuis le PC

Le 29 novembre 2026, console en M22 (empreinte `51E6E8B6…`), essai mené par
l'utilisateur à la manette : choix de son réseau, mot de passe tapé au
clavier de la console. Reçu par le journal, sans nom, adresse ni secret :

```text
WIFI : ECOUTE, 4 COMMANDES, 3570 OCTETS, 11 RESEAUX
WIFI : CLES 2, RESULTATS 0000 0000, TRAMES ENSUITE 5
WIFI : CONNEXION, ISSUE 0, CODE 00000000
WIFI : DECONNEXION, RESULTAT 0000
```

**XenonOS s'est connecté à un réseau wifi WPA2.** L'issue 0 n'est rendue que
si la poignée de main est allée au bout : la box a donc accepté notre preuve
(le mot de passe était juste et nos messages 2 et 4 bien formés), nous avons
vérifié la sienne, et le module a accepté les deux clés (résultats 0). Cinq
trames du réseau sont ensuite arrivées en trois secondes, déchiffrées par le
module, puis le noyau s'est déconnecté (résultat 0).

Sont donc confirmés sur la console : `kernel/wpa.c` face à une vraie box ;
l'en-tête d'émission des trames ; la remise des clés par la commande `005E`
dans sa première variante ; la réception de trames chiffrées.

Les deux lignes du journal qui précèdent (association, compte des messages
de la poignée de main) ne sont pas arrivées jusqu'au PC : elles sont
déduites de l'issue, non lues. L'agent n'a pas vu l'écran de la console.

Erreur de l'agent à signaler : il a d'abord annoncé n'avoir rien reçu, parce
qu'il avait relu le fichier d'écoute avant que les lignes n'y soient
écrites. L'utilisateur lui a demandé de relire.

## Jalon M22 (connexion avec le mot de passe) : tests sur PC

- **321 tests réussis, aucun ignoré** : 294 précédents, 13 pour la poignée
  de main (`tests/test_wpa.py`) et 14 pour la connexion de bout en bout
  (`tests/test_wificonnect.py`).
- **La box simulée est écrite à part, en Python** (`tests/wpa_ap.py`),
  d'après la norme, avec les fonctions de hachage de Python : elle calcule
  ses clés de son côté et n'accepte nos messages 2 et 4 que si nos preuves
  sont justes. Seul l'enveloppement de la clé de groupe lui est prêté par le
  noyau (Python n'a pas d'AES) ; il est vérifié par ailleurs contre la
  RFC 3394.
- Poignée de main : clés identiques des deux côtés ; les deux ordres
  d'adresses et de nombres aléatoires ; clé de groupe de 16 ou 32 octets ;
  mauvais mot de passe refusé par la box, trois fois ; message 3 d'un
  imposteur refusé ; **200 altérations d'un seul bit du message 3, toutes
  refusées** ; messages 3 authentiques mais inutilisables ; messages anciens
  ou répétés ; onze trames étrangères ignorées ; 1500 trames altérées au
  hasard ; effacement complet.
- De bout en bout : quatre commandes (association, deux clés,
  déconnexion) et deux trames (messages 2 et 4), dans cet ordre et avec le
  contenu attendu ; les deux clés remises au module sont exactement celles
  de la box ; mots de passe de 8 et 63 caractères et avec signes ; deux
  connexions de suite donnent des clés différentes.
- Échecs : mauvais mot de passe (aucune clé remise, déconnexion faite) ;
  demandes écartées sans rien envoyer (mot de passe trop court ou trop long,
  réseau non conforme, chiffrement de groupe ancien) ; association refusée ;
  box muette ; imposteur ; clé refusée par le module ; envoi impossible.
- Secrets : ni le mot de passe, ni la clé maîtresse, ni les clés, ni les
  adresses n'apparaissent dans le journal, à l'écran ou dans le résultat
  rendu, console recopiée dans le journal comprise.
- Menu : A ouvre le clavier, rien n'est envoyé avant START ; annuler ramène
  à la liste et efface la saisie ; X lance l'essai sans mot de passe.

Non couvert par les tests PC : le comportement du vrai micrologiciel pour
les trames envoyées (son en-tête d'émission) et pour les clés (la variante
de commande qu'il attend) ; les particularités d'une vraie box ; la qualité
de l'aléa fourni par les horloges du noyau ; la liaison dans
`kernel/main.c`, relue seulement.

## Essai M21 : observé directement depuis le PC

Le 29 novembre 2026, console en M21 (empreinte `76990B26…`), essais lancés
par l'utilisateur à la manette (lui seul voit la liste et choisit le
réseau). Reçu par le journal, sans nom ni adresse :

```text
WIFI : ASSOCIATION, RESULTAT 0002, CAPACITES FFFC, IDENTIFIANT 16383
```

puis, après une nouvelle recherche et un nouveau choix :

```text
WIFI : ASSOCIATION, RESULTAT 0000, CAPACITES 1411, IDENTIFIANT 21
WIFI : EVENEMENTS AUCUN
WIFI : TRAME DE 113 OCTETS, TYPE 888E, EAPOL 3, INFO 008A, DONNEES 0
WIFI : DECONNEXION, RESULTAT 0000
```

**Le module s'est associé à une box, et le premier message de la poignée de
main WPA2 est arrivé par la voie de données.** Sont donc confirmés sur la
console : la commande d'association telle que Linux la construit, sans les
enregistrements 802.11n ; la voie de données USB (voie n° 2) et la réserve
de mémoire agrandie ; la forme des trames reçues (en-tête du micrologiciel,
puis trame avec en-tête LLC/SNAP) ; le message 1 lui-même (type 3,
informations `008A`, soit une clé par paire avec accusé demandé, sans
données) ; la déconnexion.

Le premier essai a été refusé : résultat 2 avec le code `FFFC`, que le
pilote Linux nomme « délai d'association dépassé ». L'agent ne sait pas
quel réseau avait été choisi ni pourquoi il n'a pas répondu (trop faible,
ou autre box).

Aucun événement du micrologiciel n'a été vu pendant les cinq secondes
d'attente.

**Incident non expliqué.** Avant ces essais, l'agent a écouté sans rien
recevoir pendant cinq minutes (de 21 h 04 à 21 h 09), puis a vu le noyau
redémarrer. Un premier essai, lancé par l'utilisateur avant que l'agent
n'écoute, n'a laissé aucune trace. Il est possible que le noyau se soit
figé après cet essai ; à demander à l'utilisateur.

## Jalon M21 (essai d'association) : tests sur PC

- **294 tests réussis, aucun ignoré** : 275 précédents et 19 nouveaux
  (`tests/test_wifijoin.py`).
- Module et box simulés : **leurs réponses à l'association et à la
  déconnexion, et ce qui arrive sur la voie de données, ne sont pas des
  observations** ; elles suivent les structures du pilote Linux.
- Commande d'association : comparée champ par champ à ce que Linux
  construit (adresse, capacités masquées, nom, canal, débits communs,
  authentification ouverte, canal, offre WPA2-CCMP, horodatages) ; l'offre
  reprend le chiffrement de groupe annoncé par la box ; l'horodatage du
  micrologiciel relevé à la recherche est rendu.
- Déroulement : exactement deux commandes, association puis déconnexion ;
  rien n'est envoyé sur la voie de données.
- Réseaux écartés sans rien envoyer : ouvert, WEP, WPA, nom caché, WPA2
  d'entreprise, WPA2 sans CCMP, canal inconnu, chiffrement de groupe
  inconnu, ligne inexistante, liste oubliée.
- Échecs : association refusée (pas de déconnexion envoyée) ; aucun premier
  message (cinq secondes, puis déconnexion quand même) ; autre trame reçue ;
  en-têtes de réception mensongers (quatre cas) ; commande sans réponse ;
  module sans voie de données.
- Voie de données : trames de 1 à 1600 octets envoyées entières ; réception
  paquet par paquet ; en-tête de réception de 19, 20, 24 ou 40 octets.
- Menu : curseur circulaire sur la liste, A lance l'essai sur la ligne
  pointée, la page de résultat ne se quitte que par B, et quitter la liste
  ou le résultat efface la liste. Pages et journal : contenu exact ; ni nom
  ni adresse dans le journal ni dans le résultat rendu.
- Clé : lectures exactes après l'essai.

Non couvert par les tests PC : tout ce que fait le vrai micrologiciel
(accepte-t-il cette commande sans les enregistrements 802.11n, quel en-tête
précède les trames reçues) ; la réserve USB agrandie sur le vrai contrôleur.

## Essai M20 et M19 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M20
(empreinte `0276500E…`). Reçu en réponse à `INFO` :

```text
XENONOS M20
CHIFFREMENT : AUTOTEST 0 (0 = BON)
```

**Les calculs de WPA2 donnent les résultats publiés sur le PowerPC de la
console** (SHA-1, HMAC, PBKDF2, AES dans les deux sens, enveloppement de clé
dans les deux sens), comme sur le PC.

« ESSAI DU CLAVIER » ouvert à distance : à deux demandes `TEXTE`, avant et
après un caractère tapé à distance, le noyau a répondu
`E-- ECRAN PRIVE, NON TRANSMIS`. **Le refus d'envoyer un écran privé
fonctionne.** L'agent n'a donc pas vu le clavier : sa lisibilité et sa
commodité restent à rapporter par l'utilisateur.

Remarque : à la première lecture d'écran après le démarrage, le menu était
décalé d'une ligne vers le haut (titre sorti de l'écran). Le menu a neuf
entrées et les messages USB du démarrage, affichés dessous, font maintenant
défiler la page. Sans gravité : le premier appui redessine le menu. À
corriger.

## Jalon M20 (clavier à l'écran, écrans privés) : tests sur PC

- **275 tests réussis, aucun ignoré** : 262 précédents et 13 nouveaux
  (`tests/test_keyboard.py`).
- Clavier : les 95 caractères ASCII imprimables peuvent tous être tapés ;
  phrase mêlant minuscules, majuscules, chiffres, espaces et signes rendue
  exactement ; déplacement circulaire ; trois pages ; effacement ; minimum
  de 8 et maximum de 63 caractères, avec message ; cases vides sans effet ;
  page de 64 colonnes au plus, qui ne défile pas, même pleine.
- Effacement : annulation, fermeture et réouverture ne laissent rien ; le
  texte n'est remis qu'à un tampon assez grand.
- Depuis le menu : saisie, validation refusée si trop courte, puis retour
  au menu avec la seule longueur ; annulation ; un bouton maintenu ne tape
  qu'un caractère.
- Discrétion : avec la console recopiée dans le journal comme sur le vrai
  noyau, **rien de ce qui est tapé n'y arrive** ; seule la ligne donnant la
  longueur y figure. L'écran du clavier et la liste des réseaux sont
  déclarés privés.

Non couvert par les tests PC : le refus de `TEXTE` sur un écran privé (dans
`kernel/main.c`, relu seulement) ; la lisibilité et la commodité réelles du
clavier, que seul l'utilisateur peut juger.

## Jalon M19 (calculs de WPA2) : tests sur PC

Autotest observé sur la console avec M20, voir plus haut. Rien de nouveau n'est envoyé au
module : M19 n'ajoute que des calculs et une ligne à la réponse `INFO`.

- **262 tests réussis, aucun ignoré** : 255 précédents et 7 nouveaux
  (`tests/test_crypto.py`).
- SHA-1 : comparé à `hashlib` de Python pour 206 longueurs de 0 à 10000
  octets, et pour 40 découpages au hasard d'un même message.
- HMAC-SHA1 : comparé à `hmac` de Python pour 70 couples de longueurs de clé
  et de message, en un ou trois morceaux ; exemple de la RFC 2202.
- PBKDF2 : comparé à Python pour six cas, dont 4096 tours ; exemple de la
  RFC 6070 ; **exemple de la norme 802.11** (phrase « password », réseau
  « IEEE »).
- Dérivation de la norme : comparée à une écriture Python indépendante pour
  32 combinaisons de longueurs ; jamais plus de 80 octets écrits.
- AES-128 : trois exemples publiés (FIPS 197, SP 800-38A) dans les deux
  sens, dernière clé de tour de FIPS 197, et 300 allers-retours au hasard.
  Python n'ayant pas d'AES, il n'y a pas ici de comparaison à une seconde
  implémentation.
- Enveloppement de clé : exemple de la RFC 3394 dans les deux sens ; toutes
  les longueurs de 16 à 256 octets ; un seul bit changé ou une mauvaise clé
  sont refusés et rien n'est rendu ; longueurs interdites refusées.
- Aucun débordement : chaque tampon de sortie est suivi d'un témoin vérifié.

Non couvert par les tests PC : **l'exécution sur le PowerPC de la console**
(ordre des octets inverse, autre compilateur) ; c'est l'objet de l'autotest
rapporté par `INFO`. Le temps de calcul sur la console n'est pas mesuré.

## Essai M18 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M18
(empreinte `115766B1…`, `INFO` répond `XENONOS M18`). « RESEAUX WIFI »
choisi et validé à distance, écran de confirmation relu avant de valider.
Reçu par le journal, seize secondes environ après le démarrage du noyau :

```text
WIFI : MICROLOGICIEL 12.135.3.P43 CAPACITES 00000BF3 REGION 0010 ANTENNES 2
WIFI : RECEPTION, RESULTAT 0000
WIFI : ECOUTE, 4 COMMANDES, 2487 OCTETS, 8 RESEAUX
```

suivi de huit lignes, une par réseau, sans nom ni adresse : six sur le canal
1, un sur le 6, un sur le 11 ; signaux de -20 à -81 dBm ; tous en WPA2 ;
deux à nom caché, six nommés (noms de 10 à 18 octets).

**Le module wifi écoute sous XENONOS.** En une seule demande, à froid, le
noyau a lancé le micrologiciel, lu ses caractéristiques, mis le récepteur en
marche (résultat 0) et obtenu une réponse aux quatre commandes de recherche
passive. Les réponses, de plusieurs paquets chacune (2487 octets en tout),
ont été recollées et comprises. Le micrologiciel accepte donc ces commandes
telles que le pilote Linux les construit. Le noyau continue ensuite
(lignes `VIVANT`).

Non observé par l'agent, volontairement : la page affichée et les noms des
réseaux. **Rapporté par l'utilisateur le même jour : son propre réseau
figure dans la liste** (« Oui, il y est »). Non rapporté : le nombre de
réseaux comparé à son téléphone, la lisibilité de la page en entier.
Non observé non plus : une seconde recherche, la lecture de la clé après
coup, les cas d'échec.

## Jalon M18 (recherche des réseaux) : tests sur PC

- **255 tests réussis, aucun ignoré** : 232 précédents, 1 pour le menu et
  22 pour la recherche (`tests/test_wifiscan.py`).
- Module simulé : il recolle les paquets reçus, découpe ses réponses en
  paquets de 64 octets et répond aux commandes `0003`, `0028` et `0006`.
  **Ces réponses suivent les structures du pilote Linux ; ce ne sont pas des
  observations**, et leur contenu (version, réseaux) est inventé.
- Messages envoyés : comparés octet par octet à ce que le pilote Linux
  construit, pour les trois commandes ; canaux 1 à 13 une fois chacun, en
  quatre commandes ; **chaque canal porte le bit « écoute seule »** et
  aucun nom de réseau n'est demandé.
- Découpage en paquets : neuf longueurs de 1 à 1024 octets, toujours
  terminées par un paquet incomplet (vide pour 64, 128 et 1024).
- Résultats : tri du plus fort au plus faible ; une même box entendue sur
  plusieurs canaux comptée une fois ; noms cachés (absents, vides, nuls) ;
  nom de 32 octets ; canal absent ; sécurité ouverte, WEP, WPA, WPA2, les
  deux ; 45 box pour une table de 32 ; réponse qui remplit exactement son
  dernier paquet, avec ou sans paquet vide final ; événements intercalés.
- Réponses fausses : coupée, plus longue qu'annoncé, longueur absurde,
  sept incohérences internes, et 60 recherches avec des octets altérés au
  hasard : jamais d'accès hors des données reçues, la voie reste utilisable.
- Échecs : module absent, micrologiciel qui ne démarre pas, chaque commande
  laissée sans réponse (délai respecté), recherche refusée, envoi refusé.
- Discrétion : ni l'adresse matérielle du module ni celles des box simulées
  n'apparaissent dans le résultat rendu, à l'écran ou dans le journal ; les
  noms n'apparaissent pas dans le journal, même quand la console y est
  recopiée comme sur le vrai noyau.
- Page : contenu exact, 64 caractères au plus par ligne, pas de défilement
  avec 13 réseaux ni avec 45 (« ET 32 AUTRES ») ; pages d'échec.
- Clé : lectures exactes après recherche, aucune écriture.

Non couvert par les tests PC : le comportement du vrai micrologiciel devant
ces commandes ; la durée d'écoute nécessaire ; la lisibilité réelle de la
page ; la liaison dans `kernel/main.c`, relue seulement.

## Essai M17 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M17
(empreinte `23CF2E27…`, `INFO` répond `XENONOS M17`). « ESSAI DU MODULE
WIFI » choisi et validé à distance, écran de confirmation relu avant de
valider. Reçu par le journal, en une seule fois et dans l'ordre :

```text
MODULE WIFI : USB1 PORT 3
MODULE WIFI : ENVOI, 12 OCTETS
  CEFA0DF0A900080001000000
MODULE WIFI : RECU, 8 OCTETS
  0100000000000000
MODULE WIFI : ENVOI, 16 OCTETS
  4D52564C010000000000000000000000
MODULE WIFI : RECU, 8 OCTETS
  B2ADA9B301010000
MODULE WIFI : RECU, 12 OCTETS
  CEFAEFBE0700000000000000
MODULE WIFI : ENVOI, 12 OCTETS
  CEFA0DF0A900080002000000
MODULE WIFI : RECU, 12 OCTETS
  CEFA0DF0A980080002000000
MODULE WIFI : PROGRAMME D'AMORCE, PUIS MICROLOGICIEL LANCE
MODULE WIFI : INITIALISATION, RESULTAT 0000
```

**Le micrologiciel du module wifi tourne sous XenonOS.** Le programme
d'amorce a répondu comme en M16 ; au message `MRVL` le module a accusé
réception par 8 octets (`B2 AD A9 B3 01 01 00 00`, contenu dont la source ne
disait rien), puis a émis l'événement 7 (12 octets) ; la commande
d'initialisation a ensuite reçu une réponse de commande, résultat 0. Chaque
étape s'est déroulée comme le correctif publié l'annonçait.

Essai refait aussitôt : le module répond cette fois directement par une
réponse de commande (`CEFA0DF0A980080003000000`), le noyau affiche
`MICROLOGICIEL DEJA EN MARCHE` et **n'a pas renvoyé `MRVL`**.

Après les deux essais : lignes `VIVANT` régulières, menu utilisable, et
l'explorateur liste les onze entrées de la clé (dont `XENON.ELF` 152200).

**Le journal direct fonctionne.** Les 17 lignes ci-dessus sont arrivées
toutes ensemble ; une lecture d'écran complète (22 lignes) arrive en une
seule demande, alors qu'il en fallait trois ou quatre recollées en M16.
Windows accepte donc les datagrammes adressés directement au PC. Les deux
copies de chaque ligne n'arrivent pas toujours dans le même ordre :
`scripts/netlog.py` écarte le doublon et remet les lignes en ordre
(correction faite pendant l'essai, essayée sur la console).

Non observé : ce que devient le module au retour sous le dashboard (à
vérifier par l'utilisateur au prochain démarrage normal), les cas d'échec,
et toute commande autre que l'initialisation.

## Jalon M17 (lancement du micrologiciel, journal direct) : tests sur PC

Rédigé avant l'essai sur console ; depuis, le module simulé a été aligné sur
les octets observés (accusé de réception, événement de 12 octets).

- **232 tests réussis, aucun ignoré** : 221 précédents (ceux du module
  réécrits pour la nouvelle répartition du code) et 11 nouveaux.
- Module simulé : son chemin normal (amorce, lancement, initialisation)
  reproduit maintenant les octets observés ; ses comportements d'échec
  viennent du correctif publié ou sont inventés pour exercer le code.
- Lancement : séquence exacte question, réponse d'amorce, `MRVL`, accusé,
  événement 7, initialisation, réponse ; numéro d'ordre différent pour les
  deux questions ; à la demande suivante le micrologiciel répond et `MRVL`
  n'est pas renvoyé.
- **`MRVL` n'est jamais envoyé sans la réponse d'amorce** : micrologiciel
  déjà lancé, réponse inconnue, silence, 8 octets nuls, 9 octets, 4 octets,
  premier mot différent de 1 (sept cas). Le module simulé se bloque s'il
  reçoit `MRVL` en marche, comme le correctif l'annonce : aucun test ne le
  bloque.
- Échecs : accusé sans événement 7 (quatre lectures, puis « non confirmé »,
  pas de seconde question) ; messages parasites avant l'événement ;
  micrologiciel qui ignore l'initialisation ou la refuse (résultat non nul
  affiché) ; événement intercalé avant la réponse ; refus du message de
  lancement ; refus d'activation.
- Transport (`kernel/usb.c`) : arguments contrôlés, message de 64 octets,
  rien d'envoyé sans voie ouverte ; cohabitation avec la clé comme en M16.
- Journal direct (`tests/test_net.py`) : trame exacte vers l'adresse
  matérielle du PC, durée de vie 1, sommes de contrôle valides ; 7 adresses
  locales acceptées, 12 autres refusées, ainsi que les adresses matérielles
  de diffusion ou de groupe ; la ligne n'est pas retirée de la file ; même
  numéro pour l'envoi direct et la diffusion ; un destinataire refusé ne
  remplace pas le précédent ; une remise à zéro l'oublie.

Non couvert par les tests PC : le vrai module ; l'acceptation par Windows
d'un datagramme venant d'une adresse `169.254.x.x` hors de son réseau ; la
boucle `network()` de `kernel/main.c` (relue seulement) ; le tri des
doublons dans `scripts/netlog.py`.

## Essai M16 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M16
(empreinte `D503D571…`, `INFO` répond `XENONOS M16`). L'entrée « ESSAI DU
MODULE WIFI » a été choisie et validée à distance (commandes `MANETTE`,
écran relu avant chaque validation). Reçu par le journal, puis relu à
l'écran sous le menu :

```text
MODULE WIFI : USB1 PORT 3
MODULE WIFI : REPONSE 1, 8 OCTETS
  0100000000000000
MODULE WIFI : PROGRAMME D'AMORCE, MICROLOGICIEL NON LANCE
```

**Premier échange avec le vrai module.** Il a accepté son activation, reçu
le message de 12 octets et répondu 8 octets dont le premier mot vaut 1 :
c'est, mot pour mot, la réponse que le correctif publié attribue au
programme d'amorce. Sont donc confirmés sur la console : la voie de commande
« en bloc » n° 1 dans les deux sens, la seconde voie ajoutée à la liste du
contrôleur à côté de celle de la clé, et la première affirmation vérifiable
du correctif. Le micrologiciel du module n'a pas été lancé.

Après l'essai : le noyau continue (lignes `VIVANT`), le menu répond, et
l'explorateur de fichiers, ouvert à distance, liste les onze entrées de la
clé (dont `XENON.ELF` 147652) : la clé se lit toujours.

**L'espacement des lignes n'a pas suffi.** Avec une ligne toutes les 25 ms,
les lectures d'écran perdent encore des lignes : les sept premières
arrivent, les suivantes une sur deux environ, et tout redevient normal après
quelques secondes de silence. Même allure qu'en M15, où les lignes partaient
d'un coup. C'est le comportement d'une limitation des diffusions par un
équipement du trajet (hypothèse, non vérifiée) ; ce n'est pas un débit trop
élevé. Contournement utilisé : `scripts/ecran.py`, qui relit l'écran
plusieurs fois et recolle les lignes. Une commande `MANETTE` sur huit a dû
être envoyée deux fois ; elle n'a été exécutée qu'une fois.

Non observé : le cas « micrologiciel en marche », les cas d'échec, et le
comportement du module à une seconde question.

## Jalon M16 (question au module wifi) : tests sur PC

- **221 tests réussis, aucun ignoré** : les 201 précédents et 20 nouveaux.
- Module simulé (`tests/usb_sim.py`, `tests/test_wifi.py`) : ses
  descripteurs sont les octets lus sur la console en M15 ; **ses réponses,
  elles, sont celles que décrit le correctif publié, pas des observations.**
- Vérifié : le noyau envoie exactement un message de 12 octets sur la voie 1
  et rien d'autre (jamais `MRVL`) ; micrologiciel reconnu par une réponse de
  commande ou par un événement ; programme d'amorce reconnu par 8 octets
  commençant par 1 ; 8 octets différents non reconnus ; réponses gardées
  entières jusqu'à 64 octets.
- Silence : trois lectures de deux secondes, puis la voie reste utilisable.
  Refus à l'envoi ou à la lecture : signalé avec son code, voie rouverte à
  l'essai suivant. Module refusant son activation : signalé, rien d'envoyé.
- Cohabitation avec la clé : lectures de la clé exactes avant et après
  chaque essai, aucune écriture sur la clé ; module seul sur son contrôleur ;
  clé branchée puis débranchée après coup ; module sur l'autre contrôleur ;
  module débranché. Aucun accès hors de la réserve de mémoire USB.
- Rien n'est envoyé : sans module, à un appareil de même identifiant sans la
  voie attendue (cinq variantes), ni à un autre appareil de la même famille.
- Texte affiché : cinq cas, lignes de 64 caractères au plus.
- Menu : nouvelle entrée, écran de confirmation, annulation, un appui long
  ne peut pas à la fois ouvrir et confirmer.

Non couvert par les tests PC : le comportement du vrai module, le vrai
contrôleur USB avec deux voies en bloc dans sa liste, et l'espacement des
lignes du journal (`network()` dans `kernel/main.c`, relu seulement).

## Essai M15 : observé directement depuis le PC

Le 29 novembre 2026, console démarrée par l'utilisateur sur le noyau M15
(empreinte `39BCFB17…`), `scripts/netlog.py` a reçu :

- en réponse à `INFO` : `XENONOS M15`, `USB EN SERVICE`, `MENU`, aucune
  ligne de journal perdue par le noyau ;
- un accusé de réception dès le premier envoi pour les onze commandes
  numérotées envoyées (`INFO`, `USB`, `TEXTE`) ;
- en réponse à `USB`, la description du module wifi, complète (18 + 60
  octets), identique aux deux demandes pour la partie reçue deux fois :

  ```text
  U 1 3 D 12010002000000405E046507201001020301
  U 1 3 C 000 09023C0001010480FA0904000006FFFFFF050705010240000007058102400000
  U 1 3 C 032 07050202400000070582024000000705030240000007058302400000
  ```

  Lecture : appareil `045E:0765` version `10.20`, une configuration, une
  interface de classe « constructeur » (`FF/FF/FF`) avec **six voies en
  bloc** : n° 1, 2 et 3, chacune en sortie et en entrée, paquets de 64
  octets. C'est la disposition qu'attend le pilote Linux `mwifiex` (voie 1 :
  commandes et événements ; 2 et 3 : données). Voir [WIFI.md](WIFI.md).
- la description de la clé (`0781:5581`, stockage de masse, deux voies en
  bloc) et le descripteur d'appareil du récepteur des manettes (`045E:02A9`).

**Défaut observé : la fin des longues réponses se perd.** Aux deux demandes
`USB` (14 lignes d'un coup), les 7 puis 9 dernières lignes ne sont pas
arrivées ; sur sept lectures d'écran (`TEXTE`, 10 lignes), deux ont perdu
leurs 3 dernières lignes et cinq sont arrivées entières. Le noyau n'a compté
aucune ligne perdue dans sa file, et les réponses entières ont traversé
toutes les positions de l'anneau d'émission : la perte se produit donc après
le pilote, sur le trajet (la console est sur la box, le PC en Wi-Fi, et le
journal est diffusé à tout le réseau). La configuration du récepteur des
manettes n'a de ce fait pas été reçue ; elle n'est pas nécessaire à l'étude.
Remède prévu : espacer l'envoi des lignes.

Non observé : le refus d'une commande répétée (`RECU n DEJA FAIT`), aucune
commande n'ayant dû être renvoyée.

## Jalon M15 (étude du wifi, étape 1) : tests sur PC

Pendant la mise au point du script, la console tournait encore en M14 : elle
a répondu `COMMANDE INCONNUE` aux commandes numérotées, comme attendu d'un
noyau M14.

- **201 tests réussis, aucun ignoré** : les 200 précédents, dont deux
  étendus, et un nouveau.
- Descripteurs USB (`tests/test_menu.py`) : ce que le noyau garde est
  exactement ce que l'appareil simulé a envoyé ; un descripteur plus long que
  192 octets est tronqué à 192 ; port vide ou inexistant refusé.
- Commandes (`tests/test_net.py`) : `USB` reconnue ; préfixe `#n ` accepté de
  1 à 99999999 et refusé sous neuf formes incorrectes (sans chiffre, zéro,
  neuf chiffres, sans espace, sans commande…).
- Lignes de réponse à `USB` : format exact, jamais plus de 32 octets par
  ligne, rien d'écrit au-delà de la ligne, et un descripteur découpé puis
  recollé redonne les octets d'origine.
- `scripts/netlog.py` essayé contre un faux noyau sur le PC : accusé reçu au
  premier envoi ; au troisième quand les deux premiers sont perdus ; abandon
  signalé après six envois sans réponse.

Non couvert par les tests PC : la partie de `kernel/main.c` qui répond aux
commandes (accusé de réception, refus de la répétition, parcours des
appareils pour `USB`), vérifiée par relecture seulement ; et le contenu réel
des descripteurs du module wifi, qui est justement ce que l'essai doit
apprendre.

Les faits sur le module tirés de pages web (voir [WIFI.md](WIFI.md)) ne sont
pas des validations : seul son identifiant a été lu sur la console.

## Essais M14 et M13 : observés directement depuis le PC

Le 29 novembre 2026, l'utilisateur ayant branché un câble Ethernet et
démarré la console, `scripts/netlog.py` a reçu sur le PC, pour la première
fois sans photo ni témoignage :

- des lignes `VIVANT n S` toutes les cinq secondes, venant de `169.254.36.60` ;
- `PONG 116 S` en réponse à `PING` ;
- en réponse à `INFO` : `XENONOS M14`, « ADRESSE MATERIELLE DE LA CONSOLE »
  (l'adresse laissée par XeLL a donc bien été relue), `USB EN SERVICE`,
  `MENU`, aucune ligne de journal perdue ;
- en réponse à `TEXTE` : le contenu de l'écran, à savoir l'explorateur de
  fichiers avec la liste de la clé (dont `XENON.ELF` 139172 et `COMETE.SAV`
  512) et la ligne d'état ;
- l'effet des commandes `MANETTE` : retour au menu, déplacement de la
  sélection, ouverture de l'écran INFORMATIONS, vérifié à chaque fois par
  `TEXTE` avant de valider.

Sont donc confirmés par observation : le pilote Ethernet (émission et
réception), ARP ou diffusion, UDP dans les deux sens, la file du journal,
l'analyse des commandes, la manette à distance et la boucle réseau du noyau.

**M13, lu par ce canal** sur l'écran INFORMATIONS de la console :

```text
USB1 PORT 1 : 0781:5581  CLE USB
USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE)
USB1 PORT 4 : 045E:02A9  RECEPTEUR DES MANETTES
```

Le module wifi a bien l'identifiant publié pour la Slim (`045e:0765`). Le
récepteur des manettes est un `045e:02a9`, et non le `0291` cité par
libxenon ; il est reconnu par son interface, pas par son identifiant.

Réserves : la carte Ethernet du PC était « déconnectée » pendant l'essai et
les datagrammes sont arrivés par le Wi-Fi du PC. **La console est donc
branchée sur la box, pas directement sur le PC** : elle partage le réseau
domestique, et le dashboard y a accès à Internet avant le lancement de
XenonOS. Sur deux commandes `MANETTE` envoyées de suite, une seule a eu un
effet une fois : une perte de datagramme est possible sur ce chemin.
Informé, l'utilisateur a choisi de garder ce branchement (« Je garde la
box »).

## Jalon M14 (réseau filaire) : tests sur PC

L'observation sur console est décrite plus haut ; voici ce que couvraient
les tests PC de ce jalon.

- **200 tests réussis, aucun ignoré** : les 185 précédents et 15 nouveaux.
- Pile réseau (`tests/test_net.py`) : les trames sont fabriquées et
  contrôlées par un code Python séparé (sommes de contrôle recalculées).
  Réponse ARP exacte, réponses `ping` de 0 à 1400 octets, commandes UDP avec
  ou sans somme de contrôle, diffusion du journal. Sont ignorés : autre
  adresse, sommes fausses, fragments, TCP, IPv6, longueurs incohérentes,
  trames tronquées. 3000 trames altérées au hasard : aucune réponse ne
  dépasse la place donnée.
- Journal : ordre et numérotation des lignes, lignes vides et texte réécrit
  sur place écartés, file pleine (les plus anciennes perdues et comptées).
- Commandes : formes acceptées et refusées, durée bornée à 5 secondes.
- Pilote Ethernet contre un contrôleur simulé : séquence de démarrage,
  adresse relue puis reprogrammée, adresse de secours si elle manque, anneaux
  de descripteurs, deux adresses de transmetteur, relance seulement sans
  câble, émission exacte avec bourrage à 60 octets, trois tours d'anneau,
  anneau plein signalé sans rien écraser, réception exacte, trame trop
  grande écartée.
- Chaîne complète simulée : ARP, `ping` et commande reçus, réponses et ligne
  de journal émises.
- `scripts/netlog.py` essayé en boucle locale sur le PC.

Non couvert par les tests PC : le contrôleur et le transmetteur réels, la
présence de l'adresse laissée par XeLL, le pare-feu et la configuration
réseau de Windows sur un câble direct, et la boucle du noyau elle-même
(`network()` dans `kernel/main.c`), qui n'est vérifiée que par relecture.

## Jalon M13 (inventaire USB) : validé sur PC uniquement

**Aucun essai sur console n'a encore été rapporté pour M13.** Ce jalon ne
gère pas le wifi : il affiche l'identité des appareils USB pour établir,
sur la console, quel est le module wifi (voir WIFI.md).

- **185 tests réussis, aucun ignoré** : les 184 précédents et un nouveau.
- L'écran « INFORMATIONS » liste chaque appareil identifié (clé, manette,
  récepteur, appareil non géré, module d'identifiant `045e:0765`) ; un module
  wifi simulé est identifié par les requêtes standard puis laissé sans
  configuration ; les appareils débranchés quittent la liste.

## Essai M12 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M12 (empreinte
`0cbe04ed…5a5b9135`), de `COMETE.XOA` et d'un `COMETE.SAV` vide, à la
question « Le record de COMETE est-il toujours là après avoir éteint puis
relancé la console ? », l'utilisateur a répondu « Oui, record gardé ».
Sont donc confirmés par son témoignage : la première écriture USB réelle du
noyau, sa relecture après extinction, et le fait que la console redémarre
ensuite sur XenonOS à partir de la même clé.

**Contrôle fait ensuite depuis le PC, en lecture seule**, la clé ayant été
rebranchée :

- `COMETE.SAV` fait toujours 512 octets et contient une sauvegarde valide :
  signature `XOSV`, version 1, longueur 4, somme de contrôle `2C9F6F7B`
  recalculée et identique, données `0E 00 00 00` (record de 14), le reste à
  zéro. C'est exactement le format écrit par `kernel/save.c`.
- Les 19 autres fichiers de la clé sont identiques, par empreinte SHA-256, à
  leur référence : la copie faite avant M12 pour les 16 fichiers de
  `BadUpdatePayload`, `Content` et les images, et le build pour `xenon.elf`,
  `COMETE.XOA` et `BONJOUR.XOA`. Aucun fichier manquant, aucun en trop.
- La date et la taille de `COMETE.SAV` dans le dossier sont celles de sa
  copie initiale : l'entrée de dossier n'a pas été réécrite.

Sur le matériel réel, l'écriture n'a donc modifié que le contenu du fichier
de sauvegarde. Limite de ce contrôle : il compare les fichiers visibles, pas
les secteurs libres ni les tables du système de fichiers octet par octet ;
Windows monte et lit la clé sans erreur.

## Jalon M12 (sauvegarde) : tests PC

- **184 tests réussis, aucun ignoré** : les 169 précédents (adaptés à la
  version 5 des services) et 15 nouveaux.
- Ce qui est écrit (`tests/test_save.py`) : contenu exact du secteur
  (signature, version, longueur, somme de contrôle, données, zéros), relecture,
  remplacement par une sauvegarde plus courte sans reste de l'ancienne,
  maximum de 496 octets, sauvegarde dans un sous-dossier.
- **Ce qui n'est pas écrit** : après chaque sauvegarde, toute la clé simulée
  est comparée à sa copie d'avant ; seul le secteur du fichier diffère, dans
  quatre dispositions de volume. Entrées de dossier, FAT et secteur de
  démarrage sont inchangés.
- Refus sans aucune tentative d'écriture : fichier absent, de 0, 511, 513 ou
  1024 octets, en lecture seule, contenant autre chose, sauvegarde abîmée ou
  de version inconnue, dossier portant le nom, données trop longues.
- Verrou du volume : dix numéros de secteur hors de la zone de données
  (partition, secteur de démarrage, FAT, au-delà de la clé) refusés avant
  toute commande.
- Pannes : clé protégée (échec signalé, clé intacte), clé qui enregistre autre
  chose (détecté par la relecture), clé sans commande de vidage (sauvegarde
  réussie), clé retirée.
- Jeu : record gardé d'une partie à l'autre, non écrasé par un score moindre,
  message à l'écran, jeu utilisable sans fichier de sauvegarde, sauvegarde
  absurde ignorée.

Non couvert par les tests PC : une écriture sur la vraie clé, et son
comportement en cas de coupure de courant pendant l'écriture.

## Essai M11 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M11 (empreinte
`9a7c0e7f…5478b96443`), de `COMETE.XOA` et des trois images (tous vérifiés
par empreinte), à la question « La mire s'affiche-t-elle correctement sur la
console ? », l'utilisateur a répondu « Oui, tout s'affiche ». Sont donc
confirmés par son témoignage : la lecture d'un BMP sur la clé et son
affichage agrandi. Non rapportés : la visibilité du cadre blanc sur les
quatre côtés, la rondeur du cercle, le temps d'affichage, l'aspect du jeu
avec ses dessins, et l'ouverture d'une vraie photo. Pas de photo de l'écran.

## Jalon M11 (images) : tests PC

- **169 tests réussis, aucun ignoré** : les 155 précédents (adaptés à la
  version 4 des services) et 14 nouveaux.
- Lecteur BMP (`tests/test_image.py`) : des images aléatoires de six tailles
  sont écrites dans huit variantes (24 et 32 bits, haut-bas et bas-haut,
  masques, en-têtes v4 et v5, 8 bits avec palette courte ou complète), lues
  par le vrai code depuis un volume FAT32 simulé et comparées pixel par
  pixel. Lecture partielle d'une ligne, volume fragmenté, capacité respectée
  sans écriture au-delà.
- Refus vérifiés : texte, PNG, compression RLE, 1/4/16 bits, en-tête OS/2,
  masques non standard, dimensions nulles, négatives ou supérieures à 4096,
  fichier tronqué, données ou palette hors du fichier, erreurs de lecture.
- Visionneuse : agrandissement (×1 à ×4), réduction (÷2 à ÷4) et centrage
  comparés à un modèle sur l'écran simulé ; la mire remplit exactement
  1280 × 720 ; arrêt en cours d'affichage.
- Explorateur : une image est confiée à la visionneuse, retour à la liste,
  messages d'erreur. Jeu : avec les deux dessins, la partie est identique et
  dessinée par copie d'images ; sans eux ou avec une mauvaise taille, les
  carrés sont conservés.
- Aperçus contrôlés visuellement : `build/apercu-image-simule.png` (mire
  affichée par le vrai code) et les deux dessins agrandis.

Non couvert par les tests PC : la durée réelle de lecture sur la clé,
l'aspect sur le téléviseur, et de vraies photos enregistrées par un logiciel
de dessin (seul le format décrit est testé, pas chaque logiciel).

## Essai M10 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M10 (empreinte
`880ff5df…68dbe3a5`) et de `COMETE.XOA` avec bruitages, à la question
« Entends-tu les notes avec l'essai du son ? », l'utilisateur a répondu
« Oui, j'entends ». Sont donc confirmés par son témoignage : la sortie
sonore, le fait que l'initialisation audio faite par XeLL reste valable une
fois le noyau lancé, et la séquence de démarrage reprise de libxenon.
Non rapportés : la qualité du son (propre ou haché), la ligne
« SON : POSITION … », les bruitages du jeu, et la façon dont l'écran restitue
le son. Pas de photo.

## Jalon M10 (son) : tests PC

- **155 tests réussis, aucun ignoré** : les 147 précédents (adaptés à la
  version 3 des services) et 8 nouveaux.
- Son (`tests/test_sound.py`) : contrôleur audio simulé, qui « lit » l'anneau
  à 192 octets par milliseconde. Séquence de démarrage et table des 32
  descripteurs exactes ; pilote inactif sans aucun accès au matériel ; une
  note de 440 Hz mesurée dans les échantillons joués (hauteur, durée de
  24000 échantillons, amplitude, fondus sans claquement, gauche = droite) ;
  enchaînement de notes et silences ; quatre secondes de son continu sans
  trou malgré le repli de l'anneau, avec 40 ms d'avance au plus ; limites
  (file pleine, durée, fréquence et volume bornés) ; arrêt de la file.
- Menu : l'essai du son se déclenche sans quitter le menu.
- Jeu : notes attendues au début, à chaque étoile et au choc.
- Chargeur : versions 1 à 3 acceptées, 0 et 4 refusées.

Non couvert par les tests PC : le contrôleur réel, l'état audio laissé par
XeLL (dont dépend toute sortie sonore), le format réellement attendu des
échantillons, et la présence de haut-parleurs sur l'écran de l'utilisateur.

## Essai M9 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M9 (empreinte
`5817cc63…f759e19d06`), de `BONJOUR.XOA` et de `COMETE.XOA` (vérifiés par
empreinte), à la question « Le jeu COMETE est-il jouable sur la console ? »,
l'utilisateur a répondu « Oui, il est fluide ». Sont donc confirmés par son
témoignage : le chargement d'un programme en version 2, le dessin graphique
depuis un programme et un jeu jouable à la manette. **Non rapportés** : les
deux mesures affichées (`EFFACER`, `DECOR`), donc la vitesse de dessin reste
non chiffrée ; l'absence ou non de scintillement ; le rognage éventuel par le
téléviseur ; le retour à l'écran texte. Pas de photo.

## Jalon M9 (graphisme, jeu) : tests PC

- **147 tests réussis, aucun ignoré** : les 131 précédents (adaptés à la
  version 2 des services) et 16 nouveaux.
- Dessin (`tests/test_gfx.py`) : chaque image produite par le vrai code est
  relue par la formule indépendante de disposition des pixels et comparée à
  un modèle Python : rectangles alignés ou non sur les blocs de 32 pixels,
  180 rectangles aléatoires dans trois modes vidéo, découpage aux bords,
  arguments débordant 32 bits, copie d'image, texte limité à ses cellules.
  La zone à publier couvre tous les mots modifiés et reste un multiple de
  128 octets. Rien n'est dessiné hors d'une session graphique.
- Console : pendant qu'un programme dessine, le texte est mémorisé sans être
  affiché ; au retour, l'écran est identique au pixel près à celui d'une
  console jamais recouverte.
- Chargeur : programmes demandant la version 1 ou 2 acceptés, 0, 3 et plus
  refusés ; `COMETE.XOA` se charge avec sa zone de données à zéro.
- Jeu (`apps/comete`, logique compilée pour le PC, faux noyau) : trajectoire
  droite jusqu'au mur, demi-tour ignoré, pause sans manette, nouvelle partie
  après un choc, un joueur automatique qui ramasse cinq étoiles, cinq tailles
  d'écran. Dans chaque essai : aucun dessin hors de l'image, écran rendu au
  noyau à la fin.
- Aperçu `build/apercu-jeu-simule.png` : partie jouée par le joueur
  automatique, dessinée par le vrai code graphique, contrôlée visuellement.

Non couvert par les tests PC : la vitesse réelle du dessin sur la console
(inconnue), d'éventuels scintillements pendant le dessin direct à l'écran, et
l'exécution PowerPC du jeu.

## Essai M8 rapporté

Le 29 novembre 2026, après copie sur la clé de l'ELF M8 (empreinte
`959620fe…161af6d1`), de `BONJOUR.XOA` et de `LISEZMOI.TXT` (les trois
vérifiés par empreinte), à la question « Le programme BONJOUR se lance-t-il
sur la console ? », l'utilisateur a répondu « Oui, il fonctionne ».
C'est la première exécution d'un programme séparé du noyau. Sont donc
confirmés par son témoignage : le chargement depuis la clé, l'appel sur la
pile du programme, et au moins une partie des services (le programme les
utilise tous). Non rapportés : le détail de l'affichage, le résultat
renvoyé, le retour au menu, la sortie de secours à quatre boutons. Pas de
photo.

## Jalon M8 (programmes) : tests PC

Au moment de ces tests, aucun code de programme PowerPC n'avait été exécuté.

- **131 tests réussis, aucun ignoré** : les 113 précédents et 18 nouveaux.
- Chargeur (`tests/test_app.py`) : des fichiers programmes fabriqués en
  Python sont placés sur un volume FAT32 simulé, chargés par le vrai code, et
  la mémoire obtenue est comparée octet par octet (un et deux segments, zone
  à zéro, fichier fragmenté, zone remplie jusqu'à la pile). Le vrai
  `BONJOUR.XOA` produit par le build se charge.
- Refus, chacun sans un seul octet écrit en mémoire (zone et octets de garde
  vérifiés) : fichier texte, ELF 64 bits, petit-boutiste, autre processeur,
  **`xenon.elf` lui-même**, segments hors de la zone (adresse du noyau, du
  framebuffer, des registres USB, dans la pile), débordement de 32 bits,
  chevauchement, tables incohérentes, données au-delà de la fin du fichier,
  en-tête absent, version différente, adresse d'entrée invalide, erreurs de
  lecture, taille de fichier mensongère.
- Explorateur : confirmation obligatoire avant lancement, annulation, simple
  aperçu pour les autres fichiers, programme dans un sous-dossier, écrans de
  résultat et d'erreur.
- Programme d'exemple : sa logique, compilée pour le PC, tourne contre un
  faux noyau en Python (appuis comptés, fichier lu ou absent, texte non
  imprimable). Ce banc a trouvé un défaut réel, corrigé : le programme
  pouvait écrire au-delà de la largeur de l'écran.
- Le code machine de `xo_app_call` (sauvegarde des registres, changement de
  pile, appel, restauration) a été relu instruction par instruction.

Non couvert par les tests PC : l'exécution réelle d'un programme, le
changement de pile, les services appelés depuis un programme, la sortie de
secours à quatre boutons, et le contenu réel de la mémoire à `0x00400000`.

## Essai M7 rapporté

Le 29 novembre 2026, après copie de l'ELF M7 sur la clé (empreinte vérifiée
`5f8c39a6…5962c044`), à la question « L'explorateur affiche-t-il les
fichiers de ta clé ? », l'utilisateur a répondu « Oui, fichiers affichés ».
Sont donc confirmés par son témoignage, sur sa clé FAT32 de 30 Go : les
transferts « bulk » OHCI, le protocole Bulk-Only, la lecture de blocs, le
montage FAT32 et l'affichage de la liste. Non rapportés : le nom et la taille
annoncés pour la clé, la navigation dans les sous-dossiers, l'aperçu d'un
fichier, la durée des lectures. Pas de photo.

Note : les archives `XenonOS-m6*.zip` ont été écrasées par erreur lors de la
préparation de M7 puis supprimées ; l'ELF M6 essayé par l'utilisateur a été
relu sur la clé (empreinte `94500daa…f67c69b` vérifiée) et conservé sous
`outputs/XenonOS-m6-xenon.elf`.

## Jalon M7 (fichiers de la clé USB) : tests PC

- **113 tests réussis, aucun ignoré** : les 91 précédents, 9 pour FAT32 et
  13 de bout en bout.
- FAT32 (`tests/test_fat.py`) : le lecteur du noyau est comparé à un
  générateur de volumes écrit séparément en Python. Volumes directs et
  partitionnés, clusters de 1 à 8 secteurs, fichiers fragmentés, lectures à
  des positions et longueurs variées, dossier de 300 entrées paginé, noms
  longs (tronqués, non ASCII, somme de contrôle fausse). Volumes refusés :
  vide, FAT16, exFAT, NTFS, géométrie incohérente. Chaînes abîmées (boucle,
  cluster libre, hors limites, fin prématurée) : arrêt borné avec un code
  d'erreur. Aucune lecture hors du volume, aucune écriture hors des tampons.
- Bout en bout (`tests/test_files.py`) : clé simulée → transferts « bulk » →
  protocole Bulk-Only → FAT32 → explorateur → menu. Identification et
  démarrage de la clé, blocs comparés octet à octet, lecture refusée puis
  réessayée, clé muette abandonnée après délai, débranchement et changement
  de clé, manette et clé simultanées, navigation, affichage de fichiers texte
  et binaires, pagination, absence de clé, formats non lisibles, profondeur
  maximale.
- **Lecture seule vérifiée** : après chaque essai, la clé simulée ne doit
  avoir reçu que les commandes `00`, `03`, `12`, `25` et `28`.
- Défauts trouvés par les tests et corrigés : parcours de dossier non borné
  sur un volume en boucle ; nom de clé mal espacé.

Non couvert par les tests PC : une vraie clé (délais, premières réponses,
refus particuliers), les transferts « bulk » sur le contrôleur réel, et le
volume réel de l'utilisateur (30 Go, taille de cluster inconnue).

## Essai M6 rapporté

Le 29 novembre 2026, après copie de l'ELF M6 sur la clé (empreinte vérifiée
`94500daa…f67c69b`) et la liste d'essais proposée (menu, voyant, boutons
restants, écran d'erreur, extinction), l'utilisateur a répondu
« tout fonctionne ». Le menu, l'envoi de la commande de voyant, le rapport
d'exception déclenché depuis le menu et l'extinction par le SMC sont donc
confirmés par son témoignage global. Pas de photo ni de détail par essai :
en particulier l'état exact du voyant et le contenu de l'écran rouge ne sont
pas rapportés.

Le même jour, l'utilisateur a écarté pour le moment la liaison réseau.

## Jalon M6 (menu) : tests PC

- **91 tests réussis, aucun ignoré** : les 76 précédents (adaptés : les
  paquets bruts ne sont plus affichés) et 15 nouveaux pour le menu, le voyant
  et l'extinction.
- Menu : contenu des cinq écrans, déplacement et retour au début, bouton
  maintenu qui n'agit qu'une fois, confirmation obligatoire avant la faute
  volontaire et l'extinction, appui long qui ne peut pas choisir puis
  confirmer, touche maintenue pendant une déconnexion de manette sans effet,
  effacement de l'ancien texte.
- Les tests ont révélé un défaut réel, corrigé : l'ancien texte restait
  visible sur les lignes vides d'une page.
- Voyant : paquet exact envoyé une fois à la manette filaire simulée ; pour le
  récepteur sans fil, envoi à la demande, demande ignorée tant que la
  précédente n'est pas partie, réception des rapports non perturbée.
- Extinction : séquence exacte d'écritures vers le SMC simulé ; abandon sans
  aucune écriture si le SMC n'est pas prêt en 100 ms.
- Aperçu PC du menu contrôlé visuellement (`build/apercu-menu-simule.png`).

Non couvert par les tests PC : le SMC réel, la réaction de la manette à la
commande de voyant, et l'envoi de données vers un appareil USB sur la console.

## Essai M5.1 rapporté, avec photo : la manette sans fil est lue

Le 29 novembre 2026, l'utilisateur écrit « tout fonctionne » et fournit une
photo de l'écran à 43 secondes :

- « MANETTE CONNECTEE », puis des paquets du récepteur sans fil, par exemple
  `0001 00F0 0013 0000 0000 3405 28F4 8CFA 460C 0000` ;
- un paquet avec `0040` à l'emplacement des boutons, suivi de « MANETTE : X » ;
- les lignes X, Y, B, A, RB, LB, LB, RB, LS, chacune suivie de « RELACHEE » ;
- ligne d'état : `LT 00 RT 00 G 081C F32C D FA8C 0A4E` (sticks au repos).

Sont ainsi confirmés sur cette Trinity : les transferts de contrôle et
d'interruption OHCI, l'identification et l'activation du récepteur interne,
le format des paquets sans fil repris de libxenon, et le décodage des boutons
essayés. Non observés sur la photo : croix directionnelle, START, BACK, GUIDE,
RS, gâchettes enfoncées, débranchement, et une manette filaire (l'utilisateur
n'en a pas).

**Ce qui a corrigé M5 n'est pas établi.** M5.1 diffère de M5 par deux
points pouvant agir : la réécriture de `HcFmInterval` et `HcPeriodicStart`
après le passage à l'état opérationnel, et l'activation de l'accès mémoire
dans le registre PCI quinze secondes après un échec. Le haut de l'écran
(lignes de démarrage, éventuels « ECHEC » et « PCI ») avait défilé hors de
la photo. Les deux mesures sont conservées.

## Essai M5 rapporté, avec photo : échec de l'identification

Le 29 novembre 2026, photo de l'écran M5 : démarrage normal, les deux EHCI
remis à zéro, OHCI0 (4 ports) et OHCI1 (5 ports) démarrés, les trois appareils
de USB1 ports 2, 3 et 4 détectés. Mais pour chacun :
`ECHEC DESCRIPTEUR : 00000001`. Le premier transfert de contrôle n'aboutit
donc pas en une seconde, et le contrôleur ne signale aucune erreur (un
appareil muet donnerait `00000105`). La remise à zéro des ports réussit.
L'utilisateur précise qu'il n'a pas de manette filaire.

Trois appareils différents échouant de la même façon, la cause est du côté du
noyau ou du contrôleur, pas des appareils. La relecture du pilote OHCI de
libxenon (`ohci.c`, options `-D_CFE_=1 -DENDIAN_BIG=1`) n'a montré aucun écart
de format, d'ordre des octets ou d'adresse mémoire. **Cause non établie.**

## M5.1 : diagnostic, validé sur PC uniquement

- Au démarrage, contrôle que le contrôleur écrit bien son numéro de trame
  dans la mémoire du noyau (sinon « MEMOIRE NON ECRITE »).
- Après le premier échec, cinq lignes grises une seule fois : registres de
  contrôle, compteurs de trames (registre et mémoire), descripteur de point
  d'accès, codes des trois transferts, intervalle de trame.
- Quinze secondes plus tard, lecture du registre de commande PCI du
  contrôleur ; si l'accès mémoire y est désactivé, il est activé et
  l'identification recommence. C'est le seul cas où ce registre est écrit.
- Les registres de cadence sont réécrits après le passage à l'état
  opérationnel, comme le fait libxenon.
- **76 tests réussis, aucun ignoré**, dont un contrôleur simulé privé d'accès
  mémoire : détection, diagnostic, réparation, puis manette reconnue.

L'adresse de l'espace de configuration PCI (`0xd0120000`, `0xd0128000`) vient
des écritures de pré-initialisation de libxenon ; elle n'a jamais été lue par
ce noyau. Une faute à cet instant afficherait l'écran d'exception, d'où le
délai de quinze secondes pour lire d'abord le diagnostic.

## Jalon M5 (identification, manette) : validé sur PC uniquement

**Aucun essai sur console n'a encore été rapporté pour M5.**

- Compilation et contrôle ELF réussis pour les deux fichiers ; empreintes dans
  `build/build-report.json` et `SHA256SUMS.txt`.
- **73 tests réussis, aucun ignoré** : 16 ELF, 3 mémoire, 6 compteur, 7 vidéo,
  15 console et 26 USB. Les tests USB exécutent le vrai code C contre des
  contrôleurs OHCI/EHCI et des appareils simulés en Python
  (`tests/usb_sim.py`) : le simulateur parcourt réellement les listes de
  transfert écrites par le noyau dans sa mémoire.
- Cas couverts : identification d'une clé (requêtes exactes et leur ordre),
  adresses distinctes par appareil, débranchement et rebranchement rapide,
  appareil muet, requête refusée, absence de réponse (délai borné), port qui
  ne se remet pas à zéro ; manette filaire et récepteur sans fil (attachement,
  40 rapports consécutifs, paquets inconnus ignorés, liaison radio), une seule
  manette suivie, erreurs de transfert limitées puis reprise, débranchement ;
  décodage de chaque bouton ; lignes d'écran. Chaque test vérifie en outre que
  toute adresse mémoire donnée à un contrôleur est dans la zone réservée.

Non couvert par les tests PC : le matériel réel. En particulier la cohérence
entre le cache du processeur et la mémoire lue par les contrôleurs
(`dcbf`), les délais réels des appareils, et le format exact des paquets du
récepteur sans fil, repris de libxenon sans pouvoir être observé ici.

## Essai M4 rapporté, avec photo

Le 29 novembre 2026, l'utilisateur a fourni une photo de l'écran M4 :

- lecture des registres : OHCI0 `CTL 00000000 RH 00001204` (4 ports),
  OHCI1 `RH 00001205` (5 ports), tous les ports OHCI à `00000100` ;
  EHCI0 et EHCI1 `CMD 00000000 STS 00001008 CFG 1` ; EHCI1 ports 2 et 3 à
  `00001005`, port 4 à `00003002` ;
- les deux EHCI remis à zéro, OHCI0 et OHCI1 démarrés (lignes vertes) ;
- trois appareils pleine vitesse : USB1 ports 2, 3 et 4 ;
- compteur à 25 secondes, `MSR 00001000`, `PIR 0`, texte net et non rogné.

Sont ainsi confirmés sur cette Trinity : l'accès aux registres depuis le C
(passage en mode 64 bits), les adresses et l'ordre des octets des quatre
contrôleurs, leur remise à zéro et leur démarrage, l'avance des trames, et la
détection des ports. C'est aussi la première photo de l'écran XenonOS.
La nature des trois appareils n'était pas encore connue (M5 l'affiche).

## Jalon M4 (détection USB) : tests PC

- Compilation et contrôle ELF réussis pour les deux fichiers ; empreintes dans
  `build/build-report.json` et `SHA256SUMS.txt`.
- **56 tests réussis, aucun ignoré** : les 47 précédents et 9 tests USB.
  Ces derniers exécutent le vrai code C contre des contrôleurs simulés en
  Python : lecture seule sans aucune écriture, contrôleurs absents ou de
  révision inconnue jamais écrits, séquence de démarrage (délai entre remise
  à zéro et état opérationnel, listes et interruptions jamais activées,
  adresses écrites limitées aux registres prévus), remises à zéro bloquées,
  compteur de trames figé, branchement et débranchement signalés une fois.
- Le code machine des deux accesseurs de registres a été relu instruction par
  instruction (passage en 64 bits, accès inversé, retour).

Non couvert par les tests PC : tout le comportement réel — passage en mode
64 bits depuis le C, adresses et ordre des octets des registres, réaction des
contrôleurs, nombre de ports. Le simulateur est écrit d'après les
spécifications, pas d'après la console.

## Essai M3 rapporté

Le 29 novembre 2026, après copie de l'ELF M3 sur la clé (empreinte vérifiée
`ed379afe…ed4515`), l'utilisateur a répondu « texte et compteur OK ». La
console texte, l'installation des vecteurs (le noyau continue ensuite de
tourner) et le compteur sont donc confirmés par son témoignage. Le rapport
d'exception lui-même n'a pas été déclenché sur la console : la variante
d'essai de faute n'a pas été essayée. Pas de photo.

## Jalon M3 (console texte, exceptions) : tests PC

- Compilation et contrôle ELF réussis pour `xenon.elf` et pour la variante
  `xenon-crashtest.elf` ; empreintes dans `build/build-report.json` et
  `SHA256SUMS.txt`.
- **47 tests réussis, aucun ignoré** : 16 ELF, 3 mémoire, 6 logique du
  compteur, 7 vidéo (validation des modes, disposition des pixels) et
  15 console/écrans. Ces derniers exécutent le vrai code C sur Windows x64 :
  géométrie et marges dans six modes, défilement comparé pixel à pixel à une
  console neuve, retour à la ligne, nombres, ligne d'état, écran de démarrage,
  rapport d'exception, refus des tampons trop courts, sentinelles intactes.
- Le contrôle ELF vérifie désormais le modèle de vecteur (ses trois
  instructions et la cible de son saut absolu), la présence de l'entrée
  d'exception, et que la pile et la zone de rapport sont dans la BSS.
- Deux aperçus PC contrôlés visuellement : écran de démarrage et rapport
  d'exception (avec des valeurs de registres inventées pour la mise en page).

Non couvert par les tests PC : l'installation des vecteurs en RAM basse,
l'entrée réelle en exception, le changement de mode et de pile, la
publication du cache d'instructions. La variante d'essai de faute existe pour
observer cela sur la console.

Les écrans M1 et M2 décrits ci-dessous ont été remplacés par la console
texte ; leurs résultats restent valables pour le démarrage, la vidéo et la
base de temps, dont le code n'a pas changé.

## Jalon M2 (compteur) : validé sur PC, puis confirmé sur Trinity

Le compteur de secondes a été ajouté après l'essai M1 décrit plus bas.
Le 29 novembre 2026, après la copie sur la clé, l'utilisateur a répondu
« Oui, il avance » à la question « Le compteur avance-t-il sur la console ? ».
L'exécution continue du noyau et la lecture de la base de temps sur le
thread principal sont donc confirmées par son témoignage. Non rapportés :
photo de l'écran, comparaison du rythme avec une montre, durée d'observation,
couleur de la ligne (blanche attendue ; orange « BOUCLES » en cas de repli).

- Compilation et contrôle ELF réussis ; **41 tests réussis, aucun ignoré** :
  16 ELF, 3 mémoire, 16 vidéo (dont 5 pour la ligne du compteur) et 6 pour la
  logique du compteur, exécutée sur Windows x64 avec une base de temps simulée.
- SHA-256 de `build/xenon.elf` (75296 octets) :
  `34dd11f084540b47b4cc1f26390f5f574d6bfcaec2bad646c75cdd2d896e4416`.
- À la demande de l'utilisateur, ce fichier a été copié à la racine de sa clé
  USB (FAT32) à la place de l'ELF M1. Avant remplacement, l'ELF présent sur la
  clé avait bien l'empreinte M1 `f5147b00…316b52` : le fichier essayé pour M1
  était donc le fichier livré. Après copie, l'empreinte sur la clé est
  identique à celle ci-dessus. Aucun autre fichier de la clé n'a été modifié.
- L'aperçu `build/apercu-simule.png` montre « SECONDES 00042 » : rendu PC.

Ce que les tests PC ne couvraient pas avant cet essai : la lecture de la base de
temps (`mfspr 268`, codage produit par Clang pour `mftb`), sa fréquence
réelle (49 875 000 Hz d'après libxenon) et le rafraîchissement de la ligne.
Si cette instruction n'était pas acceptée, l'écran M1 resterait affiché sans
la ligne du compteur.

# Validation de l'affichage M1

## Premier essai matériel rapporté

Le 29 novembre 2026, après avoir confirmé la mise à jour vers 17559,
l'utilisateur a fourni une photo montrant XeLL lancé et identifiant la
console comme Trinity. Après les instructions de copie de `xenon.elf` et de
relancement de XeLL, il a répondu : « oui ca fonctuionne j'ai le message ».

Le premier affichage XenonOS sur cette Trinity est donc confirmé par son
témoignage. L'agent n'a pas accès à la console. Aucune photo du message
XenonOS, transcription du résultat mémoire, résolution vidéo ou vérification
de l'empreinte du fichier effectivement copié n'a été fournie. Les clés et
identifiants présents sur la photo XeLL ne sont pas transcrits dans le projet.

## Résultat obtenu sur PC avant cet essai

Compilation réelle réussie sur ce PC Windows x64 avec Clang/LLD 19.1.7
fourni par Zig 0.14.1. Aucun SDK console, système Linux invité ou runtime
C externe n'est utilisé. Le noyau PowerPC a été lié et contrôlé, pas exécuté
sur une Xbox 360 par les outils de validation PC.

SHA-256 de `build/xenon.elf` :
`f5147b005eefc921bc548cfa9303abd5d3d18a5a4ad9e3e95ad9e49bfc316b52`.

Le rapport `build/build-report.json` permet de rapprocher ce résultat des
sources exactes. Il enregistre explicitement `hardware_tested: false` : ce
rapport automatisé antérieur à l'essai reste inchangé ; le témoignage matériel
est consigné séparément ci-dessus.
Le script de préparation avait été validé au jalon M0 avec l'archive officielle
vérifiée. La même chaîne sert à M1. Le journal courant des tests se trouve dans
`build/test-results.txt`.

## Tests réalisés

**30 tests réussis, aucun ignoré**, avec la commande documentée dans le README.

| Groupe | Nombre | Ce qui a effectivement été vérifié |
| --- | --- | --- |
| ELF et modèle de chargement | 16 | Format valide ; rejet des classes, endianness, architecture, entrée, tailles, permissions, alignements et segments invalides ; protection des réserves de démarrage ; modèle de copie/initialisation en RAM |
| C natif Windows x64 | 3 | Autotest compilé, limites de remplissage, copie et checksum avec données déterministes et sentinelles ; tailles de 0 à 4096 octets |
| Vidéo C native Windows x64 | 11 | Paramètres refusés, tailles et adresses bornées, permutation des blocs, pixels et sentinelles, buffer trop court, pointeurs nuls et résultat d'échec en rouge |

La validation ELF obligatoire vérifie aussi les symboles, la pile, les bornes
de BSS et l'absence de symboles externes ou de relocations restantes. Le script
de liaison rejette les petites zones de données/GOT/TOC incompatibles avec
l'initialisation minimale de r2/r13. La capture vidéo est vérifiée dans un
segment de données initialisées hors BSS, pour qu'elle survive au démarrage C.

Les sorties assembleur du compilateur ont été relues. Les primitives mémoire
utilisent explicitement des octets et ne sont pas intégrées aux appels : cela
évite les écritures non alignées produites par certaines optimisations et
préserve un autotest réellement exécuté. La pile des fonctions C observées
reste largement sous les 16 Kio réservés.

Le même code C a produit une image 1280×720 sur PC. La disposition des pixels
a été décodée par une formulation indépendante des positions de bits, puis
le PNG a été contrôlé visuellement : message centré, lisible, couleurs attendues.
Ce test ne simule pas les registres GPU ni le vidage des caches PowerPC.

## Limites des tests PC et du premier essai

- Aucun essai matériel Corona ou Fat, ni campagne de redémarrages sur Trinity.
- Aucun traçage matériel de `rfid`, du changement MSR, des caches, de HRMOR
  ou des six threads ; le succès d'affichage ne les valide pas exhaustivement.
- La chaîne de démarrage fonctionne selon l'utilisateur ; versions binaires
  exactes et contenu de sa clé non inspectés directement par l'agent.
- Aucune lecture externe de la boîte RAM ni confirmation du texte de l'autotest
  mémoire. Le PNG livré reste un rendu PC, pas une capture matérielle.
- Aucune certification d'absence d'écriture persistante dans les logiciels
  tiers chargés avant XenonOS.

L'affichage M1 est confirmé sur une Trinity par l'utilisateur. Cela ne constitue
pas une validation des autres modes vidéo, consoles ou futures fonctions.
