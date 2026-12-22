# Le lecteur de disque (M32)

Depuis M32 le noyau sait lire un CD ou un DVD **de données** placé dans le
lecteur de la console, et l'explorateur de fichiers sait le parcourir.

Lecture seule, par nature et par construction : un disque gravé ne peut pas
être modifié depuis ce lecteur, et le noyau ne contient aucune commande qui
écrive, règle ou reconfigure le lecteur.

## Base vérifiée dans les sources

libxenon (`drivers/diskio/ata.c`, `ata.h`), même version que dans
[BOOT.md](BOOT.md) ; lu, pas lié.

- Le lecteur est un appareil ATAPI ordinaire, derrière un contrôleur à
  l'adresse `0xea001200`. Ses registres font un octet ; le registre de
  données se lit quatre octets à la fois, dans l'ordre où ils viennent du
  disque.
- On lui parle par « paquets » de 12 octets, les mêmes commandes que pour
  une clé USB. Lire un secteur de 2 048 octets est la commande `READ`.
- XeLL prépare ce contrôleur avant de lancer le noyau. XenonOS le prend tel
  quel, sans refaire la remise à zéro que fait XeLL.

Le format des disques de données, ISO 9660, est une norme publique
(ECMA-119), avec son extension Joliet pour les noms longs. Depuis V1.7.0
(M136), aussi UDF (ECMA-167 et OSTA UDF 1.02 à 2.60), voir plus bas.

## Ce que fait le noyau

`kernel/dvd.c`, le lecteur :

- pour les disques de données, trois paquets : `INQUIRY` (12, « qui
  es-tu ? »), `REQUEST SENSE` (03, « pourquoi as-tu refusé ? ») et `READ`
  (28) ; deux de plus pour les CD audio, voir plus bas ;
- la question « qui es-tu ? » porte en dernier octet la valeur `0xC0`,
  comme dans libxenon : observé sur une Trinity, le lecteur la refuse sans
  cela. Sa réponse ne sert qu'au journal : un lecteur qui refuse de se
  nommer est quand même utilisé pour lire ;
- un secteur par lecture jusqu'à M97 ; **depuis M98, jusqu'à seize
  secteurs (32 Ko) par commande de lecture** pour les fichiers (voir plus
  bas) ;
- un disque qu'on vient de fermer met quelques secondes à tourner : le
  lecteur répond « pas encore prêt », et la lecture est redemandée toutes
  les demi-secondes, vingt fois au plus ;
- **toutes les attentes sont bornées** : un lecteur muet fait perdre trois
  secondes, pas la console.

`kernel/iso.c`, le disque :

- cherche le descripteur du disque à partir du secteur 16 ; préfère les
  noms longs (Joliet) quand le disque en a ;
- liste un dossier, lit un fichier ;
- **se méfie de tout ce qui vient du disque** : chaque longueur est
  comparée au secteur qui la contient et à la taille du disque avant de
  servir. Un disque abîmé donne un message, pas une lecture au hasard.

Le disque est présenté au reste du noyau comme la clé USB l'est : les
mêmes deux appels listent et lisent. L'explorateur, l'afficheur de texte,
la visionneuse d'images et le lancement de programmes marchent donc sur un
disque sans avoir été réécrits.

## Dans le menu

Nouvelle ligne « FICHIERS DU DISQUE », sous « FICHIERS DE LA CLE USB ».
C'est le même explorateur, sur l'autre support. À l'ouverture, l'écran
peut rester figé une dizaine de secondes pendant que le disque se lance.

| Message | Sens |
| --- | --- |
| LE LECTEUR DE DISQUE NE REPOND PAS | rien ne répond à l'adresse du lecteur |
| PAS DE DISQUE LISIBLE DANS LE LECTEUR | tiroir vide, ou disque qui ne se lance pas |
| LE LECTEUR A REFUSE LA LECTURE DE CE DISQUE | le lecteur a répondu non (voir plus bas) |
| CE N'EST PAS UN DISQUE DE DONNEES (ISO 9660) | disque audio, vidéo protégée, ou autre format |
| LE CONTENU DU DISQUE EST INCOHERENT OU NON GERE | disque abîmé, ou secteurs d'une autre taille que 2 048 octets |

Un programme lancé depuis un disque n'a pas de sauvegarde : on ne peut rien
y écrire, et le noyau ne va pas chercher un fichier de sauvegarde sur la
clé à sa place.

Le journal reçoit à chaque ouverture ce que le lecteur a répondu (son nom,
ses registres, la raison d'un refus, le nombre de secteurs lus), jamais le
nom des fichiers du disque.

## Les CD audio (M36)

Un CD audio n'a pas de fichiers : il a des pistes. L'explorateur le montre
comme un dossier, une ligne par piste avec sa durée :

```text
CD AUDIO

DOSSIER : RACINE DU DISQUE
> Piste 01.cda                                      3:42
  Piste 02.cda                                      4:05

A : ECOUTER     B : RETOUR
```

A lance la lecture. L'écran affiche la piste et le temps ; gauche et
droite changent de piste, B arrête. À la fin d'une piste, la suivante
s'enchaîne.

Comment c'est fait :

- deux commandes de plus pour le lecteur, toutes deux de lecture :
  `READ TOC` (43), la liste des pistes, et `READ CD` (BE), un secteur de
  son. Le lecteur ne reçoit donc que cinq commandes en tout : 03, 12, 28,
  43, BE ;
- un secteur de CD audio contient 588 instants de son stéréo, soit un
  soixante-quinzième de seconde ;
- **le CD est enregistré à 44 100 instants par seconde, la console en joue
  48 000.** `kernel/cdaudio.c` fait la conversion : pour 160 instants
  joués, 147 sont lus, et chaque instant joué est placé sur la droite qui
  relie les deux instants lus qui l'encadrent. C'est la méthode la plus
  simple ; elle adoucit très légèrement les aigus ;
- le son converti est rangé dans la file du contrôleur audio, un tiers de
  seconde d'avance. Entre deux secteurs le noyau continue de vivre :
  manette, horloge, réseau.

Le journal donne à la fin le nombre de secteurs lus et le nombre de
« retards » (fois où la file s'est trouvée vide, ce qui s'entend comme un
accroc).

Un disque qui mêle données et son est traité comme un disque de données.
Les pistes de données d'un CD audio sont laissées de côté.

Depuis M37 le lecteur a ses commandes :

![Le lecteur de CD, tel que l'interface le dessine depuis V1.0.0 (simulation sur PC)](images/interface-cd.png)

| Bouton | Effet |
| --- | --- |
| A | pause, puis reprise |
| gauche, droite | piste précédente, suivante |
| LB, RB | dix secondes en arrière, en avant (sans sortir de la piste) |
| haut, bas | volume, de 0 à 10 ; il est gardé d'une piste à l'autre |
| B | arrêter |

La barre montre où en est la piste. La pause n'est pas immédiate : le
tiers de seconde déjà mis en file se joue encore. Le volume est appliqué
par le noyau au son avant de le mettre en file ; à 10 le son est celui du
disque.

## Plusieurs secteurs par commande, et la mesure (M98)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, annonce M98 », puis
« Oui, écris M98 »), première étape du plan du lecteur.

libxenon (`drivers/diskio/ata.c`, `xenon_atapi_read_sectors`) lit
plusieurs secteurs par une seule commande `READ` (28) : la même commande,
avec un nombre plus grand qu'un. Il a deux façons de recevoir les données :
par défaut le contrôleur les copie lui-même en mémoire (DMA) ; sinon elles
passent par le registre de données, secteur après secteur. XenonOS prend
**la seconde**, qui utilise **les mêmes registres et les mêmes valeurs**
qu'avant M98 ; le DMA demanderait de nouvelles écritures dans le
contrôleur, et n'est pas fait.

- `xo_dvd_read_many` : de 1 à 16 secteurs par commande (au-delà, ou zéro :
  rien n'est envoyé). Chaque secteur est attendu (le lecteur n'est plus
  occupé, il offre la donnée) ; s'il signale une erreur entre deux
  secteurs, elle est vue aussitôt, sans attendre la fin du délai ; les
  mêmes nouvelles demandes qu'avant quand le disque n'est pas prêt.
- La lecture d'un fichier (`kernel/iso.c`) prend ses secteurs entiers par
  paquets de seize au plus, directement dans la mémoire de destination ;
  le début et la fin d'un morceau qui ne sont pas des secteurs entiers
  passent comme avant, un secteur à la fois. Les listes de dossiers ne
  changent pas.
- **X : MESURER LA LECTURE**, sur la page « FICHIERS DU DISQUE », le
  curseur sur un fichier (pas un dossier, pas un fichier vide, pas un CD
  audio) : le fichier est lu deux fois depuis son début, 8 Mo au plus,
  d'abord un secteur par commande, puis seize ; l'écran donne les deux
  vitesses en Ko/s. B arrête. Rien n'est écrit ni gardé ; la donnée lue va
  dans un tampon jeté, celui de la copie (les deux ne tournent jamais
  ensemble).
- Le journal : « LECTEUR : COMMANDES DE LECTURE n » à l'ouverture du
  disque, et pour chaque passe de la mesure « LECTEUR : MESURE A 1
  SECTEUR, n KO EN m MS, c COMMANDES » ; jamais le nom d'un fichier.

Toujours cinq commandes, toutes de lecture : 03, 12, 28, 43, BE.

**Essayé le 4 décembre 2026 avec un CD de données** : les fichiers s'ouvrent
(les paquets de seize secteurs marchent sur le vrai lecteur), mais **la
mesure donne la même vitesse dans les deux passes**. Le nombre de commandes
n'est donc pas ce qui limite. Mesure refaite câble branché : **460 Ko/s à
un secteur par commande, 464 Ko/s à seize**, environ 4,3 ms par secteur dans
les deux cas : c'est le rythme du lecteur sur ce disque (régler sa vitesse
serait changer un réglage, ce qui est exclu). Détail dans
[VALIDATION.md](VALIDATION.md).

`tests/test_disc.py` : seize secteurs par commande, la commande telle que
libxenon l'envoie, zéro ou dix-sept refusés sans rien envoyer, un lecteur
qui s'arrête entre deux secteurs, une erreur au milieu (vue en moins de
100 ms), un disque qui tarde, une lecture au-delà de la fin du disque ; un
fichier lu par paquets, jamais au-delà de ce qui est demandé ; la mesure
de bout en bout (les deux passes, l'écran, B, les refus). **Huit défauts
volontaires** sur `kernel/dvd.c` compilé seul, chacun vu par l'essai
prévu.

## La vitesse du lecteur (M99)

Décidé par l'utilisateur le 4 décembre 2026 : après la mesure de M98
(460 Ko/s quel que soit le nombre de secteurs par commande), il a levé
l'interdiction de changer la vitesse de lecture du lecteur (« tu peux
lever ce blocage »), puis « Oui, écris M99 ».

- **Une seule commande nouvelle, SET CD SPEED (BB)** : vitesse de lecture
  « la plus haute que le lecteur permet » (0xFFFF), vitesse d'écriture
  laissée à 0xFFFF comme la norme le demande à un lecteur qui n'écrit pas,
  aucune donnée échangée. Elle vient de la norme publique des lecteurs
  (MMC) : ni libxenon ni XeLL ne l'envoient. Le lecteur l'oublie à l'arrêt
  de la console ; rien n'est gardé dans sa mémoire.
- **Envoyée seulement par la mesure (X), entre ses deux passes**, et
  seulement sur un disque de données (jamais un CD audio, jamais la clé).
  La passe 1 se fait à la vitesse choisie par le lecteur, la passe 2 après
  la demande ; toutes deux à seize secteurs par commande. Si le lecteur
  refuse la commande, l'écran le dit et la passe 2 se fait à sa vitesse.
- **Les attentes sont comptées** : combien de fois le noyau attend le
  lecteur, combien de fois il relit son état, combien de pauses d'une
  milliseconde il fait. Le journal les donne pour chaque passe ; l'écran
  donne les pauses. Beaucoup de pauses : c'est le lecteur qui fait
  attendre, et la vitesse doit aider ; presque aucune : c'est la lecture
  des données mot à mot qui limite, et seule la copie directe en mémoire
  (DMA) de libxenon aiderait, étape à part avec l'accord de l'utilisateur.
- Les essais à distance n'appuient jamais sur X dans la page du disque :
  envoyer la vitesse reste le geste de l'utilisateur.

Toujours interdits : la clé du lecteur, tout autre réglage, son
micrologiciel, les disques de jeux.

**Essayé le 4 décembre 2026 avec un CD de données** : le lecteur de la
console (PLDS DG-16D4S) **refuse la commande** (« requête illégale »,
raison 81 propre au fabricant) ; les deux passes sont identiques (464 Ko/s).
Les compteurs montrent que **les trois quarts du temps passent à attendre
le lecteur** (environ 51 ms avant chaque paquet de seize secteurs), le
quart restant à lire les mots un à un. La commande reste dans la mesure :
refusée, elle ne change rien. Détail dans [VALIDATION.md](VALIDATION.md).

`tests/test_disc.py` : le lecteur simulé accepte ou refuse la commande et
lit plus vite après l'avoir acceptée (supposé d'après la norme, jamais vu
sur la console) ; la commande envoyée une fois, entre les deux passes,
jamais à l'ouverture d'un disque, ni sur un CD audio, ni sur la clé ; les
attentes comptées ; l'écran dans les deux cas. **Quatre défauts
volontaires de plus** sur `kernel/dvd.c` (douze en tout), chacun vu.

## La console vivante, B, et le disque changé (M100)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, annonce M100 », puis
« Oui, écris M100 »). Aucune commande nouvelle au lecteur, aucune écriture.

- **La console vit pendant que le lecteur la fait attendre.** Pendant les
  demi-secondes d'un disque qui démarre, et dans les longues attentes d'une
  lecture (environ 51 ms avant chaque paquet de seize secteurs, mesurés avec
  M99), le pilote rend la main au noyau toutes les 20 ms environ
  (`xo_dvd_on_idle`) : l'heure, le réseau, le journal, la manette et
  l'écran continuent. Le menu ne prend aucun bouton pendant ce temps, pour
  qu'aucune autre action ne parte au milieu ; jamais quand un programme est
  ouvert.
- **B arrête une longue lecture** : tout de suite pendant qu'un disque
  démarre (entre deux commandes), sinon dès la fin de la commande en cours,
  quelques dizaines de millisecondes plus tard. Une commande n'est jamais
  laissée à moitié : le lecteur garderait ses données en attente et ne
  prendrait pas la suivante. L'écran dit « LECTURE DU DISQUE ARRETEE (B) »
  ou « LECTURE ARRETEE (B). ».
- **Un disque changé est vu tout seul**, par deux signes que le noyau
  reçoit déjà :
  - **les messages du tiroir** du gestionnaire d'alimentation (`60` à `65`,
    lus seulement, jamais commandés) : la page du disque affiche « LE
    TIROIR A BOUGE. », puis, trois secondes après le dernier mouvement,
    relit le disque depuis sa racine ;
  - **la réponse « le disque a changé »** du lecteur (clé 6), au milieu
    d'une lecture : la lecture est refusée et le disque relu depuis sa
    racine. Un fichier ouvert de l'ancien disque n'est jamais lu sur le
    nouveau : l'écran dit « LE DISQUE A CHANGE : B, PUIS IL EST RELU ».
- **Un défaut ancien corrigé** : pendant une copie de la clé vers le disque
  dur (et pendant la mesure), un appui sur A arrivait au menu, qui croyait
  qu'on redemandait la copie ; à la fin, l'écran « COPIE FAITE » était
  remplacé par « CE FICHIER NE SE COPIE PAS ». La copie elle-même n'était
  pas touchée. Désormais seul B est lu pendant une opération longue.

**Essayé le 4 décembre 2026 par l'utilisateur, réussi** : tiroir ouvert
puis fermé avec un CD, « LE TIROIR A BOUGE. » puis la liste toute seule ;
B arrête la lecture d'une grande image et la mesure ; A pendant une copie
n'arrive plus au menu.

`tests/test_disc.py` : un disque qui met trois secondes à démarrer (le
noyau appelé environ toutes les 20 ms), B pendant un démarrage et pendant
une longue attente, la page du disque après B puis A, un disque changé sous
les lectures, le tiroir qui bouge (la page, l'attente de trois secondes, le
fichier de l'ancien disque refusé), les autres pages laissées tranquilles ;
qui prend les boutons pendant une opération longue. **Cinq défauts
volontaires de plus** sur `kernel/dvd.c` (dix-sept en tout), chacun vu.
Le lecteur simulé suppose le comportement de la norme pour un disque
changé ; les codes du tiroir ont été vus sur la console (30 novembre et
4 décembre 2026).

## Copier depuis le disque vers le disque dur (M105)

Choisi par l'utilisateur le 4 décembre 2026 (« on attaque ça », puis « Oui,
écris M105 »), points 1 et 2 de [A-FAIRE.md](A-FAIRE.md).

- **Une piste d'un CD audio en WAV.** Sur la page « CD AUDIO », **Y** sur
  « Piste 03.cda » demande de la copier en **« Piste 03.wav »** dans
  `XENONOS/MUSIQUE` (ou un autre dossier, avec X) : un vrai fichier WAV,
  44,1 kHz, 16 bits, stéréo, le son tel que le disque le porte, sans
  aucune perte ni conversion (l'ordre des octets du CD est celui du WAV),
  derrière un en-tête de 44 octets. Il se rejoue ensuite depuis le disque
  dur comme tout WAV.
- **Un fichier d'un CD de données** : **Y** sur un fichier de « FICHIERS DU
  DISQUE » le copie comme un fichier de la clé (dossier de son genre, ou un
  autre avec X ; jamais un dossier ni un `.SAV`).
- **Pour copier vite**, le son est lu jusqu'à **seize secteurs par commande
  READ CD** (`xo_dvd_read_audio_many`), le même paquet qu'avant avec un
  nombre plus grand, comme M98 l'a fait pour les données ; les octets sont
  pris dans les blocs que le lecteur offre, chacun de la longueur qu'il
  annonce (un bloc impossible est pris quand même puis rejeté, le lecteur
  n'étant jamais laissé avec des données en attente). Si le lecteur refuse
  plusieurs secteurs à la fois, la copie continue **un secteur à la fois**,
  et le journal le dit. Aucune autre commande n'est envoyée au lecteur.
- **Le même écrivain** que pour la clé (`copy_core` dans `kernel/disk.c`) :
  la porte du disque dur ouverte autour de la seule copie, chaque secteur
  relu, rien ailleurs que dans `XENONOS`. **B** arrête et tout est rendu,
  même pendant que le lecteur fait attendre ; un disque changé pendant la
  copie, ou une erreur de lecture, rendent tout aussi. La liste des
  dossiers (X) est lue du disque dur à part, sans démonter le disque.
- Le journal dit la source (« COPIE D'UNE PISTE DU CD, EN WAV »), la taille,
  la vitesse et combien de secteurs de son chaque commande a portés ; jamais
  un nom de fichier. Les essais à distance n'appuient jamais sur Y sur la
  page « CD AUDIO ».

`tests/test_disc_copy.py` : la copie d'une piste octet par octet (l'en-tête
WAV écrit à part d'après la norme, le son), **chaque secteur lu une seule
fois**, des blocs qui coupent les secteurs, des blocs non annoncés, un bloc
impossible, un lecteur qui ne donne qu'un secteur à la fois, B, une erreur
de lecture, un disque changé, une piste de données refusée, un fichier de CD
de données copié dans un dossier choisi avec X, B pendant une attente du
lecteur ; **douze défauts volontaires** sur `kernel/dvd.c`, `kernel/disk.c`
et `kernel/files.c`, chacun vu (une nouvelle fabrique, `load_variant`, ne
recompile que le fichier touché). Le lecteur simulé suppose la norme pour
plusieurs secteurs de son par commande. **Essayé le 4 décembre 2026 par
l'utilisateur, réussi au second essai** : le lecteur accepte seize
secteurs de son par READ CD ; une piste de 60 Mo copiée en 81 s (environ
740 Ko/s), rejouée propre depuis le disque dur. Au premier essai, la page
ouverte tiroir vide puis le CD mis, la copie a été refusée sans rien écrire
(un défaut de M100 : voir M106).

## Le tiroir bougé pendant qu'aucun disque n'est lu (M106)

Vu sur la console avec M105 : la page « FICHIERS DU DISQUE » ouverte tiroir
vide, puis un CD mis, la page relisait bien le disque toute seule, mais la
copie d'une piste était ensuite refusée sans rien écrire. Le mouvement du
tiroir laissait la note « le disque a peut-être changé » (M100), que la
relecture n'effaçait que si un disque avait déjà été lu. Depuis M106
(« Oui, écris M106 »), toute lecture d'un disque depuis sa racine efface
cette note ; et si un disque a vraiment changé avant une copie, l'écran le
dit (« LE DISQUE A CHANGE ») au lieu de « CE FICHIER NE SE COPIE PAS ».
`tests/test_disc_copy.py` rejoue le cas de l'utilisateur (page ouverte
tiroir vide, CD mis, copie) et un disque changé juste avant la copie ; deux
défauts volontaires de plus, chacun vu. **Essayé le 4 décembre 2026 par
l'utilisateur, réussi** : page ouverte tiroir vide, CD mis, une piste de
49 Mo copiée en 78 s ; B au milieu d'une seconde copie, rien n'est resté.

## Les DVD vidéo (V1.40.0)

Un DVD vidéo non protégé se lit depuis son dossier `VIDEO_TS`, montré comme
« DVD vidéo » : voir [LECTEUR-VIDEO.md](LECTEUR-VIDEO.md). Le lecteur reçoit
les mêmes commandes de lecture qu'avant, rien de plus ; un DVD protégé (CSS)
est reconnu à ses paquets chiffrés, ou à son début illisible, et refusé
avec un message.

## Ce qui est exclu, et pourquoi

- **Les disques de jeux Xbox et Xbox 360.** Le lecteur ne les ouvre
  qu'après un échange fondé sur une clé secrète propre à chaque console.
  Les règles du projet interdisent de manipuler ce secret.
- **La commande qui écrit une clé dans le lecteur.** Elle existe dans
  libxenon ; c'est une modification durable d'un appareil. Le noyau ne la
  contient pas. (La vitesse de lecture, elle, est permise depuis M99 par
  l'utilisateur : voir plus haut.)
- **L'ouverture du tiroir par le noyau.** Le bouton du lecteur suffit, et
  cela évite une commande de plus.
- **Le disque dur interne** a son propre pilote, en lecture seule, depuis
  M36 : voir [DISQUE-DUR.md](DISQUE-DUR.md). Le pilote du lecteur de
  disque, lui, ne touche jamais au contrôleur du disque dur, et les tests
  le vérifient à chaque essai.

## Limites

- Disques de données seulement. Jusqu'à V1.6.0, les DVD au seul format
  UDF (certains disques gravés « comme une clé USB ») n'étaient pas lus ;
  depuis V1.7.0, voir « Les disques UDF ».
- Sans Joliet, les noms sont ceux du disque, en majuscules, aussi longs
  qu'il les porte (31 caractères en ISO 9660 niveau 2 ; huit lettres et
  trois d'extension au niveau 1). Jusqu'à V1.6.0 le journal disait
  « NOMS COURTS » pour « sans Joliet » : il dit désormais « SANS JOLIET ».
- Disques UDF : un fichier de 4 Go ou plus apparaît vide et n'est jamais
  lu ; 64 morceaux au plus par fichier.
- Disques de Mac (V1.13.0) : de même ; seule la partie « données » des
  fichiers ; les liens durs de HFS Plus apparaissent vides ; des nœuds de
  catalogue de 8 Ko au plus (Apple en fait de 4 ou 8 Ko).
- Le tiroir ne s'ouvre qu'au bouton de la console : le lecteur de cette
  console refuse START STOP UNIT (V1.8.0) et la seule autre voie connue,
  un message du contrôleur que seul le wiki Free60 cite, n'a pas été
  retenue par l'utilisateur (6 décembre 2026).
- Les fichiers découpés en plusieurs morceaux (plus de 4 Go) sont ignorés.
- Jusqu'à M97, un secteur par commande : la lecture était lente. Depuis
  M98, seize secteurs par commande pour les fichiers (la vitesse mesurée
  sur la console est dans [VALIDATION.md](VALIDATION.md)).
- Jusqu'à M99 le noyau était figé pendant une lecture, et pour changer de
  disque il fallait revenir au menu et rouvrir « FICHIERS DU DISQUE ».
  Depuis M100, voir plus haut.

## Ce qui n'est pas encore su

Observé sur une Xbox 360 S « Trinity » le 30 novembre 2026 (lecteur PLDS
DG-16D4S) : le lecteur se nomme, annonce un tiroir vide, refuse un CD audio
(« mode illégal pour cette piste »), et **lit un CD de données ordinaire
sans aucun échange de clé** ; l'explorateur en a listé le contenu, noms
longs compris. Détail dans [VALIDATION.md](VALIDATION.md).

Ce qui suit était écrit avant cet essai et n'est plus une inconnue, sauf
pour les DVD de données, non essayés :

- si le lecteur d'une Xbox 360 S répond bien à ces commandes sans échange
  de clé préalable, même pour un disque de données ordinaire ;
- si le contrôleur laissé par XeLL est utilisable tel quel.

Si le lecteur refuse, le journal dira avec quelle raison, et la suite se
décidera là-dessus.

## Tests

`tests/test_disc.py` (51 tests depuis M100), avec `tests/dvd_sim.py` : un fabricant
d'images de disque écrit à part du noyau, et un lecteur simulé.

- lecture : noms courts et longs, dossiers imbriqués, fichiers lus en
  entier et par morceaux à cheval sur les secteurs, pagination ;
- disques abîmés : descripteur faux, dossier trop court, fichier annoncé
  hors du disque, taille de secteur non gérée : refus, jamais de lecture
  hors du disque ;
- lecteur : absent, tiroir vide, disque qui tarde, lecteur bloqué (abandon
  borné), secteur hors du disque ;
- sûreté, vérifiée après chaque test : seuls les trois paquets de lecture
  sont partis, et aucun accès n'a visé le contrôleur du disque dur.

## Les disques UDF (M136, V1.7.0)

Demandé par l'utilisateur le 5 décembre 2026, après un DVD de données que
XenonOS ne lisait pas (« DISQUE : NON LU, CODE 302 » : pas de volume
ISO 9660). `kernel/udf.c`, écrit d'après les normes publiques ; ce que le
pilote UDF de Linux vérifie y est vérifié aussi.

- **Essayé seulement quand le disque n'a pas de volume ISO 9660.** Un
  disque des deux formats (le cas le plus courant) reste lu comme avant.
- **Rien de nouveau pour le lecteur** : la commande `READ`, et la liste
  des pistes (`READ TOC`, déjà employée pour les CD audio) pour connaître
  le dernier secteur et le début de la dernière session.
- Le chemin : la séquence de reconnaissance (`BEA01`, `NSR02` ou `NSR03`,
  `TEA01`, au secteur 16 ou 16 après le début de la dernière session),
  une ancre (secteur 256, 256 après la dernière session, le dernier
  secteur, 256 avant lui, 512), les descripteurs du volume (la suite
  principale, puis celle de réserve), les cartes des partitions, le
  « file set », la racine.
- Les partitions : simples ; **virtuelles** (disques gravés en plusieurs
  fois, « comme une clé USB » sur un DVD-R ou un DVD+R : une table à la
  fin du disque dit où chaque bloc a été réécrit, UDF 1.50 et 2.00 et
  suivants) ; « sparable » (disques réinscriptibles : des paquets
  déplacés) ; de métadonnées (UDF 2.50, avec leur copie de secours).
- Les fichiers : entrées simples ou étendues, entrées indirectes,
  descripteurs courts, longs ou étendus, données dans l'entrée même,
  suite des descripteurs dans un autre bloc, morceaux non enregistrés (lus
  comme des zéros). Les noms en 8 ou 16 bits ; ce que le Latin-1 ne sait
  pas dire devient « ? ».
- **Tout ce qui vient du disque est vérifié** avant de servir : chaque
  étiquette (son type, sa somme, sa version, sa place, et son CRC quand le
  secteur contient ce qu'il couvre), chaque longueur, chaque nombre (4
  cartes, 64 morceaux, 128 paquets déplacés), chaque chaîne (32 sauts au
  plus). Un disque abîmé donne un message, jamais une lecture hors du
  disque.
- Les fichiers sont lus par paquets de seize secteurs quand ils se suivent
  sur le disque ; X (la mesure) lit le premier morceau du fichier.

Le journal dit ce qui a été lu, ou où la lecture s'est arrêtée :

```
DISQUE : UDF 2.01, SECTEURS 1136448, CARTES 0021
DISQUE : NON LU, CODE 304
DISQUE : UDF 2.01, ETAPE 7, RECONNU 0D, ANCRE 256, CARTES 0021
```

`CARTES` : un chiffre par carte, la première à droite (1 simple, 2
virtuelle, 3 « sparable », 4 métadonnées, F inconnue). `ETAPE` : 1
reconnaissance, 2 ancre, 3 descripteurs, 4 taille de bloc, 5 cartes,
6 table des paquets déplacés, 7 table virtuelle, 8 métadonnées, 9 « file
set », 10 racine. `RECONNU` : 1 BEA01, 2 NSR02, 4 NSR03, 8 TEA01,
10 CD001.

Tests : `tests/udf_image.py` écrit des disques UDF d'après les normes, sans
rien partager avec le lecteur du noyau ; `tests/test_udf.py` les lit tous,
abîmés ou non, seuls puis par le lecteur et la page du disque. Rien de cela
n'a été vu sur une console.

## Par interruption, un essai (M128, V1.3.0)

Le pilote reste en lecture seule et garde ses paquets. Depuis M128, il
compte les paquets que le lecteur a pris et sait lire son état une fois
à la demande (ce que fait chacune de ses attentes). L'essai de l'Atelier
« Le lecteur par interruption (essai) » laisse le lecteur prévenir
lui-même le processeur le temps de neuf commandes, puis remet tout comme
avant : voir [EXCEPTIONS.md](EXCEPTIONS.md), étape 7 des appareils
suivants. **Essayé sur la console le 6 décembre 2026 : réussi** (9
commandes, 17 interruptions).

## Le tiroir, les disques nommés, plusieurs fichiers et tout un CD (V1.8.0)

Demandé par l'utilisateur le 5 décembre 2026.

- **START sur la page du disque** (avec ou sans disque) ouvre le tiroir
  s'il est fermé, le ferme s'il est ouvert, d'après ce que le contrôleur
  du système a dit de lui. Un paquet nouveau, START STOP UNIT (1B), de la
  norme publique (MMC) : ni libxenon ni XeLL ne l'envoient (le bouton de la
  console passe par le contrôleur). Jamais depuis un appui venu du PC. Si
  le lecteur refuse, l'écran le dit : le bouton de la console marche
  toujours.
- **Un disque ni ISO 9660 ni UDF** est nommé à l'écran et dans le journal :
  « DISQUE DE JEU XBOX » (la marque « MICROSOFT*XBOX*MEDIA » au secteur 32 ;
  rien n'est lu plus loin : XenonOS ne lit pas les jeux), « DISQUE DE MAC
  (HFS) » (lu depuis V1.13.0), sinon le journal donne les huit premiers octets de son
  secteur 16 (« DISQUE : FORMAT INCONNU, SECTEUR 16 : ... »). La même
  commande `READ`, trois secteurs au plus.
- **RB** marque un fichier (« + » devant son nom), **LB** tous ceux du
  dossier, ou aucun ; **Y** copie les fichiers marqués sur le disque dur.
- **X sur un CD audio** copie tout le CD, en fichiers WAV, dans un nouveau
  dossier « CD 01 » de MUSIQUE (« CD 02 » s'il existe déjà, et ainsi de
  suite).
- Un nom déjà pris sur le disque dur devient « nom (2) », jusqu'à (99) :
  rien n'est jamais remplacé, et une piste déjà copiée n'empêche plus d'en
  copier une autre du même nom.

## Les disques de Mac (V1.13.0)

Demandé par l'utilisateur le 6 décembre 2026 (« les disques Mac (HFS) ne
sont pas lus »), après son second DVD que V1.8.0 nommait « FORMAT HFS
(MAC) ». `kernel/hfs.c`, écrit d'après les descriptions publiques d'Apple
(Inside Macintosh: Files et Devices, note technique TN1150).

- **Quand** : seulement si le disque n'est ni ISO 9660 ni UDF (un disque
  hybride reste lu en ISO 9660). La même commande `READ`, rien d'autre.
- **Ce qui est lu** : HFS (les disques des Mac d'avant Mac OS X), HFS Plus
  et HFSX, un volume HFS Plus dans une enveloppe HFS ; au début du disque
  ou dans la première partition `Apple_HFS` (ou `Apple_HFSX`) d'une carte
  de partitions Apple. Les fichiers en plusieurs morceaux (jusqu'à 64), même
  ceux rangés dans le fichier des débordements.
- **Les noms** : en Latin-1, comme à l'écran ailleurs : les accents de HFS
  Plus (écrits à part de leur lettre) remis dessus, Mac OS Roman pour HFS ;
  `?` pour ce que Latin-1 n'a pas.
- **Ce qui n'est pas montré**, comme le Finder : un nom qui commence par un
  point (`.DS_Store`, le journal), les dossiers privés de HFS Plus, ce qui
  porte le drapeau « invisible ». Seule la partie « données » d'un fichier
  est lue : la partie « ressources » des anciens fichiers Mac (souvent tout
  le contenu d'un programme) n'est jamais montrée.
- **Le journal** dit la sorte de volume, la carte, son début, la taille des
  blocs et des nœuds, et les nombres de fichiers et de dossiers ; ou
  l'étape où la lecture s'est arrêtée (« DISQUE : NON LU A L'ETAPE ... »).
  L'écran dit « DISQUE DE MAC (HFS) ABIME OU NON GERE : VOIR LE JOURNAL »,
  ou « DISQUE DE MAC SANS VOLUME HFS : NON LU » pour une carte Apple sans
  volume HFS.
- **Chaque valeur lue est vérifiée** avant usage : la sorte de chaque nœud
  et sa table d'enregistrements, chaque clé et enregistrement contre son
  nœud, chaque bloc contre le volume et son fichier, chaque nombre contre
  une borne, chaque chaîne contre un nombre de pas. Aucun nom n'est
  comparé : le catalogue est cherché par numéro seulement. Un fichier HFS
  sans « fil » est cherché dans les dossiers vus récemment, puis dans tout
  le catalogue.

`tests/test_v1130.py` et `tests/hfs_image.py` : vingt sortes de volumes, la
page du disque, 240 disques abîmés au hasard, cinq règles retirées une à
une. **Lu sur la console le 6 décembre 2026** : le DVD de l'utilisateur,
un HFS Plus dans une carte de partitions Apple (« DISQUE : MAC, HFS+,
CARTE APPLE, DEBUT 4 », blocs de 4096 octets, nœuds de 8 Ko, 5349
fichiers, 125 dossiers) ; les noms et les dossiers sont bons, dit
l'utilisateur.

## Un disque mis dans le lecteur est annoncé (V1.79.0)

Quand le tiroir a bougé (le contrôleur du système le dit), le noyau attend
trois secondes puis demande au lecteur la liste des pistes du disque : une
seule demande, sans attendre. Tant que le disque se lance, il redemande
toutes les 1,5 s, quatorze fois au plus. Un disque déjà là à l'allumage est
demandé une fois, cinq secondes après l'arrivée du menu.

- Sur le menu principal : une fenêtre, « CD audio » (A : Jouer, B : Fermer)
  quand le disque a des pistes de son, sinon « CD et DVD » (A : Ouvrir,
  B : Fermer). A ouvre la page du disque ; pour un CD audio, sa première
  piste est jouée par Pulsar ([LECTEUR.md](LECTEUR.md)).
- Ailleurs dans le menu, et pour le disque déjà là à l'allumage : une note
  en haut de l'écran.
- Rien n'est demandé pendant qu'un programme est ouvert, pendant un travail
  du noyau ou quand la page des fichiers est à l'écran ; un tiroir vide
  n'est pas annoncé.

Le journal dit le genre (« DISQUE : UN CD AUDIO EST DANS LE LECTEUR »),
jamais ce qu'est le disque. Un film en DVD n'est pas distingué d'un disque
de données par cette fenêtre : il faudrait lire le disque.

Sur la console : essayé le 16 décembre 2026 avec des CD audio (vus en 6 s
environ après la fermeture du tiroir).

**Depuis V1.82.2** (17 décembre 2026, un CD PlayStation original que le
lecteur disait absent) : après un mouvement du tiroir, le noyau redemande
pendant **60 s** tant que le lecteur répond « pas de disque » ou « pas
prêt », et le journal dit chaque nouvelle réponse, avec les secondes depuis
le tiroir : « LECTEUR, TIROIR + 3 S : CLE 2, CODE 58, PRECISION 0 » (les
codes de la norme, en décimal : 58 = `0x3A`, pas de disque ; 4 = pas encore
prêt), « LISTE DE 14 PISTES, DONNEES 0 », « TOUJOURS PAREIL, QUESTIONS 39,
FIN », ou « QUESTIONS ARRETEES (MENU OCCUPE) » si l'utilisateur ouvre un
programme ou la page des fichiers entre-temps. Aucune commande nouvelle :
les codes viennent de la question « pourquoi » (REQUEST SENSE) que le noyau
posait déjà. Le disque présent à l'allumage garde la règle d'avant.

**Depuis V1.82.3** (18 décembre 2026, « on ne peut pas créer un petit
programme pour forcer des lectures ou des demandes au lecteur pour
l'interroger ») : une fois connues les réponses du lecteur après le tiroir
(une liste, ou le même refus jusqu'au bout), le noyau lui pose des questions
de la norme qui ne changent rien, et le journal en dit les réponses, en
codes : « LECTEUR, MICROLOGICIEL …, PRET : … » (TEST UNIT READY, la version
de son logiciel interne), « LECTEUR, EVENEMENTS : DISQUE 0/1, TIROIR OUVERT
0/1, EVENEMENT n » (GET EVENT STATUS NOTIFICATION : voit-il un disque sur le
plateau, même sans le lire), « LECTEUR, PROFIL : ACTUEL …, CONNUS … » (GET
CONFIGURATION : 0008 un CD-ROM, 0010 un DVD-ROM, 0000 aucun), « LECTEUR,
CAPACITES : …, VITESSE MAX … KO/S, ACTUELLE … » (MODE SENSE, page 2A),
« LECTEUR, DISQUE : ETAT …, SESSIONS …, GENRE … » (READ DISC INFORMATION :
20 un CD-ROM XA, celui d'une PlayStation ; 00 un CD audio ou un CD-ROM),
« LECTEUR, TABLE COMPLETE : ENTREES …, GENRE … » (READ TOC, format 2),
« LECTEUR, MECANISME : … » (MECHANISM STATUS), puis deux lectures forcées du
secteur 16, ses données et le secteur entier. Jamais ce que contient le
disque. Le lecteur de la console a déjà refusé la commande de vitesse (SET
CD SPEED, 4 décembre) et celle du tiroir et de la rotation (START STOP
UNIT, 5 décembre), toutes deux avec 05/81/00 : il choisit sa vitesse
lui-même (environ 630 Ko/s mesurés sur un CD de données), et rien ici ne
les lui redemande.

**Essai du 18 décembre 2026** : ce lecteur refuse les événements, le profil,
l'état du disque et la mécanique (05/81/00) et la page des capacités
(05/24/00) ; il répond à « prêt ? » et à la table complète. Trois secondes
après la fermeture du tiroir, il « devient prêt » (2/04/01) avec un CD
audio, un CD PlayStation gravé ou un disque GameCube (que ce dernier soit
illisible, il le dit ensuite : 3/57/00), mais répond déjà « pas de disque »
(2/3A/00) avec un CD PlayStation original noir, et jusqu'au bout : il ne
le détecte pas. Le CD gravé, lui, a été reconnu (CD-ROM XA) et son jeu
s'est lancé dans PS1.XOA. Détail dans `docs/VALIDATION.md`, V1.82.3.

**Depuis V1.82.4** (18 décembre 2026, « les 2 ») : pendant un jeu PlayStation
joué depuis le lecteur (secteurs entiers), le noyau lit le disque d'avance
pendant que l'émulateur calcule : deux fenêtres de 64 secteurs, remplies
16 secteurs à la fois par la même commande READ CD, dont il prend les
blocs au fil de ses tours sans jamais attendre. Il ne le fait qu'une fois
deux lectures à la suite (un film, un son, un fichier lu dans l'ordre) ;
toute autre commande attend la fin de la lecture en cours. Le journal le
dit toutes les 10 s : « DISQUE PS1 : DEMANDES n, PRETES n, ATTENDUES n
EN n MS, AU PLUS n, SAUTS n, ENNUIS n ».

## Tout un CD copié au nom de son album (V1.82.0)

Demandé le 17 décembre 2026 : « si on rip un CD audio il faut créer un
dossier avec le nom de l'album et le titre des tracks ». Quand MusicBrainz a
donné les titres du disque (V1.80.0), X sur la page du CD copie tout le CD
dans `XENONOS/MUSIQUE/<l'album>` (« <l'album> (2) » s'il existe déjà), chaque
piste sous `01 <son titre>.wav`, son en-tête portant le titre, l'artiste et
l'album. Les noms sont faits par `xo_disk_title_name` : accents ôtés,
apostrophes laissées, tout autre signe que les lettres, les chiffres, `-`,
`_` et les parenthèses devient une espace, 42 caractères au plus. Une piste
sans titre garde « Piste 02.wav ». Sans titres, comme avant : « CD 01 ».

## Un vrai CD PlayStation (V1.82.0)

Demandé le 17 décembre 2026 : « il faut aussi pouvoir jouer avec un vrai CD
de PlayStation dans le lecteur ». Le disque est reconnu à son descripteur
ISO 9660 (`xo_iso_playstation` : son système commence par « PLAYSTATION »).
A dans la fenêtre du disque inséré le donne à `PS1.XOA` comme une image :
`xo_disk_image` dit son nombre de secteurs (la fin de sa dernière piste) et
essaie un READ CD de secteurs entiers (`xo_dvd_read_raw_many`, neuvième
octet 0xF8 : la marque, les en-têtes, les données, les codes) sur le
secteur 16 ; si le lecteur le refuse, ce sont ses données seules (READ,
2 048 octets), sans les films ni les sons en flux. `xo_disk_image_read` lit
ensuite ce que le jeu demande, 16 secteurs par commande au plus. Pas encore
essayé sur la console : on ne sait pas encore si son lecteur donne les
secteurs entiers d'un disque de données.

