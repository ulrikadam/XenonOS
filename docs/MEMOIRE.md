# La mémoire : carte des zones et distribution à la demande (M44)

Jusqu'à M43 le noyau se servait de la mémoire par adresses fixes, écrites
à plusieurs endroits du code, sans rien qui dise d'un coup qui possède
quoi. M44 ajoute deux choses, dans `kernel/zones.c` :

- une **carte des zones** : chaque partie de la mémoire dont le noyau se
  sert y est déclarée une fois, au démarrage ; déclarer deux fois le même
  endroit est refusé ;
- un **distributeur** pour la partie que personne n'utilisait : on lui
  demande de la mémoire, il en prête, on la lui rend.

Ni l'un ni l'autre ne touchent la mémoire qu'ils décrivent : ce sont des
comptes. C'est ce qui permet de les essayer entièrement sur PC.

## Ce qui n'est pas mesuré

La taille, 512 Mo, vient du modèle de la console. Le code de référence
(libxenon, XeLL) ne la lit nulle part : il la suppose. Le noyau fait de
même et le dit sur la page. L'essai de la mémoire (M39) vérifie que les
416 Mo dont il se sert répondent ; il ne « mesure » rien au-delà, et le
noyau ne sonde pas d'adresse qu'il ne connaît pas.

## La carte

| Adresse | Taille | Zone | Usage |
| --- | --- | --- | --- |
| `00000000` | 1 Mo | vecteurs, bas de la mémoire | vecteurs d'exception ; le reste n'est pas utilisé |
| `00100000` | 3 Mo | noyau | code, données, piles, puis la réserve (environ 2 Mo en M60) |
| `00400000` | 4 Mo | programme de la clé | un `.XOA` et sa pile |
| `00800000` | 9 Mo | image cachée | ce que dessine un programme avant de le montrer |
| `01100000` | 9 Mo | image mise de côté | l'écran gardé pendant le volet du bouton guide |
| `01A00000` | 4 Mo | deuxième programme | réservé par M66 ([PROTECTION.md](PROTECTION.md), étape 7) |
| `01E00000` | 450 Mo | **à distribuer** | le distributeur (depuis M126 ; 418 Mo jusqu'à V1.9.1) ; les programmes empruntent au-dessus de `10000000` |
| `1E000000` | 32 Mo | laissée | l'image à l'écran (`1E000000`, environ 3,6 Mo) et ce qui reste au-dessus : regardée seulement (M126) |

**Depuis M126 (V1.1.0)**, demandé par l'utilisateur le 5 décembre 2026
(« continue le développement pour intégrer à 100 % le matériel », puis
« Ok la mémoire ») : les trois zones des images (le fichier, 32 Mo ; le
décodage, 64 Mo ; l'image décodée, 128 Mo) et les 2 Mo sans emploi ne sont
plus des zones fixes. Ils font partie du distributeur, qui passe de 192 à
**418 Mo**, et les images PNG et JPEG y empruntent leurs trois zones le
temps d'être lues et montrées, puis les rendent ([IMAGES.md](IMAGES.md)).
Toute la mémoire a maintenant un rôle : « sans emploi : 0 Mo ».

Jusqu'à M125, la carte avait onze zones :

| Adresse | Taille | Zone (jusqu'à M125) |
| --- | --- | --- |
| `01E00000` | 2 Mo | sans emploi |
| `02000000` | 32 Mo | fichier d'image |
| `04000000` | 64 Mo | décodage |
| `08000000` | 128 Mo | image décodée |
| `10000000` | 192 Mo | à distribuer |

### La réserve du noyau (M60)

**Ce qu'elle veut dire (11 décembre 2026)** : la réserve est la place encore
libre dans la fenêtre de 3 Mo du noyau. Ce n'est pas la taille limite du
noyau.

- En V1.51.1, le noyau occupe 1,9 Mo et la réserve fait 1 133 Ko.
- En V1.84.0, la réserve ne faisait plus que 721 Ko. En V1.85.0 (« Libérer de
  la place »), les grandes lettres et trois tailles de pictogrammes (232 Ko)
  sont passées dans `APP\INTERFACE.DAT`, lu sur la clé au démarrage
  (`kernel/ui_file.c`, qui vérifie son empreinte SHA-256) : la réserve fait
  953 Ko, puis 945 Ko avec les vibrations et les manettes d'autres marques. Sans ce fichier, les titres s'écrivent avec les lettres du texte.
  En V1.86.0, le même fichier porte aussi les objets réels des cartes
  (1,9 Mo en tout, gardé en mémoire), et le noyau prend 631 Ko de plus pour
  les images des cartes à la couleur du thème ; la réserve fait 941 Ko.
  Les plus gros tampons fixes restants (Ethernet, USB, lecteur de disque,
  son : 252 Ko) sont remplis par le matériel ; ils restent en place.
- Le vrai mur est dans `arch/powerpc/kernel.ld` : la construction s'arrête
  s'il reste moins de 64 Ko.
- Les tests (`test_v1235`, `test_v1236`) sonnent l'alarme sous **512 Ko**
  libres, sur la décision de l'utilisateur (« Oui, à 512 Ko ») ; l'alarme
  était à 1 130 Ko jusque-là.

Pour grandir sans s'en approcher :
- les grosses choses vont dans des programmes `.XOA` ou dans des fichiers
  de la clé (langues, thèmes) ;
- les gros tampons fixes du noyau (environ 0,7 Mo : réseau, son, USB,
  fichiers…) peuvent être pris au distributeur au démarrage ; certains
  servent au matériel et demandent de la prudence ;
- à long terme, la fenêtre pourrait être agrandie (8 ou 16 Mo). Ce serait
  un chantier à part : la zone des programmes se déplacerait et il
  faudrait un nouveau petit chargeur.

Jusqu'à M59, le noyau devait s'arrêter avant `00200000` : une limite fixée
au premier jalon, et il ne restait que 49 Ko. Sa fenêtre va maintenant
jusqu'à la zone des programmes, à `00400000`. La même adresse est inscrite
dans `arch/powerpc/kernel.ld`, `scripts/verify_elf.py`, `include/zones.h`
et `include/xo_app.h` ; un essai vérifie que les quatre sont d'accord.

XeLL tournait dans cette mémoire, et un appareil qu'il aurait laissé en
marche pourrait encore y écrire. Le noyau la surveille donc :

- au démarrage, la réserve doit être **vide** (XeLL l'a mise à zéro) ; le
  journal dit combien de mots ne le sont pas ;
- le noyau la remplit ensuite d'un motif différent à chaque mot ;
- la page « Mémoire » vérifie que le motif est **intact**. À chaque fois,
  le cache du processeur est vidé pour relire la vraie mémoire.

```text
NOYAU : 2092 KO DE LIBRES, INTACTS
```

(C'est le chiffre de M60. Il baisse quand le noyau grossit : 2084 en M61 et M62, 2080 en M63, 2068 en M64 et M65,
2046 en M66, qui a une deuxième table de pages.)

Cela ne surveille que la réserve, et seulement quand on ouvre la page.

Au démarrage (`zones_boot`, `kernel/main.c`) :

1. les zones sont déclarées ; un recouvrement, une zone vide ou qui
   dépasse la mémoire donne un code d'erreur ;
2. l'image à l'écran, dont l'adresse vient de XeLL, doit se trouver dans
   la zone laissée ; sinon elle est déclarée comme une zone à part, ce qui
   échoue si elle touche quoi que ce soit ;
3. le distributeur ne s'ouvre que si tout cela a réussi. Dans le cas
   contraire rien n'est jamais prêté, et la page l'écrit en rouge avec le
   code.

Une ligne part dans le journal :

```text
MEMOIRE : ZONES 0A LIBRE 00800000 ECRAN ........ ........ CODE 0000
```

## La pile du noyau (V1.42.0)

La pile du fil principal fait **64 Ko** (16 jusqu'à la V1.41.3, dont environ
15 pris au plus profond, avec les variables du noyau juste dessous). Au
démarrage, ce qui n'est pas encore utilisé est mis à zéro et une marque de 16
mots est écrite tout en bas (`kernel/stack.c`). À chaque tour de la boucle
principale la marque est regardée : écrasée, la pile est descendue jusqu'en
bas et le noyau le dit, une fois, à l'écran et au journal. Toutes les 5 s, le
mot le plus bas jamais écrit dit jusqu'où elle est allée ; le journal l'écrit
quand cela grandit d'un Ko :

```text
PILE DU NOYAU : 14720 OCTETS AU PLUS SUR 65536
PILE DU NOYAU : MARQUE ECRASEE, ETEINDRE ET RALLUMER LA CONSOLE
```

Les piles des cinq autres fils (8 Ko chacune) ne changent pas. La profondeur
réelle sur la console n'est pas encore relevée.

## Le distributeur

- Unité : le **bloc de 64 Ko**. Une demande est arrondie au bloc
  supérieur ; un octet demandé coûte un bloc.
- Le morceau prêté est le premier assez grand, à l'adresse la plus basse.
- Chaque morceau a un propriétaire (le noyau, un programme, l'essai) ;
  `xo_heap_give_all` reprend tout ce qu'un propriétaire détient.
- Rendre une adresse qui n'est pas le début d'un morceau prêté est refusé,
  y compris rendre deux fois.
- Fil 0 seulement : aucun verrou.

Ce qu'il ne fait pas : pas de petits objets (ce n'est pas un `malloc`),
pas de déplacement des morceaux pour boucher les trous. (Depuis la
protection des étapes 1 à 7, un programme sans droits ne voit que ce qui
lui est prêté.)

**Les programmes empruntent au-dessus de `10000000`** (M126,
`xo_heap_take_above` et `XO_LEND_BASE`) : leurs pages ne montrent qu'une
fenêtre de 256 Mo, où la mémoire prêtée est placée à son adresse plus
`21000000` ([PROTECTION.md](PROTECTION.md)) ; ils ont donc les 192 Mo du
haut du distributeur, comme avant. Le noyau, lui, emprunte depuis le bas
(les images d'abord) : les deux se gênent le moins possible.

## Pour les programmes (version 6 des services)

```c
void *(*memory_take)(u32 bytes);
void (*memory_give)(void *base);
```

`memory_take` renvoie un morceau rempli de zéros, ou 0 s'il ne reste rien
d'assez grand. `memory_give` ne rend que ce que `memory_take` a prêté à
un programme ; toute autre adresse est ignorée. Ce qu'un programme détient
encore quand il se termine, de quelque façon que ce soit, lui est repris.

Un programme qui s'en sert doit demander la version 6 et ne tourne donc
pas sur un noyau plus ancien. Les deux programmes d'exemple n'en ont pas
besoin : BONJOUR demande toujours la version 1, COMETE la version 5.

## L'essai de la mémoire et le distributeur

L'essai de M39 écrit partout entre `02000000` et `1C000000` (depuis M126
entre `01E00000` et `1C000000` : tout le distributeur). Il saute
désormais toute tranche de 16 Mo dans laquelle un morceau est prêté, et le
dit (« MO LAISSES »). Aujourd'hui rien n'est prêté quand on peut lancer
l'essai : la précaution sert pour la suite.

## La page

« Informations », **X** (Matériel), puis **X** (Mémoire) : la carte, ce
qui reste à distribuer, et deux essais.

- **X** : l'essai de la mémoire, comme avant.
- **Y** : l'essai de la distribution, sur la vraie mémoire : trois
  morceaux de 1 Mo, 64 Ko et 16 Mo sont pris, remplis, relus ; celui du
  milieu est rendu puis repris, et doit revenir à la même adresse ; tout
  est rendu. Attendu : `ESSAI : 4 PRISES, 4 RENDUES, 0 ERREUR`.

## Ce que les essais sur PC couvrent, et ce qu'ils ne couvrent pas

Couvert (`tests/test_zones.py`, douze essais) : l'ordre et le refus des
recouvrements, les limites de la table et de la mémoire, l'arrondi au
bloc, le choix de l'adresse la plus basse, la réutilisation d'un trou, les
refus, la reprise par propriétaire, les tranches prêtées vues par l'essai
de la mémoire, et trois mille prises et remises au hasard comparées à un
modèle.

Pas couvert : tout ce qui est dans `kernel/main.c` (la déclaration au
démarrage, la page, l'essai sur la vraie mémoire, les deux services aux
programmes), et le fait que l'image à l'écran soit bien là où on la croit
sur chaque console.

## Le haut de la mémoire, regardé seulement (M126)

Les 64 Mo au-dessus du distributeur (`1C000000` jusqu'au bout) sont laissés
à ce qui démarre la console : la première partie de XeLL, notre chargeur,
et l'image à l'écran (`1E000000`, environ 3,6 Mo). Le noyau n'y écrit que
l'image à l'écran. Avant que le reste puisse un jour être prêté, il faut
savoir si quelqu'un d'autre s'en sert encore (la puce graphique, le
code qui a lancé XeLL). M126 **regarde seulement** :

- vingt secondes après l'allumage, puis toutes les minutes, le noyau
  calcule une somme de chaque mégaoctet (l'image à l'écran mise à part),
  un mégaoctet par tour de sa boucle ; le cache est rafraîchi avant ;
- il compte les mégaoctets dont la somme a **changé** d'un passage à
  l'autre ;
- le journal le dit (« MEMOIRE DU HAUT : PASSAGE 3, MO REGARDES 60, MO
  CHANGES 0 », à chacun des cinq premiers passages, puis quand le compte
  change), et la page Mémoire de l'Atelier aussi.

Si rien ne change pendant de longues séances, une étape suivante (sur
décision) pourra proposer d'en prêter une partie. Rien n'y est écrit
avant.

**Fait en V1.10.0** (« on fait la mémoire », 6 décembre 2026) : aucune
séance n'a jamais vu changer un seul de ces mégaoctets ; les **32 Mo sous
l'écran** (`1C000000` à `1E000000`) entrent dans le distributeur, qui passe
à **450 Mo**, et l'essai de la mémoire les essaie aussi. Les 32 Mo à partir
de l'écran restent regardés seulement : une image de 1080 lignes, si un
jour elle devenait possible, y prendrait 8 Mo. La liste des ordres de
dessin de l'interface (64 Kio) est empruntée au distributeur quand
l'interface démarre (de la place gagnée dans la fenêtre du noyau).

## Suite possible

- ~~faire passer les zones de travail des images par le distributeur~~ :
  fait en M126 ;
- charger des fichiers plus gros que les zones fixes ;
- la protection de la mémoire entre programmes, qui demande d'abord la
  traduction d'adresses : un chantier à part, du côté du processeur.
