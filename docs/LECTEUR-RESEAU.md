# Lecteur réseau (NAS) — V1.36.0, V1.38.0, V1.39.0

Demande de l'utilisateur, le 9 décembre 2026 : « je souhaite que tu crées un
module pour lire les lecteurs réseau, NAS, etc. ». Il a choisi **SMB** (les
partages Windows, ce que proposent la plupart des NAS et les PC) et de
**garder le compte sur la clé**.

Puis, après l'essai de la V1.36.0 sur sa console (connexion en invité, deux
films lus, mais un départ de 18 à 25 secondes et des images sautées) : « si
je ne mets pas de nom de partage ça ne fonctionne pas, c'est embêtant, la
plupart des serveurs ont plusieurs partages », « comment enregistrer
plusieurs serveurs ? » et « fait toutes les améliorations » : c'est la
V1.38.0. Après son essai : « oui les 2 corrections » et « comme pour les ROM
de jeux, partout dans le lecteur réseau, ajoute LB/RB pour changer de page
et X pour recherche » : c'est la V1.39.0.

## Ce que l'on peut faire

- Régler jusqu'à **quatre serveurs** dans **Réglages › Réseau › Lecteur
  réseau (NAS)**. La première ligne, « Serveur 1 sur 4 », choisit celui que
  la page montre (gauche et droite, ou A). Pour chacun : l'adresse (par
  exemple `192.168.1.20`), le dossier partagé, l'utilisateur (vide :
  invité) et le mot de passe. Chaque ligne s'ouvre avec A et se tape au
  clavier de l'écran (START garde, B annule). « Oublier le lecteur réseau »
  n'oublie que le serveur montré.
- **Le dossier partagé peut rester vide** (« Tous ») : le serveur donne
  alors la liste de ses partages, et chacun s'ouvre comme un dossier. Les
  partages cachés (`C$`, `ADMIN$`, un nom finissant par `$`), les
  imprimantes et `IPC$` ne sont pas montrés.
- Ouvrir les fichiers par **Fichiers › Lecteur réseau** ou par
  **Multimédia › Lecteur réseau** : avec un seul serveur réglé, on entre
  directement chez lui ; avec plusieurs, la première page les montre tous
  (son adresse, et son partage quand il en a un). La ligne « Ouvrir le
  lecteur réseau » du réglage ouvre le serveur que la page montre. Quand
  rien n'est réglé, ces entrées ouvrent le réglage.
- Dans le navigateur : parcourir les dossiers (dossiers d'abord, puis par
  nom), voir les images, donner une musique à Pulsar ou un film à Cinéma.
  Ils lisent alors le fichier sur le NAS, comme ils le feraient sur la clé.
- **Pages et recherche** (V1.39.0, comme dans une liste de jeux) : dans
  chaque page du lecteur réseau (serveurs, partages, dossiers), **LB** et
  **RB** (gauche et droite aussi) passent à la page précédente ou suivante,
  en boucle ; le haut de l'écran dit « page 2 sur 5 ». **X** ouvre le
  clavier de l'écran : START ne montre plus que les éléments dont le nom
  contient chacun des mots tapés (sans tenir compte des majuscules ni des
  accents), avec leurs propres pages ; **B** rend tout le dossier, le
  curseur sur l'élément où il était. Entrer dans un autre dossier repart
  sans recherche.

## Ce que l'on ne peut pas faire (pour l'instant)

- **Écrire** : rien n'est jamais écrit sur le NAS. Fichiers et dossiers sont
  ouverts avec le seul droit de les lire ; le NAS refuserait donc toute
  modification, même si le code se trompait. Il n'y a ni copie depuis le
  NAS, ni renommage, ni suppression. (La seule chose ouverte avec le droit
  d'écrire est la « conduite » `srvsvc` du partage spécial `IPC$`, où l'on
  écrit la question « quels sont tes partages ? » : voir plus bas.)
- **Trouver le NAS tout seul** : il faut taper son adresse (elle se lit
  dans l'application du NAS ou dans la box). Les noms (`nas.local`) ne sont
  pas cherchés.
- **SMB 3** : seuls SMB 2.0.2 et 2.1 sont parlés. Un NAS réglé sur « SMB 3
  minimum » répond « ne parle pas SMB 2 ».
- Les **fichiers de plus de 4 Go** ne sont lus que sur leurs 4 premiers Go.
- Un dossier de plus de 4 096 éléments n'en montre que 4 096.
- Les lettres accentuées des noms s'affichent « ? », comme sur la clé.
- Le partage et l'utilisateur font **39 caractères au plus** (63 en V1.36.0).

## Comment c'est fait

| Fichier | Rôle |
|---|---|
| `kernel/digest.c` | MD4, MD5, SHA-256, leurs HMAC, RC4 (RFC 1320, 1321, FIPS 180-4, RFC 2104) |
| `kernel/smb.c` | Le client SMB 2 : négociation, connexion NTLMv2 dans SPNEGO, partages, dossiers, lecture, fermeture ; la liste des partages (V1.38.0) |
| `kernel/nas.c` | Les serveurs et leurs partages vus comme un volume (`xo_fat_list`, `xo_fat_read`) ; la lecture d'avance ; NAS.SAV |
| `kernel/sock.c` | Un mode « maison » : les adresses du réseau local seulement, jamais un nom |
| `kernel/main.c` | La connexion TCP vers le port 445, NAS.SAV, les réponses du clavier, les lignes du journal |

- **Connexion** : TCP vers le port 445 de l'adresse tapée, par le câble s'il
  a une adresse, sinon par le Wi-Fi. Le NAS doit être sur le réseau de la
  maison : une adresse publique d'Internet est refusée. Ce lien a son propre
  jeu de connexions, séparé de celui des programmes (qui, lui, ne va que
  vers Internet). Une seule connexion à la fois : passer d'un serveur à un
  autre ferme la première.
- **Identification** : NTLMv2 (MS-NLMP), avec une clé de session tirée au
  hasard et envoyée chiffrée (RC4). En invité : connexion anonyme.
- **Signature** : une fois connecté (sauf en invité), chaque message envoyé
  est signé (HMAC-SHA256) et la signature de chaque réponse est vérifiée.
  Une réponse mal signée coupe la connexion. En invité, rien n'est signé :
  un compte du NAS est plus sûr.
- **La liste des partages (V1.38.0)** : comme le fait Windows, le module
  ouvre le partage spécial `IPC$`, puis sa conduite `srvsvc`, y écrit une
  demande RPC (MS-RPCE) « NetrShareEnum, niveau 1 » (MS-SRVS) et lit la
  réponse : les noms et les genres des partages. C'est la seule commande
  IOCTL du module (`FSCTL_PIPE_TRANSCEIVE`), et la seule ouverture avec le
  droit d'écrire, sur cette conduite seulement. Certains serveurs refusent
  la liste aux invités : il faut alors taper le partage, ou donner un
  compte.
- **Plusieurs partages sur une connexion** : passer d'un partage à l'autre
  ferme le précédent (`TREE_DISCONNECT`) puis ouvre le suivant.
- **Lecture d'avance (V1.38.0)** : un fichier est lu par morceaux de 64 Ko,
  gardés en mémoire. Quand un programme lit la suite de ce qu'il vient de
  lire, le morceau suivant est demandé tout de suite au NAS, et il arrive
  pendant que le programme se sert de celui-ci. Un saut ailleurs dans le
  fichier (une recherche dans un film) ne demande rien d'avance.
- **Attente** : chaque demande attend sa réponse au plus 8 secondes sans
  rien recevoir ; l'ouverture de la connexion, 6 secondes. Pendant ce temps
  l'écran ne bouge pas. Depuis la V1.40.1, la lecture d'un fichier n'attend
  que 2 secondes avant de se reconnecter et de redemander (la seconde fois,
  les 8 secondes entières).
- **Reconnexion** : si la connexion tombe en cours de route, le module se
  reconnecte une fois tout seul et reprend là où il en était.
- **Numéros** : le navigateur nomme un dossier ou un fichier par un numéro ;
  le module garde le chemin de chaque nom vu (jusqu'à 2 Mo de noms) pour que
  les numéros restent les mêmes en montant et en descendant.

## Plus vite par le Wi-Fi (V1.38.0)

Sur la console, la V1.36.0 lisait environ 300 Ko/s par le Wi-Fi : assez
pour un film en définition ordinaire, mais avec des à-coups, et le départ
d'un AVI (qui lit d'abord tout l'index à la fin du fichier) prenait 18 à
25 secondes. Trois causes, trois changements :

- Le module Wi-Fi interne est sur un port USB à 12 Mbit/s, et le noyau ne
  lui demandait la trame suivante qu'au tour suivant de sa boucle : le
  câble restait inoccupé entre deux trames. Maintenant, la lecture de la
  trame suivante est armée dès que la précédente est copiée
  (`kernel/usb.c`, dans le noyau seulement : le petit chargeur ne change
  pas).
- Chaque segment TCP reçu du NAS valait un accusé de réception, donc un
  envoi USB attendu jusqu'au bout. Vers le NAS seulement (le mode
  « maison »), un segment sur deux est accusé, comme le veut la RFC 1122,
  et la fin d'un message (PSH) aussitôt ; un accusé dû part au plus tard
  10 ms après (2 ms en V1.38.0 : moins que les 3 ms environ entre deux
  trames du Wi-Fi, si bien que la console accusait encore chaque segment ;
  corrigé en V1.39.0).
- La lecture d'avance décrite plus haut.

Sur la console (V1.38.0, le 9 décembre 2026) : environ **500 Ko/s**, contre
300 Ko/s en V1.36.0 ; un film AVI part en 21 s et se lit sans à-coup. Un film
MP4 s'est figé une minute : ce n'était pas le NAS, mais FFmpeg, qui lisait
16 Mo d'un coup à chaque saut dans le fichier (voir
[LECTEUR-VIDEO.md](LECTEUR-VIDEO.md), V1.39.0). Un film demande en général
150 à 300 Ko/s ; un index rangé à la fin du fichier (MP4) se lit d'abord en
entier : 9 Mo, une quinzaine de secondes.

Sur la console (V1.39.0, le même soir) : le film MP4 part en 39 s et se lit
24 minutes sans blocage d'une minute ; la console envoie 0,55 accusé par
trame reçue (0,98 avant), mais le débit reste vers 500 Ko/s. Restent des
arrêts de 4 à 9 s où rien n'arrive, à chaque fois que Cinéma saute ailleurs
dans le fichier ; la V1.40.0 dit au journal ce que fait alors la connexion
(lignes `TCP 5S` et `PIRE ATTENTE` ci-dessous).

Sur la console (V1.40.0, le même soir) : 5,6 % des segments arrivent hors
d'ordre (un segment perdu avant eux) ; six arrêts de 8 à 9 s, chacun après
un saut dans le film, sont l'attente entière d'une réponse qui ne vient pas,
puis la reconnexion. La V1.40.1 :

- n'attend plus que **2 s** pendant la lecture d'un fichier avant de se
  reconnecter ;
- dit au journal l'**état de la connexion** quand elle est lâchée (lignes
  `CONNEXION LACHEE` et `TCP : A LIRE` ci-dessous), pour trouver pourquoi
  la réponse se perd ;
- arme **cinq lectures** à la fois sur le module Wi-Fi, chacune avec sa
  trame (une seule avant) : le module peut donner cinq trames pendant que
  la console est occupée, au lieu d'en garder ou d'en perdre.

Depuis la V1.41.2, un segment que le NAS n'a pas accusé est renvoyé après
**250 ms** au lieu d'une seconde (`XO_SOCK_HOME_RTO_MS`, à la maison
seulement) : dans tous les journaux, chaque demande perdue en route coûtait
une seconde (`PIRE ATTENTE 10xx MS` à côté de `1 RENVOYES`), plusieurs fois
par minute. Et le module Wi-Fi passe à la haute vitesse de l'USB quand la clé
y est ([WIFI.md](WIFI.md)) : 722 Ko/s vus sur la console en V1.41.0.

## La fenêtre qui ne se rouvrait pas (V1.42.0)

Les arrêts de 2 s pendant un film (`CONNEXION LACHEE`) avaient très
probablement une cause sans rapport avec la vitesse du Wi-Fi. La réponse à un
morceau demandé d'avance (65 620 octets) remplissait l'anneau de réception
(65 536) pendant que le programme travaillait : la console disait sa fenêtre
fermée. Quand le programme lisait, elle la redisait ouverte, une seule fois,
par un accusé que rien ne fait renvoyer. Perdu en route, le NAS attendait, et
relançait par un segment vide auquel la console ne répondait pas.

Depuis la V1.42.0 : l'anneau fait 131 072 octets (une réponse y attend
entière, la fenêtre reste ouverte) ; un segment vide qui n'est pas à sa place
reçoit une réponse ; une fenêtre rouverte est redite 50 ms plus tard si rien
ne vient, deux fois au plus.

Sur la console (le 10 décembre 2026) : la fenêtre ne s'est plus fermée une
seule fois en cinq minutes de film, et aucune sonde n'est venue. Les arrêts
de cette forme n'ont pas reparu. Il en reste d'un autre genre (silence total
de 2 s), qui tiennent à la réception Wi-Fi : le film n'est pas encore fluide.

## Dire ce qui est déjà arrivé (V1.44.0)

Sur la console (V1.43.0, le 10 décembre 2026), aucune trame n'arrive abîmée :
celles qui manquent se perdent avant le noyau. Il en manque peu, mais chaque
perte coûtait cher. La console redisait seulement « j'attends toujours tel
octet » ; le NAS ne savait pas ce qu'elle avait reçu après le trou, et devait
attendre avant de renvoyer.

Depuis la V1.44.0, la console utilise les **accusés sélectifs** (RFC 2018) :

- à l'ouverture, elle dit qu'elle les permet ;
- si le NAS le dit aussi, chaque accusé envoyé pendant qu'un trou est ouvert
  nomme les morceaux qu'elle garde (quatre au plus, le plus récent d'abord) ;
- si le NAS ne le dit pas, rien ne change.

La ligne `TCP 5S : n ACCUSES SELECTIFS` paraît dès qu'il y a eu des trous :
un zéro veut dire que le NAS ne les a pas permis. Ce que cela fait gagner
dépend du NAS : sur PC, seul un émetteur écrit pour l'essai l'a montré
([VALIDATION.md](VALIDATION.md)).

Sur la console (le 10 décembre 2026) : le NAS les permet, et **le film est
fluide**. Le lecteur n'attend plus le NAS que 4,5 % du temps (30 % avant),
trois attentes de plus d'une seconde en 25 minutes (34 en 15 minutes avant),
aucune connexion lâchée. Les trames se perdent toujours autant avant le
noyau ; c'est la reprise qui est devenue rapide. Ce qui limite maintenant un
film dense, c'est le décodage dans Cinéma, plus le réseau.

## NAS.SAV et le mot de passe

- Le mot de passe **n'est pas gardé**. Dès qu'il est tapé, il est remplacé
  par son empreinte NTLMv2 (NTOWFv2, 16 octets), puis effacé de la mémoire.
- NAS.SAV, à la racine de la clé, garde pour chacun des quatre serveurs :
  l'adresse, le dossier partagé, l'utilisateur et cette empreinte (forme 2,
  456 octets, V1.38.0). Le NAS.SAV de la V1.36.0 (forme 1, un serveur) est
  lu comme le serveur 1 ; il est réécrit dans la forme 2 au premier
  changement. Le fichier n'est **pas chiffré** : quelqu'un qui lit la clé
  peut se connecter à ces NAS avec ces comptes (sans pour autant connaître
  les mots de passe). Mieux vaut donc un compte du NAS réservé à la console,
  en lecture seule.
- Changer d'utilisateur efface l'empreinte : il faut retaper le mot de passe.
- Comme les autres .SAV, NAS.SAV est **réécrit en place, jamais créé** : un
  fichier vide de 512 octets est fourni avec le paquet. Sans lui, le réglage
  ne vaut que jusqu'à l'extinction.
- Le journal ne nomme jamais un NAS, son partage, son utilisateur ni ses
  fichiers (seulement le numéro du serveur, de 1 à 4) ; le contenu de
  NAS.SAV n'est jamais montré, écrit au journal ni envoyé. L'écran du
  réglage et celui du clavier ne sont jamais lus par le PC.
- Les appuis venus du PC ne changent pas le réglage.

## Messages du journal

| Ligne | Sens |
|---|---|
| `LECTEUR RESEAU : 2 SERVEURS REGLES SUR LA CLE (NAS.SAV)` | Au démarrage : combien de serveurs sont réglés |
| `LECTEUR RESEAU 1 : CONNECTE EN SMB 2.1, MESSAGES SIGNES` | Connexion réussie au serveur 1 (`EN INVITE` sans compte) |
| `LECTEUR RESEAU : ECHEC, ... (CODE nn)` | Connexion ou liste refusée, avec la raison |
| `LECTEUR RESEAU 1 : ADRESSE CHANGEE`, `... : OUBLIE` | Un réglage du serveur 1 changé, puis écrit (`GARDE SUR LA CLE (NAS.SAV)`) |
| `LECTEUR RESEAU 5S : 640 KO, 2 BLOCS DEMANDES, 8 VENUS D'AVANCE, ATTENTE 120 MS` | Toutes les 5 s pendant une lecture : ce qui a été lu, les morceaux attendus, ceux venus d'avance, le temps passé à attendre |
| `WIFI 5S : 480 TRAMES RECUES (650 KO), 240 ENVOYEES EN 90 MS` | En même temps, par le Wi-Fi : les trames reçues, celles envoyées au NAS et le temps de leur envoi |
| `TCP 5S : 2 HORS D'ORDRE, 0 EN DOUBLE, 1 RENVOYES, ANNEAU PLEIN 0, FENETRE FERMEE 4` | V1.40.0, quand il y a quelque chose : les segments arrivés hors d'ordre ou en double, ceux que la console a renvoyés, ceux que son anneau n'a pas pu prendre, les accusés qui disaient une fenêtre fermée |
| `WIFI 5S : PIRE ENVOI 12 MS, 0 RATES, PLEINES 3, GARDEES 14` | V1.43.0, à chaque ligne `WIFI 5S` : l'envoi le plus long, les envois ratés, les fois où les six lectures armées étaient toutes pleines, les trames prises pendant qu'un transfert attendait |
| `WIFI 5S : TRAMES COURTES 0, SOMMES FAUSSES 0` | V1.43.0, juste après : les trames plus courtes que ce que dit leur en-tête et celles dont la somme de contrôle est fausse (rejetées comme avant, comptées maintenant) |
| `TCP 5S : 14 ACCUSES SELECTIFS` | V1.44.0, quand des segments sont arrivés hors d'ordre : les accusés qui ont nommé au NAS les morceaux gardés après un trou ; zéro : le NAS n'a pas permis les accusés sélectifs |
| `TCP 5S : 3 SONDES REPONDUES, FENETRE REDITE 1` | V1.42.0, quand il y a quelque chose : les relances du NAS (il croyait la fenêtre de la console fermée) auxquelles elle a répondu, et les fois où elle a redit sa fenêtre ouverte parce que rien ne venait |
| `LECTEUR RESEAU 5S : PIRE ATTENTE 8800 MS, 1 BLOC D'AVANCE LACHE` | V1.40.0, au-delà d'une seconde d'attente : la plus longue lecture, et les morceaux demandés d'avance puis lâchés (un saut ailleurs dans le fichier) |
| `LECTEUR RESEAU : CONNEXION LACHEE, RIEN RECU DEPUIS 2010 MS, AVANCE DEMANDEE OUI` | V1.40.1, quand la connexion au NAS est lâchée (avant une reconnexion, ou à la fin) : depuis quand rien n'est venu, et si un morceau était demandé d'avance |
| `TCP : A LIRE 0, FENETRES 65535 ET 64240, NON ACQUITTES 0, TROUS 1, ESSAIS 0` | Juste après : ce qui restait à lire, la fenêtre dite par la console et celle du NAS, ce qu'elle a envoyé sans accusé, les morceaux gardés au-delà d'un trou, ses essais de renvoi |

## Essais

`tests/test_v1360.py` compile `digest.c`, `smb.c` et `nas.c` pour le PC et
les fait parler à un NAS écrit en Python d'après les normes Microsoft, à part
du code C. Ce NAS vérifie la preuve NTLMv2, la clé de session, la signature
de chaque demande, et qu'aucune demande n'ouvre quoi que ce soit avec un
droit d'écriture (hors la conduite `srvsvc`). Il répond par morceaux, avec
des promesses (`STATUS_PENDING`), avec un avis que personne n'a demandé, et
en raccrochant au milieu. Quatre fautes glissées exprès dans le client
(signature, promesses, preuve, numéro de message) font toutes échouer ces
essais.

`tests/test_v1390.py` (V1.39.0) ouvre le navigateur sur un lecteur réseau
de 41 éléments écrit en Python : les pages (LB, RB, gauche, droite, en
boucle), la recherche (ses pages, rien de trouvé, un mot accentué), B qui
rend le dossier sur le bon élément, un autre dossier sans recherche, la
description de la page.

`tests/test_v1380.py` (V1.38.0) lui fait donner la liste de ses partages
(avec des partages cachés, une imprimante et `IPC$` à écarter, en fragments
de 50 octets et en réponses coupées à 100 octets), sert deux serveurs à la
fois, vérifie la lecture d'avance (un film lu d'un bout à l'autre : deux
morceaux attendus, tous les autres venus d'avance ; une liste demandée au
milieu ; des sauts au hasard ; la connexion coupée pendant un morceau
demandé d'avance), l'ancien NAS.SAV repris, la ligne « Serveur », et les
accusés de réception un sur deux à la maison (un sur un ailleurs).

Ce qui n'est **pas** vérifié sur PC : un vrai NAS (Synology, QNAP, Windows)
pour la liste des partages et les quatre serveurs, le Wi-Fi de la console,
la vitesse de lecture. Cela se verra sur la console.
