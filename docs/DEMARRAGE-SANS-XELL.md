# Démarrer sans XeLL (chemin B)

Choisi par l'utilisateur le 4 décembre 2026 (« Chemin B ») : se passer de
l'écran bleu de XeLL Reloaded, et de XeLL tout entier. Aujourd'hui la
console démarre ainsi : l'exploit (ABadAvatar, BadUpdate), FreeMyXe, puis
XeLL, qui lance `xenon.elf`.

## Ce que fait XeLL avant XenonOS

- **Sa première partie** (`work/xell-reloaded/source/lv1`) reprend les six
  fils du processeur au tableau de bord : elle place des sauts dans les
  vecteurs de l'hyperviseur, réveille les autres fils par le contrôleur
  d'interruptions, remet HRMOR à zéro, puis décompresse la seconde partie.
  Elle règle aussi des registres du processeur, dont **HID1** et **TSCR**,
  que nos règles interdisent : une décision de l'utilisateur sera
  nécessaire à l'étape 4.
- **Sa seconde partie** (l'écran bleu, `source/lv2/main.c`) prépare
  l'écran (`xenos_init` de libxenon), le son, le réseau et un serveur web,
  l'USB, le disque, le lecteur, la NAND ; **elle affiche les clés de la
  console** ; puis elle cherche `xenon.elf`.
- **FreeMyXe lance une image de 256 Kio exactement** (`xell-2f.bin`).
  XenonOS n'y tient pas, même compressé (environ 340 Kio en gzip, 265 Kio en
  xz) : il faudra un petit chargeur qui lit `xenon.elf` sur la clé.

## Les étapes

1. **M111 : XenonOS prépare l'écran lui-même**, avec le code de libxenon
   que XeLL utilise, essayé à la demande pendant que XeLL est encore là.
   Réussi le 4 décembre 2026. La liste détaillée de la suite : M112, plus
   bas.
2. **XenonOS n'a plus besoin du reste** de ce que XeLL prépare : d'abord la
   liste exacte, puis chaque partie refaite.
3. **Le petit chargeur de XenonOS** (clé USB, fichiers, chargement du
   noyau), essayé d'abord lancé par XeLL. **Réussi en M118** (plus bas).
4. **Le saut**, en trois pas (annoncés le 4 décembre 2026, plus bas ;
   **réussi le 4 décembre 2026**, M121) :
   M119, XenonOS prépare tout lui-même à chaque démarrage ; M120, l'image
   de 256 Kio construite sur le PC (la première partie de XeLL octet pour
   octet, notre chargeur à la place de l'écran bleu) ; M121, cette image à
   la place de `xell-2f.bin`, seulement avec l'accord exprès de
   l'utilisateur, l'original gardé.

Chaque étape est annoncée et écrite seulement sur sa décision.

## M111 : l'écran préparé par XenonOS

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M111 »).

- **Le code est celui de libxenon**, sans retouche : `xenos_init` et tout ce
  qu'il appelle (`drivers/xenos/xenos.c`, `xenos_edid.c`, les tables des
  modes et de la puce ANA, les messages ANA et I2C de `xenon_smc.c`,
  l'identification de `xb360.c`, les sorties générales de
  `xenon_gpio.c`). `scripts/xenos_from_libxenon.py` le recopie entre deux
  marques de `kernel/xenos_init.c` (jamais à la main) ; au-dessus, la
  couche sur laquelle il s'appuie (registres, messages, attentes).
- **Ce qu'il fait** : il écrit les registres de la puce graphique (mode,
  image à `0x1E000000`, la même adresse que XeLL), les sorties générales
  (`0xEA001020`, `0xEA001034`), et parle par le contrôleur d'alimentation
  à la puce ANA et au DDC de l'HDMI (message `0x11`). XeLL fait tout cela à
  chaque démarrage.
- **Le contrôleur** (`kernel/smc.c`) n'accepte le message `0x11` que pendant
  l'essai (`xo_smc_bridge_gate`), et seulement avec les sous-commandes que
  libxenon envoie (lire, écrire, verrouiller le DDC).
- **Jamais la NAND.** libxenon la lirait dans deux cas : le réglage de
  région d'un câble standard (péritel, composite...) et le genre de mémoire
  d'une Corona récente. L'essai les refuse **avant d'écrire quoi que ce
  soit** ; seuls l'HDMI, le composante HD et le VGA sont acceptés.
- **Une attente sans fin s'arrête** après 200 000 lectures du même
  registre, comptée ; les messages s'arrêtent après 20 000.
- **Où** : INFORMATIONS, X, LB (la page « PUCE GRAPHIQUE »), **A**, puis
  la question « PREPARER L'ECRAN SANS XELL ? », **A**. Jamais au
  démarrage, jamais avec un programme ouvert, jamais sur un appui venu du
  PC. L'image s'éteint quelques secondes puis revient ; la page dit le
  résultat (mode, écritures, messages, refus, attentes coupées) et le
  journal aussi, avec l'image avant et après.

`tests/test_xenos_init.py` : le texte de libxenon inchangé (SHA-256), et
pour quatre cartes (Trinity en HDMI, une Corona, composante HD, VGA) chaque
accès et chaque message **dans le même ordre que le texte original de
libxenon** exécuté sur PC derrière une couche écrite à part
(`tests/xenos_golden.json`) ; les refus sans rien écrire (câble composite,
vieille puce ANA, Corona et Winchester récentes, contrôleur muet) ; une
attente sans fin ; la porte du contrôleur ; **neuf défauts volontaires**,
chacun vu ; qui peut le lancer. **Réussi sur la console le 4 décembre 2026**, par
l'utilisateur : l'image s'est éteinte un instant puis est revenue normale ; le journal : « FAIT, MODE HDMI 720p », puce ANA 0x11, pont 0x60, 490 écritures, 3121 messages, aucun refus, aucune attente coupée, aucune assertion fausse, NAND jamais lue ; la même image avant et après (1E000000, 1280 x 720), 59,9 images par seconde ensuite.

## M112 : ce que XeLL prépare encore, point par point

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M112 ») : la liste
exacte, avant d'écrire la suite. **Un document seulement** : le noyau ne
change pas (il reste M111), rien n'est à essayer sur la console.

Sources lues : XeLL Reloaded `source/lv2/main.c` (commit b1bb00b, celui du
`xell-2f.bin` de FreeMyXe 1.2.1), `source/lv1/startup.S` et `main.c` ;
libxenon (commit 1334a0ff) ; le code de XenonOS M111. Les numéros sont ceux
des lignes de `lv2/main.c`.

### Ce que fait la seconde partie de XeLL (l'écran bleu)

| Ligne | Ce que fait XeLL | XenonOS aujourd'hui | Sans XeLL |
| --- | --- | --- | --- |
| 96 | **Les horloges des six fils** remises à zéro ensemble (`synchronize_timebases` : la base de temps arrêtée par `0x200611A0`, chaque fil met TBL et TBU à 0, puis elle repart) | S'en sert sans la régler (attentes, mesures, sommeil des fils) | **À refaire** si le tableau de bord ne les laisse pas déjà alignées ; à mesurer d'abord (lecture seule) |
| 99-101 | **Les interruptions du contrôleur d'alimentation** préparées : `0xEA00106C` = `0x01000000`, `0xEA001064` = `0x10`, `0xEA00105C` = `0x0C000000` | Écrit la première seulement, dans ses essais (M75 à M86) | **À refaire** : trois écritures, les valeurs de XeLL |
| 105, 107 | Le voyant remis à zéro, l'animation de démarrage du contrôleur | Rien (nos règles : jamais les voyants) | **Pas refait** : décoratif |
| 112 | **L'écran** (`xenos_init`) | **Fait en M111**, réussi le 4 décembre 2026 | Déjà prêt : à lancer au démarrage plutôt que par un bouton |
| 131 | **Le son** (`xenon_sound_init`) : le convertisseur remis à zéro par trois sorties générales, le son de l'HDMI allumé par onze écritures I2C (message `0x11`), le message `0x8D 01 01` au contrôleur, puis le contrôleur du son | Fait seulement la dernière partie (la table et les registres de `0xEA001600`) | **À refaire** : les sorties, les écritures I2C (comme en M111) et le message `0x8D` (nouveau : ton accord) |
| 133 | **La vitesse du processeur** (`xenon_make_it_faster`) : si elle n'est pas déjà au maximum, XeLL lit la NAND, met le ventilateur et la tension, change la vitesse | Rien | **Jamais refait** (tension, ventilateur, NAND : interdits). Venant du tableau de bord, elle devrait déjà être au maximum : à **vérifier** en lisant le registre que libxenon lit (`0x20061188`, `xenon_get_speed`), sans rien écrire |
| 137, 146 | La NAND : son contrôleur, puis les réglages (région, adresse réseau) | Rien | **Jamais** |
| 151, 154 | **Le réseau câblé** (`network_init` : la puce remise à zéro, l'adresse de la console prise dans la NAND) et un serveur web | Lit l'adresse que XeLL a écrite dans la puce ; suppose sa partie physique déjà réveillée | **À refaire** : la remise à zéro de libxenon ; l'adresse lue dans la puce telle que le tableau de bord l'a laissée, sinon une adresse locale (jamais la NAND, jamais au journal). Pas de serveur |
| 160 | L'USB (`usb_init`) | **Fait lui-même** (remise à zéro de chaque contrôleur OHCI, le EHCI selon libxenon) | Rien de plus, sauf l'arrêt (plus bas) |
| 166, 170 | **Le disque dur et le lecteur** (`xenon_ata_init`, `xenon_atapi_init`) : deux registres de configuration PCI chacun (`0xD0110060`/`0080`, `0xD0108060`/`0080`), un bit de `0xEA001318`/`0xEA001218`, une remise à zéro de chaque contrôleur | Les prend tels que XeLL les laisse (`kernel/hdd.c`, `kernel/dvd.c`) | **À refaire** : la préparation de libxenon, telle quelle |
| 185-199 | **Les fusibles et les clés de la console affichés** | Jamais | **Jamais** |
| 231 | La recherche de `xenon.elf` | — | Le petit chargeur (étape 3) |

### Au moment de lancer XenonOS

`elf_runFromMemory` (libxenon `drivers/elf/elf.c`) arrête d'abord le réseau
et l'USB (`shutdown_drivers` : `enet_quiesce`, `usb_shutdown` — les
interruptions coupées et les contrôleurs arrêtés), copie le noyau, vide les
caches, puis lâche les cinq autres fils à l'entrée + `0x60` et saute à
l'entrée (voir [BOOT.md](BOOT.md)). **Le petit chargeur devra faire de même.**

### Ce que fait la première partie de XeLL

Elle reprend les six fils au tableau de bord (des sauts dans les vecteurs de
l'hyperviseur, un réveil par le contrôleur d'interruptions), remet HRMOR à
zéro et règle HID0, HID1, HID4, HID6, TSCR et TTR (`init_regs`). **HID1 et
TSCR sont interdits par nos règles** : ton accord sera demandé à l'étape 4.

### Le point délicat : faire taire l'ancien système

Venant de XeLL, chaque appareil a été remis à zéro par lui. Venant du tableau
de bord, **ses appareils tournent encore** et certains écrivent seuls dans la
mémoire : la puce graphique (sa file de commandes, l'image affichée), le
réseau (ses anneaux de réception), l'USB (ses listes), le son (sa table), le
disque et le lecteur. Avant que XenonOS ne s'installe, chacun doit être
arrêté : c'est le travail de la première partie et du petit chargeur. La
plupart des remises à zéro ci-dessus le font déjà ; la puce graphique, elle,
est remise en ordre par `xenos_init` (M111) mais sa file de commandes du
tableau de bord est à étudier.

### L'ordre proposé (du plus sûr au plus délicat)

Chaque étape annoncée, écrite seulement sur décision, essayée à la demande
pendant que XeLL est encore là quand c'est possible :

1. **M113 : lire sans rien écrire** ce que XeLL laisse et dont XenonOS
   dépend (vitesse du processeur, horloges des fils, les trois registres du
   contrôleur), pour comparer plus tard avec ce que laisse le tableau de
   bord.
2. **M114 : le disque dur et le lecteur** préparés par XenonOS (le code de
   libxenon, comme en M111).
3. **M115 : le réseau câblé** préparé par XenonOS.
4. **M116 : le son de l'HDMI** (le message `0x8D` : ton accord).
5. **M117 : les horloges et les interruptions du contrôleur** réglées par
   XenonOS.
6. **M118 : le petit chargeur** (clé USB, fichiers, noyau), lancé d'abord
   par XeLL ; il fait taire chaque appareil avant de lancer XenonOS.
7. **M119 à M121 : le saut**, en trois pas (voir la partie M119).

Les étapes 2 à 5 rendent XenonOS indépendant de XeLL pendant que XeLL est
encore là : chacune s'essaie sans risque. Les étapes 6 et 7 sont le saut.

## M113 : le relevé de ce que le chargeur laisse

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M113 »). À chaque
démarrage, une fois, **rien n'est écrit** : XenonOS lit ce que le chargeur
(aujourd'hui XeLL) a laissé et l'écrit au journal, des lignes qui
commencent par « LAISSE AU DEPART » :

- **la vitesse du processeur** : le registre que lit libxenon
  (`xenon_get_speed`, `0x200_0006_1188`, ses 3 bits bas) ; 1 = pleine ;
- **le disque dur et le lecteur** : les deux mots de configuration et le mot
  de contrôle que libxenon règle en les préparant, avec « COMME LIBXENON »
  quand ils ont ses valeurs ;
- **les trois sorties du son** que libxenon lève pour remettre le son à zéro
  (`0xEA001020`, `0xEA001034`, `0xEA001038`, bit `0x1000`) ;
- **les horloges des six fils** : chaque fil lit la sienne entre deux
  lectures de celle du fil 0 ; dedans, elles sont alignées. La ligne dit
  lesquelles (un masque, 3F = toutes) et la largeur de la fenêtre.

Pas les registres du contrôleur d'alimentation : en lire certains efface ce
qu'ils tiennent. Pas l'adresse réseau. Le jour du démarrage sans XeLL, les
mêmes lignes diront ce que le tableau de bord a laissé.

`tests/test_leftover.py` : les dix places lues, exactement celles de
libxenon, aucune écriture ; la reconnaissance des valeurs de XeLL ; la
forme de `kernel/main.c` (une fois au démarrage ; chaque fil n'écrit que
son propre mot ; jamais l'adresse réseau).

**Vu sur la console le 4 décembre 2026** (M113, démarré par XeLL) :

| Ligne du journal | Ce qu'elle dit |
| --- | --- |
| `VITESSE DU PROCESSEUR 1 (PLEINE)` | Pleine vitesse : rien à faire, jamais à changer |
| `DISQUE DUR 00112400 C07231BE 00000300` | Le premier mot est celui de libxenon ; le deuxième aussi, **avec en plus le bit du haut** (`C0…` au lieu de `40…`), que le contrôleur lève sans doute lui-même ; les 4 bits bas du troisième sont à 0, comme libxenon les laisse. D'où « AUTREMENT » : à revoir avec la puce telle que le tableau de bord la laisse |
| `LECTEUR 00112400 C07231BE 00000300` | Exactement pareil |
| `SORTIES DU SON FFFF3330 00000000 00000000` | `0xEA001020` a le bit `0x1000` ; **`0xEA001034` et `0xEA001038` se lisent 0** alors que XeLL y écrit (`0x2300` par `xenos_init`, `0x1000` par le son) : ces deux registres ne se relisent sans doute pas comme on les écrit. Ils ne pourront pas servir de témoin |
| `HORLOGES DES FILS ALIGNEES 3F SUR 3F, FENETRE AU PLUS 1018 US` | Les six horloges sont alignées (la fenêtre d'une milliseconde vient de l'attente de la tâche) |

C'est le modèle : le jour du démarrage sans XeLL, les mêmes lignes diront ce
que le tableau de bord laisse, et la différence sera le travail des étapes
suivantes.

## M114 : le disque dur et le lecteur préparés par XenonOS

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M114 »), avec
trois nouveautés acceptées : la remise à zéro des deux contrôleurs, la
question d'identité générale au lecteur, les réglages de configuration.

- **Le code suit** `xenon_ata_init` et `xenon_atapi_init` de libxenon
  (`drivers/diskio/ata.c`), que XeLL exécute à chaque démarrage, pas à pas,
  avec les mêmes valeurs. **Il n'est pas recopié** : ce fichier vient de
  GRUB, sous GPL version 3 ou suivante, et XenonOS est sous GPL-2.0 ;
  `kernel/atainit.c` est écrit à part.
- **Pour chacun** (le disque à `0xEA001300`, le lecteur à `0xEA001200`) :
  deux mots de configuration (`0x00112400`, `0x407231BE`) et les quatre
  bits bas du mot de contrôle à 0 ; une pause (1 s, 0,2 s) ; IDENTIFY DEVICE
  (`EC`) ; le lecteur le refuse et reçoit INQUIRY (paquet `12`) ; la
  présence sur le port (`0x5A` écrit puis relu) ; la remise à zéro du
  contrôleur (registre de contrôle : 6, puis 2), son état relu comme
  libxenon.
- **Rien n'est lu ni écrit dans le contenu** du disque ou d'un disque ;
  aucune commande qui règle, formate ou verrouille ; jamais une clé.
  L'identité lue est effacée aussitôt (le numéro de série du disque y est).
  Une attente qui ne finit pas s'arrête, comptée.
- **Où** : INFORMATIONS, **X** (la page « MATERIEL DE LA CONSOLE »), **A**,
  la question « PREPARER LE DISQUE ET LE LECTEUR SANS XELL ? », **A**.
  Jamais au démarrage, jamais avec un programme ouvert, jamais sur un appui
  venu du PC. Le service du disque est arrêté d'abord (Y sur la page
  « ALIMENTATION » le remet). La page et le journal disent le résultat de
  chacun.

`tests/test_atainit.py` : chaque accès, dans l'ordre de libxenon, pour un
disque, un lecteur, un port vide de chaque côté (pas de remise à zéro
alors) ; un appareil jamais prêt (les attentes coupées) ; **sept défauts
volontaires**, chacun vu ; qui peut le lancer. **Réussi sur la console le 4
décembre 2026**, par l'utilisateur : « DISQUE DUR : PREPARE, IDENTITE DONNEE » (erreur d'identité 0) et « LECTEUR : PREPARE, A REPONDU A INQUIRY » (erreur d'identité 4 : il refuse IDENTIFY, comme prévu), aucune attente coupée ; ensuite le disque dur lu (FATX), une image affichée, un CD lu (d'abord « pas encore prêt » le temps qu'il tourne, 11 lectures redemandées, puis normalement) ; rien d'anormal à l'écran.

## M115 : le réseau câblé

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M115 »). En
comparant `enet_open` de libxenon (`drivers/lwip/xenon/netif/enet.c`) avec
`kernel/enet.c` : **XenonOS prépare déjà lui-même** la puce réseau (remise
à zéro, filtres, files de paquets, le transceiver trouvé à l'une de ses
deux adresses, relancé quand le câble manque). Il ne dépend de XeLL que
pour deux choses :

- **l'adresse de la console**, que XeLL écrit dans la puce après l'avoir
  lue dans la NAND : XenonOS la relit dans la puce ; sans XeLL, il relira
  ce que le tableau de bord y laisse, et si elle n'est pas valable il prend
  déjà une adresse locale. Jamais la NAND ;
- **le transceiver sorti de son sommeil** par deux sorties générales
  (`0xEA001020`, `0xEA001034`, bit `0x10`). M113 a montré que `0xEA001034`
  se relit 0 alors que XeLL y écrit : y écrire à l'aveugle pourrait effacer
  les réglages de l'écran et du son. **On n'y touche pas** ; venant du
  tableau de bord, qui se sert du réseau, il devrait déjà être réveillé.

**M115 n'ajoute donc aucune commande** : une ligne de plus au relevé du
démarrage, « LAISSE AU DEPART : RESEAU », avec ce que la mise en route a
trouvé : l'adresse de la console trouvée ou non (**jamais sa valeur**), le
transceiver et son adresse (0 ou 1), le câble, une relance éventuelle. Le
jour du démarrage sans XeLL, elle dira tout de suite si le réseau marche.

`tests/test_net.py` : ce qui est trouvé, avec et sans câble, sans adresse,
sans transceiver, le même ordre d'accès qu'avant. **Vu sur la console le 4
décembre 2026** : « LAISSE AU DEPART : RESEAU, ADRESSE TROUVEE, TRANSCEIVER EN 1, PAS DE CABLE, RELANCE » (démarré sans le câble, comme d'habitude).

## M116 : le son de l'HDMI

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M116 »), avec le
nouveau message `8D 01 01` au contrôleur d'alimentation.

- Comme `xenon_sound_init` de libxenon : **si l'écran est en HDMI** (son
  EDID, lu comme `xenos_init` le lit), les **onze réglages I2C** de la puce
  HDMI (`0x214` = `0x11` … `0x2DF` = `0x10`), dans le même ordre, puis le
  message **`8D 01 01`** (sans attendre de réponse, comme libxenon). Le
  contrôleur du son, XenonOS le préparait déjà.
- **Pas les trois sorties générales** du son analogique : deux ne se
  relisent pas (M113) et libxenon les change en les relisant ; l'HDMI n'en
  a pas besoin.
- **Pour un câble HDMI seulement** (sinon rien n'est écrit) ; un écran DVI
  (sans son) ne reçoit que le message `8D`.
- Le contrôleur (`kernel/smc.c`) n'accepte `8D 01 01` que pendant l'essai,
  porte ouverte.
- **Où** : le menu principal, l'entrée « ESSAI DU SON », **X**, la question
  « PREPARER LE SON SANS XELL ? », **A** ; puis les quatre notes d'essai.
  Jamais au démarrage, avec un programme ouvert ou depuis le PC.

`tests/test_hdmi_sound.py` : les onze messages et le `8D` dans l'ordre de
libxenon pour un écran HDMI ; le `8D` seul pour un écran DVI ; rien pour un
autre câble ou un contrôleur muet ; le `8D` refusé hors essai ; **six
défauts volontaires**, chacun vu. **Réussi sur la console le 4 décembre 2026**,
par l'utilisateur : « SON HDMI : FAIT, CODE 0 » ; câble 1F, puce ANA 0x11, écran reconnu HDMI, 11 réglages, aucun raté, 3104 messages (la lecture de l'EDID) ; puis les quatre notes, entendues comme d'habitude.

## M117 : les interruptions du contrôleur, et les horloges laissées telles

Décidé par l'utilisateur le 4 décembre 2026 (« Oui » à l'annonce de M117).

- **Les trois réglages du contrôleur d'alimentation** que XeLL fait à son
  début (`source/lv2/main.c`, lignes 99 à 101) : `0xEA00106C` =
  `0x01000000`, `0xEA001064` = `0x10`, `0xEA00105C` = `0x0C000000`, dans cet
  ordre, **une fois à chaque démarrage**, après le relevé et avant que le
  service du contrôleur ne démarre ; jamais lus avant (en lire certains
  efface ce qu'ils tiennent). Aujourd'hui XeLL vient de les écrire : rien ne
  change. Le journal le dit (« CONTROLEUR : INTERRUPTIONS PREPAREES COMME
  XELL »).
- **Les horloges des six fils ne sont pas remises à zéro** : M113 les a vues
  alignées, et les remettre à zéro pendant que XenonOS tourne dérèglerait
  toutes ses mesures du temps. Si un jour, sans XeLL, le relevé dit qu'elles
  ne le sont plus, elles le seront dans la première partie du démarrage,
  avant XenonOS, là où XeLL le fait.

Avec M117, **XenonOS refait tout ce que XeLL prépare pour lui** (sauf ce qui
est exclu : la NAND, les clés, le serveur, les voyants, la vitesse, les
sorties générales). Restent le petit chargeur (M118) et le saut (M119).

`tests/test_smc_preinit.py` : par la forme (ce code ne tourne pas sur PC),
les trois écritures, leurs valeurs et leur ordre, rien de lu, une fois au
démarrage, au bon moment ; **cinq défauts volontaires**, chacun vu. **Vu sur la
console le 4 décembre 2026** : « CONTROLEUR : INTERRUPTIONS PREPAREES COMME XELL (3 REGLAGES) » ; ensuite le service du contrôleur démarré comme d'habitude, les températures lues, le tiroir ouvert et fermé (messages 61, 63, 60, 64, 62).

## M118 : le petit chargeur de XenonOS

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M118 »).

- **Deux fichiers sur la clé pour l'essai** : `xenon.elf` devient le petit
  chargeur (`build/xenon-loader.elf`) et **`NOYAU.ELF`** est XenonOS
  lui-même (`build/xenon.elf`), un fichier nouveau. XeLL lance le chargeur
  comme il lançait XenonOS ; le chargeur lit `NOYAU.ELF` et lance XenonOS.
  XeLL ne connaît pas le nom `NOYAU.ELF` : **si le menu de XenonOS
  apparaît, c'est le chargeur qui l'a lancé.**
- **Ce qu'il fait** (`loader/loader.c`), dans l'ordre : il démarre l'USB
  avec le code de XenonOS (`kernel/usb.c`, `kernel/ehci.c`), attend la clé
  (10 secondes au plus), cherche `NOYAU.ELF` à la racine avec le lecteur FAT
  de XenonOS (`kernel/fat.c`), le vérifie puis le met en place
  (`loader/elfload.c`), rend le code copié visible au processeur, arrête
  l'USB comme `usb_shutdown` de libxenon (les mêmes écritures, dans le même
  ordre), puis lâche les six fils **comme `elf_run` de libxenon** : les
  fils 1 à 5 à l'entrée + `0x60` (r3 = leur numéro, r4 = cette adresse,
  r5 = 0), le fil 0 à l'entrée, en 64 bits, en mode réel, r3 = l'adresse de
  l'arbre matériel que XeLL lui avait donnée, r4 = l'entrée, r5 = 0.
- **Ce qu'il vérifie avant d'écrire le premier octet** : un exécutable
  PowerPC 32 bits ; l'entrée à `0x00100000` ; chaque partie chargée dans la
  fenêtre du noyau [`0x00100000`, `0x00400000`), sans chevauchement, lue
  dans le fichier ; l'entrée dans une partie exécutable ; la marque de
  XenonOS « _arg » à l'entrée + 4 ; 4 Mio au plus. Ce qui manque au fichier
  (la BSS, la réserve) est mis à zéro, comme le fait XeLL.
- **Où il vit** : à 16 Mio (`0x01000000`), loin de la fenêtre du noyau, de
  l'arbre matériel (`0x05FE0000`) et de ce que XeLL utilise pour lancer un
  programme (`0x07F80000` et au-dessus) ; tout entier, pile comprise, sous
  17 Mio.
- **Ce qu'il ne touche pas** : l'écran (celui de XeLL reste affiché
  jusqu'au départ de XenonOS), le disque dur, le lecteur, le réseau, la
  NAND, le contrôleur d'alimentation, les registres du processeur. La clé
  USB, il la lit seulement.
- **Sa taille** : 42 Kio chargés, **23 Kio compressé** (gzip) : il tiendra
  dans l'image de 256 Kio de M119, à côté de la première partie.
- **S'il échoue**, il s'arrête là où il est (`loader_stage` dit où, sans
  rien afficher) : l'écran de XeLL reste figé. Il suffit alors de remettre
  XenonOS comme `xenon.elf` sur la clé (le fichier
  `XenonOS-m118-xenon.elf`), depuis le PC.
- XeLL écrit aussi ses arguments à l'entrée + 8 ; le chargeur, non : XenonOS
  ne les lit pas (la place reste à zéro, comme dans le fichier).

`tests/test_loader.py` : la partie qui juge et place le noyau, compilée pour
le PC, met le vrai `build/xenon.elf` en place octet par octet (ce qui manque
au fichier à zéro, rien d'autre touché) ; **dix-sept fichiers abîmés**
(pas un ELF, 64 bits, petit-boutiste, autre processeur, pas exécutable,
entrée ailleurs, en-têtes d'une autre taille, aucun en-tête, lu ailleurs,
sous la fenêtre, au-delà, plus dans le fichier qu'en mémoire, au-delà du
fichier, deux parties au même endroit, pas XenonOS, trop grand, trop court)
refusés sans rien écrire ; un fichier coupé en cours de lecture vu ;
**dix défauts volontaires**, chacun vu. Par la forme : l'entrée et le
départ comme XeLL, l'arrêt de l'USB de libxenon avant le saut, le nom du
fichier, rien d'autre que la clé ; sa taille et sa place. **Réussi sur la
console le 4 décembre 2026**, par l'utilisateur : « XENONOS M118 » au journal, puis tout comme d'habitude (mémoire, écran, USB, manette, Wi-Fi, relevé identique à M117, réserve vide, son, disque dur, une image) ; le menu à l'écran, l'écran bleu de XeLL pas plus long.

## M119 : XenonOS prépare tout lui-même à chaque démarrage

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M119 »). Premier
des trois pas du saut :

- **M119** : ce que XenonOS faisait seulement sur un bouton d'essai, il le
  fait à chaque démarrage.
- **M120** : l'image de 256 Kio, construite et vérifiée sur le PC seulement.
  `xell-2f.bin` (FreeMyXe 1.2.1) a deux parties : la première (16 Kio, dont
  10 676 octets utiles) reprend les fils au tableau de bord, puis
  décompresse la seconde (l'écran bleu, 200 012 octets en gzip) et la lance
  comme notre chargeur s'attend à l'être (le fil 0 à l'entrée, r3 = 0 ; les
  autres à l'entrée + `0x60`, r3 = leur numéro). On garde la première partie
  **octet pour octet** : ses réglages du processeur (HID1, TSCR) restent
  ceux d'aujourd'hui, faits par le code de XeLL, et XenonOS n'en écrit
  aucun. Notre chargeur remplace l'écran bleu ; la taille (256 Kio) et le
  pied de page restent.
- **M121** : cette image à la place de `xell-2f.bin` dans
  `BadUpdatePayload`, seulement sur l'accord exprès de l'utilisateur,
  l'original gardé sur le PC.

Ce que fait M119, **dans l'ordre de XeLL** (`source/lv2/main.c`) :

1. **Le relevé d'abord** (M113) : ce que le chargeur laisse est lu avant
   que XenonOS ne prépare quoi que ce soit, puis écrit au journal plus tard.
2. **Les trois réglages du contrôleur** (M117, lignes 99 à 101), avant
   l'écran, comme XeLL.
3. **L'écran** (M111, ligne 112), avant que XenonOS n'affiche quoi que ce
   soit. Ensuite les dix registres que XenonOS lit à son entrée sont relus
   (lecture seule) ; si l'écran préparé ne convient pas, XenonOS prend
   l'écran tel qu'il l'a trouvé, comme avant M119.
4. **Le son de l'HDMI** (M116, ligne 131), sans les quatre notes.
5. **Le disque dur et le lecteur** (M114, lignes 166 et 170), juste avant
   que le menu ne réponde, le service du disque pas encore démarré.

Le journal dit tout, après le relevé (« ECRAN : PREPARE AU DEMARRAGE … »,
« SON HDMI : … », « DISQUE ET LECTEUR : … »). Les boutons d'essai restent.
Avec XeLL, rien ne devrait changer, sauf l'écran qui s'éteint un instant au
démarrage et le menu qui arrive quelques secondes plus tard ; sans l'écran
bleu (M121), personne d'autre ne le ferait.

`tests/test_boot_prepare.py` : par la forme (ce code ne tourne pas sur PC),
l'ordre de XeLL, le relevé d'abord, chaque préparation une fois au
démarrage, les registres relus les mêmes que ceux de l'entrée, chacun dans
son champ, rien d'écrit en les relisant, le repli sur l'écran trouvé, le
journal, pas de notes au démarrage ; **dix défauts volontaires**, chacun vu.
Les trois préparations elles-mêmes tournent sur le PC dans leurs essais
(`test_xenos_init`, `test_hdmi_sound`, `test_atainit`). **Réussi sur la
console le 4 décembre 2026**, par l'utilisateur : l'écran « FAIT, MODE HDMI 720p » (490 écritures, 3120 messages, aucun raté), pris tel que préparé ; le son de l'HDMI « FAIT » (11 réglages) ; le disque dur et le lecteur préparés ; puis la manette, les quatre notes, le disque dur et une image comme d'habitude. À l'écran : noir un instant, puis le menu. Appris au passage : le journal garde 48 lignes en attendant le réseau ; avec les lignes de M119, les trois premières (le titre, « BONJOUR », la taille de l'écran) se sont perdues avant que le Wi-Fi ne se connecte.

## M120 : l'image de 256 Kio, sur le PC seulement ; un journal plus grand

Décidé par l'utilisateur le 4 décembre 2026 (« Oui, écris M120 »).

**L'image** (`scripts/xell_image.py`, `build/xell-xenonos.bin`) :

- **les 16 premiers Kio** : la première partie de XeLL, recopiée **octet
  pour octet** depuis le `xell-2f.bin` de FreeMyXe 1.2.1 (le fichier entier
  et ses 16 premiers Kio sont reconnus à leur empreinte SHA-256 ; sinon le
  script n'écrit rien) ;
- **à 16 Kio** : notre petit chargeur, le même fichier que celui essayé en
  M118 (`build/xenon-loader.elf`), compressé en gzip (26 155 octets, pour
  245 744 permis) ;
- des zéros, puis **le pied de page** de XeLL (seize « x ») : 262 144 octets
  en tout, comme l'original.

Ce que la première partie de XeLL en fera (lu dans `source/lv1/main.c`) :
elle vérifie l'en-tête gzip (`1F 8B 08 00`), décompresse dans un tampon
de 1 Mio, place chaque **section** marquée « à charger » à son adresse (les
sections vides mises à zéro), puis lâche les fils 1 à 5 à l'entrée +
`0x60` (r3 = leur numéro) et le fil 0 à l'entrée (r3 = 0) : ce que notre
chargeur attend. Notre chargeur était jusqu'ici placé par ses **segments**
(par XeLL en M118) : placé par ses sections, chaque octet utile est le
même ; seuls trois petits trous de remplissage (des zéros entre deux
sections, 3 988 octets) ne sont pas écrits, et rien ne s'en sert.

`tests/test_xell_image.py` : l'original passe les mêmes vérifications (elles
décrivent donc bien la première partie) ; l'image garde la première partie,
la taille et le pied de page ; elle se décompresse comme le fera XeLL en
notre chargeur, octet pour octet ; placée par sections, chaque octet est
celui de ses segments ; l'entrée et son contrat (« _arg », le saut à
l'entrée + `0x60`). **Quinze images abîmées**, chacune refusée pour sa
propre raison ; une trop grande et une qui déborderait le tampon de 1 Mio
refusées. Les suppositions du script sont relues dans le source de XeLL
(`main.c`, `Makefile`). Le script ne touche jamais la clé.

**Rien n'est mis sur la clé** : remplacer `xell-2f.bin` est M121, sur
l'accord exprès de l'utilisateur.

**Le journal** garde maintenant **128 lignes** en attendant le réseau
(48 jusqu'ici ; 8 Kio de mémoire en plus) : avec M119, ses trois premières
lignes se perdaient avant que le Wi-Fi ne se connecte. **Vu sur la console
le 4 décembre 2026** : le journal commence par « XENONOS M120 », « BONJOUR ! NOYAU DEMARRE » et la taille de l'écran, plus rien de perdu ; les préparations du démarrage comme M119 ; à l'écran, noir un instant puis le menu. Le `xell-2f.bin` de la clé (lu
seulement) est bien l'original dont l'image est faite (même empreinte).

## M121 : le saut, sans l'écran bleu

Décidé par l'utilisateur le 4 décembre 2026, par son accord exprès (« Oui,
remplace xell-2f.bin »). **Réussi sur la console le 4 décembre 2026.**

**Sur la clé** (la seconde clé XENONOS ; l'autre garde le XeLL normal) :
`BadUpdatePayload/xell-2f.bin` est l'image de M120 (relue identique) ; les
neuf autres fichiers du dossier comparés identiques avant et après ;
`xenon.elf` est le petit chargeur, `NOYAU.ELF` XenonOS. **L'original** a
été sauvegardé depuis la clé elle-même sur le PC
(`outputs/sauvegarde-xell-2026-12-04/xell-2f.bin`, relu identique) : pour
retrouver XeLL, il suffit de le recopier.

**La chaîne** : le tableau de bord, l'exploit, FreeMyXe, puis la première
partie de XeLL (inchangée), **notre petit chargeur**, XenonOS. Plus d'écran
bleu, plus de clés de la console affichées.

**Ce que l'utilisateur a vu** : l'image figée un moment, noir un instant,
puis le menu de XenonOS ; **plus rapide qu'avec l'écran bleu** ; la manette
et le son normaux.

**Ce que le tableau de bord laisse** (le relevé du journal, comparé à XeLL) :

| Quoi | Avec l'écran bleu de XeLL | Sans (M121) |
| --- | --- | --- |
| L'écran affiché | `1E000000`, 1280 × 720 (celui de XeLL) | `1FC59000`, 960 × 720 (celui du tableau de bord) |
| Disque dur et lecteur (mot de réglage) | `00112400 C07231BE 00000300` | `00112400 E07231BE 00000300` |
| Vitesse du processeur | pleine | pleine |
| Horloges des six fils | alignées | alignées (fenêtre 1 019 µs) |
| Sorties générales du son | `FFFF3330 0 0` | les mêmes |
| Réseau câblé | adresse trouvée, transceiver en 1 | le même |

XenonOS a préparé l'écran (« FAIT, MODE HDMI 720p », 490 écritures, 3 120
messages, aucun raté), puis l'a pris tel que préparé ; le son de l'HDMI
(« FAIT », 11 réglages) ; le disque et le lecteur ; ensuite la clé, le
récepteur des manettes, le Wi-Fi, les deux étapes de la protection, les
services du contrôleur et du disque, comme d'habitude. **M119 était donc
nécessaire** : l'écran laissé par le tableau de bord n'est pas celui que
XenonOS sait utiliser, et sans sa propre préparation il n'aurait rien
affiché.

## M123 : le logo dès le chargeur

Décidé par l'utilisateur le 5 décembre 2026 (« Oui, écris M123 »).

- **Le petit chargeur prépare l'écran** quand il n'est pas déjà prêt : les
  trois réglages de XeLL au contrôleur (M117), puis `xenos_init` de libxenon
  et ses messages au contrôleur derrière leur porte (le même code que
  XenonOS, M111). Un écran déjà comme libxenon le laisse (celui de XeLL,
  avec l'autre clé) est gardé tel quel.
- Puis il montre **le logo, « CHARGEMENT » et une barre de quatre pas** :
  la clé trouvée, `NOYAU.ELF` trouvé, XenonOS placé, l'USB arrêté.
- Sans écran utilisable, il ne dessine rien : XenonOS prépare alors l'écran
  lui-même, comme avant.
- **XenonOS ne prépare plus l'écran s'il le trouve déjà prêt** : celui du
  chargeur ou celui de XeLL ; il n'y a donc plus de second passage au noir.
  Le journal le dit (« ECRAN : DEJA PRET AU DEPART… »), et dit aussi d'où il
  part (« DEPART : SANS L'ECRAN BLEU DE XELL » quand XeLL n'a passé que sa
  première partie, qui donne 0 dans r3). Le son de l'HDMI reste préparé par
  XenonOS.
- Le chargeur grandit : 107 Kio chargés, **42 609 octets compressés** (place
  permise : 245 726) ; tout entier sous `0x0102BD60`. L'image de 256 Kio est
  refaite (`build/xell-xenonos.bin`, la première partie de XeLL toujours
  identique) et repasse toutes les vérifications de M120.

`tests/test_loader.py` : par la forme, l'écran préparé seulement s'il n'est
pas prêt, les trois réglages avant `xenos_init`, le logo d'abord puis les
quatre pas avant le saut, rien d'autre que la clé et l'écran.
`tests/test_boot_prepare.py` : XenonOS garde un écran prêt (deux défauts
volontaires de plus). `tests/test_logo.py` : le mot sous la barre
(« CHARGEMENT », un mot trop long coupé, un défaut de plus).
`tests/test_xell_image.py` : la nouvelle image. **Réussi sur la console le
5 décembre 2026**, par l'utilisateur : le logo avec « CHARGEMENT », puis avec « DEMARRAGE », sans nouveau passage au noir ; puis le lanceur, la manette et le son normaux ; l'image figée du début à peu près aussi longue (c'est maintenant la première partie de XeLL et la préparation de l'écran, avec la lecture de l'EDID, qui la font durer). Au journal : « DEPART : SANS L'ECRAN BLEU DE XELL », « ECRAN : DEJA PRET AU DEPART, PAS PREPARE UNE SECONDE FOIS ».
