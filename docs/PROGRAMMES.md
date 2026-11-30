# Programmes chargés depuis la clé USB (M8, graphisme en M9)

> Depuis M29, un programme tourne sur un autre fil du processeur que le
> noyau, sans rien changer à son interface : voir [COEURS.md](COEURS.md).

## Principe

Jusqu'à M7, tout ce que fait XenonOS était compilé dans le noyau. M8 permet
de lancer un **programme séparé**, lu sur la clé USB : un fichier `.XOA`
choisi dans l'explorateur, chargé en mémoire, exécuté, puis retour au menu.

**Avertissement.** Un programme s'exécute avec les mêmes droits que le noyau
et sans protection mémoire : il peut tout faire sur la console, y compris ce
que le noyau s'interdit (écrire librement sur un stockage, par exemple). Les
limites d'écriture décrites ailleurs valent pour le noyau, pas pour les
programmes qu'on lui demande de lancer. Ne lancer que des programmes dont on
connaît la source ; l'explorateur le rappelle et demande confirmation.

## Format d'un programme

- Fichier ELF32 PowerPC gros-boutiste, lié avec `apps/app.ld` à l'adresse
  `0x00400000` (`XO_APP_BASE`), extension `.XOA`.
- Zone des programmes : `0x00400000`–`0x007fffff` (4 Mio). Les 64 derniers
  Kio sont la pile du programme.
- L'image commence par un en-tête de 16 octets (`struct xo_app_header`) :
  signature `XOAP`, version des services attendue, adresse de la fonction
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
publie que les bandes de 32 lignes touchées. Il n'y a ni double tampon ni
synchronisation verticale : un programme qui efface puis redessine de grandes
zones à chaque image scintillera ; mieux vaut ne redessiner que ce qui change.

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

Créer `apps/<nom>/main.c` ; `scripts/build.py` produit `build/<NOM>.XOA`.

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

Pas de bibliothèque C, pas de flottants, pas de variables dans les petites
sections de données (mêmes options que le noyau). `apps/bonjour` est
l'exemple fourni : texte, heure, boutons, lecture de `LISEZMOI.TXT`.

## Limites

- `BONJOUR.XOA` a été rapporté fonctionnel sur la console le 29 novembre 2026
  (voir VALIDATION.md). Les tests PC, eux, chargent des programmes et
  comparent la mémoire octet par octet, et exécutent la logique de l'exemple
  compilée pour le PC ; ils n'exécutent aucun code PowerPC.
- Un seul programme à la fois ; pas de mémoire dynamique ; pas de protection.
- La zone `0x00400000`–`0x007fffff` est supposée libre : le noyau n'y met
  rien, mais son contenu laissé par le chargeur XeLL n'a pas été examiné.
