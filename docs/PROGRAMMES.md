# Programmes chargés depuis la clé USB (M8, graphisme en M9)

> Depuis M29, un programme tourne sur un autre fil du processeur que le
> noyau, sans rien changer à son interface : voir [COEURS.md](COEURS.md).

## Principe

Jusqu'à M7, tout ce que fait XenonOS était compilé dans le noyau. M8 permet
de lancer un **programme séparé**, lu sur la clé USB : un fichier `.XOA`
choisi dans l'explorateur, chargé en mémoire, exécuté, puis retour au menu.

Depuis M59, un programme est construit **sans droits** par défaut : il
ne voit que sa mémoire et demande tout au noyau, qui contrôle ses demandes
([PROTECTION.md](PROTECTION.md)).

**Avertissement.** Un programme **à tous les droits** (il les demande par
`#define XO_APP_ALL_RIGHTS 1`, ou il a été construit avant M59 sans
protection) s'exécute avec les mêmes droits que le noyau et sans
protection mémoire : il peut tout faire sur la console, y compris ce que
le noyau s'interdit (écrire librement sur un stockage, par exemple). Les
garanties du noyau ne valent pas pour lui. Le noyau prévient et demande
une confirmation de plus avant de le lancer. Dans tous les cas, ne lancer
que des programmes dont on connaît la source.

## Le dossier APP, les noms et les icônes (V1.22.0, jalon M154)

Le 7 décembre 2026, l'utilisateur : « il faut leur trouver un nom », « pour
la hiérarchie dans la clé il faut un dossier APP (tous les .XOA) et l'onglet
programme les voit tout seul », « si possible un picto (icon) des
programmes ».

- **Les noms** : le lecteur de sons s'appelle **Pulsar** (`PULSAR.XOA`,
  `LECTEUR.XOA` avant), le lecteur vidéo **Cinéma** (`CINEMA.XOA`,
  `VIDEO.XOA` avant), le navigateur **Boussole** (`BOUSSOLE.XOA`,
  `NAVIGUE.XOA` avant), les noms qu'il a choisis. Leurs dossiers de sources
  ne changent pas (`apps/lecteur`, `apps/video`, `apps/navigue`) : une ligne
  `nom` de leur `sources.txt` donne le nom du fichier (`scripts/build.py`,
  `sdk/xoa.py`).
- **Le dossier `APP`** à la racine de la clé : l'onglet **Programmes** y
  cherche les `.XOA` d'abord, puis à la racine (un programme du même nom
  n'est montré qu'une fois), dix au plus (huit avant). Le noyau y cherche
  aussi Pulsar et Cinéma quand un son ou un film est ouvert. Un programme
  lit ses fichiers à côté de lui (`CACERT.PEM` pour Boussole, `LISEZMOI.TXT`
  pour Bonjour, `ETOILE.BMP` et `TETE.BMP` pour Comète, `LIVRE.TXT` pour
  Chrono). Sa **sauvegarde** est cherchée à côté de lui, puis à la racine de
  la même clé : les `.SAV` restent où ils étaient (le record de Comète n'est
  ni déplacé ni copié).
- **Les icônes** : chaque programme porte dans son fichier une section
  `.xo_icone` jamais chargée en mémoire : « XOIC », la version 1, les côtés
  96 et 40 (ceux des icônes des cartes du menu), le nom qu'il se donne
  (« Cinéma », avec son accent, 24 octets en Latin-1) et son icône aux deux
  tailles en 16 niveaux, d'une seule couleur comme celles du noyau (le menu
  la teinte). `scripts/make_icones.py` les dessine (des cercles, des traits,
  des polygones : une onde pour Pulsar, un clap pour Cinéma, une boussole,
  une comète, un cube, un chronomètre, une bulle, un bouclier, une liste)
  et écrit le `icone.c` de chaque programme, jamais à la main. Le noyau la
  lit sur la clé (`kernel/app.c`, `xo_app_icon` : chaque place et chaque
  longueur vérifiées avant lecture) dans 54 Ko empruntés une fois au
  distributeur ; un programme sans elle garde l'icône habituelle.

## Format d'un programme

- Fichier ELF32 PowerPC gros-boutiste, extension `.XOA`, lié avec
  `apps/app_user.ld` à l'adresse `0x30400000` (sans droits), ou avec
  `apps/app.ld` à `0x00400000` (`XO_APP_BASE`, tous les droits). En
  mémoire, c'est le même endroit.
- Zone des programmes : `0x00400000`–`0x007fffff` (4 Mio). Les 64 derniers
  Kio sont la pile du programme.
- L'image commence par un en-tête de 16 octets (`struct xo_app_header`) :
  signature `XOAU` (sans droits) ou `XOAP` (tous les droits), version des services attendue, adresse de la fonction
  principale. La macro `XO_APP(fonction);` le produit.
- La fonction principale reçoit un pointeur vers `struct xo_api` et renvoie un
  nombre, affiché par le noyau à la fin.

## Services offerts (`include/xo_app.h`)

### Version 1 : texte, manette, temps, fichiers

| Service | Rôle |
| --- | --- |
| `clear`, `locate`, `color`, `puts`, `put_dec`, `put_hex` | Écran texte (`columns` × `rows`) |
| `pad` | État de la manette ; rafraîchit aussi l'écran et fait vivre l'USB |
| `sleep_ms` | Attente, pendant laquelle l'écran et l'USB continuent |
| `uptime_ms` | Millisecondes depuis le démarrage du noyau |
| `file_read` | Lecture d'un fichier du dossier d'où le programme a été lancé |

### Version 2 : dessin graphique

| Service | Rôle |
| --- | --- |
| `width`, `height` | Taille de l'image en pixels |
| `gfx_start(couleur)` | Quitte l'écran texte et remplit l'image |
| `gfx_fill(x, y, l, h, couleur)` | Rectangle plein |
| `gfx_blit(x, y, l, h, pixels)` | Copie d'une image, ligne par ligne |
| `gfx_text(x, y, échelle, couleur, fond, texte)` | Texte au pixel, caractères de 6 × 9 fois l'échelle |
| `gfx_present()` | Affiche ce qui a été dessiné depuis le dernier appel |
| `gfx_end()` | Retour à l'écran texte, redessiné par le noyau |

Les couleurs sont au format `0x00RRVVBB`. Tout dessin est découpé aux bords
de l'image. Le framebuffer est fait de blocs de 32 × 32 pixels rangés dans un
ordre particulier : un rectangle aligné sur des multiples de 32 est rempli
bloc par bloc, bien plus vite qu'un rectangle quelconque. `gfx_present` ne
publie que les bandes de 32 lignes touchées. Depuis M46B il attend que
l'écran soit entre deux images avant de les publier : un dessin n'apparaît
plus à moitié fait. Il reste préférable de ne redessiner que ce qui change :
chaque bande touchée est recopiée vers l'écran.

Pendant une session graphique, le texte du noyau (ligne d'état, messages USB)
est mémorisé sans être affiché ; il réapparaît à `gfx_end` ou à la fin du
programme. Les services ne font que s'ajouter d'une version à l'autre : un
programme indique la version dont il a besoin (`#define XO_APP_NEEDS 1` avant
d'inclure `xo_app.h` pour un programme en mode texte) et le noyau accepte
toute version jusqu'à la sienne.

### Version 3 : son

| Service | Rôle |
| --- | --- |
| `sound_note(fréquence, durée, volume)` | Ajoute une note en onde carrée à une file de 16 |
| `sound_stop()` | Abandonne les notes pas encore jouées |

Fréquence de 20 à 12000 Hz (0 = silence), durée jusqu'à 5000 ms, volume de 0
à 100. Les notes sont produites pendant que le programme appelle `pad`,
`sleep_ms` ou `uptime_ms`. Voir [SON.md](SON.md).

### Version 4 : images

| Service | Rôle |
| --- | --- |
| `image_load(nom, pixels, capacité, &largeur, &hauteur)` | Lit un BMP du dossier du programme, prêt pour `gfx_blit` |

Renvoie 1 en cas de succès ; 0, sans rien écrire, si le fichier est absent,
illisible, non pris en charge ou plus grand que la capacité donnée (en
pixels). Voir [IMAGES.md](IMAGES.md).

### Version 5 : sauvegarde

`save_read` et `save_write` gardent jusqu'à 496 octets dans le fichier `.SAV`
du programme, qui doit avoir été créé à l'avance. Voir
[SAUVEGARDE.md](SAUVEGARDE.md).

### Version 6 : mémoire à la demande

`memory_take` prête un morceau de mémoire rempli de zéros, par blocs de
64 Ko, pris sur 192 Mo ; `memory_give` le rend. Ce qu'un programme détient
encore à sa fin lui est repris. Voir [MEMOIRE.md](MEMOIRE.md).

### Version 7 : la 3D, dessinée par la puce graphique

Cinq services ; l'histoire et les garde-fous sont dans [3D.md](3D.md).
Essayés sur la console le 1er décembre 2026 avec CUBE3D.

- `g3d_start(rgb)` prend l'image comme `gfx_start`, met la puce en route
  si elle ne l'était pas et lui donne l'écran. `rgb` est le fond de toutes
  les images. Rend 1 si la 3D est prête, 0 sinon : le programme continue
  alors en 2D.
- `g3d_mesh(coins, nombre, indices, nombre)` donne un objet. Chaque coin
  tient en **douze nombres** : sa place (x, y, z), sa normale (x, y, z),
  quatre nombres inutilisés, puis sa place dans l'image qu'il porte (u, v,
  de 0 à 1, répétée au-delà). Les indices vont par trois, un triangle. Au
  plus 8 objets, de 340 coins et 2 040 indices. Rend le numéro de l'objet,
  à partir de 1, ou 0 s'il est refusé.
- `g3d_draw(objet, position, lumière)` ajoute un objet à l'image en cours.
  La position tient en 32 nombres : la matrice qui amène un coin à l'écran,
  puis celle qui tourne sa normale. La lumière : une direction, puis 0. Au
  plus 32 objets par image.
- `g3d_show()` montre l'image, au moment où l'écran finit la sienne :
  soixante par seconde. Rend 0 si la puce ne répond plus.
- `g3d_end()` revient à ce que dessinent les services `gfx_`.

Ce que portent les triangles, c'est **ce que le programme dessine avec les
services 2D** : tant que la 3D est en route, ce dessin n'est pas montré et
`gfx_present` ne fait rien.

Les nombres sont des nombres à virgule de 32 bits. Un programme qui
calcule avec écrit `#define XO_APP_FLOAT 1` avant d'inclure `xo_app.h` :
il est alors compilé avec les calculs à virgule du processeur. Il n'a
toujours pas de bibliothèque : `apps/cube3d/g3d_math.h` fournit sinus,
racine et les matrices (perspective, déplacement, rotation), avec les
conventions de l'exemple du cube de libxenon.

### Version 10 : les autres manettes et la souris (V1.14.0)

`player_pad(joueur, &etat)` donne la manette du joueur 2, 3 ou 4 (1 : la
première seule ; `pad` les donne toutes ensemble), et `mouse(&souris)` la
souris : ses boutons (1 gauche, 2 droit, 4 milieu), son pointeur sur l'image
(il part du milieu) et les crans de la molette depuis le dernier appel. Les
programmes sans droits les ont aussi (`kernel/user.c` vérifie l'adresse
donnée), même pendant leurs tâches : le noyau y écrit seulement.

### Version 11 : le document et le son du programme (V1.15.0)

Pour [Pulsar](LECTEUR.md) (`LECTEUR.XOA` alors), le premier à s'en servir.

| Service | Rôle |
| --- | --- |
| `doc_name(nom, place)` | le nom du document (coupé à `place` octets, zéro final compris) ; rend sa taille, 0 sans document |
| `doc_read(où, sortie, octets)` | lit le document comme `file_read` lit un fichier : les octets lus, 0 sans document, après sa fin ou une fois son volume changé |
| `sound_pcm(échantillons, images, fréquence, canaux)` | donne du son au noyau : des échantillons de 16 bits dans l'ordre du processeur, 1 ou 2 canaux, 4 000 à 192 000 images par seconde, 4 096 images au plus ; rend celles prises (0 : la file est pleine) ; 0 image : le dernier morceau est joué, complété de silence |
| `sound_waiting()` | les millisecondes de son qui restent à entendre |

Le **document** est le fichier que l'utilisateur a ouvert dans
l'explorateur et que le noyau a donné à ce programme (un son, pour le
lecteur), sur la clé, un disque ou le disque dur : en lecture seule, à ce
programme seul, oublié à sa fin. Depuis V1.17.1 il reste lisible quand
l'explorateur change de support (la clé par elle-même, le disque dur par un
montage à part), sauf un disque, lu seulement sur son montage. Le noyau met le son à 48 000 images par
seconde (`kernel/wav.c`, la conversion des WAV) et le joint à la file du
contrôleur. `sound_pcm` ne se mélange pas avec `sound_note`.
`kernel/user.c` vérifie chaque adresse (et, pour le son, l'alignement, le
nombre d'images, la fréquence, les canaux) ; ni les tâches ni le programme
qui attend derrière n'ont ces services.

Depuis V1.15.0, un programme peut être fait de **plusieurs fichiers C**
(tous ceux de son dossier, `main.c` d'abord) et apporter les en-têtes de sa
propre petite bibliothèque C dans un dossier `libc/` : `scripts/build.py`
les compile tous avec les mêmes options. Depuis V1.16.0, un fichier
`sources.txt` dans son dossier nomme d'autres fichiers C à compiler avec
lui : `noyau` (un fichier du noyau, tel quel, avec tous ses
avertissements), `tiers` (du code d'autrui, tel quel, sans ses
avertissements), précédés au besoin d'une ligne `options`
([LECTEUR.md](LECTEUR.md) : les décodeurs d'images du noyau et faad2).

### Version 12 : les ordres du bouton GUIDE, les autres sons du dossier (V1.17.0)

Pour [Pulsar](LECTEUR.md) encore.

| Service | Rôle |
| --- | --- |
| `orders()` | `XO_ORDER_BEHIND` (le bit de poids fort) tant que le programme attend derrière le menu, plus le dernier ordre du bouton GUIDE, donné une fois : `XO_ORDER_PAUSE`, `XO_ORDER_NEXT`, `XO_ORDER_PREVIOUS`, ou `XO_ORDER_NEW` (un autre son a été ouvert : le document est maintenant celui-là) |
| `doc_next(pas, nom, place, où)` | le document devient le son suivant (1) ou précédent (−1) de son dossier, dans l'ordre de l'explorateur (0 : il reste le même) ; son nom copié comme `doc_name`, `où[0]` sa place (depuis 1), `où[1]` le nombre de sons du dossier ; rend sa taille, 0 s'il n'y en a pas (le document ne change pas) |

Ils ne servent qu'au programme qui tient le document. **Derrière le
menu**, ce programme-là reçoit aussi une réponse pour son son, son
document, ses ordres, sa manette (qui ne dit rien) et son dessin (laissé
de côté), jusqu'à huit demandes par tour ([PROTECTION.md](PROTECTION.md)) :
il peut continuer de jouer ; depuis V1.22.0 sa souris aussi (elle ne dit rien). `kernel/user.c` vérifie le pas (−1, 0 ou 1), la
place (1 à 4 096 octets), les adresses et l'alignement de `où`.

### Version 13 : l'unité vectorielle (V1.20.0)

Aucun service nouveau : un programme sans droits qui demande la version 13
(`#define XO_APP_VECTOR 1`) a l'unité vectorielle du processeur, ses 128
registres vidés au départ ([PROTECTION.md](PROTECTION.md)). La construction
refuse les instructions AltiVec que le Xenon n'a pas. Pour
[Cinéma](LECTEUR-VIDEO.md) (`VIDEO.XOA` alors).

### Version 14 : Internet (V1.21.0)

Seulement quand Internet a été ouvert à la manette, seulement vers des
adresses publiques ([RESEAU.md](RESEAU.md)). Pour
[Boussole](NAVIGATEUR.md) (`NAVIGUE.XOA` alors).

| Service | Rôle |
| --- | --- |
| `net_open(hôte, port)` | cherche le nom (ou prend l'adresse écrite) et ouvre une connexion TCP ; rend son numéro (1 à 4), 0 si les quatre sont prises |
| `net_state(c)` | `XO_NET_FINDING`, `_CONNECTING`, `_OPEN`, `_ENDED` (l'autre côté a fini), puis, quand c'est fini, pourquoi : `_CLOSED` (Internet fermé), `_NO_WAY`, `_BAD_NAME`, `_NO_SUCH_NAME`, `_NO_ADDRESS`, `_NAME_FAILED`, `_REFUSED`, `_NO_ANSWER`, `_CUT` |
| `net_send(c, octets, combien)` | prend ce qui tient (64 Kio au plus par appel) et rend combien |
| `net_receive(c, où, place)` | copie ce qui est arrivé, rend combien (0 : rien pour l'instant) |
| `net_close(c)` | la laisse : doucement si tout a été lu et l'autre côté a fini, sinon tout de suite |
| `net_random(où, combien)` | des octets imprévisibles (256 au plus) |
| `clock_utc()` | l'heure de la console, en secondes depuis 1970 (0 : inconnue) |

### Version 9 : tâches sur plusieurs fils (M63)

Pour les programmes sans droits. Le programme écrit
`#define XO_APP_TASKS 3` (1 à 3) avant d'inclure `xo_app.h`.

| Service | Rôle |
| --- | --- |
| `tasks` | Combien de tâches le noyau a données : peut-être moins que demandé, ou 0 |
| `task_start(fonction, argument)` | Lance la fonction sur un autre fil. Rend le numéro de la tâche, ou 0 si aucun fil n'est libre |
| `task_done(numéro)` | 1 quand la tâche a fini |
| `task_wait(numéro)` | Attend la fin et rend le résultat de la fonction. Le fil n'est libre pour une autre tâche qu'après |

- Les tâches partagent la mémoire du programme. Aucune ne doit utiliser
  ce qu'une autre écrit avant que `task_done` ou `task_wait` ait dit
  qu'elle a fini. Deux tâches ne devraient pas écrire dans le même bloc de
  128 octets : ce serait juste, mais lent.
- Une tâche n'a droit à **aucun service** du noyau. Pendant qu'une tâche
  tourne, le programme n'a droit qu'à `pad`, `sleep_ms`, `uptime_ms` et
  aux fonctions ci-dessus : **les autres services ne font rien et
  répondent 0**, `memory_give` compris.
- Les fils donnés restent réservés jusqu'à la fin du programme et n'aident
  plus le noyau à copier l'image : n'en demander que ce qui sert.
- Un résultat de `0xfffffff0` ou plus devient `0xffffffef`.

`TACHES.XOA` (`apps/taches`) en est un exemple. Un programme à tous les
droits reçoit `tasks` = 0. Les programmes construits avant M63 marchent
sans changement.

### Programmes sans droits (M57, par défaut depuis M59)

`scripts/build.py` construit ainsi tout programme qui n'écrit pas
`#define XO_APP_ALL_RIGHTS 1` avant d'inclure `xo_app.h`. Le code source
est le même. Le programme a **tous les services** (version 9), avec
quelques limites :

- un texte fait au plus 4 095 caractères ;
- un fichier `.SAV` ne se lit que par les services de sauvegarde, et
  `WIFI.SAV` n'est jamais la sauvegarde d'un programme (ces deux règles
  valent pour tous les programmes) ;
- au plus 64 morceaux de mémoire prêtés à la fois ;
- pas de calcul vectoriel, sauf pour un programme qui demande la version
  13 (V1.20.0, `#define XO_APP_VECTOR 1` : voir `sdk/LISEZMOI.md`) ;
- un résultat de `0xfffffff0` ou plus devient `0xffffffef` ;
- il peut attendre derrière un autre programme (M67). Il ne le voit pas,
  sinon que sa prochaine demande attend, puis trouve l'écran comme il
  l'avait laissé. Depuis M69, l'heure, les attentes, ses fichiers, sa
  sauvegarde et sa mémoire lui sont encore donnés pendant qu'il attend :
  seul ce qui se voit ou s'entend attend son retour.

`apps/garde` essaie ce qui doit être refusé. Tout est expliqué dans
[PROTECTION.md](PROTECTION.md).

### CHRONO, le programme qui travaille derrière (M69)

`apps/chrono` : A lance soixante secondes de travail qui ne demandent au
noyau que l'heure, des attentes de 100 ms, la lecture de `LIVRE.TXT` (512
octets chaque seconde) et 64 Ko de mémoire pris puis rendus toutes les cinq
secondes. L'écran n'est écrit qu'avant et après. Gardé ouvert pendant ce
temps, il continue (M69) ; ramené devant après une minute, il montre déjà
son résultat : la durée, le nombre d'attentes, **la plus longue** (un peu
plus de 100 ms s'il n'a pas été retenu), les lectures et la mémoire. B
quitte ; le résultat renvoyé est le nombre de travaux faits.

### CUBE3D, l'exemple en 3D

`apps/cube3d` : un cube qu'on tourne au stick gauche ; A le laisse tourner
seul ou l'arrête, B quitte. Le résultat renvoyé est le nombre d'images
montrées.

### COMETE, le jeu d'exemple

`apps/comete` : on dirige une comète à la croix ou au stick gauche, on ramasse
des étoiles, on évite les murs et sa propre traînée, qui s'allonge. START
rejoue après un choc, B quitte ; le résultat renvoyé est le meilleur score.
Tout est dessiné sur une grille de cellules de 32 pixels, et seules les
cellules qui changent sont redessinées. En haut à droite, deux mesures prises
au lancement : `EFFACER` (remplissage de toute l'image) et `DECOR` (dessin du
terrain cellule par cellule), en millisecondes.

Rien n'est piloté par interruption : l'écran et la manette ne sont mis à jour
que lorsque le programme appelle `pad`, `sleep_ms` ou `uptime_ms`. Un
programme doit donc en appeler un régulièrement.

## Chargement (`kernel/app.c`)

Le fichier vient d'un support amovible : il est traité comme une donnée non
fiable. Avant d'écrire le moindre octet en mémoire, le chargeur vérifie
l'en-tête ELF, la table des segments (8 au plus), que chaque segment tient
dans le fichier et **entièrement dans la zone des programmes, sous la pile**,
sans chevauchement ni dépassement de 32 bits, puis la signature, la version et
l'adresse d'entrée de l'en-tête XenonOS, lues dans le fichier. `xenon.elf`
lui-même est ainsi refusé (mauvaise adresse). Ensuite seulement les segments
sont copiés, le reste mis à zéro et le cache d'instructions publié.

Ces contrôles protègent le noyau contre un fichier abîmé ou choisi par
erreur. Ils ne rendent pas un programme sûr.

## Exécution (`arch/powerpc/appcall.S`, `kernel/main.c`)

`xo_app_call` sauvegarde les registres que l'ABI confie à l'appelé, passe sur
la pile du programme et l'appelle. Au retour, l'écran de résultat s'affiche.

**Sortie de secours.** Si le programme ne rend pas la main mais appelle encore
les services, maintenir **BACK, START, LB et RB** ensemble l'interrompt :
le noyau restaure sa pile et ses registres comme si le programme était
revenu. Un programme qui boucle sans jamais appeler de service ne peut pas
être interrompu (il n'y a pas d'interruptions) : il faut éteindre la console.
Une faute du processeur dans un programme affiche l'écran rouge de M3.

## Écrire un programme

**Le kit des développeurs (V1.18.0)** permet d'écrire un programme sans
compiler le noyau : [sdk/LISEZMOI.md](../sdk/LISEZMOI.md) (le guide pas à
pas, service par service), [sdk/README.md](../sdk/README.md) en anglais.
Son outil `sdk/xoa.py` crée un programme à partir d'un modèle
(`sdk/modele/main.c`), le compile avec les options et l'édition des liens
de `scripts/build.py`, fait une sauvegarde vierge, et nomme la fonction à
l'adresse d'un écran de faute (par la carte `NOM.map` qu'il écrit à côté).
`scripts/make_sdk.py` en fait le zip publié (`build/XenonOS-SDK-vX.Y.Z.zip` :
l'outil, les trois en-têtes, les deux scripts d'édition des liens, le modèle,
six exemples, les deux guides, la licence). `tests/test_sdk.py` vérifie que
le kit construit chaque programme d'`apps/` octet pour octet comme
`scripts/build.py`, depuis les sources et depuis le zip seul, fait jouer le
modèle sur PC contre le faux noyau de `tests/test_app.py`, et essaie les
refus de l'outil. Le modèle n'a pas encore tourné sur la console.

Dans les sources : créer `apps/<nom>/main.c` ; `scripts/build.py` produit
`build/<NOM>.XOA` (et `python sdk/xoa.py compiler apps/<nom>` le seul).

```c
#include "xo_app.h"

static u32 run(const struct xo_api *api) {
    struct xo_pad_state pad;
    api->clear();
    api->puts("BONJOUR\n");
    while (!(api->pad(&pad) && (pad.buttons & XO_PAD_B))) api->sleep_ms(20);
    return 0;
}

XO_APP(run);
```

Pas de bibliothèque C, pas de variables dans les petites sections de
données (mêmes options que le noyau). Pas de flottants non plus, sauf pour
un programme qui le demande (version 7, `XO_APP_FLOAT`). `apps/bonjour` est
l'exemple fourni : texte, heure, boutons, lecture de `LISEZMOI.TXT`.

## Limites

- `BONJOUR.XOA` a été rapporté fonctionnel sur la console le 29 novembre 2026
  (voir VALIDATION.md). Les tests PC, eux, chargent des programmes et
  comparent la mémoire octet par octet, et exécutent la logique de l'exemple
  compilée pour le PC ; ils n'exécutent aucun code PowerPC.
- Deux programmes ouverts au plus, un seul devant (M67, [LANCEUR.md](LANCEUR.md)).
  Celui qui attend derrière n'a de réponse, jusqu'à son retour, que pour
  l'heure, les attentes, ses fichiers, sa sauvegarde et sa mémoire (M69), et
  ne lit ses fichiers que sur le support d'où il a été lancé. Depuis
  V1.17.0, celui qui tient le document (le lecteur) a aussi son son, son
  document et ses ordres (version 12).
- Depuis V1.21.0 (version 14), un programme atteint Internet, quand
  l'utilisateur l'a ouvert à la manette ; jamais le réseau de la maison.
- La zone `0x00400000`–`0x007fffff` est supposée libre : le noyau n'y met
  rien, mais son contenu laissé par le chargeur XeLL n'a pas été examiné.
