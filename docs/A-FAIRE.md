# Ce qui manque à XenonOS, par ordre d'importance (4 décembre 2026, après M104)

Liste demandée par l'utilisateur le 4 décembre 2026. Rien de ce qui suit
n'est écrit : ce sont des manques, chacun avec son importance et un ordre de
grandeur de son coût. Chaque point deviendrait un jalon annoncé, écrit
seulement sur décision de l'utilisateur.

**Importance** : **haute** = gêne l'usage courant, la sûreté ou la
fiabilité ; **moyenne** = un vrai gain d'usage ; **basse** = du confort, ou
rarement utile ; **lointaine** = un très gros chantier. **Coût** : petit
(un jalon court), moyen (un à deux jalons), gros (plusieurs jalons).

Depuis V1.0.0 (5 décembre 2026), la suite pour le processeur, la mémoire
et la puce graphique est dans [FEUILLE-DE-ROUTE-MATERIEL.md](FEUILLE-DE-ROUTE-MATERIEL.md).

## Importance haute

| # | Ce qui manque | Pourquoi c'est important | Coût |
| --- | --- | --- | --- |
| 1 | **Fait en M105, réussi sur la console le 4 décembre 2026** (après le défaut du tiroir, corrigé en M106). **Copier une piste de CD audio en WAV** sur le disque dur (dans `XENONOS/MUSIQUE`, nommée par son numéro) | Demandé par l'utilisateur ; le lecteur lit déjà les pistes, et l'écriture sur le disque dur existe | moyen |
| 2 | **Écrit en M105, pas encore essayé sur la console.** **Copier un fichier d'un CD de données** vers le disque dur | La copie existe depuis la clé seulement ; le disque est déjà lu | petit à moyen |
| 3 | **Écrit en M107, pas encore essayé sur la console.** **Reconnexion automatique du wifi** après une coupure en cours de route | Aujourd'hui il ne se reconnecte qu'au démarrage : une coupure de la box oblige à rouvrir « RESEAUX WIFI » | petit à moyen |
| 4 | **Écrit en M108 ; l'ouverture à la manette vue sur la console le 4 décembre 2026, la fermeture et le refus pas encore essayés.** **Un verrou sur les commandes à distance** (mot de passe, ou un interrupteur à la manette, fermé par défaut) | Toute machine de la maison peut aujourd'hui appuyer sur les boutons, y compris sur les écrans qui écrivent sur le disque dur ou éteignent la console | petit |
| 5 | **Essayer sur la console ce qui n'est vu que sur PC** : la clé de groupe du wifi (M102, une séance wifi d'une à deux heures), le bail redemandé à la moitié (12 h), Internet par le wifi, B sur « OUVRIR INTERNET ? », un DVD de données | Rien de cela n'est prouvé sur le vrai matériel | nul (des essais seulement) |

## Importance moyenne

| # | Ce qui manque | Pourquoi | Coût |
| --- | --- | --- | --- |
| 6 | ~~**Décoder le MP3**~~ | **Fait en V1.15.0** (M146) : `LECTEUR.XOA` lit les MP3, MP2 et MP1 avec minimp3 ([LECTEUR.md](LECTEUR.md)) ; pas encore entendu sur la console | — |
| 7 | **Écrit en M109, pas encore essayé sur la console.** **Renommer** un fichier ou un dossier dans `XENONOS` | Opération de base d'un explorateur, absente | petit |
| 8 | **Fait en M110, réussi sur la console le 4 décembre 2026.** **Effacer un dossier qui n'est pas vide** dans `XENONOS` | Aujourd'hui il faut vider le dossier fichier par fichier | petit à moyen |
| 9 | **Chiffrer les réseaux retenus** dans `WIFI.SAV` | Ils sont rangés sans chiffrement : qui lit la clé USB peut rejoindre le réseau (« OUBLIER LES RESEAUX WIFI » est le seul remède aujourd'hui) | moyen (d'où viendrait la clé de chiffrement est à décider) |
| 10 | **Copier du disque dur vers la clé USB** | Impossible : la clé n'accepte que la réécriture des `.SAV`. Demande de **changer une règle de sûreté** (créer des fichiers sur la clé), donc une décision de l'utilisateur | moyen |
| 11 | **Mettre à jour le README et GitHub** (M98 à M104) | La présentation publique s'arrête à M97 | petit |
| 12 | **Les programmes `.XOA` et le réseau** | Les programmes n'ont aucun accès au réseau ni à Internet | moyen |
| 30 | ~~**Démarrer sans XeLL**~~ **FAIT** (M121, réussi le 4 décembre 2026) (chemin B, choisi le 4 décembre 2026, [DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)) : **étape 1 faite en M111** (l'écran préparé par XenonOS), réussie sur la console le 4 décembre 2026 ; la liste de la suite écrite en M112 (M113 à M119) ; M113 (le relevé, en lecture seule) vu sur la console le 4 décembre 2026 ; M114 (disque et lecteur) réussi sur la console le 4 décembre 2026 ; M115 (le réseau, dans le relevé) vu sur la console ; M116 (le son de l'HDMI) réussi sur la console ; M117 (le contrôleur) réussi ; M118 (le petit chargeur, lancé par XeLL, qui lance `NOYAU.ELF`) réussi sur la console ; le saut annoncé en trois pas : M119 (tout préparé à chaque démarrage) réussi sur la console ; M120 (l'image de 256 Kio, sur le PC, et un journal plus grand) vu sur la console ; M121 (le remplacement de `xell-2f.bin`, ton accord exprès) réussi : XenonOS démarre sans l'écran bleu | L'écran bleu de XeLL est lent et affiche les clés de la console | gros (quatre étapes) |

| 33 | **Fait en M124, essayé sur la console le 5 décembre 2026** (« un peu saccadée », accents bien dessinés), **complété en V1.0.0 (M125)**. **Une belle interface** : sept sections (LB, RB), cartes à grands pictogrammes dessinés, fond animé, lettres lissées, glissements, réglages gardés sur la clé, essais rangés dans l'Atelier ([INTERFACE.md](INTERFACE.md)) | Demandée par l'utilisateur le 5 décembre 2026 | gros |

## Importance basse

| # | Ce qui manque | Pourquoi | Coût |
| --- | --- | --- | --- |
| 13 | **DVD au format UDF** (la plupart des DVD vidéo, certains DVD de données) | Utile seulement avec de tels disques ; l'utilisateur n'en a pas pour essayer | moyen |
| 14 | **Lecture directe en mémoire (DMA) du lecteur de disque** | Environ +25 % au mieux sur CD ; demande de nouvelles écritures dans le contrôleur, donc l'accord de l'utilisateur | moyen |
| 15 | **Les titres des CD** (gnudb) | Mis de côté par décision de l'utilisateur (gnudb exige une adresse électronique) | petit, une fois la décision prise |
| 16 | **Déplacer un dossier**, **copier d'un dossier à l'autre** du disque dur | Moins courant que déplacer un fichier | petit à moyen |
| 17 | **Opus, WMA** (FLAC, Ogg Vorbis et AIFF faits en V1.15.0 ; AAC et M4A en V1.16.0) | `LECTEUR.XOA` lit maintenant le MP3, l'AAC, le FLAC, l'Ogg Vorbis et l'AIFF ; restent l'Opus (libopus) et le WMA, chacun avec son propre accord | moyen chacun (un décodeur libre à télécharger) |
| 18 | **Plusieurs manettes à la fois** | Utile seulement pour des jeux à plusieurs | moyen |
| 19 | **Plus de deux programmes à la fois** | Deux suffisent aujourd'hui | moyen |
| 20 | **Mise en veille** | Seule l'extinction existe | moyen à gros |
| 21 | **Clés USB en exFAT ou NTFS** | FAT32 suffit, la plupart des clés s'y formatent | moyen à gros |
| 22 | **Wifi : WPA3, réseaux cachés, renouvellement de la clé propre à la console** | Rares à la maison ; la box de l'utilisateur marche en WPA2 | moyen |
| 23 | **IPv6** | IPv4 suffit dans la maison | moyen |
| 24 | **Autres dispositions de clavier essayées** avec un vrai clavier | Seule la française l'a été | nul à petit |
| 25 | **Autres modèles de Xbox 360** (Phat, Slim « Winchester ») | Pas de console pour essayer | inconnu |
| 26 | **Un essai qui dépend de l'ordre** des fichiers d'essai (`test_menu` après `test_wifiscan`) | Ne touche que les essais sur PC, pas le noyau | petit |
| 31 | **Fait en V1.18.0, pas encore essayé sur la console.** ~~**Retirer l'ancien lanceur** (la grille de M34, `xo_launcher_show`, et `kernel/skin.c`) : plus appelés depuis l'interface de M124, seulement gardés pour leurs tests ; redessiner le volet du bouton guide dans le style de M124~~ | Du code mort dans le noyau ; le volet a encore l'ancien style | petit |
| 32 | **Fait en V1.0.0 (M125), pas encore essayé sur la console.** **Une interface sans lettres capitales sur les pages** : chaque page dans sa fenêtre, en français écrit (les principales se décrivent, les autres sont relues mot à mot), boutons en couleurs ([INTERFACE.md](INTERFACE.md)) | Demandé par l'utilisateur : « comme un système propre et fini » | fait |
| 34 | **Lire les vidéos** (Multimédia, Vidéos) : le dossier s'ouvre, mais aucun format vidéo n'est lu ; un premier pas possible : des images JPEG à la suite (MJPEG), sans son | Le dossier Vidéos est là depuis V1.0.0 | gros |
| 35 | **Des miniatures des images** dans l'explorateur, et des **sons de l'interface** (un petit clic au déplacement) | Pour finir le soin de l'interface | moyen |
| 36 | **La police d'Aileron avec ses vraies lettres accentuées** (une copie complète d'Aileron, CC0, ou une autre police libre) au lieu des accents composés | Les accents composés sont réussis, mais une police complète serait plus régulière | petit (un téléchargement, avec permission) |
| 37 | **La musique du lecteur pendant les longues opérations** (V1.17.0 ; l'image faite en V1.17.1) : derrière le menu, `LECTEUR.XOA` se tait pendant une copie, une mesure du disque, et pendant que le noyau joue lui-même un son (CD, WAV sans le lecteur) ; aussi « aléatoire » et « répéter » | Le noyau ne le sert que dans sa boucle, le panneau du bouton GUIDE et l'image montrée ; servir ailleurs demanderait de le faire dans chaque attente | petit à moyen |

## Importance lointaine (très gros chantiers)

| # | Ce qui manque | Pourquoi | Coût |
| --- | --- | --- | --- |
| 27 | **HTTPS (chiffrement des connexions)** | Presque tous les sites l'exigent, MusicBrainz compris ; demande une cryptographie complète (échange de clés, certificats) | très gros |
| 28 | **Lecture de vidéo** | Le dossier `VIDEOS` existe, mais il faudrait des décodeurs vidéo | très gros |
| 29 | **Un navigateur, des téléchargements** | Demande HTTPS d'abord | très gros |

## Impossible, ou exclu par choix (ce ne sont pas des manques)

- **Fichiers de plus de 4 Go** : limite du format du disque dur (FATX) et de
  la clé (FAT32).
- **Jeux Xbox 360, clé du lecteur, Xbox Live** : exclus par les règles du
  projet.
- **Écrire la NAND, les eFuses, un micrologiciel** : exclu, le noyau n'en
  contient pas le code.
- **Écrire sur le disque dur hors de `XENONOS`** : exclu.
- **Régler le ventilateur, les tensions, les voyants, l'horloge** : exclu
  sans demande expresse (la console les gère seule).
- **Envoyer une information sur l'utilisateur** : exclu.
