# Sauvegarde sur la clé USB (M12)

## Décision

Jusqu'à M11 le noyau ne faisait que lire la clé. Le 29 novembre 2026,
l'utilisateur a choisi « Oui, sauvegarder » après avoir été prévenu que la clé
sert aussi à démarrer la console et qu'une erreur d'écriture pourrait obliger
à la repréparer depuis le PC. M12 ajoute donc **une seule écriture, la plus
étroite possible**.

## Ce que le noyau écrit, et ce qu'il n'écrit jamais

Le noyau réécrit **le contenu d'un secteur de 512 octets** : celui d'un
fichier de sauvegarde qui existe déjà. Rien d'autre.

| Le noyau fait | Le noyau ne fait jamais |
| --- | --- |
| Réécrire les 512 octets d'un fichier `.SAV` existant | Créer, supprimer, renommer ou agrandir un fichier |
| Relire ce secteur et le comparer | Écrire une entrée de dossier (taille, date) |
| | Écrire la FAT, le secteur de démarrage, la table de partitions |
| | Formater, effacer, ou écrire ailleurs que sur une clé USB |

Un fichier de sauvegarde est créé à l'avance sur le PC : exactement 512
octets à zéro, portant le nom du programme avec l'extension `.SAV`, dans le
même dossier (`COMETE.XOA` → `COMETE.SAV`). `scripts/make_assets.py` en
produit un vide dans `build/COMETE.SAV`. Sans ce fichier, le programme
fonctionne mais rien n'est enregistré.

## Les verrous, du plus haut au plus bas

1. **`kernel/save.c`** n'écrit que si le fichier est trouvé par son nom, fait
   exactement 512 octets, n'est pas en lecture seule, et contient soit des
   zéros, soit une sauvegarde XenonOS valide (signature `XOSV`, version,
   longueur, somme de contrôle). Un fichier de 512 octets qui contient autre
   chose est laissé intact. Après l'écriture, le secteur est relu et comparé.
2. **`xo_disk_write`** (`kernel/disk.c`) refuse tout secteur hors de la zone
   de données du volume monté : le secteur de démarrage, la table de
   partitions et les FAT sont hors d'atteinte, quel que soit l'appelant.
3. **`xo_usb_storage_write`** (`kernel/usb.c`) n'écrit qu'un bloc à la fois
   (commande `2A`) et refuse un numéro de bloc au-delà de la clé. Elle envoie
   ensuite `35` (vidage du cache), dont le refus par la clé est ignoré.

Le noyau envoie donc désormais sept commandes SCSI au plus : les cinq de
lecture, `2A` et `35`. Aucune commande de formatage ou d'effacement n'existe.

## Service pour les programmes (version 5)

| Service | Rôle |
| --- | --- |
| `save_read(tampon, capacité)` | Copie la sauvegarde ; renvoie le nombre d'octets (0 s'il n'y en a pas) |
| `save_write(données, octets)` | Remplace la sauvegarde (496 octets au plus) ; renvoie 1 si elle est écrite et relue |

Un programme ne peut désigner aucun autre fichier : le nom est déduit du
sien par le noyau. `COMETE` y garde son meilleur score (quatre octets) et
affiche « NOUVEAU RECORD ENREGISTRE SUR LA CLE » ou « (NON ENREGISTRE) ».

Rappel : cette limite vaut pour les services du noyau. Un programme a tous
les droits sur la machine et pourrait, s'il était écrit pour cela, piloter
lui-même la clé (voir PROGRAMMES.md).

## Si une sauvegarde est abîmée

Une coupure de courant pendant l'écriture, ou une clé défaillante, peut
laisser un secteur qui n'est ni vide ni valide. Le noyau le signale comme
étranger et **refuse alors d'y écrire** : il ne répare rien tout seul. Il
suffit de recopier un fichier `.SAV` vide depuis le PC ; seul le record est
perdu.

## Limites

- Rapporté fonctionnel sur la console le 29 novembre 2026 : record conservé
  après extinction (voir VALIDATION.md). Les tests PC utilisent une clé
  simulée.
- Après cet essai, les autres fichiers de la vraie clé ont été comparés à
  leur référence depuis le PC : tous identiques (voir VALIDATION.md).
- Une seule sauvegarde par programme, 496 octets au plus.

## Les réglages de l'interface : `REGLAGES.SAV` (M124, V1.0.0)

Depuis M124, le noyau garde aussi **ses propres réglages** (le fond animé,
les animations) dans `REGLAGES.SAV`, à la racine de la clé
([INTERFACE.md](INTERFACE.md)). C'est la même écriture, avec les mêmes
verrous : un fichier qui existe déjà, de 512 octets, vide ou déjà une
sauvegarde XenonOS, réécrit en place puis relu. Le noyau ne le crée
jamais : le fichier vide est livré avec la clé de M124 (`build/REGLAGES.SAV`,
512 octets à zéro) et se copie depuis le PC **sans en écraser un autre**.
Son contenu : « XOUI », la version 1, le fond, les animations (M124) ;
depuis V1.0.0 (M125) la version 2, puis aussi la couleur de l'interface et
la veille (9 octets). Un fichier de version 1 est encore lu.

Il est lu une fois, dès que la clé est lisible, et écrit à chaque A sur
« Fond animé », « Animations », « Couleur » ou « Veille ». Sans lui, les réglages valent pour la
session. Comme `WIFI.SAV`, il n'est jamais le fichier d'un programme : un
programme ne peut désigner que la sauvegarde déduite de son propre nom.

## Les clés et la NAND : `CLES.SAV` et `NAND.SAV` (M130, V1.5.0)

Demandé par l'utilisateur le 5 décembre 2026 : « une sauvegarde de la clé
cpu et lecteur et de la nand si possible », puis « Si il faut sauvegarder
les key et nand sur la clé usb je l'autorise et ajoute un écran
d'avertissement et mets un garde-fou pour [éviter] la lecture via le
réseau », puis « Oui ». **Ces deux fichiers sont les secrets de la
console** : à garder sur le PC, à ne jamais publier ni envoyer à qui que
ce soit (ni à l'agent).

**Où** : Réglages › Avancé › Sauvegarde des clés et de la NAND, puis un
écran d'avertissement, puis A.

**Ce qui est écrit**, et seulement là : deux fichiers à la racine de la
clé USB, **copiés vides d'abord** (ils sont dans le kit, `CLES.SAV` de
512 octets et `NAND.SAV` de 17 301 504 octets). Comme pour les autres
`.SAV`, le noyau ne crée, n'efface, ne renomme et ne retaille jamais rien :
il réécrit sur place les secteurs du fichier, en suivant sa propre chaîne
de grappes, puis il relit tout et compare. Un fichier qui n'est ni vide ni
déjà une sauvegarde de XenonOS (le titre de `CLES.SAV`, ou `FF 4F` au
début de `NAND.SAV`) est laissé tel quel.

- `CLES.SAV`, en texte : la clé CPU, la clé du lecteur et les douze lignes
  de fusibles. La clé du lecteur n'y est que si le keyvault se déchiffre
  et se vérifie ; sinon « ILLISIBLE (KEYVAULT) ».
- `NAND.SAV` : toute la NAND de 16 Mo, page par page avec ses 16 octets de
  contrôle (528 octets par page), comme le `flashdmp.bin` de XeLL.
  À renommer sur le PC pour les outils habituels.

**Ce qui est lu dans la console**, comme libxenon le lit, rien d'écrit :

- les fusibles (`xenon_secotp_read_line`), et la clé CPU comme
  `cpu_get_key` la forme (lignes 3 et 4, puis 5 et 6) ;
- le keyvault, lu par le contrôleur de la NAND page logique par page
  logique (commande `02`, comme `sfcx_read_page` sans le brut), déchiffré
  comme `kv_read` ; la clé du lecteur à `0x100`. **Depuis V1.5.1** : V1.5.0
  le lisait par la fenêtre de lecture de la NAND (`0xC8000000`), comme
  libxenon, mais la table des adresses du fil 0 (la protection de la
  mémoire, depuis M70) n'a pas cette fenêtre : sur la console, la
  sauvegarde s'est arrêtée là (écran rouge, exception 300), avant d'écrire
  quoi que ce soit ;
- la NAND brute, par son contrôleur : l'état effacé, l'adresse, la
  commande `03` (une page vers le tampon), puis la commande `00` et le
  registre de données. Les mêmes refus valent avant toute lecture, celle
  des clés comprise ; la clé du lecteur est alors « NON LUE ». **Jamais**
  les commandes d'écriture, d'effacement,
  de copie directe ou de déverrouillage. Une NAND qui n'est pas de 16 Mo
  à petits blocs, ou une eMMC (certaines Corona de 4 Go), est refusée,
  comme XeLL qui la saute.
- **Son registre de configuration, depuis V1.5.2** (accord de
  l'utilisateur, « Oui, écris V1.5.2 ») : sur la console, avec V1.5.1, le
  contrôleur avait **ses interruptions allumées** (`000230D4`) : le
  système de la console le laisse ainsi, et seule la deuxième partie de
  XeLL les éteint (`sfcx_init`) ; or la clé démarre XenonOS sans elle. La
  sauvegarde a alors écrit `CLES.SAV` sans la clé du lecteur et refusé la
  NAND (code 9). Depuis V1.5.2, dans ce cas seulement, le registre reçoit
  pour le temps de la sauvegarde **la valeur qu'y écrit libxenon**
  (interruptions, protection en écriture et longueur de copie directe
  coupées : `00023010` pour cette console), puis, l'état laissé par les
  lectures effacé, **sa propre valeur**, relue. Le journal dit les deux
  valeurs et « REMIS COMME AVANT ». Un contrôleur qui garde ses
  interruptions malgré l'écriture est laissé tranquille.

**Le garde-fou réseau** :

- refusé pour un appui venu du PC, si les commandes du PC ou Internet sont
  ouverts, ou si un programme est ouvert ;
- rien de secret n'est écrit dans le journal ni à l'écran (seulement des
  codes et des nombres) ; les deux pages ne peuvent pas être lues depuis
  le PC ;
- la mémoire de travail est prise au distributeur et effacée avant d'être
  rendue ; le code de la sauvegarde efface aussi la sienne ;
- depuis V1.5.1, pendant la sauvegarde, un écran rouge cache les registres
  qui pourraient porter un morceau de clé (R0, R3, R4, CTR) ;
- en `.SAV`, ni un programme ni l'explorateur de fichiers ne les ouvre.

B arrête la copie de la NAND entre deux blocs : le fichier n'est alors
qu'en partie rempli, et la page le dit.

**Le Wi-Fi pendant la sauvegarde (V1.5.3)** : avec V1.5.2, sur la console,
la sauvegarde a réussi mais le Wi-Fi est tombé. À l'avant, la clé USB et
le module Wi-Fi interne sont sur le même contrôleur USB, et la sauvegarde
y envoyait environ 34 000 écritures d'un secteur, puis autant de lectures,
le noyau ne servant le reste qu'une fois par seconde environ. Depuis
V1.5.3 : `NAND.SAV` est écrit et relu **par 16 secteurs à la fois** (la
même commande WRITE (10), plus longue ; jamais au-delà d'une grappe du
fichier), le noyau fait son tour (Wi-Fi, manette, écran) **quatre fois
par seconde**, et un Wi-Fi perdu quand même est rejoint aussitôt après.

