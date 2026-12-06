# Lecture des fichiers de la clé USB (M7)

> Depuis M12, à la demande de l'utilisateur, le noyau peut réécrire le
> contenu d'un fichier de sauvegarde `.SAV` existant, et rien d'autre : voir
> [SAUVEGARDE.md](SAUVEGARDE.md). Tout ce qui suit décrit la lecture, qui
> reste sans effet sur la clé.

## Décision et périmètre

Jusqu'à M6 le noyau ne lisait aucun stockage. Le 29 novembre 2026,
l'utilisateur a demandé la lecture des fichiers de la clé USB. M7 l'a ajoutée
en lecture seule (état de M7 à M11) :

- pour lire, le pilote n'envoie à la clé que cinq commandes SCSI : INQUIRY
  (`12`), TEST UNIT READY (`00`), REQUEST SENSE (`03`), READ CAPACITY (`25`)
  et READ(10) (`28`). Il n'existe aucune commande de formatage ou
  d'effacement ;
- le lecteur FAT32 n'a pas de chemin d'écriture ;
- les tests de lecture vérifient, à la fin de chaque essai, que la clé simulée
  n'a reçu que ces cinq commandes.

Le disque dur, la mémoire interne de la console et la NAND ne sont pas
concernés : seul un appareil USB de classe « stockage » est pris en charge.

## Les trois étages

| Étage | Fichier | Rôle |
| --- | --- | --- |
| Transport USB | `kernel/usb.c` | Transferts « bulk » OHCI, protocole Bulk-Only, lecture d'un bloc de 512 octets |
| Volume | `kernel/disk.c` | Monte le volume à la première utilisation et de nouveau si la clé change |
| FAT32 | `kernel/fat.c` | Partition, dossiers, noms longs, chaînes de clusters, contenu des fichiers |
| Explorateur | `kernel/files.c` | Écran du menu : liste, navigation, début d'un fichier |

**Transport.** À l'identification, une interface de classe `08`, sous-classe
`06`, protocole `50` avec deux points d'accès « bulk » est activée ; la liste
« bulk » du contrôleur est alors mise en service. Chaque commande suit le
protocole Bulk-Only : bloc de commande de 31 octets, données, état de
13 octets vérifié (signature, numéro, résultat). Un refus de la clé est suivi
de la remise en état du point d'accès, puis d'un nouvel essai pour une
lecture. Chaque phase a un délai maximal ; passé ce délai le transfert est
retiré proprement et l'erreur est signalée.

La clé fonctionne ici en « pleine vitesse » (12 Mbit/s), puisque les ports
sont confiés aux contrôleurs OHCI : environ 100 à 150 Ko par seconde.
C'est suffisant pour parcourir des dossiers et lire de petits fichiers.

**FAT32.** Le volume est cherché au secteur 0 ou dans la première partition
FAT32 (types `0B`, `0C`) d'une table MBR. FAT12, FAT16, exFAT, NTFS et GPT ne
sont pas pris en charge et sont signalés. Toute valeur lue sur la clé est
contrôlée avant de servir d'adresse ou de longueur : taille des tables,
numéro de cluster, longueur des chaînes (un dossier est limité à 65536
entrées, une lecture de fichier à sa taille). Un volume abîmé donne un
message, jamais une lecture hors du volume ni une boucle sans fin.

**Explorateur.** Quatorze entrées par écran, sept niveaux de dossiers au
plus. Les noms longs sont affichés (63 caractères au plus, les caractères non
ASCII deviennent « ? ») ; la console les montre en majuscules. Ouvrir un
fichier affiche sa taille et ses 600 premiers octets sous forme de texte, les
octets non imprimables étant remplacés par des points.

## Messages

| Message | Signification |
| --- | --- |
| `CLE USB <nom> : n MO` | Clé reconnue et prête |
| `ECHEC CLE USB : code` | La clé ne répond pas aux commandes ; elle est ignorée |
| `AUCUNE CLE USB LISIBLE N'EST BRANCHEE` | Pas de clé prête |
| `AUCUNE PARTITION FAT32 SUR LA CLE` | Ni volume FAT32 direct ni partition FAT32 |
| `LA CLE N'EST PAS FORMATEE EN FAT32` | FAT12 ou FAT16 |
| `ERREUR DE LECTURE DE LA CLE` | Un bloc n'a pas pu être lu |
| `LE SYSTEME DE FICHIERS DE LA CLE EST INCOHERENT` | Tables ou chaînes invalides |

## Limites

- Rapporté fonctionnel sur la console le 29 novembre 2026 (liste des
  fichiers affichée ; voir VALIDATION.md). Les tests PC, eux, utilisent une
  clé, un contrôleur et un volume simulés.
- Une seule clé, la première reconnue ; pas de concentrateur USB.
- Blocs de 512 octets uniquement ; clés de plus de 2 To non prévues.
- Pas encore de chargement de programme ni d'image : seulement la lecture.

## Lire un texte page par page (M38)

Avant M38 l'explorateur ne montrait que les 600 premiers octets d'un
fichier. Depuis, tout fichier qui n'est ni un programme, ni une image, ni
un son s'ouvre dans un lecteur (depuis V1.15.0, un MP3, MP2, MP1, FLAC,
OGG, OGA, AIF ou AIFF s'ouvre avec le programme `LECTEUR.XOA` de la racine
de la clé, depuis V1.16.0 un AAC ou un M4A, et depuis V1.17.0 un WAV, que le
lecteur du noyau joue encore quand `LECTEUR.XOA` n'est pas sur la clé :
[LECTEUR.md](LECTEUR.md)) :

- **bas**, droite, RB ou A : page suivante ; **haut**, gauche ou LB : page
  précédente ; B : retour à la liste ;
- les lignes trop longues sont coupées **entre deux mots** ;
- les lettres accentuées sont lues dans les deux écritures courantes : un
  octet par lettre (ISO 8859-1, Windows) ou UTF-8. Les guillemets
  courbes, tirets longs, points de suspension et le signe euro, que la
  police n'a pas, deviennent `'`, `"`, `-`, `.` et `E` ; tout autre signe
  inconnu devient un point ;
- le fichier n'est pas chargé en entier : 16 Ko sont lus pour chaque
  page, et le début de chaque page vue est retenu (2 048 pages au plus).

Ce n'est qu'un lecteur de texte brut : un PDF, un document Word ou une
page web s'ouvrent, mais montrent leur contenu tel qu'il est rangé, donc
surtout des signes sans suite.
