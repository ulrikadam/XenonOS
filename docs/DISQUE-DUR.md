# Le disque dur interne : lu (M36), et un seul dossier écrit (M88)

Depuis M36 l'explorateur sait parcourir le disque dur interne de la console
et en lire les fichiers. **Il ne sait pas y écrire, et ne peut pas
l'apprendre par accident.** Depuis M88, une seule écriture existe : créer
le dossier `XENONOS`, vide, à la racine, après une confirmation à l'écran
(« L'écriture », plus bas).

Jusqu'à M35 la règle du projet était de ne pas toucher du tout à ce disque.
L'auteur a demandé sa lecture le 30 novembre 2026 ; la règle est devenue :
lecture seule, garantie par construction.

## La garantie

Le disque contient le profil, les sauvegardes et les jeux de son
propriétaire. Un pilote qui « n'écrit pas, sauf erreur » ne suffit pas.

- `kernel/hdd.c` contient **trois commandes** : `IDENTIFY DEVICE` (`EC`,
  « qui es-tu, quelle taille ? »), `READ SECTORS EXT` (`24`, « lis ce
  secteur ») et, depuis M88, `WRITE SECTORS EXT` (`34`, « écris ce
  secteur »), un secteur à la fois comme libxenon. Chaque octet de
  commande est une constante écrite en toutes lettres : aucun paramètre
  faux ne peut le changer en autre chose.
- L'écriture a **deux verrous dans le pilote** : la porte
  (`xo_hdd_write_gate`), fermée au démarrage et ouverte par le noyau
  seulement autour de l'opération confirmée à l'écran, et les bornes de la
  zone des données. Hors de là, rien n'est envoyé au disque.
- Aucune commande de formatage, de mot de passe, de sécurité ni de réglage
  n'existe dans le noyau.
- Rien n'est écrit dans le registre de données du disque, sauf les 128
  mots d'un secteur pendant l'écriture confirmée.
- Depuis M81, un essai de la page du pont **lit** aussi son registre de
  contrôle, aux adresses de Linux et de libxenon, sans jamais y écrire
  ([EXCEPTIONS.md](EXCEPTIONS.md)). Depuis M82, un autre essai le sert par
  interruption le temps de neuf commandes, les deux mêmes : rien n'y est
  écrit non plus. Depuis M84 (réussi le 3 décembre 2026, 44
  interruptions), un interrupteur (LB, page Alimentation) le
  sert en continu, toujours avec ces deux commandes seulement. Depuis
  M85, il lui est relié dès le démarrage (essayé : une avalanche
  d'interruptions jusqu'à la première commande). Depuis M86, l'état du
  disque est lu une fois juste avant de le relier, sans commande, et le
  disque est détaché s'il envoie plus d'interruptions que de commandes.
  Le pilote compte les commandes qu'il envoie ; il n'en a toujours que
  deux. Réussi sur la console le 3 décembre 2026.
- `kernel/fatx.c`, qui comprend le format, n'a pas de chemin d'écriture.
- `kernel/fatx_write.c` (M87) sait écrire dans le dossier `XENONOS`, avec
  sa clôture. Depuis M88 il est dans le noyau, appelé d'un seul endroit
  (`xo_disk_make_home`, `kernel/disk.c`) pour une seule chose : le dossier
  `XENONOS` vide. Ses autres usages (fichiers, sous-dossiers) restent
  essayés sur le PC seulement, jusqu'à leur étape.
- Les sauvegardes des programmes et les réseaux wifi retenus continuent
  d'aller sur la clé USB, jamais sur le disque dur. Un programme lancé
  depuis le disque dur n'a pas de sauvegarde.
- Les tests de lecture vérifient, après chaque essai, que seules les deux
  commandes de lecture sont parties, toujours pour un seul secteur, et que
  rien n'a été écrit dans le registre de données ; ceux de l'écriture, que
  rien n'a été écrit hors de la zone des données ni hors de l'opération.

Le numéro de série du disque, que sa réponse d'identification contient,
n'est jamais recopié : seuls le modèle et la taille en sont tirés, et la
réponse est effacée de la mémoire aussitôt.

## Base vérifiée dans les sources

Pour le pilote : libxenon `drivers/diskio/ata.c` (lu, pas lié). Le disque
est un appareil ATA ordinaire derrière le contrôleur à l'adresse
`0xea001300`, voisin de celui du lecteur de disque. XeLL le prépare avant de
lancer le noyau.

Pour le format : le wiki Free60
([FATX](https://free60.org/System-Software/Systems/FATX/)), le wiki
[xboxdevwiki](https://xboxdevwiki.net/FATX) et les notes d'aerosoul94
([lecture de FATX](https://aerosoul94.github.io/blog/2020/02/25/fatx-reading-and-recovery.html)).
Ces pages ne sont pas d'accord sur tout (date des fichiers, nom du volume) ;
le noyau ne lit aucun des champs sur lesquels elles divergent.

## Le format, en bref

- **Pas de table de partitions** sur un disque du commerce : les zones sont
  à des positions fixes que seule la console connaît. La zone des données
  commence à l'octet `0x130EB0000` et va jusqu'à la fin du disque. C'est la
  seule que le noyau regarde.
- Elle commence par les quatre lettres `XTAF`. **Ce sont elles, et elles
  seules, qui confirment qu'on est au bon endroit** : si elles n'y sont
  pas, le noyau s'arrête là et l'écrit dans le journal.
- Tous les nombres sont rangés octet de poids fort en premier, à l'inverse
  d'une clé USB.
- Après 4 Kio d'en-tête vient la table des grappes (2 ou 4 octets par
  grappe selon la taille de la zone), puis les grappes, numérotées à
  partir de 1.
- Un dossier est une suite de fiches de 64 octets : longueur du nom,
  attributs, nom de 42 lettres au plus, première grappe, taille.

## Dans le menu

Nouvelle case « Disque dur » (« FICHIERS DU DISQUE DUR » dans le menu de
texte). C'est le même explorateur que pour la clé et le disque : dossiers,
aperçu des fichiers texte, images BMP, programmes `.XOA`. Le titre rappelle
« LECTURE SEULE ».

| Message | Sens |
| --- | --- |
| PAS DE DISQUE DUR INTERNE | rien ne répond à l'adresse du disque |
| LE DISQUE DUR NE REPOND PAS COMME ATTENDU | il répond, mais pas comme un disque que ce pilote sait lire |
| PAS DE PARTITION XBOX 360 A L'ENDROIT ATTENDU | les lettres `XTAF` n'y sont pas |
| LE CONTENU DU DISQUE DUR EST INCOHERENT OU NON GERE | en-tête ou dossier invraisemblable |

Le journal reçoit le modèle du disque, sa taille, le résultat, et, en cas
d'échec, les quatre octets trouvés à la place des lettres. Jamais un nom de
fichier.

## Ce qui est su et ce qui ne l'est pas

Observé le 30 novembre 2026 sur une console « Corona » au dashboard 17559 :
le disque (250 Go) répond à l'identification, **les lettres `XTAF` sont
bien à la position attendue**, et l'en-tête est accepté (près de 15
millions de grappes). Détail dans [VALIDATION.md](VALIDATION.md).

Ce qui suit était écrit avant cet essai ; reste à voir le parcours des
dossiers sur d'autres consoles et d'autres versions du système :

- si la zone des données est bien à cette position sur le disque d'une
  console à jour (les pages disent que ces positions ont changé au fil des
  versions du système) ;
- si le disque répond aux deux commandes comme libxenon le suppose.

Si les lettres ne sont pas trouvées, rien n'est tenté d'autre : pas de
recherche ailleurs sur le disque.

## Limites

- La zone des données seulement : pas les caches, pas les zones système.
- Un disque qui dort met plusieurs secondes à répondre ; le noyau est figé
  pendant ce temps.
- Un secteur par commande : lent pour de gros fichiers.
- Une chaîne de grappes qui boucle n'est pas reconnue comme telle : la
  lecture s'arrête à la taille du fichier, avec un contenu faux. Elle ne
  peut ni durer sans fin ni sortir du disque.
- Les fichiers des jeux et des profils sont dans des formats propres à la
  console : le noyau les liste, il ne les interprète pas.

## Tests

`tests/test_hdd.py` (19 tests), avec `tests/hdd_sim.py` : un fabricant de
partitions FATX écrit à part du noyau, et un disque simulé.
`tests/test_fatx_write.py` (18 tests, M87) et `tests/test_hdd_write.py`
(10 tests, M88) : l'écriture, voir plus haut.

- lecture : racine, dossiers imbriqués, fiches effacées ignorées, fichiers
  lus entiers et par morceaux, grappes contiguës ou dispersées, tables à 2
  et à 4 octets ;
- disques abîmés : lettres absentes, en-tête faux, nom trop long, grappe
  hors du disque, chaîne coupée, chaîne qui boucle, dossier sans fin ;
- pilote : disque absent, ancien adressage refusé, secteur au-delà de la
  fin jamais demandé, disque lent, disque bloqué (abandon borné) ;
- la garantie, vérifiée après chaque test : deux commandes seulement, un
  secteur à la fois, rien d'écrit, numéro de série jamais recopié, lecteur
  de disque voisin jamais touché.

## L'écriture : décidée, pas encore faite

Le 3 décembre 2026, l'utilisateur a demandé la lecture **et l'écriture**,
« sauf pour les sauvegardes Xbox, elles doivent rester en lecture seule »,
puis a précisé : « oui, dossier XENONOS, où on peut créer des sous-dossiers
et copier des vidéos, musique, images, texte, etc. ». L'ordre, accepté :
**d'abord les interruptions du disque dur**, en lecture seule, **ensuite
l'écriture**, comme une série d'étapes à part, chacune annoncée.

Ce qui est prévu, et seulement cela :

1. écrire **uniquement dans un dossier `XENONOS`** à la racine de la zone
   des données, et dans ses sous-dossiers ;
2. **jamais dans `Content`** (profils, sauvegardes, jeux), jamais dans les
   autres zones du disque ;
3. ne jamais effacer, renommer ni changer un fichier que XenonOS n'a pas
   créé ;
4. ne prendre de la place que là où la table des grappes la dit libre,
   relue avant et vérifiée après chaque écriture ;
5. avant le premier essai, l'utilisateur copie son profil et ses
   sauvegardes sur une clé depuis le tableau de bord Xbox ;
6. chaque étape d'abord sur PC, contre une image simulée de disque Xbox :
   aucun octet hors du dossier et de nos propres entrées ne doit changer.

Le risque, dit à l'utilisateur : dans FATX, tous les fichiers partagent une
seule table ; une erreur dans cette table peut abîmer une sauvegarde même
protégée, et le tableau de bord pourrait alors proposer de formater le
disque.

**Plus tard**, selon l'utilisateur : une page « Paramètres » pour formater
depuis XenonOS un disque vierge ou ancien et en utiliser toute la place, et
le copier/coller. Chacun sera une décision à part.

**Tant que les étapes de l'écriture ne sont pas faites, la garantie
ci-dessus reste entière** : deux commandes, aucune écriture.

### Étape 1 (M87) : le code d'écriture, sur le PC seulement

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'écriture »,
puis « Oui, écris M87 »). `kernel/fatx_write.c` crée le dossier `XENONOS` à
la racine de la zone des données, des dossiers dedans et des fichiers
dedans, rien d'autre. **Il n'est pas dans le noyau de la console** : celui
de M86 reste sur la clé, inchangé à l'octet près.

Ses règles, écrites dans le code :

- les quatre lettres `XTAF` d'abord, et la même géométrie que le lecteur ;
- tout chemin commence par `XENONOS` (quelle que soit la casse de celui
  qui existe déjà) ; un fichier qui porterait ce nom arrête tout ;
- des noms de 1 à 42 lettres, chiffres, espace, `-`, `_`, `.`, `(`, `)`,
  jamais d'espace ou de point au début ni à la fin ; huit niveaux au plus ;
- aucun nom déjà pris dans le dossier, quelle que soit la casse : rien
  n'est jamais remplacé, renommé ni effacé ;
- la nouvelle fiche prend la première fin du dossier, et seulement si la
  place suivante est aussi une fin (sinon des fiches cachées
  réapparaîtraient) ; la place d'une fiche effacée n'est jamais reprise ;
  un dossier plein n'est pas agrandi dans cette étape ;
- seulement des grappes libres dans la table, les plus basses ; chacune
  relue libre juste avant d'être marquée ;
- l'ordre : le contenu des grappes, puis la table, la fiche en dernier ;
  une coupure ne laisse que des grappes marquées et que rien n'atteint ;
- **la clôture** : chaque secteur est relu juste avant d'être écrit ; si
  un seul octet changeait hors de la nouvelle fiche, des grappes prises
  et de leurs places dans la table, rien n'est écrit ; ce qui est écrit
  est relu ;
- un fichier de 4096 grappes au plus (64 Mio pour des grappes de 16 Kio),
  donné en entier ; la date des fiches est celle que l'appelant donne.

`tests/test_fatx_write.py` (18 tests) l'essaie contre des partitions
écrites à part (`tests/hdd_sim.py`), relit tout avec le lecteur du noyau
et compare chaque octet : dossiers et fichiers créés et relus, tables à
2 et à 4 octets, grappes libres dispersées, refus qui ne changent rien
(hors de `XENONOS`, noms, déjà pris, dossier plein, place suivante
occupée, plus de place, partitions abîmées), un disque qui ne garde pas
ce qu'on lui donne, une grappe prise entre-temps, un secteur changé sous
ses pieds (la clôture), et **la coupure de courant à chacune des 130
écritures** d'un fichier de quatre grappes. Dix défauts volontaires,
tous vus. Rien de cela n'a été observé sur une console.

### Étape 2 (M88) : le dossier `XENONOS`, vide, sur la console

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 2 »,
puis « Oui, écris M88 »).

- **Le pilote** apprend `WRITE SECTORS EXT` (`34`), comme
  `xenon_ata_write_sectors` de libxenon : l'adresse comme pour une
  lecture, la commande, l'attente de la demande de données, 128 mots ;
  puis, en plus de libxenon, la fin de l'écriture attendue et son état lu
  (erreur ou panne : refusé). Toute attente est bornée. Pas de commande
  « vider le cache » : libxenon n'en envoie pas ; **après l'écriture,
  attendre 30 secondes avant d'éteindre**.
- **Deux verrous** dans le pilote : la porte, ouverte seulement autour de
  l'opération confirmée, et les bornes de la zone des données.
- **Une seule opération** : `xo_disk_make_home` ouvre la partition avec le
  code d'écriture de M87, ouvre la porte, crée le dossier `XENONOS`, ferme
  la porte. La date est celle de l'horloge de la console (format décrit
  par Free60 ; 0 si l'horloge ne répond pas).
- **Dans le menu** : sur la page « Fichiers du disque dur », à la racine,
  et seulement si aucun `XENONOS` n'existe (quelle que soit la casse),
  **Y : CREER XENONOS**. Un écran de confirmation dit ce qui sera écrit et
  ce qui ne le sera pas, et rappelle la copie du profil et des
  sauvegardes : **A : ECRIRE, B : ANNULER**. Un écran de résultat donne le
  nombre de secteurs écrits (34 pour des grappes de 16 Kio : la grappe du
  dossier, sa place dans la table, la fiche de la racine). Le journal ne
  nomme rien d'autre que `XENONOS`.
- **Les essais à distance** n'appuient jamais sur Y sur la page des
  fichiers du disque dur, et seulement sur B sur l'écran d'écriture :
  écrire est pour l'utilisateur.

`tests/test_hdd_write.py` (10 tests) : le pilote seul contre le disque
simulé (porte fermée : rien n'est envoyé ; hors de la zone : refusé sans
commande ; l'adresse et la commande comme libxenon ; la fin attendue ; un
refus et un disque bloqué), **sept défauts volontaires** du pilote, tous
vus ; puis le vrai menu, la vraie page et `kernel/disk.c` : Y, la
confirmation, B qui annule sans rien écrire, le dossier créé avec **la
partition entière comparée octet par octet**, la porte refermée après,
Y qui disparaît, une racine pleine et un disque qui refuse ne changent
rien. Rien de cela n'a été observé sur une console.

**Essayé le 3 décembre 2026, réussi**, par l'utilisateur lui-même après
la copie de son profil et de ses sauvegardes : 34 secteurs écrits, sans
erreur ; le tableau de bord Xbox montre le profil, les sauvegardes et
les jeux ; XenonOS redémarré retrouve `XENONOS`, vide, et ne propose
plus Y. **Le disque dur a reçu sa première écriture de XenonOS.**

### Étape 3 (M89) : `BONJOUR.TXT`, un petit fichier texte, relu

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 3 »,
puis « Oui, écris M89 »).

- Dans « Fichiers du disque dur », **dans le dossier `XENONOS`** (quelle
  que soit la casse) et seulement si `BONJOUR.TXT` n'y est pas : **Y :
  ECRIRE BONJOUR.TXT**, puis le même écran de confirmation « ECRIRE SUR LE
  DISQUE DUR ? » (A : ECRIRE, B : ANNULER).
- Le fichier dit qu'il a été écrit par XenonOS M89, et quand (l'horloge
  de la console) ; quelque 150 octets, 512 au plus. Écrit par le code de
  M87, derrière la porte du pilote et la clôture, comme le dossier :
  34 secteurs pour des grappes de 16 Kio.
- **Relu ensuite** par le lecteur ordinaire (`xo_disk_current`, la fiche
  trouvée dans `XENONOS`, `xo_fat_read`) et comparé octet par octet :
  « BONJOUR.TXT ECRIT ET RELU IDENTIQUE. », ou un avertissement.
- Toujours rien qui efface, remplace ou renomme : un `BONJOUR.TXT` qui
  existe déjà n'est jamais réécrit.

`tests/test_hdd_write.py` (14 tests) y ajoute : le fichier écrit par le
vrai menu, la partition comparée octet par octet, relu par la vraie page
(le texte affiché), Y qui disparaît ; un fichier déjà là, un autre dossier
et un disque qui refuse : rien ne change.

**Essayé le 3 décembre 2026, réussi**, par l'utilisateur lui-même :
« BONJOUR.TXT ECRIT, RELU IDENTIQUE, 34 SECTEURS ECRITS », le texte
affiché, et le tableau de bord Xbox montre toujours le profil, les
sauvegardes et les jeux.

### Étape 4a (M90) : les quatre dossiers IMAGES, MUSIQUE, VIDEOS, TEXTES

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce l'étape 4 »,
puis « Oui, écris M90 ») ; l'étape 4 est faite en deux jalons, M90 puis
M91 (la copie depuis la clé USB).

- Dans le dossier `XENONOS`, tant qu'un des quatre manque (quelle que soit
  la casse) : **X : CREER LES DOSSIERS** ; Y reste pour `BONJOUR.TXT`.
  Même écran de confirmation « ECRIRE SUR LE DISQUE DUR ? ».
- Les quatre dossiers vides sont créés, chacun comme `XENONOS` l'a été
  (34 secteurs pour des grappes de 16 Kio). Un nom déjà pris, dossier ou
  fichier, est laissé tel quel (« DEJA LA »). Les noms sont fixes, sans
  accent : FATX n'en accepte pas. Les nommer au clavier viendra à part.
- Les essais à distance n'appuient ni sur X ni sur Y sur les pages du
  disque dur.

`tests/test_hdd_write.py` (18 tests) y ajoute : les quatre créés par le
vrai menu, la partition comparée octet par octet, X qui disparaît ; ceux
déjà là laissés tels quels (un dossier en minuscules, un fichier du même
nom) ; un disque qui refuse et la racine : rien ne change.

**Essayé le 3 décembre 2026, réussi**, par l'utilisateur lui-même :
« DOSSIERS CREES 4, DEJA LA 0, 136 SECTEURS ECRITS », les quatre
dossiers visibles dans `XENONOS`, et le tableau de bord Xbox montre
toujours le profil, les sauvegardes et les jeux.

### Étape 4b, première partie (M91) : écrire par morceaux, sur le PC seulement

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M91 », puis
« Oui, écris M91 ») ; la copie depuis la clé est faite en deux jalons :
M91, le code, essayé sur le PC ; M92, le menu et l'essai sur la console.

`kernel/fatx_write.c` apprend à écrire un fichier par morceaux, jusqu'à
4 Gio moins un octet :

- **commencer** (`xo_fatxw_begin`) : le chemin (toujours dans `XENONOS`),
  le nom pas encore pris, la place de la fiche, comme avant ;
- **ajouter** (`xo_fatxw_append`), grappe après grappe : la prochaine
  grappe libre, en avançant seulement ; son contenu (ces secteurs-là, tout
  à nous, ne sont pas relus avant, seulement après) ; puis elle est
  marquée fin de chaîne et la grappe d'avant lui est reliée, chaque place
  de la table relue juste avant (encore libre ; encore notre fin). Seul le
  dernier morceau peut finir au milieu d'une grappe ;
- **finir** (`xo_fatxw_end`) : la fiche, avec la taille, en dernier, puis
  relue ;
- **arrêter** (`xo_fatxw_abandon`), après une erreur ou sur demande :
  chaque grappe prise est rendue à la table, qui redevient identique à
  l'octet près (seul le contenu de grappes de nouveau libres diffère) ;
  **sauf si une fiche est déjà à sa place** : alors rien n'est rendu.

La clôture suit ces grappes en plages (1 024 au plus : au-delà, l'espace
libre est trop émietté, et tout est rendu). Un seul fichier à la fois ;
rien d'autre ne s'écrit pendant ce temps. **Rien dans le noyau ne l'appelle
encore** : un essai le vérifie.

`tests/test_fatx_write.py` (31 tests) y ajoute treize essais : des fichiers
de 0 octet à 50 grappes, tables à 2 et à 4 octets, grappes libres
dispersées ; l'arrêt après 0, 1 et 5 grappes (la table revient identique) ;
un disque qui se remplit en route ; l'espace trop émietté ; un morceau
après un morceau court ; un seul à la fois ; une grappe prise entre-temps ;
la clôture ; un secteur pas gardé ; rien de rendu sous une fiche ; et **la
coupure de courant à chacune des 133 écritures** d'un fichier de quatre
grappes. **Sept défauts volontaires de plus** (17 en tout), tous vus.

### Étape 4b, deuxième partie (M92) : copier un fichier de la clé USB

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M92 », puis
« Oui, écris M92 »).

- Dans « Fichiers de la clé USB », le curseur sur un **fichier** : **Y :
  COPIER SUR LE DISQUE DUR**, puis l'écran de confirmation « ECRIRE SUR LE
  DISQUE DUR ? » avec le nom qu'il aura, son dossier et sa taille (A :
  COPIER, B : ANNULER). Jamais sur un dossier, **jamais sur un `.SAV`**
  (`WIFI.SAV` garde la clé du wifi).
- Le dossier selon le genre ; **depuis M95, 113 extensions** (le souhait de
  l'utilisateur), que XenonOS sache ouvrir le fichier ou non :
  - IMAGES : BMP, PNG, JPG, JPEG, JFIF, GIF, TIF, TIFF, WEBP, HEIC, HEIF,
    AVIF, ICO, TGA, PSD, SVG, RAW, DNG, CR2, CR3, NEF, ARW, ORF, RW2, PCX,
    PPM, PGM, XCF ;
  - MUSIQUE : WAV, MP3, WMA, OGG, OGA, FLAC, M4A, M4B, AAC, OPUS, AIFF,
    AIF, ALAC, APE, WV, MKA, MID, MIDI, AC3, DTS, AMR, AU, MP2, MPC, XM,
    MOD, S3M, IT, VGM, SPC, NSF ;
  - VIDEOS : MP4, M4V, AVI, MKV, WEBM, WMV, MOV, QT, MPG, MPEG, M2V, VOB,
    TS, M2TS, MTS, FLV, F4V, 3GP, 3G2, OGV, DIVX, XVID, ASF, RM, RMVB, DV ;
  - TEXTES : TXT, LOG, INI, CFG, CONF, CSV, TSV, MD, NFO, DIZ, JSON, XML,
    YAML, YML, HTML, HTM, RTF, PDF, DOC, DOCX, ODT, SRT, SUB, ASS, SSA, VTT,
    TEX, EPUB ;
  - tout le reste dans `XENONOS`. (Ouvrir un fichier reste limité à ce que
    XenonOS sait lire : texte, BMP, PNG, JPEG, WAV, programmes.)
- Le nom : lettres, chiffres, espace, `-`, `_`, `.`, `(`, `)` gardés,
  tout autre signe en `_` ; **les lettres accentuées aussi**, car le
  lecteur de la clé les montre déjà en `?` ; 42 lettres au plus, l'extension
  gardée. Le lecteur de la clé ne garde que les 63 premières lettres d'un
  nom long : au-delà, l'extension est déjà perdue (le fichier va alors dans
  `XENONOS`). Un nom déjà pris, quelle que soit la casse : refusé.
- La copie (`xo_disk_copy`, `kernel/disk.c`) : la porte ouverte, le
  fichier lu sur la clé par morceaux de 64 Kio et écrit par morceaux
  (M91) ; après chaque morceau, l'écran de progression et la manette.
  **B arrête, et tout ce qui a été pris est rendu** ; une erreur de la clé
  ou du disque aussi. Jamais pendant qu'un programme est ouvert.
- Le journal dit le dossier, la taille, le nombre de secteurs écrits et la
  durée, **jamais le nom du fichier**.
- Les essais à distance n'appuient jamais sur Y (ni sur X) sur les pages
  des fichiers de la clé.

`tests/test_hdd_write.py` (30 tests) y ajoute douze essais, avec une vraie
clé simulée et un vrai disque simulé : Y et B, jamais un dossier ni un
`.SAV`, une photo copiée (la partition comparée octet par octet), une
vidéo en douze morceaux, B qui rend tout, une clé qui faillit en route,
les noms, un nom accentué, un autre genre de fichier, un nom déjà pris,
pas de `XENONOS`. Rien de cela n'a été observé sur une console.

### La vitesse de la copie (M93)

Sur la console (M92), la clé à l'arrière et déjà en haute vitesse
(13 Mo/s en lecture), la copie allait à **environ 310 Ko par seconde** :
c'est le disque dur qui limite, à quelque 0,75 ms par commande, deux
commandes par secteur (l'écriture et sa relecture). Depuis M93 :

- le pilote lit l'état du disque **20 000 fois** (2 000 jusqu'à M92) avant
  sa première pause d'une milliseconde : les mêmes commandes, moins de
  temps perdu si le disque répond juste après ;
- il compte ses attentes (combien, combien d'états lus, combien de pauses)
  et, à la fin de chaque copie, le journal dit la vitesse : « DISQUE DUR :
  n KO/S ECRITS, ATTENTES a, ETATS LUS e, PAUSES p ».

Mesuré sur la console avec M93 (clé à l'avant) : **335 Ko/s**, 6,3 attentes
par secteur, 45 lectures de l'état par attente, 302 pauses en 15 s
seulement. Les pauses n'étaient donc pas le frein : le temps passe à
attendre la réponse du disque à chaque commande, et à faire passer les
octets mot par mot (en PIO), deux fois par secteur. Une grappe entière
(32 secteurs) par commande, comme libxenon le permet, ferait passer de
quelque 200 attentes par grappe à environ 70, et pourrait doubler la
vitesse ; au-delà, il faudrait le transfert direct en mémoire (DMA), une
autre étape. Chacune serait une décision à part : la première change la
règle « un secteur à la fois » du pilote.

### Une grappe par commande (M94)

Choisie par l'utilisateur le 4 décembre 2026 (« Oui, annonce M94 », puis
« Oui, écris M94 »). **La règle « un secteur à la fois » devient « 32
secteurs au plus par commande, comme libxenon »** :

- le pilote apprend à lire et à écrire jusqu'à 32 secteurs par commande
  (`xo_hdd_read_many`, `xo_hdd_write_many`) : les mêmes commandes `24` et
  `34`, avec un nombre plus grand qu'un, le disque demandant chaque
  secteur à son tour ; entre deux secteurs, s'il signale une erreur, elle
  est vue aussitôt ;
- **les mêmes verrous** : la porte, et **toute la plage** dans la zone des
  données (un seul secteur dehors : rien n'est envoyé) ;
- la sécurité du service continu (M86) compte une demande possible **par
  secteur**, puisque le disque peut en lever une pour chacun ;
- pendant une copie, chaque grappe pleine est écrite en **une** commande,
  puis relue et comparée en une autre (un tampon de 16 Kio) ; la dernière
  grappe d'un fichier, souvent incomplète, reste secteur par secteur ; les
  dossiers et `BONJOUR.TXT` ne changent pas.

`tests/test_hdd_write.py` : 32 secteurs en une commande (l'adresse et le
nombre comme libxenon), une plage qui sortirait de la zone refusée sans
rien envoyer, un disque qui refuse au milieu, une demande comptée par
secteur ; **cinq défauts volontaires de plus** pour le pilote (douze en
tout). `tests/test_fatx_write.py` : des grappes entières, sur un espace
libre éparpillé ou non, et un secteur pas gardé au milieu d'une grappe
(tout est rendu) ; un défaut de plus.

**Essayé le 4 décembre 2026, réussi** : 467 Ko/s au lieu de 335, la clé à
l'avant ; 3,5 attentes par secteur et 4,8 lectures de l'état par attente
(6,3 et 45 avant). L'attente du disque n'est presque plus rien : le reste
est le passage des mots un à un (écriture et relecture) et, la clé à
l'avant, la lecture de la clé elle-même (environ 700 Ko/s en vitesse
normale).

### Effacer et déplacer (M96), sur le PC seulement

Demandé par l'utilisateur le 4 décembre 2026 (« on ne sait pas encore
supprimer et déplacer un fichier du hdd », puis « ok pour tout »). Le code
d'écriture apprend deux choses, **seulement à l'intérieur de `XENONOS`** :
jamais `XENONOS` lui-même, jamais rien au dehors. Tout ce qui est dans
`XENONOS` est tenu pour à XenonOS (le choix de l'utilisateur : seul XenonOS
y écrit).

- **Effacer** (`xo_fatxw_delete`) un fichier, ou un dossier vide (un
  dossier qui contient quelque chose est refusé) :
  1. la chaîne de ses grappes est d'abord vérifiée : pas de boucle, rien
     hors de la partition et, pour un fichier, exactement le nombre de
     grappes de sa taille ; sinon rien n'est écrit ;
  2. **son entrée est marquée effacée d'abord** (son premier octet devient
     `E5`, rien d'autre) : coupé là, le fichier a disparu et ses grappes
     sont seulement perdues, jamais données à un autre ;
  3. puis ses grappes sont rendues à la table, secteur de la table par
     secteur, chaque entrée relue juste avant (encore la sienne) ;
  4. si une autre entrée de `XENONOS` commence à la même grappe (un
     déplacement coupé par le courant, plus bas), rien n'est rendu : seule
     l'entrée est marquée.

  Les données ne sont pas effacées : leurs grappes sont seulement libres à
  nouveau. La place de l'entrée effacée n'est jamais reprise (règle de
  M87).
- **Déplacer** (`xo_fatxw_move`) un fichier vers un autre dossier de
  `XENONOS` (`XENONOS` lui-même compris), sous le même nom ; les dossiers
  ne se déplacent pas :
  1. la nouvelle entrée, les mêmes 64 octets, à la fin du dossier
     d'arrivée ;
  2. puis l'ancienne marquée effacée ;
  3. puis le fichier est cherché à nouveau : là où il est allé, plus là où
     il était.

  Les données ne bougent pas. Coupé entre 1 et 2, le fichier se voit dans
  les deux dossiers ; en effacer un ne rend rien (point 4 ci-dessus),
  effacer l'autre rend tout. Refusé sans rien écrire : un nom déjà pris
  dans le dossier d'arrivée (ou le même dossier), un dossier d'arrivée
  plein, absent ou qui n'est pas un dossier.

Chaque octet écrit passe par la même clôture qu'avant : pour un effacement,
le premier octet de l'entrée et les entrées de la table de sa chaîne ; pour
un déplacement, la nouvelle entrée et ce premier octet.

**En M96, rien dans le noyau ne s'en servait encore** : le menu est venu
avec M97, plus bas (START sur un fichier ou un dossier vide de `XENONOS` :
EFFACER ou DÉPLACER VERS…, puis la confirmation ; et, avant une copie, une
touche pour choisir un autre dossier de `XENONOS` que celui du genre).

`tests/test_fatx_write.py` : effacer des fichiers (écrits d'un coup ou par
morceaux, vides ou non), des dossiers vides et un dossier qui ne contient
plus que des entrées effacées, sur une table large ou étroite et un espace
éparpillé, puis réécrire dans les grappes rendues ; les refus, qui ne
changent rien ; une chaîne qui boucle, trop courte, trop longue, qui mène à
une grappe libre, une entrée sans chaîne ; deux entrées sur une même chaîne
(dans deux dossiers) ; une chaîne changée par un autre entre-temps ;
déplacer plus bas, plus haut, vers `XENONOS`, avec un nom de dossier en
minuscules, un fichier vide ; **le courant coupé à chaque écriture** d'un
effacement (sa chaîne sur deux secteurs de la table) et d'un déplacement.
**Douze défauts volontaires de plus**, chacun vu par l'essai prévu.

### Le menu : effacer, déplacer, choisir le dossier d'une copie (M97)

Choisi par l'utilisateur le 4 décembre 2026 (« ok pour tout », sa demande
d'une touche pour mettre un fichier de la clé dans un autre dossier de
`XENONOS` avant la copie, puis « Oui, écris M97 »). Le menu se sert du
code de M96 ; **aucune nouvelle commande au disque dur**.

- **Dans `XENONOS`** (sur le disque dur, dans `XENONOS` ou l'un de ses
  dossiers), le curseur sur un fichier ou un dossier : la ligne « START :
  EFFACER OU DEPLACER » (depuis M109 : « START : EFFACER, DEPLACER OU
  RENOMMER ») s'affiche au-dessus des touches. START ouvre « QUE
  FAIRE DE CE FICHIER ? » : EFFACER ou DÉPLACER VERS… (haut et bas, A
  choisit, B annule). **Nulle part ailleurs** : ni à la racine, ni sur
  `XENONOS` lui-même, ni dans `Content`, ni dans un dossier vide.
- **EFFACER** : l'écran « ECRIRE SUR LE DISQUE DUR ? » (nom, dossier,
  taille), puis **A : EFFACER**. Un dossier qui contient encore quelque
  chose n'est pas proposé : « CE DOSSIER N'EST PAS VIDE : EFFACE D'ABORD
  CE QU'IL CONTIENT. » (Depuis M110, il est effacé avec tout ce qu'il
  contient : voir « Effacer un dossier plein ».)
- **DÉPLACER VERS…** (les fichiers seulement) : la liste des dossiers, lue
  sur le disque (`XENONOS` et ceux qui sont directement dedans, douze au
  plus), sans celui où est le fichier ; A choisit ; l'écran « DE … VERS
  … », puis **A : DEPLACER**.
- **La copie depuis la clé** : sur son écran de confirmation, **X : AUTRE
  DOSSIER** ouvre la même liste, lue sur le disque dur sans rien y écrire
  (la clé reste affichée). Le dossier du genre y est marqué « (PREVU) » ; A
  choisit et la confirmation revient avec ce dossier ; B revient sans rien
  changer. Sans X, la copie va comme avant dans le dossier du genre. Le
  choix est oublié en quittant l'écran.
- Après chaque écriture : le résultat, les secteurs écrits, « attends 30
  secondes » ; la liste est relue.

Les mêmes gardes qu'avant : la porte du pilote est ouverte seulement autour
de l'appel ; rien avec un programme ouvert (« UN PROGRAMME EST OUVERT : RIEN
N'A ETE FAIT ») ; le journal dit « EFFACEMENT CONFIRME » ou « DEPLACEMENT
CONFIRME » et le résultat, **jamais le nom du fichier ni des dossiers**.
Les essais à distance n'appuient jamais sur START (ni sur X, ni sur Y) dans
les pages des fichiers, et seulement sur B sur les écrans « ECRIRE SUR LE
DISQUE DUR ».

`tests/test_hdd_write.py` : START seulement dans `XENONOS` ; B à chaque
étape, rien d'écrit ; un fichier effacé (seuls le premier octet de sa fiche
et sa chaîne dans la table changent) ; un dossier vide effacé, un dossier
plein refusé ; un fichier déplacé puis ramené (seules les deux fiches
changent, le contenu relu) ; un nom déjà pris ; un disque qui refuse ; le
message d'un programme ouvert ; la copie vers un autre dossier et vers
`XENONOS` lui-même, B qui garde le dossier, le choix oublié ensuite, pas de
`XENONOS` à lister ; la porte refermée après chaque écriture ; qui appelle
quoi, le journal sans noms. `tests/test_essai.py` : START refusé dans les
pages des fichiers.

**Depuis M105**, la copie part aussi du disque : un fichier d'un CD de
données, ou une piste d'un CD audio en WAV, dans `XENONOS` seulement, par le
même écrivain (voir [DISQUE.md](DISQUE.md)).

### Renommer (M109)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M109 »), point 7
de [A-FAIRE.md](A-FAIRE.md). **Aucune nouvelle commande au disque dur.**

- **Dans `XENONOS`**, START sur un fichier ou un dossier : une ligne de
  plus, **RENOMMER** (la dernière : EFFACER, DÉPLACER VERS… pour un fichier,
  RENOMMER ; un dossier a EFFACER et RENOMMER).
- **Le clavier de l'écran** s'ouvre (le même que pour le mot de passe du
  wifi ; un clavier USB tape aussi), **le nom actuel déjà écrit** : X efface,
  A ajoute, START valide, B annule. Cet écran n'est jamais lu depuis le PC
  (comme les autres claviers).
- **Le nom est jugé avant tout** : lettres sans accent, chiffres, espace et
  `- _ . ( )` seulement, ni espace ni point au début ou à la fin, 42
  caractères au plus, différent de l'ancien. Sinon l'écran dit pourquoi :
  **A : CORRIGER** rouvre le clavier sur ce qui a été tapé, B annule.
- **L'écran « ECRIRE SUR LE DISQUE DUR ? »** : l'ancien nom, le nouveau, le
  dossier ; pour IMAGES, MUSIQUE, VIDEOS ou TEXTES, l'avertissement que les
  copies de ce genre n'iront plus dans ce dossier (X dans `XENONOS` en
  recrée un vide). **A : RENOMMER**, B annule.
- **Ce qui est écrit** (`xo_fatxw_rename`, `kernel/fatx_write.c`) : la
  fiche, en place — sa longueur et ses 42 octets de nom, **rien d'autre**
  (ni la chaîne, ni la taille, ni les dates) : **un seul secteur**, relu.
  Coupé par le courant, le fichier garde l'ancien nom ou le nouveau, jamais
  un mélange. Refusé : un nom déjà pris dans le dossier (majuscules et
  minuscules confondues ; changer seulement la casse est permis), `XENONOS`
  lui-même, tout ce qui est hors de `XENONOS`. Le même nom n'écrit rien.
- Les mêmes gardes qu'avant : la porte du pilote ouverte seulement autour
  de l'appel, rien avec un programme ouvert ; le journal dit « RENOMMAGE
  CONFIRME » et le résultat, **jamais l'ancien nom ni le nouveau**.

`tests/test_fatx_write.py` : des fichiers et des dossiers renommés, un nom
de 42 caractères, la casse seule, le nom d'une fiche effacée repris, le
même nom (rien d'écrit), puis effacés (tout rendu) ; les refus ; le courant
coupé et le disque qui ne garde pas l'écriture (l'ancien nom reste) ;
**huit défauts volontaires de plus**, chacun vu. `tests/test_hdd_write.py`
: tout le chemin (START, RENOMMER, le clavier sur le nom actuel, START, la
confirmation, A), un seul secteur et seuls les octets du nom changés, les
mauvais noms et A : CORRIGER, B à chaque étape, un nom pris, la casse seule,
un dossier (et l'avertissement), un disque qui refuse ; qui appelle quoi, le
journal sans noms. **Pas encore vu sur la console.**

**Essayé le 4 décembre 2026 par l'utilisateur, réussi** : une copie vers
un dossier choisi avec X, puis ce fichier déplacé et effacé avec START ;
le tableau de bord Xbox intact. Le journal n'a rien reçu pendant l'essai :
seuls les écrans ont été vus.

### Effacer un dossier plein (M110)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M110 »), point 8
de [A-FAIRE.md](A-FAIRE.md). **Aucune nouvelle commande au disque dur.**

- **Le même chemin** : dans `XENONOS`, START sur un dossier qui contient
  quelque chose, EFFACER.
- **Tout est lu et vérifié avant**, sans rien écrire (la porte du pilote
  reste fermée) : chaque fiche, chaque place, la chaîne de chaque fichier
  aussi longue que sa taille le dit, pas de boucle, huit niveaux, 256
  dossiers et 16 384 fiches au plus. **Un dossier abîmé ou trop grand est
  refusé avant tout** (« FICHIER OU DOSSIER INCOHERENT » ou « TROP DE
  FICHIERS, DE DOSSIERS OU DE NIVEAUX », puis « RIEN N'A ETE FAIT »).
- **L'écran « ECRIRE SUR LE DISQUE DUR ? »** : le nom, le dossier, ce qu'il
  y a dedans (fichiers, dossiers, taille), « XENONOS NE SAIT PAS LES
  RECUPERER ENSUITE » ; **A : TOUT EFFACER**, B annule.
- **Ensuite, une fiche après l'autre** (`xo_fatxw_delete_tree`) : la
  première du dossier, ou celle du premier dossier non vide en dessous ;
  chacune exactement comme un effacement simple (sa fiche marquée effacée,
  puis ses grappes rendues, sauf si une autre fiche part de la même
  grappe) ; **le dossier lui-même en dernier**. L'écran compte (« 3 SUR 7
  EFFACES »).
- **B arrête entre deux fiches** : ce qui est effacé le reste, ce qui reste
  est intact et se lit comme avant ; on peut recommencer plus tard. Une
  coupure de courant fait de même (au pire, des grappes marquées prises
  sans plus personne pour les lire : de la place perdue, rien d'abîmé).
- Les mêmes gardes : `XENONOS` lui-même et tout ce qui est hors de
  `XENONOS` refusés, rien avec un programme ouvert, le journal ne donne que
  des nombres (entrées, secteurs, secondes), **jamais un nom**.
- Pour aller plus vite, la chaîne d'un fichier est lue un secteur de la
  table à la fois au lieu d'une grappe à la fois (`chain_count`) : les
  mêmes vérifications.

`tests/test_fatx_write.py` : un dossier à trois niveaux effacé (seuls les
premiers octets des fiches et leurs chaînes dans la table changent, tout
rendu et repris ensuite), un dossier vide, les refus, sept sortes de
dommages (chaîne trop courte ou vers une grappe libre, nom trop long,
boucle, dossier sans grappe, trop profond, trop de dossiers) sans rien
écrire, B après deux fiches, le courant coupé à chaque écriture puis
l'effacement repris jusqu'au bout, une chaîne partagée avec une fiche hors
du dossier gardée ; **neuf défauts volontaires de plus**, chacun vu.
`tests/test_hdd_write.py` : tout le chemin (START, EFFACER, l'écran compté,
A), B puis la reprise, un dossier abîmé refusé avant tout ; qui appelle
quoi, le journal sans noms. **Réussi sur la console le 4 décembre 2026**,
par l'utilisateur : un dossier de `XENONOS` contenant un fichier (mis là
par un déplacement), « DEDANS : 1 FICHIER », puis « DOSSIER EFFACE AVEC
TOUT CE QU'IL CONTENAIT » ; le journal : 2 entrées, 4 secteurs écrits, en
moins d'une seconde ; X dans `XENONOS` l'a ensuite recréé vide ; le
tableau de bord Xbox intact.

## Nouveau dossier, plusieurs copies (V1.8.0)

Demandé par l'utilisateur le 5 décembre 2026.

- **BACK dans XENONOS** (à toute profondeur) : un nouveau dossier, dont le
  nom se tape au clavier de l'écran (les mêmes caractères que pour
  renommer, 42 au plus), puis sa confirmation et A. Un nom déjà pris dans
  le dossier est refusé avant toute écriture. L'écrivain du disque dur
  fait ce qu'il fait déjà pour les quatre dossiers de XENONOS : une grappe
  libre, sa place dans la table, une fiche dans le dossier, chaque secteur
  relu. Jamais hors de XENONOS.
- **Le clavier a un curseur** : LB et RB le déplacent dans le nom, on tape
  et on efface là où il est.
- **Plusieurs fichiers d'un coup** (marqués par RB ou LB sur la clé ou un
  disque), et **tout un CD** : un fichier après l'autre, chacun par la
  copie ordinaire ; un nom déjà pris devient « nom (2) » ; B arrête le
  fichier en cours (tout ce qu'il a pris est rendu) et la suite ; ce qui
  est déjà copié reste.

## Les places reprises et l'extinction qui attend (V1.47.0, M179)

- **La place d'une fiche supprimée est reprise**, dans XENONOS seulement.
  Jusqu'ici une nouvelle fiche allait toujours à la fin du dossier : un
  dossier de 256 places était « plein » après 256 créations, même vide. La
  première place supprimée est maintenant prise d'abord ; la fin du dossier
  ne bouge pas. Dans le dossier de la partition lui-même (où le noyau
  n'écrit que la fiche XENONOS), rien ne change : ce que d'autres y ont
  supprimé reste.
- La barrière ne change pas : un seul emplacement de 64 octets du dossier
  peut être écrit, celui que la recherche a trouvé, et il doit être une fin
  de dossier ou une fiche supprimée au moment de l'écriture.
- **L'extinction par le menu attend** ce qui reste des 30 secondes depuis la
  dernière commande d'écriture, et l'affiche. Le disque ne reçoit toujours
  aucune commande de vidage de son cache : il est laissé tranquille. Le
  bouton d'alimentation de la console, lui, n'attend rien : l'avertissement
  des écrans reste vrai.

Sur la console (V1.47.0, le 10 décembre 2026) : l'extinction a attendu
25 secondes après une copie de 85 Mo, compte à rebours affiché, et la
console s'est éteinte 30 secondes après la dernière écriture.