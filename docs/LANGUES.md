# Les langues de l'interface (V1.51.0)

Demandé par l'utilisateur le 11 décembre 2026 : « donne-moi ton plan pour
la traduction de tout l'OS dans d'autres langues », puis « Oui, commence ».

## Ce que c'est

- Le **français reste la langue du code** : celle de l'écran de texte (ce
  que le PC, les tests et les essais à distance lisent) et du journal.
- **Chaque texte dessiné** est cherché dans le fichier de la langue choisie,
  puis dessiné traduit. Un texte absent du fichier est montré en anglais
  (V1.51.2, si `EN.TXT` est sur la clé), sinon en français : il n'y a
  jamais de trou à l'écran.
- Les langues sont des **fichiers sur la clé**, dans `XENONOS\Langues` :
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
Lancer * ?=Launch *?
Le dossier XENONOS/* n'existe pas encore sur le disque dur.=The folder XENONOS/* does not exist on the hard disk yet.
```

- **Une ligne** est faite du texte français tel que l'interface le dessine,
  puis `=`, puis sa traduction.
- **`#`** remplace un nombre des deux côtés : `554 jeux` devient
  `554 games`.
- **`*`** est un trou, une seule fois par ligne, n'importe où dans le
  texte français (V1.51.2) : un nom, que la traduction place où sa
  grammaire le veut (`Lancer * ?=* starten?`) et reprend tel quel. Si ce
  qui est dans le trou commence par un nombre que le fichier connaît
  (`12 Ko`, avec la ligne `# Ko=# KB`), il est dit dans la langue : `Un
  programme XenonOS de 12 Ko.` devient `A XenonOS program of 12 KB.`. Un
  nom n'est jamais traduit, même s'il ressemble à un mot du fichier. Quand
  plusieurs lignes vont, la plus précise (la plus longue) gagne.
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
   texte en anglais dans les langues qui ne l'ont pas (en français si
   `EN.TXT` n'est pas sur la clé) : jamais de trou.

**Une phrase avec un nom au milieu** s'écrit dans le code comme avant
(morceau, nom, morceau). Elle prend une seule ligne à trou dans chaque
fichier, la phrase entière avec `*` à la place du nom, et pas deux lignes
pour ses deux morceaux.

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
  par son empreinte. Depuis la V1.51.2, deux tables : la langue choisie,
  et l'anglais derrière elle (`xo_lang_set_back`). Les lignes à trou
  (32 au plus par fichier) sont gardées à part et essayées en dernier.
- **`kernel/view.c`** : il traduit chaque texte d'une description, sauf
  les mots des touches.
- **`kernel/shell.c`** traduit :
  - les touches, au moment de les dessiner ;
  - les noms des sections et des cartes ;
  - ses propres textes ;
  - les notes et le panneau du bouton Guide ;
  - les pages lues d'après l'écran de texte.
- **`kernel/main.c`** lit `XENONOS\Langues`, charge la langue choisie et la
  garde dans `REGLAGES.SAV`. Derrière une autre langue que le français et
  l'anglais, il lit aussi `EN.TXT` dans sa propre mémoire. Le journal le
  dit : « LANGUE : DE, TEXTES : 343, ANGLAIS DERRIERE : 343 ».
- **La place** : environ 6 Ko de code et 2 Ko de mémoire pour 24 langues.
  La réserve du noyau passe de 1 145,9 Ko à 1 133,4 Ko, car le code a
  franchi une page de 4 Ko. Le minimum des tests passe donc de 1 140 à
  1 130 Ko, puis 512 Ko sur la décision de l'utilisateur. La V1.51.2
  ajoute une page : 1 129,2 Ko.

## Pourquoi le français reste la clé (V1.51.2)

L'utilisateur a demandé, le 11 décembre 2026, ce qu'on gagnerait à écrire
tous les textes du noyau en anglais, ou à leur donner des identifiants
(`texte1=Bonjour` dans `FR.TXT`, `texte1=Hello` dans `EN.TXT`).

- **Tout en anglais** : il faudrait réécrire environ 440 textes dessinés
  et 1 640 lignes de l'écran de texte et du journal, et des milliers de
  vérifications dans les tests ; l'interface française dépendrait alors
  d'un fichier sur la clé.
- **Des identifiants** : c'est le plus propre pour les traducteurs, mais
  il faudrait toucher environ 440 endroits du code, qui deviendrait moins
  lisible (`dire(T_RETOUR)` au lieu de `"Retour"`), et refaire les 21
  fichiers.
- **La place gagnée** serait faible : les textes dessinés font environ
  8 Ko, ceux de l'écran de texte et du journal environ 35 Ko.

Les deux vrais avantages de ces façons de faire ont été ajoutés sans rien
réécrire (« Oui, ajoute-les ») : **l'anglais derrière les autres
langues**, et **les phrases à trous**. Si un jour beaucoup de traducteurs
arrivent, les fichiers pourront être convertis en identifiants
automatiquement, puisqu'ils contiennent déjà toutes les paires.
