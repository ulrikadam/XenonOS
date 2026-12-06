# Le contrôleur d'alimentation, en lecture seule (M45)

Le contrôleur d'alimentation (« SMC ») est une petite puce à part, qui
reste sous tension même console éteinte. Elle tient l'horloge, surveille
les températures et règle les ventilateurs, lit les boutons de la façade
et la télécommande, commande le tiroir et les voyants.

Jusqu'à M44 le noyau lui parlait pour trois choses : éteindre la console,
lire les températures, lire le câble vidéo. M45 ajoute ce qui peut se
faire **sans lui donner aucun ordre** :

- lire son **horloge** ;
- **écouter** ce qu'il dit de lui-même : bouton d'alimentation, touches de
  la télécommande, mouvements du tiroir.

Tout vient de `kernel/smc.c`, d'après `xenon_smc.c` et `gettimeofday` de
libxenon. Rien n'est repris de mémoire.

## Ce qui n'est pas fait, et pourquoi

| Chose | Pourquoi pas |
| --- | --- |
| Régler l'horloge | ce serait un ordre ; et rien dans le code de référence ne le fait |
| Allumer ou éteindre un voyant | un ordre : seulement sur demande expresse. **Demandé le 5 décembre 2026 : fait en M129, en essai** (plus bas) |
| Ouvrir ou fermer le tiroir | un ordre : seulement sur demande expresse |
| Ventilateurs, tension, vitesse du processeur | un ordre, et dangereux : seulement sur demande expresse |
| Demander l'état du tiroir, la version du contrôleur, la cause de l'allumage | le code de référence ne pose pas ces questions : pas de source sûre |
| Réagir au bouton d'alimentation | d'abord voir ce que le contrôleur envoie vraiment |

## Les voyants de la façade, un essai (M129, V1.4.0)

Demandé par l'utilisateur le 5 décembre 2026 : « un réglage des led
avant », puis « la Xbox slim a quatre led plus une centrale ». Page
**Réglages › Avancé › Voyants (essai)** : A envoie le choix de la ligne.
Les deux messages sont ceux de libxenon, avec leur forme :

- `99 o v` (`xenon_smc_set_led`) pour les quatre lumières : `o` = 1 quand
  XenonOS les commande, 0 pour les rendre à la console ; `v` dit
  lesquelles. XeLL envoie `99 00 00` à chaque démarrage, Linux `99 01 63`
  pour son logo ;
- `8C e 00` (`xenon_smc_set_power_led`) pour la lumière du milieu :
  `e` = 1 allumée, 3 éteinte (XeLL envoie `8C 01 00`).

**Sur la console (V1.5.0, 5 décembre 2026, par l'utilisateur)** : les
quatre lumières de la Slim **n'ont que du vert**. `99 01 0F` (« rouges »)
n'allume rien, `99 01 FF` (« orange ») allume les quatre en vert,
`99 01 F0` (« vertes ») n'a rien allumé, cause inconnue. `10`, `20`, `40`,
`80` en allument une chacune, `00` les éteint, le motif de Linux et la
lumière centrale marchent. « Comme la console » ne change rien à l'œil :
la console les rallume à sa prochaine raison (une manette).

Depuis V1.5.1 :

| Ligne | Message |
| --- | --- |
| Quatre lumières : comme la console | `99 00 00` |
| Quatre lumières : allumées | `99 01 FF` |
| Quatre lumières : éteintes | `99 01 00` |
| Quatre lumières : seulement la 1, 2, 3, 4 | `99 01 10`, `20`, `40`, `80` |
| Quatre lumières : une par une | `99 01 10`, `20`, `40`, `80`, une seconde chacune, puis `99 00 00` |
| Quatre lumières : le motif de Linux | `99 01 63` |
| Lumière centrale : allumée | `8C 01 00` |
| Lumière centrale : éteinte | `8C 03 00` |

**Pas vérifié** : quel bit allume quelle lumière, et de quelle couleur.
Les quatre bits du haut en vert et ceux du bas en rouge, c'est ce que
suggère le logo de Linux ; libxenon ne le dit pas. L'essai le dira (« une
par une » montre l'ordre). Rien n'est gardé : au démarrage suivant, XeLL
rend à la console ses propres lumières. Jamais au démarrage, jamais par un
appui venu du PC ; toujours aucun message pour le ventilateur, la tension
ou la vitesse.

## L'horloge

Question `04`. La réponse porte cinq octets, le plus faible d'abord : des
**millisecondes depuis le 15 novembre 2001 à 0 h, temps universel**. Cette
origine est celle que libxenon utilise ; elle est **vérifiée** : le
30 novembre 2026 l'heure lue sur la console était juste à la seconde.

La division par mille se fait sans arithmétique sur 64 bits, que le noyau
n'a pas : 2^32 = 4 294 967 × 1000 + 296.

L'heure affichée est en **temps universel**. En France il faut ajouter une
heure l'hiver et deux l'été ; le noyau ne connaît ni fuseau ni heure
d'été, et ne prétend pas le contraire.

Si la console a été débranchée, l'horloge peut être repartie de zéro : la
page le signale quand la date est antérieure à 2020.

Une ligne part dans le journal, cinq secondes après le démarrage :

```text
HORLOGE : 30/11/2026 21:41:07 TEMPS UNIVERSEL
```

## Ce que le contrôleur dit de lui-même

Ses messages spontanés commencent par `83`. Le deuxième octet dit de quoi
il s'agit ; libxenon en connaît trois sortes :

| Deuxième octet | Sorte | Détail |
| --- | --- | --- |
| `11`, `20` | alimentation | « message d'alimentation », sans plus de précision dans la référence |
| `23` | télécommande | la touche est dans le quatrième octet |
| `60` à `65` | tiroir | un état par valeur ; la référence ne dit pas lequel. Observé le 30 novembre 2026 : `61` puis `63` à l'appui, `60` tiroir sorti, `64` puis `62` à la fermeture |
| autre | inconnu | gardé et affiché tel quel |

Le noyau regarde vingt fois par seconde si un message attend, en prend
quatre au plus à chaque fois, et en garde seize. Écouter n'écrit rien
d'autre que l'accusé de lecture du port.

Jusqu'à M44, un message arrivé juste avant une question (températures,
câble) était jeté. Il est maintenant gardé.

Chaque message part dans le journal :

```text
CONTROLEUR : TELECOMMANDE 23 00 1E HAUT
CONTROLEUR : TIROIR 62 00 00
CONTROLEUR : ALIMENTATION 11 00 00
```

## La télécommande

Dix touches font ce que fait la manette. Les codes sont ceux de
`xenon_smc.h` de libxenon.

| Touche | Code | Équivaut à |
| --- | --- | --- |
| Haut, bas, gauche, droite | `1E` `1F` `20` `21` | la croix |
| OK | `22` | A |
| Retour | `23` | B |
| A, B, X, Y | `66` `25` `68` `26` | A, B, X, Y |

Les autres touches sont affichées et consignées, sans effet. La
télécommande n'envoie que des appuis, jamais de relâchement : chaque
touche compte pour un appui bref.

## La page

« Informations », **X** (Matériel), puis **BACK** : l'horloge, et les six
derniers messages du contrôleur avec la seconde où ils sont arrivés. La
page se met à jour seule, à chaque message et chaque seconde. **X** relit,
**B** revient.

## Ce que les essais sur PC couvrent, et ce qu'ils ne couvrent pas

Couvert (`tests/test_smc.py`, dix essais) : la question de l'horloge et
rien d'autre sur le port, les quarante bits de millisecondes comparés au
calcul exact, les refus, deux mille dates comparées au calendrier, les
trois sortes de messages et leurs voisins, l'ordre, la limite de seize, et
le fait qu'écouter n'envoie rien.

Pas couvert, parce que le contrôleur simulé répond comme libxenon le
suppose : l'origine de l'horloge, ce que le contrôleur envoie réellement
quand on appuie sur un bouton, les codes du tiroir, et tout ce qui est
dans `kernel/main.c` (la page, la télécommande qui fait bouger le menu).

## Ce que l'essai sur la console doit dire

1. L'heure affichée est-elle juste, à une ou deux heures près ?
2. Que s'affiche-t-il quand on ouvre et ferme le tiroir ?
3. Que s'affiche-t-il quand on appuie brièvement sur le bouton
   d'alimentation ? **La console peut s'éteindre** : c'est le contrôleur
   qui en décide, pas le noyau.
4. Avec une télécommande, si l'utilisateur en a une : les flèches
   déplacent-elles le choix dans le menu ?
