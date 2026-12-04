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
| `01A00000` | 4 Mo | deuxième programme | réservé par M66, pas encore utilisé ([PROTECTION.md](PROTECTION.md), étape 7) |
| `01E00000` | 2 Mo | — | sans emploi |
| `02000000` | 32 Mo | fichier d'image | le fichier PNG ou JPEG lu en entier |
| `04000000` | 64 Mo | décodage | mémoire de travail du décodeur |
| `08000000` | 128 Mo | image décodée | quatre octets par point |
| `10000000` | 192 Mo | **à distribuer** | le distributeur |
| `1C000000` | 64 Mo | laissée | XeLL et l'image à l'écran : jamais touchée |

### La réserve du noyau (M60)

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
pas de déplacement des morceaux pour boucher les trous, et **aucune
protection** : un programme peut toujours écrire n'importe où, le noyau
tourne sans traduction d'adresses.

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

L'essai de M39 écrit partout entre `02000000` et `1C000000`. Il saute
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

## Suite possible

- faire passer les zones de travail des images par le distributeur, au
  lieu de 224 Mo réservés en permanence ;
- charger des fichiers plus gros que les zones fixes ;
- la protection de la mémoire entre programmes, qui demande d'abord la
  traduction d'adresses : un chantier à part, du côté du processeur.
