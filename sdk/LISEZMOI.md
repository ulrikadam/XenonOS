# Le kit des développeurs de XenonOS : écrire des programmes `.XOA`

*In English: [README.md](README.md).*

Un fichier `.XOA` est un programme pour
[XenonOS](https://github.com/ulrikadam/XenonOS), lu sur la clé USB et lancé
depuis le menu de la console. Il s'écrit en C, reçoit du noyau une table de
**services** (écran, manettes, heure, fichiers, dessin, son, images,
sauvegardes, mémoire, 3D, fils du processeur) et tourne **sans droits** : il
ne voit que sa propre mémoire, et le noyau vérifie tout ce qu'il demande.

Ce kit contient tout ce qu'il faut pour en construire un **sans compiler
XenonOS lui-même** : les en-têtes, les scripts d'édition des liens, un petit
outil (`xoa.py`), des modèles et six exemples, et, depuis V1.37.0, **libxo**
(une bibliothèque : textes, dessin, manette, son, images, sauvegarde), un
**simulateur** qui fait tourner un programme sur le PC dans une fenêtre, des
**outils** pour les images, les pictogrammes et les sons, et la **ligne** du
code où un programme a planté. Avec `--sans-lignes`, il construit un
programme exactement comme le fait la compilation de XenonOS : la même
source donne les mêmes octets (par défaut il garde aussi la table des lignes
du programme, pour la section 13, ce qui change quelques-unes de ses
instructions).

- [1. Ce qu'il faut](#1-ce-quil-faut)
- [2. Installer le kit](#2-installer-le-kit)
- [3. Votre premier programme, pas à pas](#3-votre-premier-programme-pas-à-pas)
- [4. L'essayer sur le PC : le simulateur](#4-lessayer-sur-le-pc--le-simulateur)
- [5. Partir d'un modèle](#5-partir-dun-modèle)
- [6. libxo, la bibliothèque](#6-libxo-la-bibliothèque)
- [7. Un jeu pas à pas avec libxo](#7-un-jeu-pas-à-pas-avec-libxo)
- [8. Comment un programme est fait](#8-comment-un-programme-est-fait)
- [9. Les services, famille par famille](#9-les-services-famille-par-famille)
- [10. Les règles (pas de bibliothèque C, mémoire, nombres)](#10-les-règles)
- [11. De plus gros programmes : plusieurs fichiers, votre bibliothèque C, le code d'autrui](#11-de-plus-gros-programmes)
- [12. Images, pictogrammes et sons : les outils](#12-images-pictogrammes-et-sons--les-outils)
- [13. Quand quelque chose ne va pas](#13-quand-quelque-chose-ne-va-pas)
- [14. Les exemples](#14-les-exemples)
- [15. Les commandes de l'outil](#15-les-commandes-de-loutil)
- [16. Dans les sources de XenonOS](#16-dans-les-sources-de-xenonos)
- [17. Licence](#17-licence)

## 1. Ce qu'il faut

| | |
| --- | --- |
| Un PC | Windows (x86-64 ou Arm), Linux (x86-64 ou Arm64) ou macOS (Intel ou Apple silicon) |
| Python 3.8 ou plus récent | [python.org](https://www.python.org/downloads/) ; sous Windows, cochez « Add python.exe to PATH » à l'installation. Rien d'autre à installer avec |
| Le compilateur, Zig 0.14.1 | récupéré par le kit lui-même, une fois (section 2) : 45 à 82 Mo à télécharger, environ 330 Mo une fois extrait, gardé dans le dossier du kit |
| Une Xbox 360 qui démarre XenonOS | voir `INSTALLATION.txt` de la version publiée ; les services de version 12 demandent XenonOS V1.17.0 ou plus récent |
| Une clé USB | celle d'où XenonOS démarre (FAT32) |

Ni SDK Xbox, ni libxenon, ni bibliothèque C : un programme ne parle qu'au
noyau.

## 2. Installer le kit

1. Décompressez `XenonOS-SDK-v1.84.0.zip` où vous voulez. Ouvrez un
   terminal dans le dossier `XenonOS-SDK-v1.84.0` (sous Windows : dans
   l'Explorateur, *Fichier › Ouvrir Windows PowerShell*, ou tapez
   `powershell` dans la barre d'adresse).
2. Récupérez le compilateur :

   ```
   python xoa.py zig
   ```

   Il télécharge depuis ziglang.org l'archive officielle de Zig 0.14.1 pour
   votre système, compare son empreinte SHA-256 à celle écrite dans
   `xoa.py`, et seulement ensuite l'extrait dans le dossier `zig/` du kit.
   Rien n'est installé ailleurs : supprimer le dossier du kit enlève tout.

Sous Linux et macOS, écrivez `python3` au lieu de `python`. Sous Windows,
`py` marche aussi.

Vous avez déjà Zig 0.14.1, ou un autre système ? Donnez son chemin avec
`--zig /chemin/vers/zig`, ou par la variable d'environnement `XENONOS_ZIG` ;
un `zig` trouvé dans le `PATH` sert aussi. Une autre version de Zig marchera
sans doute, mais l'outil vous prévient : XenonOS est compilé avec 0.14.1, et
seule cette version donne à coup sûr les mêmes octets.

Le dossier du kit :

| | |
| --- | --- |
| `xoa.py` | l'outil : nouveau programme, compilation, sauvegarde vierge, informations, recherche d'adresse |
| `include/` | `xo_app.h` (les services), `pad.h` (la manette), `xenonos.h` (les types de base) |
| `ld/` | les scripts d'édition des liens : `app_user.ld` (sans droits, l'habituel) et `app.ld` (tous les droits) |
| `modele/` | le modèle que copie `xoa.py nouveau` |
| `modeles/` | les modèles de `xoa.py nouveau --modele` (section 5) |
| `libxo/` | la bibliothèque (section 6) |
| `simulateur/` | le simulateur sur PC (section 4) |
| `outils.py` | les outils des images, pictogrammes, sons et lignes (section 12) |
| `exemples/` | six programmes de XenonOS, avec leurs sources (section 14) |
| `README.md`, `LISEZMOI.md` | ce guide, en anglais et en français |
| `LICENSE.txt` | la licence GNU GPL version 2 |
| `SHA256SUMS.txt` | l'empreinte SHA-256 de chaque fichier du kit |

## 3. Votre premier programme, pas à pas

**1. Le créer.** Dans le dossier du kit :

```
python xoa.py nouveau monjeu
```

Cela crée le dossier `monjeu/` avec un `main.c` copié du modèle : un carré à
amener sur une étoile à la croix ou au stick gauche, une note quand il
l'attrape, le record gardé dans une sauvegarde. Le nom du dossier donne
celui du programme : **1 à 8 lettres, chiffres, `-` ou `_`**, écrit en
capitales sur la clé (`MONJEU.XOA`).

**2. Le compiler.**

```
python xoa.py compiler monjeu
```

```
Compilé : build/MONJEU.XOA
  8 524 octets ; sans droits (protégé)
  services version 12 : XenonOS V1.17.0 ou plus récent
  mémoire : 5 Kio sur 4032 Kio (la pile de 64 Kio en plus)
Il utilise une sauvegarde : créez son fichier vierge une fois avec  python xoa.py sauvegarde MONJEU
```

Le résultat va dans `build/` (à changer avec `--out`). Si le compilateur
trouve une erreur, il montre le fichier, la ligne et la raison
(`monjeu/main.c:42:5: error: ...`), et rien n'est écrit.

**3. Sa sauvegarde (seulement pour un programme qui garde des données).**

```
python xoa.py sauvegarde MONJEU
```

écrit `build/MONJEU.SAV` : 512 octets à zéro. XenonOS ne crée jamais de
fichier sur la clé ; il réécrit seulement une sauvegarde déjà présente.

**4. Copier sur la clé.** Copiez `MONJEU.XOA` dans le dossier `APP` de la
clé USB (depuis XenonOS V1.22.0 ; la racine marche aussi) et, **la première
fois seulement**, `MONJEU.SAV` à la racine de la clé (un programme trouve sa
sauvegarde à côté de lui, sinon à la racine). Recopier plus tard la
sauvegarde vierge effacerait ce que le programme a enregistré.

**5. Le lancer sur la console.** Branchez la clé et démarrez XenonOS. Dans
la section **Programmes**, choisissez *Lancer MONJEU.XOA* et appuyez sur A,
puis encore sur A à la question. Un programme rangé dans un dossier de la
clé se lance de la même façon depuis *Tous les fichiers*.

**6. En sortir.** Dans le modèle, B quitte. XenonOS montre alors le nombre
que le programme a rendu (ici le score). Le bouton guide ouvre le panneau
de XenonOS par-dessus n'importe quel programme : *Reprendre le programme*,
*Garder ouvert, revenir au menu* ou *Arrêter le programme*.

**7. Le modifier.** Changez `monjeu/main.c` avec n'importe quel éditeur de
texte, essayez-le sur le PC (`python xoa.py lancer monjeu`, section 4), puis
compilez et copiez à nouveau. La section 9 liste tout ce que le
programme peut demander.

## 4. L'essayer sur le PC : le simulateur

Avant de copier quoi que ce soit sur la clé, lancez le programme sur votre
PC :

```
python xoa.py lancer monjeu
```

Le kit le compile pour le PC, avec une doublure de chaque service de
`xo_app.h`, et l'ouvre dans une fenêtre de 1280 × 720 points, l'écran de la
console en 720p. Le clavier fait la manette :

| Touche | Manette |
| --- | --- |
| flèches | la croix |
| `I` `J` `K` `L` | le stick gauche |
| Espace | A |
| Échap, Retour arrière | B |
| `X`, `Y` | X, Y |
| Entrée | START |
| Tab | BACK |
| `1`, `2` | LB, RB |
| `3`, `4` | LT, RT |

La souris est la souris. Sous Windows, une manette Xbox branchée au PC est le
joueur 1, comme sur la console.

Quand le programme se termine (ou quand vous fermez la fenêtre), l'outil dit
comment : son résultat (`RESULTAT 12`), et ce qui a manqué en route
(`fichier absent : FOND.BMP` : un fichier absent du dossier du programme). Il
garde aussi, dans `build/simulateur/` :

| Fichier | Ce qu'il contient |
| --- | --- |
| `NOM-son.wav` | tous les sons du programme (notes et échantillons), à écouter |
| `NOM-ecran.txt` | tout ce qu'il a écrit sur l'écran texte : pratique pour montrer des valeurs |
| `NOM-simulateur.sav` | sa sauvegarde (le `.SAV` de la clé n'est jamais touché) |

Options : `--petit` (une fenêtre moitié moins grande), `--document FICHIER`
(le fichier donné au programme comme document) et, sans fenêtre, pour des
essais et des images : `--sans-fenetre --duree 3000 --touches
"A@500,B@2500" --capture image.png` (les appuis, bouton@millisecondes, puis
le dernier écran en image PNG).

Quand le programme **plante** dans le simulateur, l'outil dit pourquoi et
où :

```
Le programme a planté : il a lu ou écrit une mémoire qui n'est pas la sienne
  où : ligne 36 de monjeu/main.c
       35 |     struct star *s = 0;
  >    36 |     s->y += 2;
  appelée depuis la ligne 91 de monjeu/main.c
```

**Ce qui diffère de la console.** Le simulateur est le moyen rapide
d'essayer, pas la console :

- c'est le processeur du PC qui fait tourner le programme : les pointeurs
  font 64 bits (ne gardez jamais un pointeur dans un `u32`), les octets sont
  dans l'autre ordre (un nombre lu tel quel dans les octets d'un fichier en
  sort différent), et tout est plus rapide : ce qui est fluide sur le PC peut
  être lent sur la console ;
- la 3D est dessinée par le processeur du PC, proche de l'image de la puce
  mais pas identique ; le son est écrit dans un fichier, pas entendu ;
- Internet est la connexion du PC lui-même ;
- pas simulés : l'unité vectorielle (les programmes avec `XO_APP_VECTOR`
  sont refusés), le panneau et les ordres du bouton guide, les joueurs 2 à 4,
  `doc_next`.

Essayez toujours le programme sur la console avant de le partager. La
fenêtre demande tkinter, livré avec Python sous Windows et macOS (sous
Linux : le paquet `python3-tk`).

## 5. Partir d'un modèle

`python xoa.py nouveau NOM --modele GENRE` fait un programme qui marche déjà :

| Genre | Ce que c'est |
| --- | --- |
| `simple` (par défaut) | le premier modèle : l'écran texte, la manette, le dessin, une note, une sauvegarde, sans libxo |
| `jeu` | un petit jeu sur une toile de 320 × 180 agrandie à l'écran : des étoiles à attraper, le score, le record gardé |
| `outil` | des pages de texte choisies dans une liste : la console, l'heure, la manette, un fichier du dossier du programme |
| `3d` | un cube tourné au stick gauche, dessiné par la puce graphique (nombres à virgule) |
| `son` | un air en notes, un accord fait échantillon par échantillon, et un fichier WAV du dossier |
| `reseau` | une page web lue sur Internet (http simple) |

Chacun dit en tête ce qu'il montre. Son mot `NOM` devient le nom de votre
programme. Essayez-le tout de suite : `python xoa.py lancer NOM`.

## 6. libxo, la bibliothèque

libxo est une petite bibliothèque faite pour les programmes de XenonOS. Pour
s'en servir, incluez `xo.h` au lieu de `xo_app.h`, et appelez d'abord
`xo_begin(api)` :

```c
#include "xo.h"

static u32 run(const struct xo_api *api) {
    xo_begin(api);
    if (!xo_canvas_open(320, 180, 1)) return 0;     /* 320 x 180 points, agrandis, nets */
    for (;;) {
        xo_frame(60);                               /* 60 fois par seconde ; lit la manette */
        if (xo_pressed(XO_PAD_B)) break;
        xo_clear(XO_RGB(16, 24, 48));
        xo_textf(10, 10, 2, XO_WHITE, "Bonjour ! %d", 42);
        xo_show();
    }
    xo_canvas_close();
    return 0;
}

XO_APP(run);
```

`python xoa.py compiler` voit le `#include "xo.h"` et ajoute libxo de
lui-même. Seules les fonctions que le programme utilise vont dans son
`.XOA`, et un programme qui ne l'inclut pas est compilé exactement comme
avant. libxo n'utilise que les services de `xo_app.h` : elle marche avec ou
sans droits, sur la console et dans le simulateur. Les services restent à
portée par `xo` (`xo->puts`, `xo->width`...). `libxo/xo.h` décrit chaque
fonction (en anglais) ; les voici, famille par famille.

**Textes et nombres.**

| Fonction | Ce qu'elle fait |
| --- | --- |
| `xo_format(out, taille, "...", ...)` | à la façon de printf dans `out` : `%d %i %u %x %X %c %s %%`, `-`, `0`, une largeur, `%.5s` ; `%f` et `%.2f` dans les programmes `XO_APP_FLOAT`. Finit toujours par un zéro ; rend la longueur |
| `xo_printf("...", ...)` | la même chose, sur l'écran texte |
| `xo_strlen`, `xo_strcopy(out, taille, texte)`, `xo_strappend(out, taille, texte)` | longueur, copie et ajout, jamais au-delà de `taille` |
| `xo_strcmp`, `xo_strequal_nocase`, `xo_atoi` | comparer ; égal aux majuscules près ; `" -12"` → -12 |
| `memcpy`, `memmove`, `memset`, `memcmp` | celles de la bibliothèque C, pour que les copies du compilateur marchent aussi |
| `xo_alloc(octets)`, `xo_free(p)` | de la mémoire au-delà des 4 Mio du programme (`memory_take`) |

**Les nombres.** `xo_random()`, `xo_random_below(n)`,
`xo_random_between(a, b)` (partis de l'heure par `xo_begin` ;
`xo_random_seed` pour une suite fixe) ; `xo_abs`, `xo_min`, `xo_max`,
`xo_clamp`, `xo_sign`, `xo_isqrt`. Des angles sans virgule : un tour vaut
4096 (`XO_TURN`), `xo_sin(a)` et `xo_cos(a)` donnent des 65536es (`XO_ONE`),
`xo_atan2(y, x)` un angle, et `xo_fixed_mul(a, b)` multiplie deux nombres
16.16. Avec `XO_APP_FLOAT` : `xo_sinf`, `xo_cosf`, `xo_sqrtf`, `xo_atan2f` et
`XO_PI`.

**Le temps.** `xo_frame(60)` est la cadence d'un jeu : il attend l'heure de
l'image suivante, puis lit la manette et la souris et nourrit le son en
cours. `xo_frame_ms()` est le temps entre les deux dernières ; `xo_now()` les
millisecondes depuis le démarrage de la console.

**La manette et la souris.**

| Fonction | Ce qu'elle dit |
| --- | --- |
| `xo_held(XO_PAD_A)` | le bouton est enfoncé (plusieurs à la fois : `XO_PAD_A \| XO_PAD_START`) |
| `xo_pressed(b)`, `xo_released(b)` | il vient d'être enfoncé, ou lâché, à ce tour |
| `xo_repeat(b)` | enfoncé, puis encore toutes les 80 ms après 400 ms tenu : pour les listes |
| `xo_stick_x()`, `xo_stick_y()` | le stick gauche, de -100 (gauche, haut) à 100 (droite, bas), 0 près du milieu ; `xo_stick2_x/y` le droit |
| `xo_direction()` | la croix et le stick gauche ensemble, en `XO_PAD_UP`, `DOWN`, `LEFT`, `RIGHT` |
| `xo_trigger_left()`, `xo_trigger_right()` | de 0 à 255 |
| `xo_mouse_x()`, `xo_mouse_y()`, `xo_mouse_held(1)`, `xo_mouse_pressed(1)`, `xo_mouse_wheel()` | la souris, en points de la toile (1 gauche, 2 droit, 4 milieu) |

**La toile.** `xo_canvas_open(largeur, hauteur, net)` ouvre une image en
mémoire (0, 0 : la taille de l'écran). Plus petite que l'écran, elle est
agrandie pour le remplir, en gardant sa forme, par la puce graphique
(`film_show`, XenonOS V1.25.0 ou plus récent) ; `net` 1 répète chaque point
(pixel art), 0 lisse. Dessinez dessus, puis `xo_show()` la met à l'écran
d'un coup. `xo_canvas_close()` la rend.

| Fonction | Dessine |
| --- | --- |
| `xo_clear(c)` | tout d'une couleur |
| `xo_pixel(x, y, c)`, `xo_get_pixel(x, y)` | un point ; ce qu'il y a |
| `xo_line`, `xo_rect`, `xo_fill_rect` | une ligne, le tour d'un rectangle, un plein |
| `xo_circle`, `xo_fill_circle`, `xo_fill_triangle` | des cercles et des triangles |
| `xo_text(x, y, échelle, c, "...")`, `xo_textf(...)` | les lettres du noyau (6 × 9 points, accents du Latin-1), `échelle` fois plus grandes, transparentes autour ; `xo_text_width` |
| `xo_blend(a, b, dose)` | une couleur entre deux (0 à 255) |

Les couleurs s'écrivent `0x00RRGGBB` ; `XO_RGB(r, g, b)` en fait une ;
`XO_BLACK`, `XO_WHITE`, `XO_RED`, `XO_GREEN`, `XO_BLUE`, `XO_YELLOW`,
`XO_ORANGE`, `XO_PURPLE`, `XO_GREY` sont prêtes. Les points hors de la toile
ne sont simplement pas dessinés.

**Les images.** `xo_image_load(&image, "VAISSEAU.BMP")` lit un BMP du
dossier du programme (`python xoa.py image` en fait un d'après un PNG,
section 12) ; `xo_draw_image`, `xo_draw_image_part` (une vignette d'une
planche, une couleur laissée transparente, `XO_NONE` pour aucune),
`xo_draw_image_scaled` ; `xo_image_free`.

**Le son.** `xo_beep(hz, ms)` met une note dans la file. `xo_sound_load(&son,
"BOUM.WAV")` lit un WAV d'échantillons de 16 bits (`python xoa.py son` en
fait un), `xo_sound_play(&son)` le lance (`xo_frame` le donne au noyau),
`xo_sound_stop`, `xo_sound_playing`, `xo_sound_free`.

**Les fichiers et la sauvegarde.** `xo_file_load("NIVEAU1.TXT", &octets)`
lit tout un fichier du dossier du programme (un octet zéro suit sa fin : un
texte est une chaîne C tel quel ; `xo_free` le rend). `xo_save_store(&donnees,
sizeof(donnees), MARQUE)` garde jusqu'à 488 octets dans la sauvegarde avec un
nombre de votre choix ; `xo_save_load(&donnees, sizeof(donnees), MARQUE)` ne
les rend que si ce nombre et cette taille y sont : une sauvegarde d'une autre
version de votre programme n'est jamais prise pour la vôtre.

## 7. Un jeu pas à pas avec libxo

Voici le chemin le plus court vers un jeu à vous. Partez du modèle de jeu et
changez-le une étape à la fois, en essayant chacune avec
`python xoa.py lancer` :

```
python xoa.py nouveau attrape --modele jeu
python xoa.py lancer attrape
```

**1. La cadence et l'écran.** Tout se passe dans `run` : ouvrir une toile,
puis, 60 fois par seconde, lire la manette (`xo_frame`), bouger les choses,
les dessiner, les montrer. Agrandissez ou réduisez la toile avec `WIDTH` et
`HEIGHT` : 320 × 180 donne de gros pixels, 640 × 360 de plus fins.

**2. Le joueur.** `play` bouge la raquette avec `xo_direction()`. Rendez-la
plus rapide en changeant le `4`, ou suivez finement le stick gauche :
`paddle += xo_stick_x() / 20;`.

**3. Ce qui tombe.** Chaque étoile a une place et une vitesse
(`struct star`). `new_star` la remet au-dessus de l'écran au hasard. Ajoutez
une deuxième sorte d'étoile avec un champ `kind`, dessinée d'une autre
couleur.

**4. Le score.** `xo_textf(4, 3, 1, XO_WHITE, "SCORE %d", score)` l'écrit.
Prenez l'échelle 2 ou 3 pour de plus grandes lettres ; `xo_text_width`
centre un titre.

**5. Des sons.** `xo_beep(880, 40)` quand une étoile est attrapée. Pour un
vrai son : `python xoa.py son boum.wav --out attrape`, puis
`xo_sound_load(&boum, "BOUM.WAV")` une fois, et `xo_sound_play(&boum)`.

**6. Une image.** Dessinez un vaisseau dans n'importe quel logiciel de dessin,
enregistrez-le en PNG, puis
`python xoa.py image vaisseau.png --largeur 24 --out attrape`, chargez-le une
fois avec `xo_image_load` et dessinez-le à la place de la raquette avec
`xo_draw_image_part(&vaisseau, 0, 0, 24, 16, paddle - 12, HEIGHT - 20, 0xFF00FF)` :
ses parties transparentes sont devenues magenta, et le magenta n'est pas
dessiné.

**7. Sa carte dans le menu.** `python xoa.py icone attrape vaisseau.png --nom
"Attrape !"` fait son pictogramme.

**8. Sur la console.** `python xoa.py compiler attrape`, puis copiez
`build/ATTRAPE.XOA`, les fichiers `.BMP` et `.WAV` dans le dossier `APP` de
la clé, et la sauvegarde une fois (`python xoa.py sauvegarde ATTRAPE`).

## 8. Comment un programme est fait

Le plus petit programme :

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

- **`XO_APP(run);`**, une fois dans le programme, nomme la fonction que
  XenonOS appelle. Elle reçoit `api`, la table des services, et rend un
  nombre que XenonOS montre à la fin du programme.
- **Chaque service est une fonction de `api`** : `api->puts(...)`,
  `api->gfx_fill(...)`. `api->version` dit quelle version des services a le
  noyau qui tourne ; `api->width` et `api->height` la taille de l'image en
  pixels (1280 × 720, ou 1920 × 1080 quand la console est gardée en
  1080p) ; `api->columns` et `api->rows` celle de l'écran texte.
- **Appelez `pad` ou `sleep_ms` souvent**, au moins toutes les quelques
  dizaines de millisecondes. Rien ne rafraîchit l'écran, les manettes ou
  l'USB entre-temps : un programme qui calcule longtemps sans les appeler
  semble figé. Une boucle avec `api->sleep_ms(16)` tourne une soixantaine
  de fois par seconde.
- **La sortie de secours** : maintenir ensemble **BACK + START + LB + RB**
  arrête un programme qui n'écoute plus, tant qu'il appelle encore un
  service.
- **Le bouton guide** ouvre le panneau de XenonOS par-dessus le programme,
  qui attend pendant ce temps. Un programme gardé derrière le menu continue
  de recevoir l'heure, ses attentes, ses fichiers, sa sauvegarde et sa
  mémoire ; ce qui se voit ou s'entend attend son retour devant.
- **Sans droits** (par défaut) : le programme tourne dans le mode
  utilisateur du processeur et ne voit que ses 4 Mio et la mémoire qui lui
  est prêtée. Un programme qui écrit `#define XO_APP_ALL_RIGHTS 1` avant
  `#include "xo_app.h"` tourne avec les droits du noyau, sans aucune
  protection ; XenonOS demande une seconde confirmation avant de le lancer,
  et rien dans ce guide n'en a besoin.
- **Les versions** : les services ne font que s'ajouter. Un programme dit
  de quelle version il a besoin par `#define XO_APP_NEEDS 5` (par exemple)
  avant l'`#include` ; par défaut, il demande la version des en-têtes de ce
  kit (12). `xoa.py compiler` affiche le plus ancien XenonOS qui peut le
  faire tourner.

## 9. Les services, famille par famille

Les couleurs s'écrivent `0x00RRVVBB`. Toute adresse donnée au noyau doit
être dans la mémoire du programme : le noyau vérifie, et refuse (le service
répond 0) ou arrête le programme.

### L'écran texte (version 1)

| Service | Ce qu'il fait |
| --- | --- |
| `clear()` | Vide l'écran, curseur en haut à gauche |
| `locate(ligne, colonne)` | Déplace le curseur |
| `color(numéro)` | `XO_COLOR_WHITE`, `XO_COLOR_TITLE`, `XO_COLOR_GREEN`, `XO_COLOR_RED`, `XO_COLOR_AMBER`, `XO_COLOR_GREY` |
| `puts(texte)` | Écrit un texte ; `\n` passe à la ligne. 4095 caractères au plus à la fois |
| `put_dec(valeur)`, `put_hex(valeur)` | Un nombre, en décimal, ou en huit chiffres hexadécimaux |

Les lettres sont celles de XenonOS : capitales, minuscules, chiffres, les
signes habituels et les lettres accentuées de l'ISO 8859-1. Une source C
est en UTF-8, où `é` prend deux octets : écrivez les lettres accentuées en
séquences d'échappement, `"\xe9"` pour `é`, `"\xe0"` pour `à`, `"\xe8"`
pour `è`, `"\xe7"` pour `ç`. Un chiffre ou une lettre de a à f juste après
une séquence en fait partie : écrivez deux chaînes côte à côte,
`"\xe9" "e"`, plutôt que `"\xe9e"`.

### La manette (version 1, plus en version 10)

```c
struct xo_pad_state pad;
if (api->pad(&pad)) {                    /* 1 : une manette est là */
    if (pad.buttons & XO_PAD_A) { ... }
}
```

`pad` donne toutes les manettes ensemble (le A de n'importe quel joueur est
A). Ses champs :

| Champ | |
| --- | --- |
| `buttons` | `XO_PAD_UP`, `_DOWN`, `_LEFT`, `_RIGHT`, `_START`, `_BACK`, `_LS`, `_RS` (sticks enfoncés), `_LB`, `_RB`, `_GUIDE`, `_A`, `_B`, `_X`, `_Y` |
| `lt`, `rt` | les gâchettes, de 0 à 255 |
| `lx`, `ly`, `rx`, `ry` | les sticks, en 16 bits bruts (complément à deux) : on les ramène de -32768 à 32767 par `(int)(brut & 0xffff) - ((brut & 0x8000) ? 0x10000 : 0)`. Le haut et la droite sont positifs. Laissez une zone morte (environ 8000) |

**Un bouton appuyé, pas maintenu.** Gardez l'état précédent et regardez ce
qui est nouveau : `nouveaux = maintenant & ~avant`. Commencez avec
`avant = 0xffffffff` : le A qui a lancé le programme est encore enfoncé au
départ. La fonction `pressed()` du modèle fait exactement cela.

**Version 10 :** `player_pad(joueur, &pad)` donne la manette du joueur 2, 3
ou 4 seule (1 : la première seule), et `mouse(&souris)` une souris USB :
`buttons` (1 gauche, 2 droit, 4 milieu), `x` et `y` son pointeur sur
l'image (il part du milieu), `wheel` les crans de la molette depuis le
dernier appel (vers le haut : positif). Les deux rendent 1 quand cette
manette, ou une souris, est là.

### L'heure (version 1)

| | |
| --- | --- |
| `uptime_ms()` | Les millisecondes depuis le démarrage de la console |
| `sleep_ms(ms)` | Attend ; l'écran et l'USB vivent pendant ce temps |

Une durée se calcule `api->uptime_ms() - debut`, en nombres non signés :
elle reste juste même quand le compteur repart de zéro.

### Les fichiers (version 1)

```c
char texte[512];
u32 lus = api->file_read("NIVEAU1.TXT", 0, texte, sizeof(texte));
```

Lit dans un fichier **du dossier d'où le programme a été lancé**, à partir
de `offset`, au plus `bytes` octets ; rend le nombre d'octets lus (0 :
absent, ou après sa fin). Un gros fichier se lit morceau par morceau. En
lecture seule : un programme n'écrit jamais de fichier, sauf sa
sauvegarde. Un fichier `.SAV` ne se lit jamais ainsi.

### Le dessin (version 2)

```c
api->gfx_start(0x00101830);                      /* l'image remplace l'écran texte */
api->gfx_fill(64, 64, 128, 32, 0x00ffd040);      /* un rectangle */
api->gfx_text(64, 128, 3, 0x00ffffff, 0x00101830, "SCORE 12");
api->gfx_present();                              /* rien ne se voit avant */
...
api->gfx_end();                                  /* retour à l'écran texte */
```

| Service | Ce qu'il fait |
| --- | --- |
| `gfx_start(rgb)` | Quitte l'écran texte et remplit l'image d'une couleur |
| `gfx_fill(x, y, l, h, rgb)` | Un rectangle plein |
| `gfx_blit(x, y, l, h, pixels)` | Copie une image : `l × h` mots `0x00RRVVBB`, ligne du haut d'abord |
| `gfx_text(x, y, échelle, rgb, fond, texte)` | Du texte : chaque lettre fait 6 × 9 pixels fois `échelle` (1 à 8), dessinée sur son fond |
| `gfx_present()` | Montre ce qui a été dessiné depuis le dernier appel, entre deux images de l'écran |
| `gfx_end()` | Retour à l'écran texte |

Tout est découpé aux bords de l'image. Le programme dessine dans une image
cachée que `gfx_present` recopie à l'écran, par bandes de 32 lignes :
**ne redessinez que ce qui change**, en effaçant un objet avec la couleur
du fond avant de le dessiner à sa nouvelle place (le modèle le fait). Les
rectangles dont la position et la taille sont des multiples de 32 sont les
plus rapides. Les fonctions de texte marchent encore pendant le dessin,
mais ce qu'elles écrivent ne se voit qu'après `gfx_end`.

### Les images (version 4)

```c
static u32 pixels[64 * 64];
u32 l, h;
if (api->image_load("HEROS.BMP", pixels, 64 * 64, &l, &h))
    api->gfx_blit(100, 100, l, h, pixels);
```

Lit une image BMP (8, 24 ou 32 bits, non compressée) du dossier du
programme, prête pour `gfx_blit`. `capacity` compte des pixels. Rend 0,
sans rien écrire, si le fichier est absent, non pris en charge ou trop
grand. Les grandes images vont dans de la mémoire prise par `memory_take`
(plus bas).

### Le son : des notes (version 3)

`sound_note(hz, ms, volume)` ajoute une note en onde carrée à une file de
16, jouées l'une après l'autre : 20 à 12 000 Hz (0 est un silence), jusqu'à
5000 ms, volume de 0 à 100. `sound_stop()` abandonne les notes pas encore
jouées. Elles sont jouées pendant que le programme appelle `pad`,
`sleep_ms` ou `uptime_ms`.

### Le son : des échantillons (version 11)

`sound_pcm(echantillons, images, frequence, canaux)` joue un son que le
programme fabrique : des échantillons de 16 bits (`short`), un ou deux
canaux (gauche puis droite), de 4000 à 192 000 images par seconde, 4096
images au plus à la fois. Environ un tiers de seconde peut attendre dans
la file : le service rend le nombre d'images prises, 0 quand la file est
pleine (appelez `sleep_ms`, puis redonnez le reste). Avec 0 image, le
dernier morceau est joué, complété de silence. `sound_waiting()` donne les
millisecondes qui restent à entendre. Ne le mélangez pas avec
`sound_note`.

### La sauvegarde (version 5)

```c
struct record { u32 mark, best; } garde;
if (api->save_read(&garde, sizeof(garde)) == sizeof(garde) && garde.mark == 0x4d4f4431u) ...
garde.mark = 0x4d4f4431u; garde.best = 30;
api->save_write(&garde, sizeof(garde));      /* 1 : écrit et relu */
```

Chaque programme a une sauvegarde, le fichier qui porte son nom avec `.SAV`
dans le même dossier (`MONJEU.XOA` → `MONJEU.SAV`), créé vierge par
`xoa.py sauvegarde` et copié une fois. Jusqu'à **496 octets**. `save_read`
rend les octets copiés (0 : pas de fichier, ou rien d'enregistré encore) ;
`save_write` rend 1 quand les données ont été écrites et relues. Sans le
fichier, le programme marche mais rien n'est gardé. Mettez une marque à
vous et un numéro de version au début de ce que vous enregistrez : vous le
reconnaîtrez après avoir changé le programme.

### La mémoire à la demande (version 6)

```c
u32 *grand = api->memory_take(1024 * 1024);  /* 1 Mio, rempli de zéros */
if (!grand) { /* refusé : il ne reste rien d'aussi grand */ }
...
api->memory_give(grand);
```

Un programme est chargé dans 4 Mio, dont les 64 derniers Kio sont sa pile.
Le reste est prêté par blocs entiers de 64 Kio, remplis de zéros, pris sur
une réserve partagée avec le noyau (environ 200 Mio) ; 64 morceaux au plus
à la fois. Ce qu'un programme détient encore à sa fin lui est repris.
`memory_take` n'est pas un `malloc` : prenez quelques grands morceaux et
partagez-les vous-même.

### Les nombres à virgule et la 3D (version 7)

Un programme est compilé **sans nombres à virgule** sauf s'il écrit
`#define XO_APP_FLOAT 1` avant `#include "xo_app.h"` : il est alors compilé
avec les calculs à virgule du processeur (toujours sans bibliothèque : ni
`sin` ni `sqrt` ; `exemples/cube3d/g3d_math.h` les fournit, avec les
matrices 4 × 4).

La 3D est dessinée par la puce graphique de la console :

| Service | Ce qu'il fait |
| --- | --- |
| `g3d_start(rgb)` | Prend l'image comme `gfx_start` et la donne à la puce ; rend 0 quand la 3D n'est pas disponible (continuez en 2D) |
| `g3d_mesh(coins, nombre, indices, nombre)` | Un objet : douze nombres par coin (x, y, z ; la normale ; quatre inutilisés ; u, v), trois indices par triangle. 8 objets au plus, de 340 coins et 2040 indices. Rend son numéro, à partir de 1 |
| `g3d_draw(objet, position, lumière)` | Ajoute un objet à l'image : `position` fait 32 nombres (la matrice 4 × 4 vers l'écran, puis celle qui tourne les normales), `lumière` une direction puis 0. 32 objets au plus par image |
| `g3d_show()` | Montre l'image, soixante par seconde ; 0 quand la puce ne répond plus |
| `g3d_end()` | Retour à l'image 2D |

Les triangles portent l'image que le programme dessine avec les services
`gfx_`. `exemples/cube3d` tourne un cube au stick gauche.

### Les fils : des tâches (version 9)

Un programme peut demander jusqu'à trois tâches, sur d'autres fils du
processeur : `#define XO_APP_TASKS 3` avant l'`#include`. `api->tasks` dit
combien il en a reçu (peut-être moins, peut-être 0 : il fait alors le
travail lui-même).

```c
static u32 travail(void *argument) { ... return 0; }
u32 tache = api->task_start(travail, &morceau);   /* 0 : aucun fil libre */
...
u32 resultat = api->task_wait(tache);             /* ou task_done(tache) : 1 une fois finie */
```

Une tâche partage la mémoire du programme et a sa propre pile de 64 Kio.
**Elle ne peut appeler aucun service.** Pendant qu'une tâche tourne, le
programme lui-même ne peut appeler que `pad`, `sleep_ms`, `uptime_ms` et
les trois services des tâches ; les autres répondent 0. Aucun des deux ne
doit utiliser ce que l'autre écrit avant que `task_done` ou `task_wait` ait
dit que la tâche a fini. `exemples/taches` partage un calcul entre trois
tâches.

### Le document et les ordres du bouton guide (versions 11 et 12)

`doc_name`, `doc_read`, `orders` et `doc_next` servent au programme à qui
XenonOS donne un fichier ouvert dans son explorateur : aujourd'hui
`PULSAR.XOA`, le lecteur de sons, et `CINEMA.XOA`, le lecteur vidéo
(`LECTEUR.XOA` et `VIDEO.XOA` avant V1.22.0), dans le dossier `APP` de la
clé ou à sa racine. Les autres programmes ne reçoivent pas de document :
`doc_name` rend 0.

### L'unité vectorielle (version 13)

Depuis XenonOS V1.20.0, un programme peut calculer avec l'unité vectorielle
du processeur (AltiVec, 16 octets à la fois). Il le dit avant
`#include "xo_app.h"` :

```c
#define XO_APP_VECTOR 1
#include "xo_app.h"
#include <altivec.h>
```

Ses fichiers sont alors compilés avec `-maltivec` et le calcul à virgule du
processeur, sans que le compilateur vectorise de lui-même : seul ce que
le code écrit (`vector float`, `vec_madd`, `vec_perm`...) est vectoriel. Il
demande la version 13 : un XenonOS plus ancien le refuse au lieu de
s'arrêter sur sa première instruction vectorielle. Au départ, ses 128
registres vectoriels sont vides ; un service peut changer v0 à v19, comme
tout appel de fonction.

**Le Xenon n'a pas toutes les instructions d'AltiVec** : il lui manque les
multiplications entières (`vec_mladd`, `vec_msum`, `vec_mule`, `vec_mulo`,
`vec_madds`, `vec_mradds`), les sommes en travers (`vec_sums`,
`vec_sum4s`, `vec_sum2s`) et les flux de données (`vec_dst`, `vec_dss`).
L'outil refuse un programme qui en contient une et dit laquelle, où et dans
quelle fonction. Pour multiplier, passez par les nombres à virgule
(`vec_ctf`, `vec_madd`, `vec_cts`). Les fichiers d'autres auteurs ne sont
compilés avec `-maltivec` que si leur ligne `options` le dit.

### Internet (version 14)

Depuis XenonOS V1.21.0, un programme peut ouvrir des connexions TCP vers
Internet, **seulement quand Internet est ouvert sur la console** (depuis V1.29.0 il
s'ouvre au démarrage, sauf si Réglages › Réseau › Internet au démarrage dit
non) et seulement vers
des adresses publiques (jamais le réseau de la maison). Rien n'attend :
le programme regarde l'état entre deux images.

```c
u32 c = api->net_open("example.com", 80);      /* 0 : les quatre sont prises */
/* puis, à chaque image : */
switch (api->net_state(c)) {
case XO_NET_FINDING: case XO_NET_CONNECTING: break;            /* patience */
case XO_NET_OPEN: api->net_send(c, demande, longueur); break;  /* rend ce qu'il a pris */
case XO_NET_ENDED: break;                                      /* l'autre côté a fini */
default: /* XO_NET_CLOSED, _NO_SUCH_NAME, _REFUSED... : c'est fini, et pourquoi */ break;
}
u32 n = api->net_receive(c, tampon, sizeof(tampon));           /* 0 : rien pour l'instant */
api->net_close(c);
```

`net_random` donne des octets imprévisibles (pour des clés), `clock_utc`
l'heure (secondes depuis 1970, 0 inconnue). XenonOS ne fait que porter les
octets : ce qui part est ce que le programme donne. Pour HTTPS, voir le
navigateur (`apps/navigue`, BearSSL).

### Une image montrée par la puce graphique (version 15)

Depuis XenonOS V1.25.0, `film_show(image, largeur, hauteur, pas,
largeur_montrée, hauteur_montrée)` met une image du programme à l'écran par
la puce graphique, agrandie ou réduite à la taille demandée, centrée, en noir
autour (`largeur_montrée | XO_FILM_SHARP`, V1.26.1 : chaque point répété,
pas lissé). Le processeur ne copie rien : l'image doit être dans une mémoire
de `memory_take`, dans la disposition de la puce (des carreaux de 32 × 32
points, décrits dans `xo_app.h`), et rester telle quelle jusqu'au retour du
`film_show` suivant : prenez-en deux, chacune à son tour. Il rend 0 quand la
puce ne peut pas servir : dessinez alors avec `gfx_blit`. La toile de libxo
(section 6) fait tout cela d'elle-même.

### L'état d'un jeu (version 16)

Depuis XenonOS V1.32.0, pour un émulateur lancé par la section Jeux (et
aucun autre programme) : `game_store(XO_GAME_STATE ou XO_GAME_BATTERY,
données, octets)` garde l'état de toute la machine, ou la mémoire à pile de
la cartouche (1 Mio au plus ; 8 Mio depuis la version 20), sur la clé à côté du jeu ;
`game_fetch(genre, out, place)` le rend (0 : rien, ou l'utilisateur a
demandé une nouvelle partie). Quand l'utilisateur arrête le jeu par le
bouton guide, `orders()` donne `XO_ORDER_QUIT` : gardez l'état, puis
terminez en moins de 15 s.

### Un document de plus de 4 Go (version 17)

Depuis XenonOS V1.40.0 un document peut dépasser 4 Go (le film d'un DVD,
ses morceaux l'un après l'autre) : `doc_size_far(&haut)` rend le mot bas de
sa taille et écrit le mot haut ; `doc_read_far(bas, haut, out, octets)` lit
à partir de là comme `doc_read`. `doc_name` dit alors 0xffffffff, et
`doc_read` lit les 4 premiers Go.

### Tout d'un coup d'œil

| Version | Services | XenonOS |
| --- | --- | --- |
| 1 | `clear`, `locate`, `color`, `puts`, `put_dec`, `put_hex`, `pad`, `sleep_ms`, `uptime_ms`, `file_read` | V1.0.0 |
| 2 | `width`, `height`, `gfx_start`, `gfx_fill`, `gfx_blit`, `gfx_text`, `gfx_present`, `gfx_end` | V1.0.0 |
| 3 | `sound_note`, `sound_stop` | V1.0.0 |
| 4 | `image_load` | V1.0.0 |
| 5 | `save_read`, `save_write` | V1.0.0 |
| 6 | `memory_take`, `memory_give` | V1.0.0 |
| 7 | `g3d_start`, `g3d_mesh`, `g3d_draw`, `g3d_show`, `g3d_end` | V1.0.0 |
| 9 | `tasks`, `task_start`, `task_done`, `task_wait` | V1.0.0 |
| 10 | `player_pad`, `mouse` | V1.14.0 |
| 11 | `doc_name`, `doc_read`, `sound_pcm`, `sound_waiting` | V1.15.0 |
| 12 | `orders`, `doc_next` | V1.17.0 |
| 13 | aucun service nouveau : l'unité vectorielle (`XO_APP_VECTOR`) | V1.20.0 |
| 14 | `net_open`, `net_state`, `net_send`, `net_receive`, `net_close`, `net_random`, `clock_utc` | V1.21.0 |
| 15 | `film_show` | V1.25.0 |
| 16 | `game_store`, `game_fetch` | V1.32.0 |
| 17 | `doc_size_far`, `doc_read_far` | V1.40.0 |
| 18 | `chip_start`, `chip_shader`, `chip_run`, `chip_end` | V1.49.0 |
| 19 | aucun service nouveau : `XO_FILM_NOW` pour `film_show` | V1.82.7 |
| 20 | aucun service nouveau : une partie de 8 Mio au plus pour `game_store` | V1.83.0 |
| 21 | `pad_rumble` (les vibrations des manettes ; le simulateur répond 0) | V1.85.0 |
| 22 | `update_begin`, `update_part`, `update_check`, `update_install` (le paquet de mise à jour donné au noyau, qui seul vérifie sa signature et l'installe ; le simulateur le refuse) | V1.87.0 |

`include/xo_app.h` décrit chacun dans ses commentaires (en anglais) : c'est
la référence.

## 10. Les règles

**Pas de bibliothèque C.** Ni `printf`, ni `malloc`, ni `strlen`, ni
`<string.h>`, ni `<math.h>` : `#include "xo_app.h"` apporte `u8` et `u32`,
et le programme écrit les petites fonctions dont il a besoin (`add_text` et
`add_number` dans le modèle). Le compilateur appelle parfois lui-même
`memcpy` ou `memset` (pour copier une structure avec `=`, ou remplir un
grand tableau local écrit `= {0}`) ; l'édition des liens s'arrête alors sur
`undefined symbol: memcpy`. Évitez-les (copiez champ par champ), ou ajoutez
ces deux fonctions au programme :

```c
void *memcpy(void *to, const void *from, __SIZE_TYPE__ bytes) {
    unsigned char *t = to;
    const unsigned char *f = from;
    while (bytes--) *t++ = *f++;
    return to;
}

void *memset(void *to, int value, __SIZE_TYPE__ bytes) {
    unsigned char *t = to;
    while (bytes--) *t++ = (unsigned char)value;
    return to;
}
```

**Les nombres.** `int` et `u32` font 32 bits. Les nombres de 64 bits
(`long long`) s'additionnent et se multiplient, mais **les diviser** appelle
une fonction de bibliothèque absente (`__udivdi3`) : gardez les divisions
sur 32 bits. Sans `XO_APP_FLOAT`, `float` et `double` sont refusés à
l'édition des liens (`__mulsf3` et compagnie).

**Les avertissements sont des erreurs.** Le programme est compilé avec
`-Wall -Wextra -Wshadow -Werror` : une variable inutilisée, une comparaison
entre nombres signés et non signés, ou un nom local qui en cache un autre
arrêtent la compilation. Corrigez-les : ce sont souvent de vraies erreurs.

**La mémoire.** Le code, les données et la pile se partagent 4 Mio ; la
pile fait 64 Kio : **pas de grands tableaux locaux**, déclarez-les `static`
ou prenez de la mémoire avec `memory_take`. `xoa.py compiler` affiche ce
qui est pris sur les 4 Mio.

**Le résultat.** Un résultat de `0xfffffff0` ou plus devient `0xffffffef`.

**Les noms.** Le nom du programme est celui de son dossier : 1 à 8 lettres,
chiffres, `-` ou `_`. Ses fichiers (`file_read`, `image_load`) sont
cherchés dans le dossier d'où il a été lancé.

## 11. De plus gros programmes

**Plusieurs fichiers C.** Tous les `.c` du dossier du programme sont
compilés, `main.c` d'abord, avec les mêmes options, puis liés ensemble. Vos
propres en-têtes vont dans le même dossier (`#include "monjeu.h"`).

**Votre petite bibliothèque C.** Du code écrit pour un système ordinaire
veut `<string.h>` ou `<stdint.h>`. Mettez vos propres en-têtes dans un
dossier `libc/` à l'intérieur du dossier du programme : ils sont trouvés par
`#include <string.h>`, et vous écrivez les fonctions dans un `.c` du
programme (`LECTEUR.XOA`, dans les sources de XenonOS, fait ainsi pour ses
décodeurs).

**Le code d'autrui.** Un fichier `sources.txt` dans le dossier du programme
nomme d'autres fichiers C à compiler, avec des chemins depuis le dossier :

```
# Les commentaires commencent par #.
options -DHAVE_CONFIG=1 -Ithird_party/lib/include
tiers third_party/lib/decoder.c
tiers third_party/lib/tables.c
```

Les fichiers `tiers` sont compilés tels quels, sans leurs avertissements,
avec les options de la dernière ligne `options` (un chemin `-I` part du
dossier du programme). Les lignes `noyau` nomment un fichier compilé avec
tous les avertissements, comme ceux du programme. Vérifiez la licence de ce
que vous apportez.

Deux lignes de plus (depuis V1.19.0) servent aux gros programmes :

- `inclure DOSSIER` : un dossier d'en-têtes pour **tous** les fichiers du
  programme, les siens compris (cherché comme ceux du système : leurs
  avertissements ne comptent pas) ; ainsi `main.c` peut inclure les en-têtes
  d'une bibliothèque apportée par des lignes `tiers` ;
- `lien MOTS` : des options de plus pour l'édition des liens, par exemple
  `lien --gc-sections`, qui retire ce que rien n'appelle (avec
  `-ffunction-sections -fdata-sections` dans la ligne `options`).

`VIDEO.XOA`, le lecteur vidéo de XenonOS, s'en sert pour les quelque 340
fichiers de FFmpeg qu'il compile (dans les sources de XenonOS,
`apps/video/sources.txt`).

Depuis V1.22.0, `nom NOM` donne le nom du fichier du programme (`NOM.XOA`, 1
à 8 lettres, chiffres, `-` ou `_`) quand ce n'est pas celui de son dossier :
le lecteur de sons, le lecteur vidéo et le navigateur de XenonOS sont
construits depuis `apps/lecteur`, `apps/video` et `apps/navigue` sous les
noms `PULSAR.XOA`, `CINEMA.XOA` et `BOUSSOLE.XOA`.

## 12. Images, pictogrammes et sons : les outils

Trois commandes préparent les fichiers d'un programme, avec Python seul (rien
d'autre à installer) :

```
python xoa.py image vaisseau.png --largeur 48 --out monjeu
```

fait d'un PNG (ou d'un BMP) le fichier `monjeu/VAISSEAU.BMP`, 24 bits, le
genre que lisent `xo_image_load` et `image_load` ; `--largeur` et/ou
`--hauteur` le redimensionnent (la forme est gardée quand un seul est donné).
Les parties transparentes deviennent magenta (`0xFF00FF`) : dessinez-le en
laissant cette couleur de côté.

```
python xoa.py icone monjeu vaisseau.png --nom "Mon jeu"
```

écrit `monjeu/icone.c` : le pictogramme du programme sur sa carte de la
section Programmes, et le nom dessous. Les parties opaques de l'image sont
dessinées (sans transparence : ses parties claires), dans la couleur du menu
comme les pictogrammes de XenonOS. Recompilez le programme : le `.XOA` le
porte.

```
python xoa.py son boum.wav --frequence 22050 --mono --out monjeu
```

fait d'un WAV (entiers de 8, 16, 24 ou 32 bits, ou nombres à virgule) un WAV
d'échantillons de 16 bits, le genre que lit `xo_sound_load`, à la fréquence
demandée (4000 à 192000 trames par seconde), en mono si demandé.

## 13. Quand quelque chose ne va pas

**La compilation s'arrête.** Lisez le premier message :
`fichier:ligne:colonne: error:` dit où. Les plus courants :

| Message | Ce qu'il veut dire | Que faire |
| --- | --- | --- |
| `undefined symbol: memcpy` (ou `memset`) | le compilateur les a appelées de lui-même | incluez `xo.h` (libxo les apporte), ou ajoutez les deux fonctions de la section 10 |
| `undefined symbol: __udivdi3` (ou `__umoddi3`) | une division de nombres de 64 bits | divisez sur 32 bits |
| `undefined symbol: __mulsf3`, `__floatunsisf`, `__adddf3`, ... | des nombres à virgule sans `XO_APP_FLOAT` | écrivez `#define XO_APP_FLOAT 1` avant l'`#include` |
| `undefined symbol: quelque_chose` | une fonction utilisée mais écrite nulle part | écrivez-la, ou retirez l'appel |
| `program too large for the 4 MiB area` | le code et les données sont trop gros | passez les grands tableaux à `memory_take` |
| `exactly one XO_APP() per program` | `XO_APP` manque, ou est écrit deux fois | un seul `XO_APP(run);`, dans un seul fichier |
| `unused variable`, `comparison of integers of different signs`, `declaration shadows` | un avertissement, et les avertissements sont des erreurs | corrigez (section 10) |
| `Zig 0.14.1 est introuvable` | le compilateur n'est pas encore là | `python xoa.py zig` |

L'outil ajoute à la fin, en clair, la raison la plus probable.

**La console dit `PROGRAMME PREVU POUR UNE AUTRE VERSION DE XENONOS`.** Le
programme demande des services plus récents que ce XenonOS : mettez XenonOS
à jour, ou écrivez `#define XO_APP_NEEDS n` avec la plus ancienne version
dont vous utilisez les services (le tableau de la section 9).

**Le programme s'arrête sur une faute.** XenonOS l'arrête et dit pourquoi :
`IL A VOULU LIRE A L'ADRESSE ...` (il a lu hors de sa mémoire : un mauvais
pointeur, un tableau dépassé), `... ECRIRE ...` (il y a écrit),
`... EXECUTER DU CODE ...` (il a sauté hors de son code), puis
`INSTRUCTION FAUTIVE A L'ADRESSE 30400A40` (où c'est arrivé). Demandez à
l'outil quelle fonction c'est :

```
python xoa.py adresse MONJEU 30400A40
```

```
30400A40 est dans draw_band (monjeu/main.c), 12 octets après son début.
  ligne 57 de monjeu/main.c :
       55 | static void draw_band(u32 score) {
       56 |     char text[40];
  >    57 |     api->gfx_fill(0, 0, api->width, BAR, BAND);
       58 |     ...
```

La ligne entière de l'écran peut être collée telle quelle. Il lit
`build/MONJEU.map` et `build/MONJEU-debogage.elf` (le même programme avec la
table de ses lignes), écrits à chaque compilation. Dans le simulateur, un
plantage est nommé de la même façon, tout seul (section 4). Le compilateur
recopie souvent les petites fonctions dans celle qui les appelle : `run`
apparaît en général comme `xo_user_start`.

**Rien ne bouge à l'écran.** Le programme n'appelle sans doute plus `pad`
ni `sleep_ms`, ou il a oublié `gfx_present` après avoir dessiné.

**Montrer des valeurs.** Il n'y a pas de débogueur : écrivez les nombres à
l'écran avec `xo_printf` (libxo), `put_dec` / `put_hex`, ou avec `gfx_text`
après les avoir changés en texte (`xo_format`). Dans le simulateur, tout ce
qui est écrit sur l'écran texte est aussi gardé dans
`build/simulateur/NOM-ecran.txt`.

## 14. Les exemples

Les six programmes d'`exemples/` sont ceux fournis avec XenonOS (le zip USB
de la version publiée les contient compilés, avec leurs fichiers de
données). Compilez-les comme les vôtres : `python xoa.py compiler
exemples/comete`.

| Exemple | Ce qu'il montre |
| --- | --- |
| `bonjour` | L'écran texte, les boutons de la manette, l'heure, la lecture de `LISEZMOI.TXT` |
| `comete` | Un jeu entier : une grille de cellules de 32 pixels, seul ce qui change redessiné, des images BMP (`ETOILE.BMP`, `TETE.BMP`, qu'il dessine lui-même sans elles), des notes, le meilleur score dans `COMETE.SAV` |
| `cube3d` | La 3D : un cube qu'on tourne au stick gauche ; les nombres à virgule et `g3d_math.h` |
| `taches` | Trois tâches qui se partagent un calcul |
| `chrono` | Une minute de travail qui n'a pas besoin de l'écran, et qui continue derrière le menu |
| `garde` | Essaie ce qu'un programme sans droits ne doit pas faire (A, X, Y, RB, START : écrire ou lire la mémoire du noyau, une instruction du noyau, une instruction vectorielle, de la mémoire relue après l'avoir rendue) : chaque essai doit finir par XenonOS qui l'arrête et dit pourquoi |

## 15. Les commandes de l'outil

| Commande | En anglais | Ce qu'elle fait |
| --- | --- | --- |
| `python xoa.py zig [--archive FICHIER]` | | Récupère Zig 0.14.1 dans `zig/` (ou extrait une archive déjà téléchargée, après l'avoir vérifiée) |
| `python xoa.py nouveau NOM [--modele GENRE] [--into DOSSIER]` | `new` | Crée le dossier `nom/` à partir d'un modèle (section 5) |
| `python xoa.py lancer DOSSIER [--petit] [--document FICHIER] [--sans-fenetre ...]` | `run` | Fait tourner le programme sur le PC, dans une fenêtre (section 4) |
| `python xoa.py compiler DOSSIER... [--out DOSSIER] [--zig CHEMIN] [--sans-lignes]` | `build` | Construit `NOM.XOA`, `NOM.map` et `NOM-debogage.elf` (ses lignes) dans `build/` ; `--sans-lignes` : sans les lignes, les octets de la compilation de XenonOS |
| `python xoa.py sauvegarde NOM [--out DOSSIER]` | `save` | Écrit un `NOM.SAV` vierge ; jamais par-dessus un fichier existant |
| `python xoa.py infos FICHIER.XOA...` | `info` | Dit ce qu'est un programme : droits, version des services, mémoire, tâches |
| `python xoa.py adresse NOM ADRESSE... [--out DOSSIER]` | `where` | Nomme la fonction et la ligne du code à une adresse d'un écran de faute (ou la ligne de l'écran, collée) |
| `python xoa.py image IMAGE [--largeur L] [--hauteur H] [--out DOSSIER]` | | Un PNG ou un BMP en BMP qu'un programme lit (section 12) |
| `python xoa.py icone DOSSIER IMAGE [--nom NOM]` | `icon` | Le pictogramme du programme dans le menu (section 12) |
| `python xoa.py son SON [--frequence HZ] [--mono] [--out DOSSIER]` | `sound` | Un WAV en WAV 16 bits qu'un programme lit (section 12) |

L'outil parle français quand le système est en français ; `XOA_LANG=fr` ou
`XOA_LANG=en` choisit. `XENONOS_ZIG` donne le chemin de Zig.

## 16. Dans les sources de XenonOS

Dans une copie du dépôt de XenonOS, le même outil est `sdk/xoa.py` : il
utilise alors `include/` et `apps/*.ld` du dépôt. Un programme placé dans
`apps/NOM/` est aussi construit par `scripts/build.py` avec le noyau, dans
`build/NOM.XOA` ; `python sdk/xoa.py compiler apps/NOM --sans-lignes` le
construit seul, et donne les mêmes octets. `tests/test_sdk.py` le vérifie pour chaque
programme d'`apps/`, depuis les sources et depuis le zip du kit. Plus de
détails : `docs/PROGRAMMES.md`, `docs/PROTECTION.md`, `docs/3D.md`,
`docs/SAUVEGARDE.md`, `docs/MEMOIRE.md`.

## 17. Licence

Les fichiers du kit font partie de XenonOS, sous la licence publique
générale GNU version 2 (`LICENSE.txt`). Zig, récupéré par `xoa.py zig`, est
sous licence MIT, depuis ziglang.org.
