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
