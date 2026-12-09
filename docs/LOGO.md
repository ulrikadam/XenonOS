# Le logo de XenonOS

Choisi par l'utilisateur le 5 décembre 2026 (« A — tuile Xe 54 », parmi
trois idées). Écrit en M122.

![Le logo, tel que XenonOS le dessine (rendu sur PC)](images/logo-xenonos-x2.png)

## Ce qu'il dit

Une case du tableau périodique : le **xénon**, élément **54**, symbole
**Xe**. Le xénon est le gaz des lampes qui brillent d'une lumière
bleu-violet : d'où le bord violet. Le logo ne doit jamais rappeler celui de
la Xbox (pas de boule verte, pas de X dans un cercle).

## Sa forme

- Une case de **216 × 216 points**, aux coins arrondis : un bord violet
  `#8F7BFF` de 5 points, un intérieur bleu nuit `#17183F`.
- Un grand **« Xe »** blanc : le X en deux traits épais, le e en arc ouvert en
  bas à droite, traversé d'une barre.
- **« 54 »** en haut à gauche et **« XenonOS »** en bas, lilas `#B9B0FF`, avec
  la police de XenonOS elle-même (grossie trois fois).
- Le fond autour : le bleu sombre de XenonOS `#101828`.

## Où il vit

- `scripts/make_logo.py` dessine la case et le « Xe » sur le PC, lissés
  (chaque point est la moyenne de 4 × 4 échantillons), et écrit
  `kernel/logo_data.c` : 38 couleurs et 3 610 octets. **On ne modifie jamais
  ce fichier à la main** : on change le script, puis on le relance.
- `kernel/logo.c` dessine le logo et l'écran de démarrage
  (`xo_boot_screen`) avec l'adressage de l'écran de XenonOS.
- `docs/images/logo-xenonos.png` (216 × 216) et `logo-xenonos-x2.png`
  (agrandi deux fois) : le logo tel que le vrai code de XenonOS le dessine,
  rendu sur le PC (`scripts/preview.py`). Ce ne sont pas des photos de la
  console.

## L'écran de démarrage (M122)

**Vu sur la console le 5 décembre 2026** : le logo et la barre pendant le
démarrage, puis le lanceur.

Dès que XenonOS a préparé l'écran, jusqu'à ce que le lanceur le prenne : le
fond sombre, le logo au milieu (un peu au-dessus), une barre violette qui
avance à chaque étape du démarrage, et « DEMARRAGE » dessous. Depuis V1.23.9 la barre a dix pas et le logo reste jusqu'à ce que la clé rapide, les réglages, le 1080p et le Wi-Fi soient faits ; le mot sous la barre dit ce qui se fait (« CLE USB », « CONNEXION AU WIFI », « ECRAN EN 1080P »), et le menu n'arrive qu'une fois, prêt.
Pendant ce temps, le texte du démarrage n'est pas affiché mais il va
toujours au journal. Si le test de la mémoire échoue, ou si une faute
survient, le texte s'affiche comme avant.

![L'écran de démarrage (rendu sur PC)](images/logo-demarrage.png)

Depuis M123 (vu sur la console le 5 décembre 2026), **le petit chargeur** montre le même écran dès qu'il a l'écran,
avec « CHARGEMENT » et une barre de quatre pas, pendant qu'il lit XenonOS sur
la clé ; XenonOS reprend ensuite avec « DEMARRAGE ».

![L'écran du chargeur (rendu sur PC)](images/logo-chargement.png)

`tests/test_logo.py` vérifie, point par point, l'écran que dessine le code de
XenonOS, la barre étape par étape, les écrans trop petits (rien de dessiné),
que `kernel/logo_data.c` est bien celui du script, et neuf défauts
volontaires.
