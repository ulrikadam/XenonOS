# Les langues de l'interface (V1.51.0)

Demandé par l'utilisateur le 11 décembre 2026 : « donne-moi ton plan pour
la traduction de tout l'OS dans d'autres langues », puis « Oui, commence ».

## Ce que c'est

- Le **français reste la langue du code** : celle de l'écran de texte (ce
  que le PC, les tests et les essais à distance lisent) et du journal.
- **Chaque texte dessiné** est cherché dans le fichier de la langue choisie,
  puis dessiné traduit. Un texte absent du fichier reste en français : il
  n'y a jamais de trou à l'écran.
- Les langues sont des **fichiers sur la clé**, dans `APP\Langues` :
  `EN.TXT` pour l'anglais. Il en faut un par langue, 24 au plus, de
  256 Ko au plus chacun, au nom de 15 signes au plus. Ajouter une langue ne
  demande pas de changer le noyau.

## Les 21 langues écrites

À la demande de l'utilisateur (« écris toutes les langues qui ne demandent
pas d'autre police d'écriture »), le dépôt a un fichier pour chaque langue
courante qui s'écrit tout entière avec les lettres des polices (Latin-1) :

| Fichier | Langue | Fichier | Langue | Fichier | Langue |
| --- | --- | --- | --- | --- | --- |
| `EN.TXT` | English | `DA.TXT` | Dansk | `GA.TXT` | Gaeilge |
| `ES.TXT` | Español | `NO.TXT` | Norsk (bokmål) | `SQ.TXT` | Shqip |
| `PT.TXT` | Português (Portugal) | `SV.TXT` | Svenska | `AF.TXT` | Afrikaans |
| `IT.TXT` | Italiano | `FI.TXT` | Suomi | `ID.TXT` | Bahasa Indonesia |
| `CA.TXT` | Català | `IS.TXT` | Íslenska | `MS.TXT` | Bahasa Melayu |
| `GL.TXT` | Galego | `DE.TXT` | Deutsch | `SW.TXT` | Kiswahili |
| `EU.TXT` | Euskara | `NL.TXT` | Nederlands | `TL.TXT` | Filipino |

- **Leur contenu** : chacun traduit les mêmes 341 textes. Ils ont été écrits
  par un assistant d'IA, puis vérifiés par `scripts/langues.py`, et
  aucun n'a été relu par quelqu'un dont c'est la langue. Une relecture est
  souhaitable avant de les publier, surtout pour le swahili, le malais, le
  filipino, l'irlandais, le basque et l'albanais.
- **La place à l'écran** : `work/coupures_langues.py` dessine dans chaque
  langue les pages que le menu décrit lui-même. Il n'y reste aucun texte
  coupé ni sorti de l'écran.
- **Les langues hors de ces polices** (polonais, tchèque, hongrois,
  roumain, turc, estonien, gallois, russe, grec, japonais, chinois, arabe…)
  demandent d'autres lettres.

**Les noms des dossiers cherchés sur la clé** (Music, Pictures, Videos,
Photos…) ne sont dans aucun fichier : un dossier de la clé qui s'appelle
ainsi garde son nom à l'écran.
- **Le choix** se fait dans Réglages › Langue et région › Langue de
  l'interface. A, gauche ou droite passent à la langue suivante : le
  français, puis celles de la clé. La page est aussitôt redessinée dans la
  nouvelle langue.
- **REGLAGES.SAV** (version 8) garde la langue par les deux premières
  lettres du nom de son fichier (`EN`). Au démarrage suivant, si le fichier
  manque, l'interface est en français.

## Le fichier d'une langue

Le fichier est en Latin-1 (l'alphabet des polices de XenonOS), une ligne
par texte :

```
@nom=English
; une note
Retour=Back
# jeux=# games
page # sur #=page # of #
Absent de la clé : *=Not on the key: *
```

- **Une ligne** est faite du texte français tel que l'interface le dessine,
  puis `=`, puis sa traduction.
- **`#`** remplace un nombre des deux côtés : `554 jeux` devient
  `554 games`.
- **`*`** à la fin du texte français remplace ce qui le suit, un nom : la
  traduction le reprend tel quel.
- **Les textes assemblés** sont traduits morceau par morceau entre leurs
  `·`, les espaces autour gardés : `40 jeux · page 2 sur 26`.
- **`@nom=`** donne le nom de la langue, montré dans Réglages. Cette ligne
  doit être **la première du fichier** : le noyau ne lit que le début du
  fichier pour trouver les noms (V1.51.1).
- **Une ligne commençant par `;`** est une note.
- **Une traduction vide** est ignorée. Un texte donné deux fois : la
  première ligne compte.
- **Une traduction doit tenir en 111 signes**, la place d'une ligne de
  page.
- **Les lettres** : celles d'Europe de l'Ouest seulement (Latin-1).
  L'anglais, l'espagnol, l'allemand, l'italien, le portugais et le
  néerlandais passent tels quels. Le polonais, le russe, le grec, le
  japonais, le chinois ou l'arabe demandent d'autres polices.

## Ce qui n'est pas traduit

- **L'écran de texte et le journal** restent en français.
- **Les noms** : programmes, jeux, fichiers, réseaux, consoles, et les
  textes de vos fiches de jeux (`gamelist.xml`).
- **Une phrase qui contient un nom au milieu** reste en partie en
  français, par exemple « Le dossier XENONOS/… n'existe pas encore ».
- **Les programmes** (Pulsar, Cinéma, Boussole, Comète, les émulateurs) ne
  sont pas encore traduits : c'est l'étape suivante, avec un service qui
  leur donnera la langue.
- **Les pages sans description**, dessinées d'après l'écran de texte, ne
  sont traduites que ligne par ligne.

## Ajouter ou changer un texte français

Rien ne peut être oublié : la suite d'essais refuse un texte qui manque.

1. **Écrire le texte dans le code**, en français, comme d'habitude.
2. **Lancer les essais** (`python scripts/tests_paralleles.py`). Le test
   `test_v1510` échoue et nomme le texte que `langues/EN.TXT` n'a pas.
   `python scripts/textes.py langues/EN.TXT` donne la même liste.
3. **L'ajouter à `EN.TXT`**, avec sa traduction anglaise.
4. **Vérifier les autres langues** avec `python scripts/langues.py`. Chaque
   autre fichier dit alors « manque : … » pour ce texte, et la suite
   d'essais échoue tant qu'une seule langue ne l'a pas.
5. **Le traduire dans chaque fichier.** En attendant, la console montre ce
   texte en français dans les langues qui ne l'ont pas : jamais de trou.

**Changer un texte** (une autre formulation) revient au même : l'ancien
texte devient « en trop » dans chaque fichier, et le nouveau y « manque ».

## Outils

- `python scripts/textes.py` liste les textes français que le code du noyau
  dessine.
- `python scripts/textes.py langues/EN.TXT` dit ceux que le fichier n'a pas.
- `tests/test_v1510.py` vérifie que le fichier anglais est bien fait et
  qu'il dit chaque texte des menus, des fichiers, des pages et du dessin.
- `work/apercu_langue.py` (hors du dépôt public) dessine quelques écrans
  dans la langue d'un fichier.

## Dans le noyau

- **`kernel/lang.c`** : le fichier est gardé là où il a été lu ; ses
  lignes y sont coupées sur place, et chaque texte français est retrouvé
  par son empreinte.
- **`kernel/view.c`** : il traduit chaque texte d'une description, sauf
  les mots des touches.
- **`kernel/shell.c`** traduit :
  - les touches, au moment de les dessiner ;
  - les noms des sections et des cartes ;
  - ses propres textes ;
  - les notes et le panneau du bouton Guide ;
  - les pages lues d'après l'écran de texte.
- **`kernel/main.c`** lit `APP\Langues`, charge la langue choisie et la
  garde dans `REGLAGES.SAV`.
- **La place** : environ 6 Ko de code et 2 Ko de mémoire pour 24 langues.
  La réserve du noyau passe de 1 145,9 Ko à 1 133,4 Ko, car le code a
  franchi une page de 4 Ko. Le minimum des tests passe donc de 1 140 à
  1 130 Ko.
