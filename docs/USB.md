# USB : détection des appareils (M4)

## Objectif

Lire la manette. La manette filaire (`045e:028e`) et le module radio interne
des manettes sans fil (`045e:0291`) sont des appareils USB « pleine vitesse »
selon `drivers/usb/usbdevs.c` de libxenon : ils passent par les contrôleurs
OHCI. M4 est la première étape : faire fonctionner ces contrôleurs et voir les
appareils branchés. **M4 n'échange encore aucune donnée avec les appareils** ;
il ne lit donc pas encore les boutons.

## Matériel, d'après libxenon `1334a0ff…`

| Contrôleur | Adresse bus | Source |
| --- | --- | --- |
| OHCI 0 | `0xea002000` | `drivers/usb/usbmain.c` |
| EHCI 0 | `0xea003000` | `drivers/usb/tinyehci/tinyehci.c` |
| OHCI 1 | `0xea004000` | `usbmain.c` |
| EHCI 1 | `0xea005000` | `tinyehci.c` |

Ces adresses s'ajoutent au préfixe physique `0x200_0000_0000`, comme les
registres vidéo. Les registres sont petit-boutistes (`read32`/`write32` de
`drivers/pci/io.h` inversent les octets). Avant de lancer un ELF, XeLL arrête
les quatre contrôleurs (`usb_shutdown`) mais laisse les ports attribués à
EHCI ; la mémoire des appareils est adressée par son adresse physique.

## Accès aux registres

Le C s'exécute en mode réel 32 bits et ne peut pas former une adresse de
64 bits. `arch/powerpc/mmio.S` passe donc brièvement en mode 64 bits pour
chaque accès (`mtmsrd`), utilise l'adresse `0x8000020000000000 | adresse`,
puis rétablit l'état précédent. Les interruptions restent masquées.

## Les trois étapes affichées à l'écran

1. **Lecture seule.** Pour chaque contrôleur : contrôle de son identité
   (révision OHCI 1.0/1.1, bloc EHCI 1.0), puis affichage de ses registres
   d'état et de l'état brut de chaque port. Un contrôleur non reconnu est
   signalé « ABSENT » et **n'est jamais écrit**.
2. **Démarrage.** Remise à zéro des EHCI : leurs ports reviennent aux OHCI.
   Remise à zéro des OHCI, puis état « opérationnel » **avec toutes les listes
   de transfert désactivées** et toutes les interruptions désactivées, et mise
   sous tension des ports. Le contrôleur n'écrit alors en mémoire que son
   numéro de trame, dans un bloc de 256 octets réservé du noyau. Le noyau
   vérifie que le compteur de trames avance.
3. **Surveillance.** Vingt fois par seconde, lecture de l'état des ports ;
   une ligne s'affiche quand un appareil est branché ou débranché, avec sa
   vitesse. Seuls les indicateurs de changement sont acquittés.

Chaque étape est publiée à l'écran avant de commencer la suivante : si le
noyau s'arrête, la dernière ligne visible indique où. Une faute du processeur
affiche le rapport d'exception de M3.

Seuls des registres volatils sont écrits : tout est effacé à l'extinction.
Aucun accès au stockage, à la NAND ou aux fusibles.

## M5 : identification et lecture de la manette

M4 a été confirmé sur la console (voir VALIDATION.md). M5 dialogue avec les
appareils, toujours sans interruption : le noyau interroge.

**Mémoire partagée.** Tout ce qu'un contrôleur lit ou écrit se trouve dans
`xo_usb_pool` (1024 octets par contrôleur) : table HCCA, descripteurs de
point d'accès (ED) et de transfert (TD), tampons. Chaque ligne de cache de
128 octets n'a qu'un seul écrivain à un instant donné, et `xo_dma_sync`
(`dcbf`) est appelé après chaque écriture du noyau et avant chaque lecture :
le processeur ne garde jamais de copie périmée. Les structures sont écrites
octet par octet en petit-boutiste.

**Identification.** À chaque branchement : remise à zéro du port, lecture
des 8 premiers octets du descripteur, attribution d'une adresse, lecture du
descripteur complet (ligne « IDENTITE vendeur:produit CLASSE ») puis de la
configuration. Les transferts de contrôle passent par la liste de contrôle,
activée seulement le temps d'un transfert, avec un délai maximal d'une
seconde. Un échec affiche une ligne « ECHEC étape : code » (`00000001` =
pas de réponse à temps, `00000104` = refus, `00000105` = appareil muet).

**Manette.** Si la configuration contient une interface de manette Xbox 360
(classe FF, sous-classe 5D, protocole 01 filaire ou 81 récepteur sans fil),
l'appareil est activé et son premier point d'entrée d'interruption est placé
dans la liste périodique. Le noyau relève les paquets toutes les
millisecondes ; les quatre premiers sont affichés en hexadécimal
(« PAQUET »), puis une ligne « MANETTE : … » à chaque changement de boutons.
Gâchettes et sticks sont sur la ligne d'état. Une seule manette est suivie,
la première trouvée ; pour le récepteur sans fil, la première des quatre
places.

Le noyau n'envoie rien à la manette : pas de voyants ni de vibrations. Une
manette sans fil continuera donc probablement de clignoter.

## État : la manette sans fil fonctionne avec M5.1

Confirmé par photo le 29 novembre 2026 (voir VALIDATION.md). La cause exacte
de l'échec de M5 reste inconnue : M5.1 réécrit les registres de cadence après
le démarrage du contrôleur et peut activer l'accès mémoire PCI après un échec ;
l'une de ces deux mesures a suffi, sans qu'on sache laquelle.

## M5.1 : diagnostic

Sur la console, M5 a échoué : chaque appareil donne
`ECHEC DESCRIPTEUR : 00000001` (voir VALIDATION.md). M5.1 affiche donc, une
seule fois, après le premier échec :

```text
  CTL … CMD … INT …            registres HcControl, HcCommandStatus, HcInterruptStatus
  TRAME … HCCA … FAIT … COUR … trame (registre), trame (mémoire), HcDoneHead, HcControlCurrentED
  ED adresse : mots 0, 1, 2    point d'accès de contrôle (drapeaux, queue, tête)
  TD … … …                     premier mot des transferts SETUP, données, état
  CBP … TETE … FI …            pointeur de données, HccaDoneHead, HcFmInterval
```

Lecture : un premier chiffre `F` dans un mot TD signifie que le contrôleur
n'a pas touché ce transfert ; `0`, qu'il a réussi. `HCCA` doit suivre `TRAME`
si le contrôleur écrit en mémoire. `INT` avec le bit 4 (`10`) signale une
erreur irrécupérable du contrôleur. Quinze secondes après, la ligne
`PCI OHCIn ID … CMD …` donne le registre de commande PCI (bit 2 = accès
mémoire autorisé).

## M16 : voie de commande du module wifi

Pour l'étude du wifi ([WIFI.md](WIFI.md)), le pilote sait ouvrir une seconde
voie « en bloc », en plus de celle de la clé :

- La fonction de transfert en bloc ne dépend plus de la clé : elle reçoit le
  contrôleur, l'emplacement de la voie dans la réserve et ses compteurs.
- Réserve de mémoire, par contrôleur : `1792` les deux descripteurs de voie
  du module et leurs quatre descripteurs de transfert ; `1920` le message
  envoyé (64 octets) et la réponse (64 octets).
- La voie n'est ouverte qu'à la demande (entrée de menu). Si la clé est sur
  le même contrôleur, la voie du module est ajoutée **après** celles de la
  clé dans la liste, sans arrêter la liste ; sinon la liste est démarrée pour
  elle seule.
- Quand la clé est branchée ou débranchée, la liste est reconstruite et la
  voie du module est refermée ; elle est rouverte à la demande suivante
  (nouvelle activation du module, qui remet ses compteurs à zéro). Après un
  refus du module, même chose.
- Une lecture sans réponse est abandonnée proprement après deux secondes,
  comme pour la clé.

Depuis M18 un message peut dépasser 64 octets. À l'envoi, il est découpé en
paquets de 64 octets, un transfert par paquet, et se termine toujours par un
paquet incomplet (vide si sa longueur est un multiple de 64, comme le fait
Linux). À la réception, le pilote ne lit qu'un paquet à la fois ; c'est
`kernel/wifiscan.c` qui recolle les paquets, en s'appuyant sur la longueur
que la réponse annonce et en refusant toute réponse qui se contredit.

Depuis M21 la réserve de mémoire USB fait 4096 octets par contrôleur (au
lieu de 2048), pour loger la **voie de données** du module (voie n° 2, en
bloc dans les deux sens) : `2048` ses descripteurs, `2176` un paquet envoyé
et un paquet reçu. Elle est ouverte en même temps que la voie de commande,
à sa suite dans la liste du contrôleur, si le module la propose ; les trames
y passent par paquets de 64 octets, comme les commandes.

Le module n'est reconnu que par son identifiant `045E:0765` **et** par la
présence, dans une interface `FF/FF/FF`, de la voie n° 1 en bloc dans les
deux sens (paquets de 64 octets au plus). Un appareil qui ne remplit pas ces
conditions ne reçoit rien.

## Ce qui reste

- Manette sans fil : envoyer les commandes de voyants et d'interrogation
  si les rapports n'arrivent pas spontanément.
- Plusieurs manettes, concentrateurs USB, appareils basse vitesse non essayés.
- Se servir de la manette : menu, extinction, retour au chargeur.

## Limites

- Non exécuté sur console au moment de la rédaction. Les tests PC utilisent
  un simulateur écrit d'après les spécifications OHCI et EHCI : ils vérifient
  la logique et l'ordre des écritures, pas le matériel réel.
- Le nombre de ports, leur correspondance avec les prises de la console et le
  port du module radio interne ne sont pas connus : l'écran les montrera.
- Une clé USB apparaîtra ici comme un appareil « pleine vitesse », car les
  ports sont rendus aux OHCI ; le noyau ne lit pas son contenu.
