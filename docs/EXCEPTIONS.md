# Console texte et écran d'erreur (M3)

## Pourquoi

Jusqu'à M2, une faute du processeur laissait l'écran figé sans explication :
le processeur partait dans les anciens gestionnaires de XeLL, qui ne sont plus
valides une fois notre noyau lancé. Avant d'écrire un pilote USB pour la
manette, le noyau doit pouvoir dire où et pourquoi il s'est arrêté.

## Console texte

`kernel/console.c` gère une grille de caractères dessinée dans le framebuffer
hérité : lignes qui défilent, retour à la ligne automatique, six couleurs,
nombres décimaux et hexadécimaux, et une ligne d'état fixe en bas (le compteur).
Seules les cellules dont le contenu change sont redessinées. Une marge de 5 %
est laissée de chaque côté, car les téléviseurs rognent parfois les bords.

| Largeur de l'image | Échelle | Exemple |
| --- | --- | --- |
| 1280 et plus | 3 | 1280×720 : 64 colonnes, 23 lignes + état |
| 640 à 1279 | 2 | 640×480 : 48 colonnes, 23 lignes + état |
| moins de 640 | 1 | 320×240 : 48 colonnes, 23 lignes + état |

Les minuscules sont affichées en majuscules ; un caractère sans dessin
apparaît comme un rectangle. `kernel/screen.c` compose l'écran de démarrage,
la ligne du compteur et le rapport d'exception. Ces trois fichiers n'accèdent
à aucun matériel et sont exécutés tels quels par les tests PC.

## Vecteurs d'exception

Base vérifiée dans libxenon `1334a0ff…` : `startup_from_xell.S` règle
`HRMOR = 1 << 63`, `drivers/elf/elf_run.S` ne le modifie pas avant de lancer
l'ELF, et `devkitxenon/app.lds` place la section `.except` au début de l'image
(adresse virtuelle `0x80000000`, soit le début de la RAM). Les vecteurs
d'exception du processeur sont donc en RAM physique, de `0x100` à `0x17ff`,
aux mêmes adresses de mode réel que celles que le noyau utilise déjà.

Après le premier affichage, le noyau copie dans chaque emplacement de vecteur
(tous les `0x80` octets de `0x100` à `0x1780`) trois instructions :
sauver r3, charger le numéro du vecteur, sauter à `xo_exception_entry`
(saut absolu, vérifié dans l'ELF par `verify_elf.py`). Les lignes de cache
sont ensuite publiées (`dcbst`, `icbi`). **Seule de la RAM est écrite** :
aucun registre de périphérique, aucune mémoire persistante.

`arch/powerpc/vectors.S` enregistre alors le vecteur, SRR0, SRR1, DAR, DSISR,
LR, CTR, r0, r1, r3, r4 et PIR, repasse en mode réel 32 bits sur une pile
séparée de 8 Kio, puis `xo_crash_main` affiche le rapport sur fond rouge et
arrête le noyau. Une seconde exception pendant le rapport arrête simplement
le processeur, sans effacer le premier rapport.

Toute exception est fatale : il n'y a ni reprise, ni interruptions (elles
restent masquées), ni pile d'appels affichée.

## Version d'essai

`build/xenon-crashtest.elf` est le même noyau avec une faute volontaire : il
affiche cinq lignes numérotées par seconde (le défilement devient visible vers
la cinquième seconde), puis exécute une instruction invalide à dix secondes.
Résultat attendu : écran rouge « EXCEPTION 00000700 », « PROGRAMME », et une
adresse SRR0 de la forme `00000000 001xxxxx`. Ce fichier sert uniquement à
vérifier le rapport d'erreur sur la console ; il se copie sous le nom
`xenon.elf` le temps de l'essai.

## Limites

- Non exécuté sur console au moment de la rédaction : l'emplacement réel des
  vecteurs et l'entrée en exception ne sont établis que par lecture des sources.
- Si cette hypothèse était fausse, l'essai de faute laisserait l'écran figé
  sur les lignes d'essai au lieu de passer au rouge ; le noyau normal, lui,
  ne serait pas affecté tant qu'aucune faute ne survient.
- Les cinq autres threads matériels n'ont pas leur propre pile d'exception ;
  ils sont à l'arrêt et une faute de leur part n'est pas attendue.
- Les valeurs sont celles du premier niveau d'exception ; une erreur machine
  peut laisser des registres peu fiables.

## Interruptions : la minuterie (M40)

Jusqu'à M39 le noyau n'avait aucune interruption : il scrutait tout en
boucle, et toute entrée dans un vecteur était une faute fatale. M40
ajoute la première interruption, celle de la minuterie du processeur
(le « décrémenteur »), **éteinte au démarrage** : on l'allume depuis la
page « Matériel » (Y), et elle reste alors allumée jusqu'à l'extinction.
Tant que l'essai sur console n'est pas concluant, le noyau démarre donc
exactement comme avant.

### Ce qui se passe à l'allumage (`irq_test` dans `kernel/main.c`)

1. Le registre LPCR est lu : si la minuterie de l'hyperviseur pouvait
   interrompre elle aussi (bit le plus faible), rien n'est tenté, car le
   noyau n'a pas d'entrée pour elle. XeLL laisse ce bit à zéro.
2. Les vecteurs `0x500` (interruption d'un appareil) et `0x900`
   (minuterie) reçoivent trois instructions qui mènent à
   `xo_interrupt_entry` au lieu du rapport d'erreur. Tous les autres
   vecteurs restent des fautes fatales.
3. Le fil 0 dit au contrôleur d'interruptions de retenir toutes les
   interruptions des appareils (priorité `0x7C` écrite à `0x50008`), comme
   libxenon le fait avant d'endormir un fil. Aucun pilote ne s'en sert
   encore.
4. Le décrémenteur est chargé pour un centième de seconde, celui de
   l'hyperviseur est repoussé au plus loin, puis le bit « interruptions »
   de l'état du processeur est mis sur le fil 0 seulement.
5. Le noyau compte les interruptions pendant une seconde : 100 attendues.
   S'il n'en vient aucune, tout est remis comme avant.

### L'entrée (`arch/powerpc/cpu.S`)

Une interruption peut tomber n'importe où, y compris au milieu d'un accès
à un registre d'appareil, qui se fait en 64 bits. L'entrée :

- sauve **tous** les registres, sur 64 bits, dans un cadre de 512 octets
  propre au fil ;
- passe en 32 bits sur une pile à part (4 Kio par fil) et appelle
  `xo_interrupt` ;
- repasse en 64 bits, remet tout en place et rend la main par `rfid`.

`xo_interrupt` ne fait que recharger le décrémenteur et compter. Les
décisions (`kernel/irq.c`) sont exécutées telles quelles par les tests
PC ; l'entrée en assembleur, elle, ne l'est pas.

### Règles pour le code exécuté dans une interruption

- Ni écran, ni appareil, ni réseau, ni mémoire que le code interrompu
  peut être en train de modifier : seulement des compteurs et les
  registres du processeur. Seule exception, depuis M71 et pendant l'essai
  du signal : deux registres du contrôleur, dans le bloc du fil lui-même
  (étape 1, plus bas).
- Jamais de calcul à virgule ni vectoriel (leurs registres ne sont pas
  sauvés).
- Tout code qui charge SRR0/SRR1 puis fait `rfid` doit s'exécuter
  interruptions masquées (c'est le cas au démarrage et dans le rapport
  d'erreur).

### Si quelque chose d'inattendu arrive

Une interruption autre que la minuterie (un appareil qui en demande une
malgré l'étape 3) ne peut pas être servie : le noyau ne sait pas encore
l'acquitter, et elle reviendrait sans fin. L'entrée rend alors la main
**avec les interruptions masquées** : la minuterie s'arrête, le noyau
continue comme avant, et la page comme le journal le disent (« VECTEUR
0500 »). Toute autre entrée dans un vecteur reste une faute, avec son
écran rouge.

### Ce qui manque pour les interruptions des appareils (étude, 1er décembre 2026)

Relecture de XeLL et de libxenon, sans rien écrire ni télécharger. Le
contrôleur a un bloc de registres par fil, à `0x20050000` plus `0x1000`
par fil.

Ce que ces deux sources montrent :

- le réglage de chaque fil (XeLL, `lv1/main.c`) : `0x7C` en `+0x70`, `0x7C`
  en `+0x08` (la priorité, que XenonOS écrit déjà), puis le masque du fil
  en `+0x00` ;
- des signaux envoyés d'un fil à d'autres : `0x140078` ou `0x3E0078`
  écrits en `+0x10` ;
- la remise à zéro de ces signaux (XeLL : écriture en `+0x68`, puis
  lecture de `+0x50` jusqu'à `0x7C`) ; au réveil après un changement de
  vitesse, libxenon écrit en `+0x50` ce qu'il lit en `+0x60`. Ce
  changement de vitesse ne doit **jamais** être exécuté ici.

Ce qu'elles ne montrent pas :

- comment **servir** une interruption : le code de libxenon pour le
  vecteur `0x500` écrit seulement « Irq », sans répondre au contrôleur ;
- comment l'USB, le son, le réseau et le retour d'image sont **reliés** au
  contrôleur, et quel numéro correspond à chacun.

Le noyau ne devine pas des écritures dans le matériel. Le fichier trouvé
pour les connaître est décrit ci-dessous.

### Ce que montre Linux (lu le 1er décembre 2026)

Avec l'accord de l'utilisateur (« telecharge ce que tu a besoin »), un seul
fichier a été téléchargé : `2.6.21/linux-2.6.20-xenon.diff`, du dépôt
public `Free60Project/linux-kernel-xbox360`. Ses 25 428 octets et son
empreinte sont ceux publiés par GitHub ([SOURCES.md](SOURCES.md)). Il est
rangé dans `work/linux-xenon`, hors du projet et des archives. Linux est
sous licence GPL : seules des informations sur le matériel sont reprises
ici, **aucun code n'est recopié ni exécuté**.

**Recevoir une interruption** (bloc du fil, à `0x20050000` plus `0x1000`
par fil) :

| Registre | Rôle selon Linux | Déjà utilisé par XeLL ou libxenon |
| --- | --- | --- |
| `+0x00` | masque du fil (1 décalé du numéro du fil) | oui, même calcul |
| `+0x08` | priorité : ce qui n'est pas au-dessus est retenu ; relu après chaque écriture | oui : `0` et `0x7C` écrits, relecture aussi |
| `+0x10` | envoie un signal : fils visés dans les bits 16 et plus, numéro du signal dans les bits du bas | oui, mais avec d'autres fils visés (`0x140078`, `0x3E0078`) |
| `+0x50` | numéro de l'interruption en attente ; **la lire la retire** ; `0x7C` : aucune | oui, lu par XeLL |
| `+0x60` | `0` écrit pour une interruption sans pilote | seulement lu, par libxenon (changement de vitesse) |
| `+0x68` | fin d'une interruption : `0` | oui, `0` écrit par XeLL |
| `+0x70` | `0x7C` au réglage | oui, même valeur |

**Les numéros des appareils** (ce sont aussi leurs priorités) : gestionnaire
d'alimentation `14`, mémoire flash `18`, disque dur `20`, lecteur de disque
`24`, USB `2C`, `30`, `34` et `38` (deux contrôleurs lents, deux rapides),
décodeur audio `40`, son `44`, réseau câblé `4C`, puce graphique `58`,
horloge `74`. Signaux entre fils : `08`, `10`, `70`, `78` (tous en
hexadécimal). D'autres numéros, pour des fonctions internes, sont aussi
donnés.

**Relier un appareil au processeur.** Le pont, à `0xEA000000`, a seize
registres de 32 bits, de `+0x10` à `+0x4C`, un par ligne. `0` coupe la
ligne. Linux relie un appareil au fil 0 avec `0x0800180` combiné au
quart de son numéro. Au démarrage, il écrit aussi dans les quatre
premiers registres du pont (`+0x00`, `+0x04`, `+0x0C`) et dans deux
registres à `0xE1040074` et `0xE1040078`. Quelques appareils demandent une
écriture de plus quand ils interrompent (puce graphique, pont, horloge).
**XeLL et libxenon ne font aucune de ces écritures**, sauf dans le
registre de l'horloge (`0xEA00106C`), où XeLL écrit une autre valeur.

Ce qu'il ne faut pas en conclure :

- ce fichier date de **2007**. Les consoles Slim (comme celle de
  l'utilisateur) sont plus récentes : leur pont peut être différent. Le
  même dépôt a des versions plus récentes (la dernière fait 185 279
  octets), pas téléchargées ;
- son auteur y note que les **seconds fils** de chaque cœur se comportaient
  mal, et Linux ne les démarrait pas. XenonOS les utilise sans problème
  dans ce qui a été essayé, mais il ne leur a encore jamais confié
  d'interruption d'appareil ;
- il ne contient **rien de particulier sur la minuterie** : il ne dit pas
  pourquoi une tâche sans fin n'est pas arrêtée (essai LB de TACHES).
  Avant de lancer XenonOS, XeLL remet à zéro puis relance l'horloge des
  six fils. L'essai M41 a montré que la minuterie de chacun des fils 1
  à 5 le réveille. Une minuterie arrêtée sur le fil 4 est donc peu
  probable, mais cela ne prouve pas qu'elle **interrompt une tâche**.

Jusqu'à M70, rien n'était écrit dans le noyau. Écrire dans un registre ou
avec une valeur que XeLL et libxenon n'écrivent pas demande un **deuxième
accord**, écriture par écriture. Étapes possibles, à choisir séparément :

1. **un signal d'un fil à un autre** : les seuls registres du contrôleur
   suffisent, sans aucun appareil ; seule la liste des fils visés
   changerait dans l'écriture du signal. Ce serait aussi un second moyen
   d'interrompre un fil, si la minuterie n'y arrive pas ;
2. **un seul appareil**, après avoir vérifié les registres du pont pour ce
   modèle de console.

La première est faite en M71 (ci-dessous), vers le fil 0 lui-même.

### Étape 1 : le fil 0 s'envoie un signal (M71)

Choisie par l'utilisateur le 2 décembre 2026 (« Ligne 1 (interruptions) »,
puis « ok pour tout », après l'annonce de chaque écriture). Aucun
appareil : le fil 0 apprend à **recevoir** une interruption venue du
contrôleur, à lire son numéro et à la **terminer**.

Page « Processeur », touche **LB**, jamais au démarrage
(`signal_trial`) :

1. Le seuil d'entrée du fil 0 (`+0x08`) passe de `0x7C` à **`0x74`** :
   les signaux (`0x78`, `0x7C`) passent, tous les appareils (`0x74` et
   moins) restent retenus. **Valeur nouvelle, accord de l'utilisateur.**
2. Cent fois, une à la fois : le signal `0x78` est envoyé **au seul fil
   0** (`0x00010078` en `+0x10`). **Destinataire nouveau, accord de
   l'utilisateur** ; XeLL et libxenon envoient le même signal à d'autres
   fils. Le noyau attend au plus un centième de seconde qu'il arrive.
3. Dans l'interruption (vecteur `0x500`), et seulement pendant l'essai :
   le numéro en attente est lu (`+0x50`, ce qui le retire, comme XeLL le
   lit), puis le signal est terminé (`0` en `+0x68`, comme XeLL). Ce sont
   les deux seuls registres qu'une interruption touche ici, ceux du bloc
   de son propre fil.
4. Le seuil revient à `0x7C`, puis, un centième de seconde plus tard,
   l'essai est fini.

Un autre numéro que `0x78` ou `0x7C`, ou plus de 200 signaux, n'est pas
servi : comme avant, le fil 0 repart interruptions coupées, la minuterie
s'arrête, et la page comme le journal le disent. La page « Processeur »
donne le nombre de signaux reçus sur cent et le temps mis, du plus rapide
au plus lent.

**Sur la console (M71, 2 décembre 2026)** : le premier signal est arrivé en
une microseconde, et le processeur a rendu la main comme prévu. Mais
l'interruption suivante a apporté un autre numéro : le fil 0 est reparti
interruptions coupées, et la minuterie s'est arrêtée. Ce numéro n'était
pas noté. **M72** le garde, avec le nombre de signaux reçus avant lui, et
l'affiche sur la page « Processeur » et dans le journal (renvoyé à chaque
mesure de la page, car une ligne peut se perdre en route). Aucune écriture
de plus.

**Sur la console (M72)** : le numéro était **`0x74`, l'horloge**, entrée
juste après que le premier signal a été terminé par `0` en `+0x68`. Elle
attendait déjà (XeLL la relie au processeur), mais n'était entrée ni quand
le seuil est passé à `0x74`, ni avant ce signal. Le plus probable : `+0x68`
termine l'interruption **et règle le niveau du fil à la valeur écrite**.
Avec `0`, tout ce qui attend entre.

**M73** termine donc chaque signal avec **`0x74`** en `+0x68`, la valeur que
XeLL écrit lui-même à cet endroit pour retirer ses signaux en gardant les
appareils dehors. Ce n'est pas une valeur nouvelle pour ce registre.

**Sur la console (M73, 2 décembre 2026)** : 100 signaux reçus sur 100, en
une microseconde au plus, minuterie intacte. L'étape 1 est faite ; ce que
fait `+0x68` est confirmé.

### Étape 2 : lire les lignes du pont (M74)

Choisie par l'utilisateur le 2 décembre 2026 (« Étape 2 (le pont) », puis
« Oui, lis-les ») : **des lectures seulement**, car ni XeLL ni libxenon ne
lisent ces registres. Page « Processeur », touche **RB**, jamais au
démarrage (`bridge_page`) :

- les seize registres de 32 bits du pont, de `0xEA000010` à `0xEA00004C`,
  un par ligne, sont lus (comme les autres registres de cette zone,
  octets à l'envers) ;
- la page montre pour chacune son appareil d'après Linux, sa valeur brute
  et, si elle n'est pas nulle, le numéro que Linux y mettrait (les six
  bits du bas, fois quatre) ; le journal reçoit les seize valeurs ;
- **rien n'est écrit**, ni dans ces lignes, ni en `+0x00`, `+0x04`, ni en
  `0xEA00106C`, ni dans le BIU : chacune de ces écritures demanderait son
  propre accord.

D'après Linux : ligne 0 l'horloge, 1 le lecteur de disque, 2 le disque
dur, 3 le gestionnaire d'alimentation, 4 à 7 les quatre contrôleurs USB,
10 le réseau, 11 le décodeur audio, 12 le son, 13 la mémoire flash ;
8, 9, 14 et 15 aucun appareil. Linux relie une ligne au fil 0 avec
`0x00800180` combiné au quart du numéro de l'appareil. La page dira si ta
console suit la même disposition.

**Sur la console (M74, 2 décembre 2026)** : oui. Les douze appareils sont
sur les lignes et aux numéros de Linux, et XeLL les laisse toutes reliées.
Les bits du milieu semblent dire le fil visé (`0x100` le fil 0 pour
l'horloge et le gestionnaire d'alimentation, `0x400` le fil 2, `0x1000` le
fil 4) : ce n'est pas vérifié. Le détail est dans
[VALIDATION.md](VALIDATION.md).

### Étape 3 : l'horloge servie pendant une seconde (M75)

Choisie par l'utilisateur le 2 décembre 2026 (« Oui, étape 3 », puis « Oui,
les deux », après l'annonce de chaque écriture). C'est le **premier vrai
appareil** servi par interruption. Page du pont, touche **A**, jamais au
démarrage (`clock_trial`) :

1. Le niveau du fil 0 passe à **`0x70`** : l'horloge (`0x74`) et les signaux
   entrent ; le gestionnaire d'alimentation (`0x14`) et tous les autres
   appareils restent retenus. **Valeur nouvelle, accord de l'utilisateur.**
2. Pendant une seconde, à chaque interruption de l'horloge :
   - **dans l'interruption**, le noyau prend seulement son numéro et la
     termine à `0x74` (la valeur de XeLL), ce qui retient l'horloge ;
   - **puis, hors de l'interruption**, la boucle du fil 0 l'acquitte comme
     Linux (**`0` en `0xEA00106C`**, accord de l'utilisateur) et la laisse
     entrer de nouveau (niveau `0x70`).
3. À la fin : le niveau revient à `0x7C`, puis `0xEA00106C` reprend la
   valeur que XeLL y met à son démarrage (`0x01000000`).

Aucun appareil n'est touché dans l'interruption : la règle ne change pas.
Au-delà de 5 000 interruptions, ou pour un autre numéro, le fil 0 repart
interruptions coupées, comme avant. La page du pont donne le nombre
d'interruptions de l'horloge en une seconde et le nombre d'acquittements ;
le journal, aussi l'écart entre la première et la dernière.

Ce que la console dira : si l'horloge revient régulièrement (et à quelle
fréquence), si le `0` de Linux l'éteint au lieu de l'acquitter (une seule
fois), ou s'il ne fait rien (5 000 d'un coup, puis interruptions coupées).

**Sur la console (M75, 2 décembre 2026)** : l'horloge est entrée **deux
fois**, à moins d'une milliseconde d'écart, acquittées toutes les deux,
puis plus rien jusqu'à la fin de la seconde. Pas de ligne orange, pas
d'arrêt ; le gestionnaire d'alimentation est resté dehors et a continué à
répondre comme avant. Juste après l'essai, la ligne 0 du pont valait
`0080019D` au lieu de `01C0019D` ; trente secondes plus tard, de nouveau
`01C0019D`.

Ce qu'on en tire, **sans que ce soit vérifié** :

- le `0` de Linux n'acquitte pas une horloge rapide : il semble
  l'**arrêter**, et la valeur de XeLL la remettre en marche (`0x01000000`
  écrit à l'endroit vaut sans doute `1` pour l'appareil, qui lit les
  octets dans l'autre sens) ;
- les bits `0x01400000` d'une ligne du pont semblent dire « l'appareil
  demande » : ils sont à 1 pour les appareils que personne ne sert ;
- la deuxième entrée est sans doute la même demande vue une seconde fois,
  l'arrêt n'étant pas encore arrivé à l'appareil.

La fréquence de l'horloge reste inconnue : entre quelques millisecondes
et trente secondes.

### Étape 4 : le gestionnaire d'alimentation servi par interruption (M76)

Choisie par l'utilisateur le 2 décembre 2026 (« Étape 4 (le SMC) », puis
« Oui, écris M76 », après l'annonce de chaque écriture). Aucun code de
référence ne le sert par interruption : libxenon lit ses messages à chaque
tour, et les notes Linux n'ont pas de pilote pour lui. Page Alimentation,
touche **A**, jamais au démarrage (`smc_trial`), pendant dix secondes :

1. L'horloge est d'abord arrêtée par le `0` de Linux en `0xEA00106C`, comme
   M75 l'a montré (valeur acceptée pour M75, accord redonné pour cet essai).
2. Le niveau du fil 0 passe à **`0`**, celui de Linux : tout ce qui va au
   fil 0 entre. **Valeur nouvelle, accord de l'utilisateur.**
3. À chaque interruption du gestionnaire d'alimentation (`0x14`) :
   - **dans l'interruption**, le noyau prend seulement son numéro et la
     termine à `0x74` (la valeur de XeLL), ce qui le retient ;
   - **puis, hors de l'interruption**, la boucle du fil 0 lit ses messages
     exactement comme la boucle principale l'a toujours fait (les lectures
     de libxenon), et le laisse entrer de nouveau (niveau `0`).
4. Si l'horloge arrive quand même (une demande déjà en route), elle est
   comptée et laissée passer, sans rien écrire ; plus de deux fois, l'essai
   s'arrête.
5. À la fin : niveau `0x7C`, puis `0x01000000` en `0xEA00106C` (la valeur
   de XeLL).

Rien n'est envoyé au gestionnaire d'alimentation, et aucun appareil n'est
touché dans l'interruption. Pour un autre numéro, ou au-delà de 5 000
demandes, le fil 0 repart interruptions coupées, comme avant. Les messages
lus pendant l'essai sont gardés, puis montrés par la page comme d'habitude.

Ce que la console dira : s'il ne demande que lorsqu'un message attend (une
interruption par appui sur éjection), ou s'il demande tout le temps (5 000
d'un coup, puis interruptions coupées : il faudrait alors un acquittement
qu'on ne connaît pas encore).

**Sur la console (M76, 2 décembre 2026)** : c'est le second cas. Le
gestionnaire d'alimentation demande **tout le temps**, même sans message :
5 000 interruptions d'un coup, aucune avec un message à lire, puis le fil 0
est reparti interruptions coupées, comme prévu. Lire ses messages ne le fait
donc pas taire : il lui faut un acquittement, ou un masque, qu'aucun code
de référence présent ici ne montre. Rien d'autre n'a bougé : l'heure est
toujours lue par la question habituelle, la page continue de vivre.

L'horloge, arrêtée d'abord, est entrée **une fois** : la demande déjà en
route, prévue par l'essai. Cela confirme ce que M75 laissait penser : le
`0` de Linux l'arrête, et une seule demande déjà partie passe encore.

Pour aller plus loin, il faudrait connaître l'acquittement du gestionnaire
d'alimentation. XeLL écrit deux autres valeurs dans la même zone à son
démarrage (`0xEA001064` et `0xEA00105C`, « irqs preinit, SMC related »),
sans dire ce qu'elles font : elles ne sont pas écrites par XenonOS. En
attendant, ses messages restent lus à chaque tour, comme avant.

### Étape 4, suite : l'acquittement de Linux (M77)

Choisie par l'utilisateur le 2 décembre 2026 (« il faut chercher
l'acquittement », puis « Oui, télécharge » et « Oui, écris M77 »). Le
pilote du gestionnaire d'alimentation de Linux 2.6.24 (Free60, fichier
téléchargé avec son accord : faits seulement, rien de copié) dit comment
il l'acquitte : à chaque interruption, il lit son état en `0xEA001050`, ne
garde que le bit `0x10000000` (« un message est arrivé ») et le réécrit en
`0xEA001058`. Ses messages sont lus ensuite, comme nous le faisons. Ce
pilote envoie aussi au démarrage un message qui allume la façade :
XenonOS ne l'envoie jamais.

Ce qu'on en tire, **sans que ce soit vérifié** : ce bit reste allumé tant
qu'on ne l'a pas réécrit, ce qui expliquerait les 5 000 demandes de M76 ;
la valeur que XeLL écrit en `0xEA001064` désigne ce même bit, vu par
l'appareil, et sert sans doute à autoriser cette interruption.

L'essai de M76 reste le même, avec deux nouveautés acceptées une par une :

1. **lire `0xEA001050`** (comme Linux) : avant l'essai, à chaque demande,
   et après ;
2. **réécrire en `0xEA001058` le bit gardé** (`0x10000000`, ou `0` s'il
   est éteint), par la boucle du fil 0, **jamais dans l'interruption**,
   avant de lire les messages.

Ce que la console dira : une demande tout de suite (le bit resté allumé,
sans message), puis une par appui sur éjection, avec son message ; ou, si
l'acquittement ne fait rien, les 5 000 de M76 et les interruptions
coupées. Le journal donne l'état avant et après l'essai.

**Sur la console (M77, 2 décembre 2026)** : **ça marche.** En dix
secondes, 12 interruptions, toutes servies, aucune coupure : le
gestionnaire d'alimentation est **le premier appareil vraiment servi
par interruption**. L'état valait `0x10000000` avant l'essai (le bit
resté allumé, comme supposé) et `0` après. Les deux appuis sur éjection
ont donné cinq messages du tiroir, tous lus et gardés, puis montrés par la
page. Ensuite, la lecture habituelle, la minuterie (100 en une seconde)
et les signaux (100 sur 100) ont continué comme avant.

Sur les 12 interruptions, 6 avaient le bit allumé (l'ancien, puis les
cinq messages) et ont été acquittées ; les 6 autres sont arrivées juste
après chacune, le bit déjà éteint. Ce qu'on en tire, **sans que ce soit
vérifié** : l'acquittement n'est pas encore arrivé à l'appareil quand la
boucle laisse entrer de nouveau, et la même demande est vue une seconde
fois (comme l'horloge en M75). Relire l'état après l'avoir écrit, avant
de laisser entrer, devrait le faire disparaître (voir l'étape 5 : ce
n'est pas sûr).

### Étape 5 : le gestionnaire d'alimentation servi en continu (M78)

Choisie par l'utilisateur le 2 décembre 2026 (« Oui, annonce-le », puis
« Oui, écris M78 », après l'annonce de chaque écriture). Ce que cela
apporte, honnêtement : les messages n'arrivent pas plus vite qu'avec la
lecture à chaque tour ; c'est l'apprentissage d'un appareil servi **en
continu** (ce qui comptera pour le réseau et l'USB), et la façon de savoir
ce qui arrive d'autre au fil 0 sur la durée.

Page Alimentation, touche **Y**, jamais au démarrage (`smcserve_start`,
`smcserve_turn`, `smcserve_stop`) :

1. **En marche** : l'horloge arrêtée, le niveau du fil 0 à `0`, et cela
   tant que l'interrupteur est en marche. L'interruption prend le numéro
   et le retient (fin à `0x74`), comme dans l'essai de l'étape 4.
2. Ensuite, **à chaque tour de la boucle** (`step`), hors de
   l'interruption : l'acquittement de Linux, puis **une seconde lecture de
   l'état** juste après, puis la lecture des messages, puis le niveau `0`
   de nouveau. La lecture habituelle des messages, à chaque tour, attend
   pendant ce temps.
3. **À l'arrêt** (Y de nouveau) : niveau `0x7C`, puis `0x01000000` à
   l'horloge, comme XeLL l'avait laissé.
4. **Retour tout seul à la lecture habituelle**, tout remis de même : si un
   autre numéro arrive (le fil 0 coupe alors ses interruptions, comme
   avant), si l'horloge revient plus de deux fois, au-delà de 200 demandes
   en une seconde, et avant chacun des essais (LB, l'horloge, A sur la page
   Alimentation).

La seconde lecture de l'état, sans que ce soit vérifié : dans M77, la
lecture des messages venait déjà après l'acquittement et avant le niveau
`0`. Une écriture pas encore arrivée n'explique donc sans doute pas, à elle
seule, les demandes vues deux fois ; M78 les compte (« DOUBLES ») pour le
savoir.

Rien n'est envoyé au gestionnaire d'alimentation, aucun nouveau registre
n'est touché, rien n'est fait dans l'interruption au-delà de prendre le
numéro et la terminer. La page et le journal donnent les demandes, les
acquittements, les messages et les doubles ; le journal les redonne chaque
minute tant que l'interrupteur est en marche.

**Sur la console (M78, 2 décembre 2026)** : **réussi.** L'interrupteur
est resté en marche **195 secondes**, arrêté à la demande, sans aucun
autre numéro, sans avalanche, et l'horloge n'est entrée qu'une fois (la
demande déjà en route). Pendant ce temps, l'utilisateur a lancé des
programmes de la clé (sur les fils 2 et 4) et **CUBE3D avec la 3D** :
rien de la puce graphique ni d'aucun autre appareil n'est arrivé au fil
0. Ensuite, la minuterie (100), les signaux (100 sur 100) et la réserve
(2 014 Ko, intacts) étaient comme avant.

- 190 demandes, 95 acquittées, 15 messages lus, **95 doubles** : chaque
  demande est encore vue deux fois, **même avec la seconde lecture**.
  Ce n'est donc pas une écriture en retard ; ce qu'on en tire, sans que
  ce soit vérifié : le contrôleur d'interruptions (ou le pont) remet la
  même demande une fois. C'est sans danger : une interruption de plus,
  qui ne trouve rien.
- 95 acquittements pour 15 messages : la plupart des demandes viennent
  des réponses aux questions du noyau lui-même (l'heure, chaque seconde
  sur la page Alimentation, et les températures), que la question lit
  elle-même.

### Étape 5, suite : en marche dès le démarrage (M79)

Choisie par l'utilisateur le 2 décembre 2026 (« M79 », puis « Oui, écris
M79 »). Le service de l'étape 5 se met en marche **tout seul, une fois par
démarrage** (`smcserve_boot`), vers dix secondes : après la minuterie, la
clé rapide, le Wi-Fi et la protection de la mémoire, depuis le menu
principal, jamais avec un programme ouvert, ni le fil 0 en sommeil, ni la
minuterie arrêtée. Les écritures sont celles de M78, pour toute la session.

Rien d'autre ne change : Y l'arrête et le remet en marche ; il s'arrête
tout seul pour les mêmes raisons et avant chaque essai ; **une fois arrêté,
il ne repart pas tout seul**. Si un autre numéro arrive un jour, le fil 0
coupe ses interruptions comme il l'a toujours fait : la minuterie reste
alors arrêtée jusqu'au redémarrage, la page le dit en orange et le journal
donne le numéro.

**Sur la console (M79, 2 décembre 2026)** : **réussi**, joué à distance
par l'outil d'essais. Au démarrage, le journal dit « MISE EN MARCHE AU
DEMARRAGE » juste après la protection de la mémoire ; 37 secondes plus
tard, la page dit « MARCHE » sans que Y ait été touché (24 demandes, 12
acquittées, 12 doubles : toujours une de plus par demande). Le contrôle de
santé a réussi ensuite ; son essai des signaux (LB) a arrêté le service
« POUR UN ESSAI » après 73 secondes, comme prévu, et un autre essai à
distance l'a remis en marche avec Y. **La ligne 1 du tableau du
processeur est faite pour son premier appareil.**

## Les appareils suivants, un par un

Choisi par l'utilisateur le 2 décembre 2026 (« oui mais je veux faire les
choses dans l'ordre pour que tout soit maîtrisé à 100 % pour la suite de
l'OS », puis « Oui, commence par le pont »). L'ordre : le pont, le disque
dur, le lecteur de disque, le son, le réseau câblé, l'USB, l'écran. Chaque
appareil passe par les mêmes étapes que le gestionnaire d'alimentation :
regarder sans rien changer, un essai court, en continu, au démarrage. Le
décodeur audio et la mémoire flash ne sont pas touchés.

### Étape 1 : le pont (M80)

Ce que disent les références : Linux relie une ligne au fil 0 avec
`0x00800180` plus le quart du numéro (« connects a PCI IRQ to CPU #0 »),
et la débranche avec `0` ; le bit `0x100` désigne donc le fil 0 (et,
sans que ce soit vérifié, `0x400` le fil 2 et `0x1000` le fil 4). Ni XeLL
ni libxenon n'écrivent dans ces lignes : ce que M74 a lu y a été mis avant
XeLL, au démarrage de la console.

L'essai, accepté écriture par écriture (« Oui ») : page du pont, touche
**Y**, jamais au démarrage (`bridge_orient`). Le service en continu du
gestionnaire d'alimentation s'arrête d'abord, comme avant chaque essai.

1. La ligne du disque dur (ligne 2, `0xEA000018`) est lue.
2. **La valeur de Linux y est écrite** : `0x00800188`, reliée au fil 0.
3. Elle est relue tout de suite, puis un dixième de seconde plus tard.
4. **La valeur lue au début y est remise**, puis relue.

Aucune commande n'est envoyée au disque pendant ce temps, aucune autre
ligne n'est touchée, et le fil 0 retient tout (niveau `0x7C`) : rien ne
peut entrer. Ce que la console dira : si la ligne garde ce qu'on y écrit,
quels bits ne dépendent pas de l'écriture (ils diraient ce que fait
l'appareil), et si la remise redonne exactement la valeur d'origine.

**Sur la console (M80, 3 décembre 2026)** : **réussi**, joué à distance.
Avant : `01C00488`. Écrite : `00800188`. **Relue : `00800188`, et encore
`00800188` un dixième de seconde plus tard.** Remise : `01C00488`, comme
avant. Rien n'est entré, aucun numéro inattendu.

Ce qu'on en tire :

- la ligne garde **exactement** ce qu'on y écrit, valeur de Linux
  comprise : l'orienter vers le fil 0 est possible ;
- les bits `0x01400000` (ceux que M75 a vus tomber puis revenir sur la
  ligne de l'horloge) ne sont pas remis par le disque, au repos, en un
  dixième de seconde. Sans que ce soit vérifié : ils disent « une
  demande attend », l'appareil les allume quand il demande et les éteint
  quand on l'acquitte, et une écriture les pose ou les efface aussi.
  Celle du disque attendait depuis le démarrage, comme le bit du
  gestionnaire d'alimentation avant M77. Relier la ligne avec la valeur
  de Linux efface donc cette vieille demande.

### Étape 2 : le disque dur, regardé (M81)

Choisie par l'utilisateur le 3 décembre 2026 (« oui hdd », puis « Oui,
écris M81 »). Ce que disent les références : Linux traite le disque comme
un disque ATA ordinaire (son interruption s'acquitte en relisant l'état du
disque ; le bit `nIEN` du registre de contrôle la coupe ou l'autorise), et
place ce registre à `0xEA00130A` ; libxenon, que XeLL lance au démarrage,
le place à `0xEA001320` et le laisse à `2`, la valeur qui **coupe**
l'interruption. Les deux références ne disent donc pas la même adresse.

L'essai, page du pont, touche **LB**, jamais au démarrage (`hdd_look`),
**en lecture seule pour le disque** :

1. le registre de contrôle est **lu** aux deux adresses (la lecture de
   `0xEA00130A`, que seul Linux fait, acceptée par l'utilisateur ; celle de
   `0xEA001320`, libxenon la fait déjà) ;
2. la ligne 2 du pont reçoit la valeur de Linux, ce qui efface sa vieille
   demande (M80) ; le fil 0 retient tout, rien n'entre ;
3. **une identification** est demandée au disque, la commande que le noyau
   a déjà ;
4. la ligne est relue : si « une demande attend » est revenu, le disque a
   levé son interruption tel que XeLL le laisse ; sinon, elle est coupée ;
5. les deux adresses sont relues, puis la ligne reprend sa valeur.

Rien n'est écrit dans le disque ni dans son registre de contrôle ;
`kernel/hdd.c` ne change pas.

**Sur la console (M81, 3 décembre 2026)** : **réussi**, joué à distance.

- `0xEA00130A` (l'adresse de Linux) se lit **`50`** avant et après :
  « prêt », ce qu'un état ATA de repos doit dire. C'est bien là le
  registre de contrôle (en lecture, l'état de secours).
- `0xEA001320` (celle de libxenon) se lit **`00`** : ce n'est pas un
  état de disque. Sans que ce soit vérifié : c'est le registre de
  commande des transferts directs, et le « 6 puis 2 » de libxenon n'a
  jamais atteint le registre de contrôle du disque.
- Ligne 2 : `01C00488` avant, `00800188` vidée, **`01C00188` après
  l'identification : le disque a demandé.** Son interruption n'est donc
  **pas coupée** tel que XeLL le laisse, et une demande allume bien les
  bits `0x01400000` de sa ligne (ce que M80 supposait). Remise
  `01C00488`, comme avant.

Pour l'étape suivante, il n'y aura donc **rien à écrire dans le
disque** : sa ligne reliée au fil 0, le niveau ouvert, son interruption
viendra ; elle s'acquitte en relisant son état, ce que le pilote fait
déjà.

Un défaut d'affichage vu pendant l'essai : avec la ligne « DISQUE DUR
(LB) », la page du pont a une ligne de trop et remonte d'un rang ; son
titre disparaît. Les essais à distance la reconnaissent par sa ligne
d'aide en attendant la correction.

### Étape 3 : le disque dur servi par interruption, neuf commandes (M82)

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M82 », puis
« Oui, écris M82 »). M81 ayant montré que le disque lève déjà son
interruption, **rien n'est écrit dans le disque**. Page du pont, touche
**RB**, jamais au démarrage (`hdd_trial`), environ une seconde :

1. le service en continu s'arrête (comme avant chaque essai), puis
   l'horloge (comme dans les essais M76 et M77) ;
2. la ligne du disque est reliée au fil 0 (valeur de Linux, qui efface sa
   vieille demande) ;
3. **le niveau du fil 0 passe à `0x14`** : le disque (`0x20`) entre, le
   gestionnaire d'alimentation (`0x14`) reste retenu. **Valeur nouvelle,
   accord de l'utilisateur** ;
4. une identification puis huit lectures du premier secteur de la zone des
   données (celui de « XTAF »), les deux commandes que le noyau a déjà :
   à chaque demande du disque, l'interruption ne prend que le numéro et le
   retient (fin à `0x74`) ; le pilote relit l'état du disque comme il l'a
   toujours fait, ce qui l'acquitte ; après chaque commande, le niveau est
   rouvert, une milliseconde à la fois, tant qu'il arrive encore quelque
   chose (au plus quatre fois : de quoi compter une demande vue deux fois,
   comme celles du gestionnaire d'alimentation) ;
5. à la fin : niveau `0x7C`, la ligne reprend sa valeur, l'horloge celle
   de XeLL.

Un autre numéro, plus de 1 000 demandes, ou l'horloge qui revient : comme
avant. La page du pont, qui débordait d'une ligne depuis M81, perd ses
lignes vides ; la page Alimentation dit en une ligne ce qu'elle disait en
deux.

**Sur la console (M82, 3 décembre 2026)** : **réussi**, joué à distance.
**Le disque dur est servi par interruption** : 9 commandes, toutes
réussies, **10 interruptions** (« PAR COMMANDE 1 2 1 1 1 1 1 1 1 »),
aucun autre numéro, l'horloge une fois (la demande déjà en route). À la
différence du gestionnaire d'alimentation, **une demande du disque n'est
pas vue deux fois** ; la demande de plus est venue pendant la première
lecture, cause inconnue. À la fin, la ligne valait `00800188` : la
demande prise et acquittée, ses bits `0x01400000` se sont éteints
(ce qu'on supposait). Remise `01C00488`. La page du pont a retrouvé son
titre.

### Étape 4 : le disque dur servi en continu (M84)

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M84 », puis
« Oui, écris M84 »). Sur la page Alimentation, **LB** relie le disque dur
au service en continu de l'étape 5 de la ligne 1, et seulement tant que ce
service tourne ; **jamais au démarrage**.

- En marche : la ligne du disque reçoit la valeur de Linux (reliée au fil
  0). Le service est déjà au niveau `0` : chaque demande du disque entre,
  l'interruption ne prend que son numéro ; le pilote relit l'état du
  disque pendant sa commande, comme il l'a toujours fait, ce qui
  l'acquitte ; la boucle laisse entrer de nouveau au tour suivant.
- Ses demandes ne viennent que des commandes du noyau : elles ne comptent
  pas dans la limite de 200 par seconde du gestionnaire d'alimentation.
- Arrêt : LB de nouveau, ou dès que le service s'arrête (Y, un essai, un
  autre numéro) : la ligne reprend exactement sa valeur.

Rien n'est écrit dans le disque. La page Alimentation gagne la ligne
« DISQUE DUR (LB) » ; elle montre cinq messages au lieu de six et ne dit
plus « EN FRANCE : ... » (seulement l'avertissement d'une date ancienne).

**Essayé le 3 décembre 2026, réussi** : pendant que l'utilisateur se
servait du disque dur, **44 interruptions**, aucun autre numéro, aucune
avalanche ; le gestionnaire d'alimentation a continué comme avant (ses
doubles aussi). À l'arrêt, la ligne relue avait exactement sa valeur
(« RENDU COMME AVANT ») et le service est resté en marche.

### Étape 5 : le disque dur relié au démarrage (M85)

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M85 », puis
« Oui, écris M85 »). Au démarrage, juste après le service en continu (au
menu principal, après 10 secondes, sans programme ouvert), le disque dur
lui est relié, comme par LB. Il ne l'est pas si le service n'a pas
démarré. **La règle « jamais au démarrage » de l'étape 4 est remplacée.**

- Avant de relier, le noyau lit la ligne : elle doit valoir ce que XeLL y
  laisse, `00800488` une fois les bits « une demande attend »
  (`0x01400000`) mis à part (`01C00488` à chaque lecture, de M80 à M84).
  Sinon rien n'est écrit ; la page et le journal disent « RIEN FAIT
  (LIGNE ...) ». Ce contrôle vaut aussi pour LB.
- Le reste ne change pas : LB arrête ou relie ; tout arrêt du service rend
  la ligne ; après un arrêt, le disque n'est plus relié tout seul avant le
  démarrage suivant.

Aucune écriture nouvelle : les deux mêmes écritures sur la ligne du
disque, à un moment de plus. Rien n'est écrit dans le disque.

Ce qu'on veut voir : dans l'essai de M84, une interruption du disque était
déjà comptée à 20 h 11 min 49 s, avant que la manette ne s'allume
(20 h 11 min 59 s) et avant la première lecture (20 h 12 min 04 s). C'est
très probablement la demande que XeLL laisse en partant, comptée une fois
juste après le branchement ; elle expliquerait aussi l'interruption de
plus de M82. Au démarrage de M85, on devrait en voir exactement une avant
toute lecture du disque.

**Essayé le 3 décembre 2026 : pas maîtrisé.** Relié au démarrage, puis
rendu tel quel (« RENDU COMME AVANT ») ; le service est resté en marche,
la minuterie à 100 par seconde, aucun autre numéro. Mais **566 348
interruptions du disque en deux minutes** (environ 4 700 par seconde, une
à chaque tour de la boucle), jusqu'à ce que la page « Matériel »
interroge le disque ; ensuite, une par commande. **La supposition était
fausse** : la demande que XeLL laisse **reste levée** tant que l'état du
disque n'est pas lu, et le service la laissait entrer de nouveau à chaque
tour. En M84, la page « Matériel » avait déjà interrogé le disque avant
LB : pas d'avalanche, et l'interruption « venue seule » était celle de
son passage suivant, au retour par B. La limite de 200 par seconde ne
compte pas le disque (voulu en M84) : rien ne l'a arrêtée. Correction à
décider (M86).

### Étape 6 : l'avalanche de M85 corrigée (M86)

Choisie par l'utilisateur le 3 décembre 2026 (« Oui, annonce M86 », puis
« Oui, écris M86 »). Deux changements, au démarrage comme pour LB :

- **L'état du disque est lu une fois juste avant de le relier** : une seule
  lecture du registre que le pilote lit déjà à chaque commande
  (`0xEA001307`), aucune commande envoyée. Elle acquitte la demande que
  XeLL laisse levée. Si elle répond `FF` (pas de disque), rien n'est
  écrit : « RIEN FAIT (PAS DE DISQUE) ».
- **Une sécurité** : le pilote compte les commandes qu'il envoie. Si les
  interruptions du disque dépassent de plus de 20 les commandes envoyées
  depuis qu'il est relié, le disque est détaché aussitôt, la ligne reprend
  sa valeur (« TROP D'INTERRUPTIONS SANS COMMANDE », puis « PAS RELIE (TROP
  SANS COMMANDE) ») ; le service du gestionnaire d'alimentation continue.

Le journal de chaque minute dit maintenant aussi le nombre de commandes.
Aucune écriture nouvelle ; le pilote garde ses deux seules commandes. Rien
n'est écrit dans le disque.

**Essayé le 3 décembre 2026, réussi** : relié au démarrage avec 0
interruption, et toujours 0 une minute plus tard ; plus d'avalanche.
Ensuite, pendant que l'utilisateur se servait du disque, **jamais plus
d'une interruption par commande** (241 pour 2 974) : quand le pilote
enchaîne ses commandes dans le même tour, il acquitte lui-même les
demandes suivantes avant que la boucle ne les laisse entrer. Aucun
autre numéro, la sécurité n'a pas eu à servir, la ligne rendue telle
quelle, le service resté en marche. **Le disque dur est servi en continu
dès le démarrage.**

### Étape 7 : le lecteur de disque, servi le temps de neuf commandes (M128)

Choisie par l'utilisateur le 5 décembre 2026 (« Oui continue et on fera
une batterie de test après »), après l'annonce de l'écriture dans la
ligne 1 du pont. C'est, pour le lecteur, les étapes 2 et 3 du disque dur
(M81 et M82) en un seul essai, avec ce que M85 et M86 ont appris. Ce que
disent les références : Linux place le lecteur sur la ligne 1 du pont, au
numéro `0x24` ; M74 l'y a lu (`01C00489`), et XeLL le relie au même fil
que le disque dur. Comme celle du disque, son interruption s'acquitte en
relisant son état, ce que le pilote fait à chaque attente.

L'essai : **Réglages › Atelier › « Le lecteur par interruption
(essai) »**, puis A sur la question. Jamais au démarrage, jamais par un
appui venu du PC, jamais avec un programme ouvert (`disc_trial` dans
`kernel/main.c`) :

1. le service en continu s'arrête, comme avant chaque essai (la ligne du
   disque dur reprend sa valeur) ;
2. la ligne 1 est lue : elle doit valoir ce que XeLL y laisse,
   `00800489` une fois les bits « une demande attend » mis à part ; sinon
   rien n'est fait (« RIEN ESSAYE (LIGNE ...) ») ;
3. l'état du lecteur est lu une fois (`0xEA001207`, le registre que le
   pilote lit à chaque attente) : une demande que XeLL aurait laissée
   levée est acquittée (la leçon de M85 et M86). `FF` : pas de lecteur,
   rien n'est fait ;
4. l'horloge s'arrête (M75), **la ligne 1 reçoit la valeur de Linux,
   `00800189`, reliée au fil 0** (écriture nouvelle, accord de
   l'utilisateur), elle est relue, et le niveau du fil 0 passe à `0x14`
   (comme en M82) : le lecteur (`0x24`) entre, le gestionnaire
   d'alimentation (`0x14`) reste retenu ;
5. neuf commandes, celles que le pilote a déjà : une identification
   (INQUIRY), puis huit lectures du secteur 16. Sans disque, chacune est
   refusée et suivie de la question « pourquoi » (REQUEST SENSE). À chaque
   demande du lecteur, l'interruption ne prend que le numéro et le
   retient (fin à `0x74`). Après chaque commande, le niveau est rouvert,
   une milliseconde à la fois, tant qu'il arrive encore quelque chose (au
   plus quatre fois) ;
6. à la fin : niveau `0x7C`, la ligne reprend exactement sa valeur,
   l'horloge celle de XeLL. Puis le service en continu repart s'il
   tournait, avec le disque dur s'il était relié, comme Y puis LB.

Un autre numéro, plus de 1 000 demandes, ou l'horloge qui revient :
comme avant. Rien n'est écrit sur le disque ni dans le lecteur, et
aucune commande nouvelle n'est envoyée. Le journal (lignes « LECTEUR,
INTERRUPTIONS : ») dit les commandes, les paquets envoyés, les
interruptions en tout et par commande, l'état lu, et la ligne avant,
reliée, à la fin et remise. Une bulle à l'écran dit « Lecteur : N
interruptions pour 9 commandes ».

Ce que la console dira : si le lecteur lève son interruption tel que XeLL
le laisse (comme le disque dur), combien par commande (d'après la norme,
un lecteur peut en lever plusieurs : quand les données sont prêtes, puis
à la fin), et si la ligne se remet exactement. Viendraient ensuite le
service en continu, puis le démarrage, chacun annoncé.

**Essayé sur la console le 6 décembre 2026 (avec V1.13.0) : réussi.** Un
disque dans le lecteur : 9 commandes, 9 réussies, 9 paquets, 17
interruptions (une pour INQUIRY, deux pour chaque lecture : « PAR COMMANDE
1 2 2 2 2 2 2 2 2 »), état `50` ; la ligne 1 valait `01C00489` avant
(XeLL, les bits « une demande attend » levés), reliée `00800189`.

### Étape 8 : tous les appareils qui le peuvent, en continu (M138, V1.9.0)

Décidée par l'utilisateur le 5 décembre 2026 (« on termine le CPU en
1 fois », puis « Oui, fais tout » sur le plan et les sources). Ce que
disent les références, lues ce jour-là (rien n'est recopié, [SOURCES.md](SOURCES.md)) :

- Linux pour Xbox 360 (`interrupt.c`, version 7.3 de Free60) : les
  numéros `0x24` (lecteur), `0x2C`, `0x30`, `0x34`, `0x38` (USB 0 lent et
  rapide, USB 1 lent et rapide), `0x4C` (réseau), `0x58` (la puce
  graphique, sans ligne du pont) ; pour faire taire la puce, Linux écrit 0
  dans `0x6540` (`R500_DxMODE_INT_MASK`) et dans `0xED0` ;
- le pilote radeon de Linux (`rs600d.h`), les registres publics R5xx :
  dans `0x6540`, le bit 0 autorise le retour de balayage du premier écran ;
  `0x10` écrit dans `0x6534` l'acquitte (son bit `0x1000`, déjà lu par
  XenonOS, dit qu'on est dans le retour) ;
- le réseau (`xenon_net`, Linux 2.6.24) : `00010054` dans le masque
  (`0x24`) puis dans l'état (`0x20`) ; l'interruption **lit** l'état ;
  0 dans le masque pour l'arrêter (ce que XenonOS et libxenon y écrivent au
  départ) ;
- l'USB : les normes OHCI (`HcInterruptStatus` `0x0C`, effacé en
  écrivant ses bits ; `HcInterruptEnable` `0x10` ; `HcInterruptDisable`
  `0x14`) et EHCI (`USBSTS`, `USBINTR`) ; Linux autorise aussi le
  changement des prises, mais note que certains contrôleurs gardent alors
  la demande levée : XenonOS ne le demande pas, il regarde les prises
  lui-même ;
- **le son** : le pilote de Linux ne reçoit jamais d'interruption (il
  l'écrit lui-même) : aucune source, il reste interrogé.

Ce qui est fait (`device_*` et `devices_*` dans `kernel/main.c`) :

1. tant que le service en continu tourne (étape 5) et que le réglage
   « Interruptions des appareils » est sur oui, chaque appareil est relié
   **depuis la boucle principale** (jamais pendant l'attente d'un pilote,
   jamais avec un programme ouvert), une fois par marche du service ;
2. une ligne n'est reliée (`00800180` plus le numéro sur 4, la valeur de
   Linux) que si elle porte, bits « une demande attend » à part, la valeur
   que XeLL y laisse (M74 : `00800489`, `0080048B` à `0080048E`,
   `00800493`) ; le lecteur seulement si son état ne vaut pas `FF`, le
   réseau seulement s'il est en marche ;
3. avant : ce que l'appareil a laissé levé est effacé (l'état du lecteur
   lu, celui de l'USB et du réseau effacé ou lu), le numéro est compté ;
   puis la ligne, puis l'appareil autorisé ;
4. l'écran : acquitté, compté, autorisé, puis vérifié **un dixième de
   seconde** : il faut entre 3 et 12 retours (6 à 60 images par seconde),
   sinon il est rendu aussitôt (« RIEN NE VIENT » ou « TROP DE
   DEMANDES ») ;
5. l'interruption ne fait que compter le numéro et finit à `0x74` ; à
   chaque tour (`smcserve_turn`), les appareils qui ont demandé sont
   effacés **avant** que le niveau ne soit rouvert ;
6. garde-fous : plus de 200 demandes par seconde pour l'écran, 2 000 pour
   le lecteur, 4 000 pour les autres ; pour le lecteur, plus de 16 demandes
   par paquet envoyé (et 20 de marge) : l'appareil seul est rendu ;
7. rendu (réglage sur non, garde-fou, arrêt du service, essai de l'écran) :
   l'appareil interdit d'abord, sa ligne remise à **sa valeur exacte**,
   puis ce qui était en route, puis le numéro n'est plus servi ;
8. le fil 0 se repose jusqu'à la prochaine interruption comptée (un
   appareil, le gestionnaire d'alimentation, le disque, la minuterie), une
   milliseconde au plus ; une image attend le retour de balayage compté
   par l'interruption (sinon comme avant, en lisant `0x6534`).

Rien n'est jamais envoyé aux appareils : les pilotes regardent tout comme
avant, les interruptions ne font qu'abréger le repos.

**Ce que la console a montré (V1.9.0, 5 décembre 2026)** : la clé rapide et
le lecteur interrompent ; l'USB ordinaire jamais : ses transferts disaient
« ne jamais interrompre » (délai 7), corrigé en V1.9.1 avec la valeur de
libxenon (1) ; l'écran rien en un dixième de seconde : V1.9.1 lit pendant
ce temps ce que montre la puce (`0x6534` entier, son mot PCI) pour savoir
si elle lève son interruption et où elle s'arrête. Le son n'a toujours
aucune source. **V1.9.1 sur la console (6 décembre 2026)** : l'USB ordinaire
interrompt (691 fois en une minute sur l'USB 1) ; la puce lève son drapeau
(bit 16 de `0x6534`) à chaque image, son mot PCI dit l'interruption
permise, mais rien n'arrive au processeur : la route de la puce vers lui
n'est décrite nulle part. L'écran reste lu. Le journal dit
chaque liaison (« APPAREILS : USB 0 LENT, RELIE »), chaque retour (avec sa
raison et le compte), et chaque minute le nombre d'interruptions de chacun,
les repos et les retours d'image.



Ce qui reste incertain :

- **qu'un fil puisse s'envoyer un signal** : XeLL ne le fait jamais. Sinon,
  l'essai dira « 0 RECUS SUR 100 », sans autre effet ;
- **la façon de rendre la main** : le noyau garde la sortie ordinaire
  (SRR0/SRR1), comme le fichier Linux, et LPCR reste comme XeLL le laisse.
  Si c'était faux, la console se figerait pendant l'essai : il suffirait de
  l'éteindre, rien n'est gardé et rien ne change au démarrage.


### Calcul à virgule et vectoriel

Depuis M40 `start.S` met, sur les six fils, les deux bits de l'état du
processeur qui autorisent le calcul à virgule et le calcul vectoriel,
comme le fait libxenon. Le C du noyau reste compilé sans ; depuis
V1.9.0 (M138), seul `arch/powerpc/vmx.S` emploie l'unité vectorielle, pour
les copies et les remplissages ([COEURS.md](COEURS.md)), avec les registres
`v0` à `v7` qu'une fonction peut changer ; une interruption n'en touche
aucun. La page
« Matériel » fait faire à chaque fil une multiplication et une addition
à virgule, et une addition de quatre nombres à la fois, et compte les
fils qui trouvent le bon résultat.

## M41 : la minuterie dès le démarrage, et le vecteur de réveil

L'essai M40 ayant donné exactement cent interruptions par seconde, la
minuterie s'allume désormais seule, trois secondes après le démarrage
(le menu est alors affiché et le journal parti). Si rien n'arrive en un
dixième de seconde, elle est éteinte et le journal le dit.

Le vecteur `0x100` mène aussi à l'entrée commune dès que le sommeil des
fils est allumé ([COEURS.md](COEURS.md)) : c'est par lui qu'un fil
endormi se réveille. Une entrée par ce vecteur sans la marque d'un fil
endormi reste inattendue et masque le fil.

## Une faute du noyau sur un fil d'aide (V1.45.0, M177)

Une faute du noyau sur un fil autre que le fil principal dessinait l'écran
rouge depuis ce fil ; le fil principal, qui continuait, redessinait
par-dessus, et rien n'était noté nulle part. Une seconde faute n'avait plus
de rapport du tout.

Depuis la V1.45.0 (`xo_crash_main`) : le fil qui a fauté ne dessine plus. Il
garde son rapport (`xo_watch_fault`), libère le cadre pour la faute suivante
et s'arrête pour de bon. La boucle principale l'écrit au journal :

```
FAUTE DU NOYAU SUR UN FIL D'AIDE : FIL 3, EXCEPTION 00000300
FAUTE : ADRESSE 00150000 RETOUR 00150040 DONNEE 00000010 DSISR 40000000 ETAT 00009030 PILE 00320000
```

Le fil est compté perdu (`xo_smp_gone`) : il ne reçoit plus de travail ; un
programme qui tournait dessus est trouvé « ne répond plus ». Les registres que
l'écran rouge cache pendant une sauvegarde (R0, R3, R4, CTR) ne sont jamais
écrits au journal. `python scripts/ou.py` nomme les fonctions.

Une faute du **fil principal** ne change pas : écran rouge, noyau arrêté.

Sur la console (V1.45.0, le 10 décembre 2026) : aucune faute n'est arrivée ;
ce chemin n'a donc pas encore servi sur la console.