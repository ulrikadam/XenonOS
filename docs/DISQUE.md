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
(ECMA-119), avec son extension Joliet pour les noms longs.

## Ce que fait le noyau

`kernel/dvd.c`, le lecteur :

- trois paquets seulement : `INQUIRY` (12, « qui es-tu ? »), `REQUEST
  SENSE` (03, « pourquoi as-tu refusé ? ») et `READ` (28) ;
- la question « qui es-tu ? » porte en dernier octet la valeur `0xC0`,
  comme dans libxenon : observé sur une Trinity, le lecteur la refuse sans
  cela. Sa réponse ne sert qu'au journal : un lecteur qui refuse de se
  nommer est quand même utilisé pour lire ;
- un secteur par lecture ;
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

## Ce qui est exclu, et pourquoi

- **Les disques de jeux Xbox et Xbox 360.** Le lecteur ne les ouvre
  qu'après un échange fondé sur une clé secrète propre à chaque console.
  Les règles du projet interdisent de manipuler ce secret.
- **La commande qui écrit une clé dans le lecteur.** Elle existe dans
  libxenon ; c'est une modification durable d'un appareil. Le noyau ne la
  contient pas.
- **L'ouverture du tiroir par le noyau.** Le bouton du lecteur suffit, et
  cela évite une commande de plus.
- **Le disque dur interne.** Son contrôleur est voisin (`0xea001300`) et
  se pilote presque pareil : le noyau n'y fait aucun accès. Les tests le
  vérifient à chaque essai.

## Limites

- Disques de données seulement. Les DVD au seul format UDF (certains
  disques gravés « comme une clé USB ») ne sont pas lus.
- Sans noms longs sur le disque, les noms sont en majuscules, huit lettres
  et trois d'extension.
- Les fichiers découpés en plusieurs morceaux (plus de 4 Go) sont ignorés.
- Un secteur par commande : la lecture est lente. Suffisant pour un
  programme ou une image, pas pour de la vidéo.
- Le noyau est figé pendant une lecture.
- Changer de disque : revenir au menu et rouvrir « FICHIERS DU DISQUE ».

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

`tests/test_disc.py` (25 tests), avec `tests/dvd_sim.py` : un fabricant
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
