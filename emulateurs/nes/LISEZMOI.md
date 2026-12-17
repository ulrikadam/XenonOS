# XNES 1.3 : la NES pour XenonOS

Un émulateur NES écrit en C pour XenonOS, sous GPL-2.0. Il a été écrit à l'origine avec ChatGPT
(versions 0.1 à 1.0), puis repris et amélioré avec un assistant de programmation par IA jusqu'à la
1.3. Programme : `XNES.XOA`, empreinte `d6eff80b` (37 332 octets).

## Ce qu'il fait

- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne (fichier `.nes`, aussi dans un `.zip`).
  Lancé seul depuis Fichiers, il joue le `GAME.NES` posé à côté de lui.
- **L'image** : par la puce graphique (`film_show`, sans lissage), agrandie ; une image en retard est
  calculée sans être dessinée (trois de suite au plus).
- **Le son** : les cinq voies, avec durées, enveloppes, balayages, le triangle et `$4015`.
- **Les cartouches** : huit types (mappers) en plus des simples ; les en-têtes douteux sont devinés.
- **La vitesse** : 50 images par seconde pour un jeu européen, d'après son nom de fichier (`(E)`,
  `(Europe)`, `(F)`, `(G)`…), 60 sinon.
- **Les parties** : l'état de la machine et la mémoire de cartouche sont gardés en quittant, puis
  repris (`game_store`, `game_fetch`).
- **Le journal** : une ligne `XNES 5S` toutes les 5 s (images calculées et montrées, temps).

## Les commandes

| Manette Xbox 360 | NES |
| --- | --- |
| croix | croix |
| A | A |
| B ou X | B |
| START | Start |
| BACK | Select |
| LB + RB | « Quitter le jeu ? » |

La deuxième manette est le joueur 2.

## État

- **Sur PC**, sur 365 jeux de la collection de l'auteur : 326 jouent, 3 restent noirs, 6 sont
  refusés (5 sans en-tête, 1 cartouche MMC5).
- **Sur la console** (9 décembre 2026) : pleine vitesse, 250 images montrées sur 250 à 50 Hz,
  9,5 ms de calcul par image.
- **Limites** : la cartouche MMC5 et d'autres puces rares ne sont pas gérées.

## Construire et essayer

Depuis ce dossier :

```powershell
python ..\..\sdk\xoa.py build XNES        # -> build\XNES.XOA
```

Le programme publié (`d6eff80b`, celui qui a été essayé sur la console) a été construit avec le
kit de XenonOS **V1.36.0** (`XenonOS-SDK-v1.36.0.zip`, page des versions) : avec lui, la commande
le redonne exactement. Le kit de ce dépôt donne `afeb1497`, le même code rangé autrement, pas
encore essayé sur la console.

Les essais sur PC (`tests/`, avec Zig) :

```powershell
zig cc -std=c11 -O2 -UNDEBUG -Wall -Wextra -I ../../include tests/test_mappers.c XNES/state.c -o test_mappers
zig cc -std=c11 -O2 -Wall -Wextra -Werror -I ../../include tests/test_state.c XNES/nes.c XNES/state.c -o test_state
zig cc -std=c11 -O2 -UNDEBUG -Wall -Wextra -I ../../include -I XNES tests/test_region.c XNES/region.c -o test_region
./test_state demo/GAME.NES
```

- `test_mappers` : les huit cartes, sur des cartouches fabriquées dans l'essai.
- `test_state` : 120 images, l'état gardé, puis repris dans une autre machine ; on obtient la même
  image et la même mémoire.
- `test_region` : 13 noms européens et 20 autres.

Avec `zig cc -O2`, gardez `-UNDEBUG` pour que les `assert` comptent.

## Les fichiers

| Chemin | Contenu |
| --- | --- |
| `XNES/` | le programme : `main.c` (XenonOS), `nes.c` (la machine), `region.c`, `save.c`, `state.c` |
| `tests/` | les essais sur PC et `make_demo.py`, qui fait `GAME.NES` |
| `demo/GAME.NES` | une démo originale (pas un jeu du commerce) |

Licence : GPL-2.0, voir `LICENSE` à la racine du dépôt.
