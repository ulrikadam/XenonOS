# Lecture des fichiers de la clé USB (M7)

> Depuis M12, à la demande de l'utilisateur, le noyau peut réécrire le
> contenu d'un fichier de sauvegarde `.SAV` existant : voir
> [SAUVEGARDE.md](SAUVEGARDE.md). Depuis V1.31.0 (M163), la clé a aussi les
> commandes du disque dur : voir « Écrire sur la clé USB » plus bas. Le
> reste de ce document décrit la lecture, qui reste sans effet sur la clé.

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

## Écrire sur la clé USB (V1.31.0, M163)

Le 8 décembre 2026, sur son « Oui, continue », l'utilisateur a voulu sur la
clé les mêmes commandes que sur le disque dur, sauf toucher au noyau et à ce
qui fait démarrer la console. Depuis V1.31.0 :

- **START** sur un fichier ou un dossier de la clé : EFFACER, DÉPLACER
  VERS... (un fichier, vers la racine de la clé ou un dossier de sa racine),
  RENOMMER ; un dossier qui n'est pas vide s'efface avec tout ce qu'il
  contient, tout étant d'abord lu, vérifié et compté (8 niveaux, 256 dossiers,
  16 384 entrées au plus), B l'arrête entre deux fiches ;
- **BACK** : un nouveau dossier, là où l'on est ;
- **Y** sur un fichier du disque dur (RB, LB pour en marquer plusieurs),
  quand une clé lisible est branchée : copie sur la clé, dans son dossier
  `Pictures`, `Audio` ou `Video` s'il existe à sa racine, sinon à sa racine ;
  X en choisit un autre (la racine ou un dossier de la racine). Un nom déjà
  pris devient « nom (2) » : rien n'est jamais remplacé. B pendant la copie :
  tout ce qui a été pris est rendu.

Chaque commande passe par un écran de confirmation, puis A.

**Jamais touchés**, quoi qu'on demande (`xo_fatw_protected`,
`kernel/fat_write.c`) : à la racine de la clé `xenon.elf`, `NOYAU.ELF`,
`FreeMyXe.ini`, les dossiers `BadUpdatePayload`, `Content` et
`System Volume Information` et tout ce qu'ils contiennent ; tout fichier
`.SAV`, où qu'il soit (un dossier qui en contient un n'est ni renommé ni
effacé) ; un fichier en lecture seule. Rien n'est créé, déplacé ou renommé
sous l'un de ces noms ni dans l'un de ces dossiers. START n'est pas proposé
sur eux.

**Comment c'est écrit** (`kernel/fat_write.c`, d'après la spécification FAT
de Microsoft) :

- jamais la table des partitions, le secteur de démarrage ni sa copie, ni les
  secteurs réservés, sauf deux mots de FSInfo (le nombre de grappes libres et
  la prochaine libre), et seulement quand FSInfo a ses trois signatures ;
- chaque secteur écrit passe par une clôture : il est relu juste avant, refusé
  entier si un seul octet hors de ce que la commande change n'est plus le même,
  puis relu après l'écriture ; les deux tables sont écrites, leurs 4 bits du
  haut gardés ; une clé dont les tables ne sont pas en miroir n'est pas
  écrite, ni un volume trop petit pour être du FAT32 ;
- une grappe n'est prise que si la table la dit libre, relue juste avant ;
- un nouveau nom : 1 à 63 caractères ASCII imprimables (ce que le lecteur de
  la clé montre), sans `" * / : < > ? \ |`, ni espace ni point à la fin ; un
  nom long et un nom court (`NOM~N.EXT`) sont écrits ; un fichier déplacé
  garde son nom long tel quel ;
- un effacement marque la fiche (nom court d'abord, puis les morceaux du nom
  long), puis rend les grappes, la chaîne vérifiée avant ; un déplacement ou
  un renommage écrit la nouvelle fiche, puis marque l'ancienne : une coupure
  entre les deux laisse le fichier à deux endroits, jamais perdu ;
- (V1.42.0) deux fiches d'un même dossier restées sur les mêmes grappes après
  une telle coupure : effacer l'une ne rend plus les grappes de l'autre (le
  dossier est relu avant ; pour un dossier effacé entier, c'est le relevé
  d'avant qui le voit). Un déplacement coupé entre deux dossiers n'est pas vu
  de cette façon : les deux fiches sont dans des dossiers différents ;
- (V1.42.0) une fiche dont l'écriture a échoué est cherchée sur la clé avant
  que ses grappes soient rendues ; si on ne peut pas le savoir, elles sont
  gardées (perdues au pire, jamais sous une fiche) ;
- deux fiches que le lecteur montre pareil (lettres accentuées montrées « ? »,
  noms coupés à 63, majuscules) : aucune n'est prise pour l'autre (refusé) ;
- une copie écrit les grappes par séries de 16 secteurs au plus, relues et
  comparées (deux sommes de Fletcher), la fiche en dernier ;
- depuis V1.31.1 (« Oui, accélère ») : les grappes d'un morceau de 64 Ko sont
  prises ensemble, chaque secteur de la table n'est écrit qu'une fois pour
  elles, les séries passent d'une grappe à la suivante, et la clé ne vide son
  cache (SYNCHRONIZE CACHE) qu'une fois, juste avant d'écrire la fiche. Pour
  1 Mo sur des grappes de 16 Ko : 163 écritures et 4 vidages sur la clé
  simulée, au lieu d'environ 384 et 384.

Le journal ne nomme jamais un fichier ni un dossier de la clé (« CLE USB :
EFFACEMENT CONFIRME », « CLE USB : COPIE FAITE »...).

**Essais.** `tests/test_v1310.py` : un vérificateur FAT32 écrit à part
(tables égales, chaînes entières, aucune grappe prise deux fois ni perdue,
noms longs, noms courts uniques, « . » et « .. », FSInfo), chaque commande,
chaque protection essayée avec chaque commande (la clé comparée entière
avant et après), une clé abîmée, un secteur changé entre-temps, une clé qui
ne garde rien, une série mal gardée, la coupure de courant à chaque
écriture ; puis les règles retirées une à une, chacune remarquée (36 depuis
V1.31.1, avec une grappe prise entre-temps par un autre et le cache de la clé
perdu à la coupure).

**Sur la console** (V1.31.0, le 8 décembre 2026) : un déplacement (10 secteurs
écrits) et un effacement (614) sans faute ; une copie de 82 Mo du disque dur
vers la clé en **371 s (environ 220 Ko/s)** : trop lent, d'où V1.31.1, dont la
vitesse reste à mesurer (le journal compte maintenant les écritures, celles en
série et les vidages : « CLE USB : ECRITURES ... »).

## Supprimer un gros fichier de la clé (V1.47.0, M179)

Les grappes d'un fichier supprimé (ou d'une copie arrêtée) étaient rendues
une par une : des millions de commandes pour un fichier d'un gigaoctet,
l'écran figé pendant des minutes. Elles sont rendues par paquets de 128,
chaque secteur de la table écrit une fois par paquet, par le même chemin
gardé que quand elles sont prises. La fiche est toujours effacée d'abord :
une coupure de courant au milieu laisse des grappes perdues, jamais une fiche
sur des grappes libres.

Sur PC : 601 grappes rendues en 21 commandes d'écriture au lieu de plus de
2 400. Sur la console : rien encore ; le gain réel dépend de la clé.