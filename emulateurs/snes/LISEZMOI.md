# XSNES 0.11 : la Super Nintendo pour XenonOS

Un émulateur Super Nintendo écrit en C pour XenonOS, sous GPL-2.0. Il a été écrit à l'origine avec
ChatGPT (jusqu'à la version 0.5), puis repris et amélioré avec un assistant de programmation par IA
jusqu'à la 0.11. Programme : `XSNES.XOA`, empreinte `3709e1ae` (61 824 octets).

## Ce qu'il fait

- **Le jeu** : celui que l'onglet Jeux de XenonOS lui donne (`.sfc`, `.smc`, aussi dans un `.zip`).
  Lancé seul depuis Fichiers, il joue le `GAME.SFC` posé à côté de lui.
- **Le processeur du son** (SPC700) : le transfert de démarrage, et le retour par son vecteur. Leur
  correction a fait jouer la plupart des jeux qui restaient noirs.
- **L'image** : les modes graphiques courants, dont le mode 7. Le dessin se fait par tuiles de
  8 points, avec des tables à la place des décalages variables, lents sur le processeur de la
  Xbox 360. Une image en retard est calculée sans être dessinée (trois de suite au plus). L'image est
  montrée au tour suivant, pour ne pas attendre l'écran. **Depuis la 0.11**, le dessin des lignes
  d'une image est partagé entre trois fils du processeur (les tâches que XenonOS lui donne),
  pendant que la machine calcule : chaque fil dessine une bande, et l'image est la même point pour
  point qu'avec un seul (12 000 états comparés sur PC, aucun écart).
- **Les interruptions de l'image** : à la ligne 225, avec les drapeaux de `$4200` et `$4210`.
- **La vitesse** : 50 images par seconde pour un jeu européen, 60 sinon.
- **Les parties** : gardées en quittant, puis reprises.
- **Le journal** : une ligne `XSNES 5S` toutes les 5 s (depuis la 0.11, aussi le temps du dessin
  des lignes et le nombre de fils qui l'ont fait).

## Les commandes

| Manette Xbox 360 | Super Nintendo |
| --- | --- |
| croix | croix |
| A, B, X, Y | A, X, B, Y (chaque bouton à la même place sur la manette) |
| LB, RB | L, R |
| START | Start |
| BACK | Select |
| LB + RB ensemble | « Quitter le jeu ? » |

## État

- **Sur PC**, sur 569 jeux de la collection de l'auteur : 462 jouent (97 avant les corrections),
  13 restent noirs, 67 figés, 27 refusés (puces de cartouche : Super FX, SA-1, DSP…).
- **Sur la console** (9 décembre 2026) : vitesse juste à 50 Hz, environ 130 images montrées sur
  250. Il faut environ 14,6 ms de calcul et 21 ms de dessin par image montrée, donc une image sur
  deux reste sautée.
- **Sur la console** (10 décembre 2026, image par la puce) : 245 images montrées sur 250 à 50 Hz,
  14,8 ms de calcul en moyenne par image et jusqu'à 17 ms, pour 20 ms disponibles. Le 11 décembre,
  l'auteur la juge bonne, mais à améliorer un peu (version 0.10).
- **La 0.11** (dessin sur trois fils) est copiée sur la clé de l'auteur le 16 décembre 2026, **pas
  encore essayée sur la console**.
- **Limites** : les puces de cartouche ne sont pas gérées ; le calcul d'une image laisse peu de
  marge (jusqu'à 17 ms sur 20).

## Construire et essayer

```powershell
python ..\..\sdk\xoa.py build XSNES       # -> build\XSNES.XOA
```

Avec le kit de ce dépôt, la commande redonne exactement le programme publié, `3709e1ae`.

Les essais sur PC sont dans `tests/`, à compiler avec Zig, avec `-I ../../include -I XSNES` :
- `test_ipl.c` : le transfert du processeur du son ;
- `test_mode7.c` : le mode 7 ;
- `test_state.c` : l'état gardé et repris ;
- `test_v3.c` à `test_v7.c` : les corrections de chaque version.

`make_demo.py` et `make_mode7.py` font les démos.

## Les fichiers

| Chemin | Contenu |
| --- | --- |
| `XSNES/` | le programme : `main.c` (XenonOS), `snes.c` (la machine), `apu.c` (le son), le reste |
| `tests/` | les essais sur PC et les générateurs de démos |
| `demo/GAME.SFC`, `demo/MODE1.SFC` | deux démos originales (pas des jeux du commerce) |

Licence : GPL-2.0, voir `LICENSE` à la racine du dépôt.
