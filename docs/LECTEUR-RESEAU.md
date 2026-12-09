# Lecteur réseau (NAS) — V1.36.0

Demande de l'utilisateur, le 9 décembre 2026 : « je souhaite que tu crées un
module pour lire les lecteurs réseau, NAS, etc. ». Il a choisi **SMB** (les
partages Windows, ce que proposent la plupart des NAS et les PC) et de
**garder le compte sur la clé**.

## Ce que l'on peut faire

- Régler un lecteur réseau dans **Réglages › Réseau › Lecteur réseau (NAS)** :
  l'adresse du NAS (par exemple `192.168.1.20`), le dossier partagé,
  l'utilisateur (vide : invité) et le mot de passe. Chaque ligne s'ouvre
  avec A et se tape au clavier de l'écran (START garde, B annule).
- Ouvrir ses fichiers par **Fichiers › Lecteur réseau**, par
  **Multimédia › Lecteur réseau**, ou par la ligne « Ouvrir le lecteur
  réseau » du réglage. Quand rien n'est réglé, ces entrées ouvrent le
  réglage.
- Dans le navigateur : parcourir les dossiers (dossiers d'abord, puis par
  nom), voir les images, donner une musique à Pulsar ou un film à Cinéma.
  Ils lisent alors le fichier sur le NAS, comme ils le feraient sur la clé.

## Ce que l'on ne peut pas faire (pour l'instant)

- **Écrire** : rien n'est jamais écrit sur le NAS. Fichiers et dossiers sont
  ouverts avec le seul droit de les lire ; le NAS refuserait donc toute
  modification, même si le code se trompait. Il n'y a ni copie depuis le
  NAS, ni renommage, ni suppression.
- **Trouver le NAS tout seul** : il faut taper son adresse (elle se lit
  dans l'application du NAS ou dans la box). Les noms (`nas.local`) ne sont
  pas cherchés.
- **Lister les partages** : il faut taper le nom du dossier partagé.
- **SMB 3** : seuls SMB 2.0.2 et 2.1 sont parlés. Un NAS réglé sur « SMB 3
  minimum » répond « ne parle pas SMB 2 ».
- Les **fichiers de plus de 4 Go** ne sont lus que sur leurs 4 premiers Go.
- Un dossier de plus de 4 096 éléments n'en montre que 4 096.
- Les lettres accentuées des noms s'affichent « ? », comme sur la clé.

## Comment c'est fait

| Fichier | Rôle |
|---|---|
| `kernel/digest.c` | MD4, MD5, SHA-256, leurs HMAC, RC4 (RFC 1320, 1321, FIPS 180-4, RFC 2104) |
| `kernel/smb.c` | Le client SMB 2 : négociation, connexion NTLMv2 dans SPNEGO, partage, dossiers, lecture, fermeture |
| `kernel/nas.c` | Le partage vu comme un volume (`xo_fat_list`, `xo_fat_read`) ; NAS.SAV |
| `kernel/sock.c` | Un mode « maison » : les adresses du réseau local seulement, jamais un nom |
| `kernel/main.c` | La connexion TCP vers le port 445, NAS.SAV, les réponses du clavier |

- **Connexion** : TCP vers le port 445 de l'adresse tapée, par le câble s'il
  a une adresse, sinon par le Wi-Fi. Le NAS doit être sur le réseau de la
  maison : une adresse publique d'Internet est refusée. Ce lien a son propre
  jeu de connexions, séparé de celui des programmes (qui, lui, ne va que
  vers Internet).
- **Identification** : NTLMv2 (MS-NLMP), avec une clé de session tirée au
  hasard et envoyée chiffrée (RC4). En invité : connexion anonyme.
- **Signature** : une fois connecté (sauf en invité), chaque message envoyé
  est signé (HMAC-SHA256) et la signature de chaque réponse est vérifiée.
  Une réponse mal signée coupe la connexion.
- **Attente** : chaque demande attend sa réponse au plus 8 secondes sans
  rien recevoir ; l'ouverture de la connexion, 6 secondes. Pendant ce temps
  l'écran ne bouge pas.
- **Reconnexion** : si la connexion tombe en cours de route, le module se
  reconnecte une fois tout seul et reprend là où il en était.
- **Numéros** : le navigateur nomme un dossier ou un fichier par un numéro ;
  le module garde le chemin de chaque nom vu (jusqu'à 2 Mo de noms) pour que
  les numéros restent les mêmes en montant et en descendant.

## NAS.SAV et le mot de passe

- Le mot de passe **n'est pas gardé**. Dès qu'il est tapé, il est remplacé
  par son empreinte NTLMv2 (NTOWFv2, 16 octets), puis effacé de la mémoire.
- NAS.SAV, à la racine de la clé, garde : l'adresse, le dossier partagé,
  l'utilisateur, le domaine (vide) et cette empreinte. Le fichier n'est
  **pas chiffré** : quelqu'un qui lit la clé peut se connecter à ce NAS avec
  ce compte (sans pour autant connaître le mot de passe). Mieux vaut donc un
  compte du NAS réservé à la console, en lecture seule.
- Changer d'utilisateur efface l'empreinte : il faut retaper le mot de passe.
- Comme les autres .SAV, NAS.SAV est **réécrit en place, jamais créé** : un
  fichier vide de 512 octets est fourni avec le paquet. Sans lui, le réglage
  ne vaut que jusqu'à l'extinction.
- Le journal ne nomme jamais le NAS, son partage, son utilisateur ni ses
  fichiers ; le contenu de NAS.SAV n'est jamais montré, écrit au journal ni
  envoyé. L'écran du réglage et celui du clavier ne sont jamais lus par le PC.
- Les appuis venus du PC ne changent pas le réglage.

## Messages du journal

| Ligne | Sens |
|---|---|
| `LECTEUR RESEAU : REGLE SUR LA CLE (NAS.SAV)` | Un lecteur réseau est réglé |
| `LECTEUR RESEAU : CONNECTE EN SMB 2.1, MESSAGES SIGNES` | Connexion réussie |
| `LECTEUR RESEAU : ECHEC, ... (CODE nn)` | Connexion refusée, avec la raison |
| `LECTEUR RESEAU : GARDE SUR LA CLE (NAS.SAV)` | Réglage écrit |

## Essais

`tests/test_v1360.py` compile `digest.c`, `smb.c` et `nas.c` pour le PC et
les fait parler à un NAS écrit en Python d'après les normes Microsoft, à part
du code C. Ce NAS vérifie la preuve NTLMv2, la clé de session, la signature
de chaque demande, et qu'aucune demande n'ouvre quoi que ce soit avec un
droit d'écriture. Il répond par morceaux, avec des promesses
(`STATUS_PENDING`), avec un avis que personne n'a demandé, et en raccrochant
au milieu. Quatre fautes glissées exprès dans le client (signature,
promesses, preuve, numéro de message) font toutes échouer ces essais.

Ce qui n'est **pas** vérifié sur PC : un vrai NAS (Synology, QNAP, Windows),
le Wi-Fi de la console, la vitesse de lecture. Cela se verra sur la console.
