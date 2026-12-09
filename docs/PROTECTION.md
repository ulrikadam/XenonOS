# Protection de la mémoire, étape par étape (M55 à M59, M63, M66, M67)

Décidée par l'utilisateur le 1er décembre 2026 (« on termine le cpu »,
puis le choix « Protection mémoire »).

## Pourquoi

Avant M57, un programme de la clé avait tous les droits : il pouvait
écrire n'importe où, y compris dans le noyau. Une erreur dans un
programme pouvait donc tout arrêter. (Les programmes qui demandent tous
les droits sont encore dans ce cas.)

Pour l'empêcher, il faut que le processeur **traduise les adresses** :
chaque adresse utilisée par le code passe par une table tenue par le
noyau, qui dit où elle mène en mémoire et qui a le droit d'y écrire. Le
noyau ne le fait pas encore : il tourne « sans traduction », chaque
adresse étant directement celle de la mémoire.

## D'où vient le code

De libxenon, sous licence BSD : son démarrage
(`startup/xenon/startup_from_xell.S`) et son traitement des exceptions
(`drivers/ppc/except.S`). libxenon allume la traduction dès son démarrage,
avec un réglage simple :

- seize segments de 256 Mo ;
- de grandes pages de 64 Ko ;
- des traductions **chargées par le logiciel** : quand le processeur
  rencontre une adresse qu'il ne connaît pas, il appelle le noyau, qui lit
  une table de seize mots (un par segment) et lui donne la traduction.

Comme pour la 3D, ces lignes ne sont pas recopiées à la main :
`scripts/vm_from_libxenon.py` les apporte telles quelles dans
`arch/powerpc/vm_libxenon.inc` (229 lignes de libxenon). Trois écarts,
tous contrôlés par les essais : les deux lignes qui nomment la table de
libxenon nomment la nôtre ; l'instruction `tlbiel`, que notre assembleur
ne connaît pas sous cette forme, est donnée par le mot qu'elle
représente ; les blocs de mise au point de libxenon sont laissés de côté.

**Le mode 64 bits** (corrigé le 1er décembre 2026 : il était écrit ici
que ni libxenon ni XeLL ne l'utilisaient, ce qui est faux) :

- la première partie de XeLL est compilée en vrai 64 bits (`-m64`) ;
- libxenon sort le processeur de ce mode à son démarrage, mais se compile
  avec `-m32 -mpowerpc64` : adresses de 32 bits, calculs et copies sur
  les registres entiers de 64 bits ;
- notre compilateur (clang 19, fourni par Zig) a un réglage comparable
  (`+64bitregs`), mais il a planté sur un petit essai.

Essai de compilation du noyau M60 en vrai 64 bits, hors du projet : 51
fichiers C sur 52 passent. Les 83 erreurs sont toutes dans `main.c`, le
seul fichier que les essais ne compilent pas pour le PC (64 bits) ; elles
concernent des conversions entre adresses et nombres. **Compiler n'est pas
fonctionner** : il resterait à revoir l'assembleur (53 lignes qui forment
des adresses et 111 lectures ou écritures de 32 bits, en comptant aussi
celles qui sont correctes), les piles, les structures partagées avec lui,
l'édition de liens, la conversion de l'image en ELF32 que demande XeLL, et
les programmes de la clé, qui sont en 32 bits.

Le noyau n'a aucun nombre de 64 bits dans son code C : un passage complet
n'accélérerait donc presque rien par lui-même, et la console n'a que
512 Mo, que 32 bits suffisent à adresser. Ce passage reste de côté. Les
registres de 64 bits peuvent servir dès maintenant dans de petites
routines en assembleur : l'entrée des interruptions les garde entiers.
C'est ce que fait M61 pour les copies ([COEURS.md](COEURS.md)).

## Les étapes

| Étape | Quoi | État |
| --- | --- | --- |
| 1 | Un essai de la traduction, lancé par un bouton | M55, **confirmé sur la console** le 1er décembre 2026 (sommes égales, 12 traductions chargées, processeur remis comme avant) |
| 2 | La traduction allumée pour de bon, par un bouton ; à chaque démarrage depuis M70 (**confirmé sur la console** le 2 décembre 2026, avec les programmes) | M56, **confirmé sur la console** le 1er décembre 2026 (seize minutes allumée, appareils et minuterie fonctionnent, moins d'une traduction par seconde) |
| 3 | Les programmes sans droits : ils demandent leurs services au noyau | M57, **confirmé sur la console** le 1er décembre 2026 (GARDE tourne ; écriture, lecture et instruction réservée refusées) |
| 4 | Un programme fautif est arrêté, pas la console | M58, **confirmé sur la console** avec M59 le 1er décembre 2026 (compte rendu global de l'utilisateur) |
| 5 | Tous les services, protection par défaut, programme bloqué, registres vidés | M59, **confirmé sur la console** le 1er décembre 2026 (« ok tout fonctionne ») ; la question pour un programme à tous les droits reste à essayer |
| 6 | Un programme sans droits sur plusieurs fils (tâches) | M63, **calcul sur un à quatre fils confirmé sur la console** le 1er décembre 2026 (jusqu'à 3,31 fois plus vite, services refusés pendant une tâche) ; trois fautes volontaires arrêtées ; **échec : une tâche sans fin n'est pas arrêtée** (cause à trouver) |
| 7 | Deux programmes ouverts ensemble, chacun avec sa mémoire, en trois parties | Partie 1 : M66, réussie sur la console ; partie 2 : M67 et M68, réussie sur la console ; partie 3 : M69, réussie sur la console |

## Étape 1 : l'essai (M55)

Page « Processeur », touche START, puis X. Depuis M70, il est aussi fait
une fois au démarrage (étape 2, plus bas).

1. Le noyau lit trois registres du processeur (HID6, LPCR, MSR) et les
   écrit dans le journal. S'ils ne sont pas réglés comme attendu, **rien
   n'est tenté**.
2. Une petite routine lit quelques mots à six endroits de la mémoire
   (le code du noyau, la zone des programmes, l'image cachée, l'image
   affichée) et écrit puis relit un motif sur quatre pages. Elle rend une
   somme. Elle tourne une première fois **sans traduction**.
3. Le noyau règle le processeur comme le fait libxenon, allume la
   traduction, refait tourner la même routine, éteint la traduction, et
   **remet tout comme avant**.
4. Les deux sommes doivent être égales : chaque adresse a mené au même
   endroit. Le noyau compte les traductions qu'il a dû charger ; il en
   faut au moins une pour le code et une pour les données, sinon la
   traduction n'était pas vraiment allumée.

La table de l'essai ne décrit que les 512 Mo de mémoire, là où ils sont.
Aucun appareil n'y figure : l'essai n'en touche aucun.

```text
1. ESSAI DE LA TRADUCTION D'ADRESSES : REUSSI
SOMME SANS TRADUCTION ........, AVEC ........ : LA MEME
TRADUCTIONS CHARGEES : .. POUR LE CODE, .. POUR LES DONNEES
PROCESSEUR REMIS COMME AVANT : OUI
```

### Ce que l'essai écrit dans le processeur

Uniquement ce que le démarrage de libxenon écrit aussi, et tout est remis
à sa valeur d'avant :

| Registre | Ce qui change | Remis |
| --- | --- | --- |
| HID6 | la taille des grandes pages (64 Ko pour les deux sortes) | oui |
| LPIDR | mis à zéro | oui |
| LPCR | « traductions chargées par le logiciel » | oui |
| les seize entrées de segments | une par tranche de 256 Mo | vidées |
| les traductions retenues | toutes oubliées, avant et après | — |
| l'état de la machine (MSR) | traduction du code et des données | oui |

Le fil 0 seulement, minuterie masquée. HID1 n'est pas touché.

### Si ça se passe mal

- Une adresse hors de la table, ou toute autre faute : l'écran rouge
  d'erreur, comme pour n'importe quelle faute.
- Des traductions qui ne tiendraient pas (le processeur les redemande
  sans fin) : au bout d'un million, l'écran rouge plutôt qu'une console
  figée.
- Écran figé malgré tout : éteindre au bouton. Rien n'est gardé : au
  démarrage suivant le processeur est comme d'habitude, puisque l'essai
  ne se lance que par un bouton.

## Étape 2 : la traduction allumée pour de bon (M56)

Demandée par l'utilisateur le 1er décembre 2026 avec l'étape 3 (« tu peut
etap2 et 3 ? »). L'étape 3 est construite sur celle-ci : elle sera écrite
après l'essai de l'étape 2 sur la console.

Même page, même touche X : une fois l'essai de l'étape 1 réussi, X
**allume** la traduction pour le fil 0, et un nouvel appui l'**éteint**.
Jusqu'à M69, toujours par un bouton, jamais au démarrage : la console
démarrait sans traduction. Depuis M70, elle s'allume aussi seule, une fois
par démarrage (ci-dessous).

### Au démarrage, sans bouton (M70)

Choisi par l'utilisateur le 1er décembre 2026 (ligne 4 du tableau du
processeur, « La traduction d'adresses du noyau s'allumerait toute seule,
sans bouton »), écrit le 2 décembre 2026 (« Oui, écris-les »), après la
réussite de M65 sur la console.

Une fois par démarrage, le noyau fait lui-même ce que font les deux appuis
sur X (`vm_boot`) : l'essai de l'étape 1, puis l'étape 2 **seulement si
l'essai a réussi**. Les registres écrits et leurs valeurs sont exactement
ceux des boutons, ceux de libxenon : rien de nouveau.

- **Quand** : depuis le menu principal, une fois la minuterie allumée et
  la clé rapide et le wifi passés, au plus tôt huit secondes après
  l'allumage. Le menu se fige alors une seconde environ.
- **Rien n'est fait** si un programme est ouvert à ce moment-là, si le
  fil 0 est réglé pour dormir, ou si la traduction est déjà allumée. Le
  journal le dit ; les boutons restent là.
- **Si l'essai échoue**, ou si la puce graphique ne se relit pas pareil,
  la traduction reste éteinte, et le journal dit pourquoi.
- **Le fil 0 ne peut pas dormir** (niveau 2) tant qu'il traduit, comme
  avant : ce sommeil est éteint par défaut. La page Protection éteint
  toujours la traduction (X), et la rallume.

Le journal montre, dans l'ordre : « PROTECTION : AU DEMARRAGE, ESSAI PUIS
TRADUCTION POUR LE FIL 0 », les lignes de l'étape 1, puis « PROTECTION :
ETAPE 2, TRADUCTION ALLUMEE POUR LE FIL 0 » et la ligne qui finit par
« : ALLUMEE ».


### Ce qui change quand elle reste allumée

- **Tout le noyau du fil 0 tourne avec la traduction** : menus, USB,
  réseau, écran, son. Les autres fils continuent sans ; comme la table
  place la mémoire là où elle est, tous voient la même chose.
- **Les appareils** sont ajoutés à la table, avec les mots mêmes de la
  table de libxenon : les registres du processeur (segment 2), les
  réglages du bus (segment D) et les appareils du bus (segment E). La
  mémoire flash, que libxenon y met aussi, n'y est pas : le noyau n'y
  touche jamais.
- **L'accès aux appareils** (`arch/powerpc/mmio.S`) : sans traduction, le
  noyau passe un instant en mode 64 bits pour former l'adresse de
  l'appareil ; avec, il fait comme libxenon, une simple adresse de 32
  bits. Chaque accès regarde dans quel mode il se trouve.
- **La minuterie** continue : une interruption fait sortir le processeur
  de la traduction le temps de la traiter, puis il y revient.

### Garde-fous

- L'essai de l'étape 1 doit avoir réussi depuis le démarrage.
- Juste après l'allumage, le noyau relit la puce graphique et compare
  avec ce qu'elle disait juste avant. Si la réponse diffère, les appareils
  ne sont pas là où la table le dit : la traduction est **éteinte
  aussitôt**.
- Le noyau compte les traductions chargées à chaque tour de sa boucle.
  Plus de quatre millions dans un seul tour, ce sont des traductions qui
  ne tiennent pas : écran rouge plutôt que console figée.
- Le fil 0 ne peut pas s'endormir (niveau de sommeil 2) tant que la
  traduction est allumée, et inversement : le réveil d'un fil n'a pas été
  essayé avec la traduction.
- Une adresse hors de la table donne l'écran rouge, avec l'adresse.

```text
2. TRADUCTION ALLUMEE POUR DE BON (FIL 0) : OUI
DEPUIS .. S, TRADUCTIONS CHARGEES : .... CODE, .... DONNEES
SOIT ... PAR SECONDE. ETAT DE LA MACHINE (MSR) : ........
```

Le nombre de traductions par seconde dira ce que la traduction coûte :
libxenon ne retient qu'une partie de l'adresse dans ce qu'il charge, et
le processeur peut redemander souvent.

### Ce qui n'est pas encore protégé

Rien. La traduction allumée ne protège pas à elle seule : la table donne
tous les droits sur toute la mémoire, et les programmes de la clé ont
toujours tous les droits. C'est l'étape 3 qui s'en sert.

## Étape 3 : les programmes sans droits (M57)

Demandée par l'utilisateur le 1er décembre 2026, après la réussite de
l'étape 2 sur la console.

### Ce qu'est un programme sans droits

Un programme « protégé » (il écrit `#define XO_APP_PROTECTED 1` avant
d'inclure `xo_app.h`) tourne dans l'état du processeur réservé aux
programmes ordinaires, que le processeur appelle « état problème » :

- il ne peut toucher ni à l'état de la machine, ni aux segments, ni aux
  traductions : ces instructions lui sont refusées par le processeur ;
- il ne voit que **ses 4 Mo** de mémoire. Le noyau, les appareils, le
  reste de la mémoire n'existent pas pour lui, ni en lecture ni en
  écriture ;
- pour tout le reste il **demande au noyau**, par l'instruction « appel
  système » du processeur.

Un programme ordinaire (BONJOUR, COMETE, CUBE3D) garde tous ses droits et
tourne comme avant : rien n'est à reconstruire. La protection ne vaut donc
que pour les programmes qui la demandent.

### Comment c'est fait

- **Les pages par programme viennent de libxenon.** Sa table ordinaire
  découpe les adresses en seize tranches de 256 Mo, ce qui est trop gros
  pour séparer un programme du noyau. libxenon a aussi des « pages
  utilisateur » de 64 Ko, chacune avec sa place en mémoire et ses droits
  (lecture et écriture, ou lecture seule). Ces lignes sont reprises
  telles quelles, comme les autres (277 lignes de libxenon en tout).
- **Chaque fil a sa table.** Celle du fil qui fait tourner un programme
  protégé ne contient que des pages utilisateur : aucune mémoire du
  noyau, aucun appareil. libxenon place ces pages entre 0x30000000 et
  0x7fffffff ; le noyau n'en donne que la première tranche.
- **Le programme est lié 0x30000000 plus haut** (`apps/app_user.ld`) :
  c'est là que la traduction lui montre ses 4 Mo, qui sont en mémoire au
  même endroit que pour tout programme.
- **Un écart avec libxenon** : libxenon n'exécute pas de code dans ses
  pages utilisateur, et ses lignes pour une instruction manquée ne les
  connaissent pas. Le noyau regarde donc d'abord, avec ses propres lignes,
  si l'adresse est dans une tranche de pages utilisateur, puis passe la
  main aux lignes de libxenon.
- **Sur un autre cœur que le noyau.** Les deux fils d'un cœur partagent
  ce que le processeur retient des traductions. Un programme protégé ne
  tourne donc jamais sur le cœur du fil 0 : seulement sur les fils 2 à 5.
  S'il n'y en a aucun de libre, il n'est pas lancé.

### Les demandes au noyau

Le programme met un numéro et jusqu'à six valeurs dans des registres et
exécute « appel système ». Le fil revient alors dans le noyau, avec tous
les droits et sans traduction (`arch/powerpc/vm_entry.S`), qui :

1. refuse tout appel qui ne vient pas d'un programme sans droits (c'est
   alors une faute comme une autre) ;
2. **vérifie chaque adresse donnée** : elle doit être, avec ce qui la
   suit, dans les 4 Mo du programme ; un texte doit se terminer avant la
   fin de ces 4 Mo. Une demande qui ne passe pas ne fait rien et répond
   0 ;
3. transmet la demande au fil 0, comme pour tout programme ;
4. rend la réponse, en effaçant des registres tout ce qui vient du noyau.

Pour l'écriture du programme, rien ne change : il reçoit la même table de
services, faite de petites fonctions à lui qui envoient les demandes.

**Première version** : texte, manette et temps. Les autres services
(fichiers, dessin, son, images, sauvegarde, mémoire, 3D) répondent 0 et ne
font rien pour un programme protégé ; ils viendront ensuite.

### GARDE, le programme d'exemple

`apps/garde` : un programme protégé qui affiche du texte et lit la
manette, et qui tente sur demande ce qu'il ne doit pas pouvoir faire :

- **A** : écrire un mot dans la mémoire du noyau ;
- **X** : lire un mot de la mémoire du noyau ;
- **Y** : lire l'état de la machine, instruction réservée au noyau ;
- **B** : quitter.

Attendu pour A, X et Y à cette étape : **l'écran d'erreur du noyau**, et
jamais la ligne rouge « C'EST PASSE ». Le noyau n'est pas abîmé, mais la
console est à éteindre : c'est l'étape 4 qui arrêtera seulement le
programme fautif.

### Ce qui n'est pas protégé

- Un programme ordinaire a toujours tous les droits.
- Un programme protégé qui boucle sans rien demander ne peut pas être
  arrêté (comme tout programme).
- Le fil 0 lui-même : le noyau tourne avec tous les droits, c'est son
  rôle.

## Étape 4 : le programme fautif est arrêté (M58)

Quand une exception arrive, le noyau regarde d'abord d'où elle vient. Si
elle vient d'un programme sans droits, il note ce qui s'est passé, quitte
ce programme comme s'il s'était terminé, et revient aux fichiers avec
l'explication :

```text
PROGRAMME ARRETE PAR LE NOYAU : IL A FAIT UNE FAUTE.
IL A VOULU ECRIRE A L'ADRESSE 00100000,
QUI N'EST PAS DANS SA MEMOIRE.
INSTRUCTION FAUTIVE A L'ADRESSE ........
LE NOYAU N'A PAS ETE TOUCHE : LA CONSOLE CONTINUE.
```

- **Seules les fautes qu'un programme peut causer comptent** : mémoire
  (vecteurs 300 à 480), alignement, instruction, virgule (600 à 800). Une
  panne de la machine ou une interruption inattendue donne toujours
  l'écran rouge, comme une faute du noyau, y compris quand il traite une
  demande.
- **Les programmes ordinaires** ont tous les droits : leurs fautes
  donnent toujours l'écran rouge.
- **Interruptions** : le processeur les permet toujours dans l'état sans
  droits (`rfid` met ce bit en même temps). Le programme n'est donc lancé
  que si la minuterie du noyau est active, pour que l'interruption trouve
  son traitement. Celles des appareils sont retenues sur son fil, par la
  même écriture que pour un fil qui s'endort. Le côté du noyau garde les
  interruptions masquées.

M58 laissait deux manques, traités à l'étape 5 : un programme qui boucle
sans rien demander, et les registres de calcul.

## Étape 5 : les quatre manques (M59)

Demandée par l'utilisateur le 1er décembre 2026, qui a repris les quatre
points de la liste des manques.

### 1. Tous les services

Toutes les demandes passent par `kernel/user.c`, un fichier à part pour
être essayé tel quel sur PC. Pour chaque adresse reçue, il vérifie que
toutes ses pages ont été données au programme, qu'elles se suivent aussi
en mémoire et que l'adresse est bien alignée. Les tailles sont bornées
**avant** toute multiplication. Si un seul point ne va pas, rien n'est
exécuté.

**Mémoire prêtée.** Un morceau du distributeur est montré au programme
0x21000000 plus haut, seulement tant qu'il le détient. Quand il le rend,
le noyau retire les pages, fait oublier au processeur ses traductions
(les lignes de libxenon), **puis seulement** rend la mémoire.

**Le secret du wifi.** Avec la lecture de fichiers, un programme aurait
pu lire `WIFI.SAV`, et un programme nommé `WIFI.XOA` l'aurait eu comme
sauvegarde. Les deux sont refusés, pour tous les programmes. Cela ne
retient pas un programme à tous les droits, qui peut tout lire lui-même.

**Les codes du noyau.** Un programme ne peut plus se terminer avec un code
réservé (« arrêté », « perdu »...) : il se ferait passer pour un autre cas.

### 2. La protection par défaut

BONJOUR, COMETE, CUBE3D et GARDE sont construits sans droits, et tout
nouveau programme aussi. Un programme à tous les droits (demandés, ou
construit avant M59) ne peut pas être protégé après coup : il est fait
pour d'autres adresses. Le noyau prévient et attend un nouvel appui sur A.
**S'il est accepté, il n'est pas protégé.**

La zone des programmes est aussi vidée avant chaque chargement : un
programme n'y trouve pas les restes du précédent.

### 3. Un programme bloqué

La minuterie du fil interrompt le programme cent fois par seconde. Quand
l'arrêt est demandé (bouton Guide, ou les quatre boutons), elle ne
revient pas au programme : le fil repasse au noyau, comme si le programme
s'était terminé. Seul un programme interrompu dans l'état sans droits est
arrêté ainsi, jamais le noyau pendant une demande. Une interruption
inattendue, impossible à masquer dans cet état, arrête aussi le programme.

Un programme **à tous les droits** qui boucle ne peut toujours pas être
arrêté. Un fil perdu garde sa mémoire tant qu'il n'est pas revenu.

### 4. Les registres de calcul

Les 32 registres à virgule, leur état et le registre de condition sont
mis à zéro avant le lancement. Les registres vectoriels, 128 sur ce
processeur, ne sont pas vidés mais rendus **inaccessibles** : le calcul
vectoriel est interdit au programme, et l'essayer est une faute
(exception F20). Les programmes sont déjà compilés sans ces instructions.

**Depuis V1.20.0 (M152)**, sur la décision de l'utilisateur (« Oui, VMX
permis »), un programme qui demande la version 13 des services
(`#define XO_APP_VECTOR 1`) a l'unité vectorielle, sur son fil et sur
ceux de ses tâches. Avant sa première instruction, `xo_user_call` vide
les 128 registres (les 32 d'AltiVec par `vxor`, les 96 que seul le Xenon
a par `vxor128`, écrits comme le correctif de binutils de libxenon les
écrit) et met VSCR en mode non-Java : rien d'un autre programme ni du
noyau n'y reste. Au retour de chaque demande, v0 à v7 sont vidés : les
copies du noyau (`vmx.S`) s'en servent. Les autres programmes restent
comme avant : `GARDE.XOA` (version 8) le vérifie toujours.

### Un défaut de M57 et M58 corrigé

Depuis que chaque fil a sa table (M57), celle du fil 0 n'était jamais
remplie. L'essai de l'étape 1 et l'allumage de l'étape 2 auraient donné
l'écran rouge. Ils n'ont pas été essayés avec M57 ni M58 : leur réussite
datait de M55 et M56 ; l'essai de M59 l'a confirmée de nouveau. Les programmes
sans droits n'étaient pas touchés, leur fil ayant sa propre table.

## Étape 6 : un programme sur plusieurs fils (M63)

Choisie par l'utilisateur le 1er décembre 2026. Un programme sans droits
peut demander jusqu'à trois **tâches** (`#define XO_APP_TASKS 3`) : des
fonctions à lui, qui tournent en même temps que lui sur d'autres fils
(voir [PROGRAMMES.md](PROGRAMMES.md), version 9). Les fils utilisés sont
ceux des cœurs 1 et 2 ; l'autre cœur que celui du programme sert en
premier. Le noyau en donne moins, ou aucun, s'ils ne sont pas libres.

Une tâche n'a **aucun droit** : elle voit la mémoire du programme, rien
d'autre. Elle a sa propre pile de 64 Ko, précédée d'une page vide (une
pile dépassée est une faute). Elle n'a droit à aucun service : elle peut
seulement demander au noyau son travail, puis finir. Une faute dans une
tâche arrête **tout le programme**, et le noyau dit sur quel fil. Les
tâches encore en route quand le programme finit doivent être arrêtées par
la minuterie de leur fil.

> **Défaut connu (M63, 1er décembre 2026).** Sur la console, une tâche
> sans fin n'a **pas** été arrêtée (essai LB de TACHES). Le noyau a
> continué, mais aucun autre programme ne pouvait être lancé avant
> l'extinction, d'après le message affiché. M64 a permis de trouver la
> cause très probable : le noyau se trompe, une fois sur deux, en comptant
> les trois secondes d'attente, et abandonne tout de suite. L'arrêt par la
> minuterie fonctionne pour GARDE ; il reste à le vérifier pour une tâche.
> M65 corrige ce compte ; **à essayer** ; voir [VALIDATION.md](VALIDATION.md).

Qui a le droit de faire quoi, et quand, est dans `kernel/team.c`, que les
essais PC exécutent. Trois dangers propres à cette étape :

1. **Changer ce que le noyau vient de contrôler.** Jusqu'ici, rien ne
   changeait dans la mémoire du programme pendant une demande, puisqu'il
   attendait. Une tâche pourrait changer un nom de fichier entre le
   contrôle et la lecture, et atteindre ainsi `WIFI.SAV`. Donc, **tant
   qu'une tâche tourne**, le programme n'a droit qu'à `pad`, `sleep_ms`,
   `uptime_ms` et aux fonctions des tâches. Les autres services ne font
   rien et répondent 0. Le noyau écrit l'état de la manette dans la
   mémoire du programme, sans jamais l'y relire.
   **V1.23.0** (« Oui, sans les noms », le 7 décembre 2026, pour Cinéma qui
   décode sur ses tâches) : s'y ajoute ce qui ne prend que des données,
   jamais un nom ni une structure que le noyau lirait deux fois, et ne
   change aucune page : le son à jouer et ce qui en reste, l'image à
   montrer et les objets 3D à dessiner (des nombres), un morceau du
   document copié dans la mémoire du programme, les ordres du panneau, le
   texte de la console (seulement montré et envoyé au journal). Une tâche
   peut tout au plus abîmer ce que son propre programme envoie. Un nom
   (un fichier, une sauvegarde, un site) attend toujours la fin des tâches.
   **V1.23.4** : le texte de la console était pourtant relu jusqu'à son
   zéro après le contrôle, ce qu'une tâche pouvait ôter entre-temps (trouvé
   à la relecture du 7 décembre 2026). Le contrôle rend maintenant la
   longueur, et rien n'est lu au-delà.
2. **Se souvenir d'une mémoire rendue.** Chaque cœur garde les
   traductions qu'il a utilisées. `memory_give` n'est pas servi tant
   qu'une tâche tourne, et chaque tâche commence par faire **oublier** à
   son cœur ce qu'il avait retenu.
3. **Remettre les réglages trop tôt.** Les deux fils d'un cœur partagent
   une partie de ces réglages (LPCR et HID6, **vu sur la console** avec
   M64), et l'un ne doit pas les remettre pendant que l'autre traduit. Les fils des tâches sont donc préparés
   **un par un, avant la première instruction du programme**, et le fil du
   programme en dernier. Rien n'est remis avant l'arrêt de **toutes** les
   tâches ; la remise se fait ensuite dans l'ordre inverse. Au démarrage
   de libxenon, les six fils (donc les deux de chaque cœur) traduisent
   avec ces mêmes réglages.

Si une tâche ne s'arrête pas, les réglages ne sont pas remis et la
mémoire du programme n'est pas rendue (depuis M66, afficher une image ne
la rend plus non plus). Aucun autre programme ne peut être
lancé tant qu'elle n'a pas rendu la main.

`TACHES.XOA` (`apps/taches`) mesure le même calcul sur un à quatre fils
et tente ce qui doit être refusé. Sur la console, le 1er décembre 2026 :

| Fils | Temps | Gain |
| --- | --- | --- |
| 1 | 998 ms | |
| 2 (deux cœurs) | 500 ms | 1,99 |
| 3 | 401 ms | 2,48 |
| 4 (deux fils sur chacun des deux cœurs) | 301 ms | 3,31 |

## Étape 7 : deux programmes ouverts ensemble (M66 à M69)

Choisie par l'utilisateur le 1er décembre 2026. Au plus **deux**
programmes, en trois parties :

| Partie | Quoi | État |
| --- | --- | --- |
| 1 | Chaque programme a sa mémoire, ses demandes, ses tâches et son signal d'arrêt ; rien ne change à l'écran | M66, PC seulement |
| 2 | Garder un programme ouvert avec le bouton guide, en lancer un deuxième, passer de l'un à l'autre. Seul celui de devant a l'écran, la manette et le son ; l'autre attend dès qu'il demande quelque chose | M67 et M68 ; réussie sur la console le 2 décembre 2026 |
| 3 | Celui de derrière peut utiliser les services qui ne touchent ni l'écran, ni la manette, ni le son | M69, réussie sur la console le 2 décembre 2026 |

En M66, un seul programme était ouvert à la fois. M67 permet d'en garder
un en attente et d'en lancer un autre ([LANCEUR.md](LANCEUR.md)).

### Chacun sa table

Les deux programmes sont construits pour les mêmes adresses. Ce qui change,
c'est la mémoire qu'ils y trouvent : chacun a sa propre table de pages
(`xo_vm_user_pages`), et chaque fil sait pour quel programme il travaille
(`xo_vm_program`). Quand une traduction manque, les lignes de libxenon
cherchent dans la table de **ce** programme : c'est la seule ligne qui
change. Elle ne garde qu'un bit du numéro : une valeur abîmée ne peut pas
faire lire plus loin que les deux tables.

Le premier programme reste à `00400000`, le second est chargé à `01A00000`
([MEMOIRE.md](MEMOIRE.md)). Un programme à tous les droits ne marche qu'à
la première place, et devra être seul.

### Les dangers propres à cette étape

1. **Les traductions retenues.** Un cœur les garde pour ses deux fils, et
   rien n'y dit de quel programme elles viennent. Deux programmes sur le
   même cœur pourraient donc **atteindre la mémoire l'un de l'autre**. Un
   fil est réservé à un programme (`xo_team_claim`) avant de recevoir sa
   table. Il est refusé si l'autre fil de son cœur travaille pour un autre
   programme. Le cœur du noyau (fils 0 et 1) n'est jamais donné. Un fil
   n'est libéré qu'à la fin complète de son programme.
2. **La même mémoire donnée deux fois.** `xo_vm_user_map` refuse toute page
   présente dans la table de l'autre programme, même si le distributeur se
   trompait.
3. **Qui demande ?** Le programme est trouvé d'après le fil qui demande, et
   non d'après ce qu'il dit. Un fil qui ne lui est pas réservé n'obtient
   rien. La mémoire est prise et rendue au nom du programme servi.
4. **Les vecteurs.** Ils servent aux deux programmes. Ils ne sont posés que
   si aucun programme n'est ouvert, et remis après le dernier. La page
   « Protection » n'y touche pas tant qu'un programme est ouvert, même
   bloqué.
5. **Un programme bloqué** garde ses fils, sa mémoire et les vecteurs. Son
   cœur reste fermé à l'autre programme.

### Partie 2 : l'un devant, l'autre derrière (M67)

- **Un seul est servi.** Le fil 0 ne répond qu'au programme devant
  (`front`, `attend_program`). Celui de derrière n'a aucune réponse : il
  attend à sa prochaine demande, sans rien voir ni rien toucher. (Depuis
  M69, il est encore servi pour ce qui ne touche ni l'écran, ni la manette,
  ni le son : partie 3 ci-dessous.)
- **L'écran de l'un n'est jamais montré à l'autre.** Quand un programme
  passe derrière, son texte et, s'il dessinait, son image vont dans un
  morceau de mémoire du distributeur, au nom du noyau. Ils reviennent
  entiers quand il revient devant, et le morceau est rendu. Son son est
  coupé.
- **Ce qui ne peut pas attendre** : un programme à tous les droits (il
  tourne seul, et n'est pas lancé à côté d'un autre) et un programme dont
  la puce dessine la 3D.
- **Ses fichiers** : seulement là où il a été lancé. Le numéro de son
  dossier ne veut rien dire sur un autre support ni sur une autre clé.
- **L'arrêter depuis le menu** : il est prévenu avant que le noyau ne
  regarde ce qu'il demandait. Sinon, le noyau aurait pu dessiner pour lui
  par-dessus le menu.
- **Un programme bloqué** garde sa place jusqu'à ce que ses fils
  reviennent. L'autre place reste utilisable ; avec un programme à tous
  les droits bloqué, plus rien ne se lance.

### Partie 3 : celui de derrière travaille encore (M69)

Demandée par l'utilisateur le 2 décembre 2026 (« partie 3 et ligne 4 »,
puis « Oui, écris-les »).

- **Ce qui lui est encore répondu** : l'heure, une attente (`sleep_ms`),
  la lecture de ses fichiers, sa sauvegarde, et la mémoire qu'il prend ou
  rend (`serve_behind`). Ses tâches tournaient déjà sur ses propres fils.
  V1.23.0 : s'il dessinait avec la 3D de la puce, il la lâche d'abord, comme
  son `g3d_end` (ses demandes 3D répondent alors « finie »).
- **Ce qui attend son retour devant** : le texte, le dessin, la manette,
  le son, la 3D, et le chargement d'une image (son décodage occupe le
  fil 0 et des zones de mémoire à lui seul).
- **Une réponse par tour du fil 0, au plus.** Celui de devant reste servi
  d'abord, jusqu'à 256 demandes par tour comme avant.
- **Il est servi pour lui-même** : le noyau note son nom (`serving`) le
  temps de sa demande, puis remet celui d'avant. Sa mémoire, ses fichiers
  et sa sauvegarde sont donc les siens, jamais ceux de l'autre.
- **Son attente ne bloque pas le fil 0** : le noyau note quand elle a
  commencé et lui répond quand son temps est venu, jamais avant. S'il
  revient devant avant, une attente commencée derrière s'arrête là, au
  lieu de recommencer depuis le début.
- **L'arrêter depuis le menu** : comme en M67, il est prévenu avant tout ;
  il n'est alors plus servi (`xo_smp_asked` ne montre plus sa demande).

Le programme d'exemple `apps/chrono` le montre : soixante secondes de
travail sans écran ni manette, qui continuent pendant qu'il attend.

**L'exception du lecteur (V1.17.0**, l'utilisateur : « laisser le lecteur
au second plan tout en gardant la lecture active ») : le programme qui
tient le document ([LECTEUR.md](LECTEUR.md)) reçoit en plus, derrière le
menu, une réponse pour son son (`sound_pcm`, `sound_waiting`), son
document (`doc_name`, `doc_read`, `doc_next`) et ses ordres (`orders`),
jusqu'à huit demandes par tour au lieu d'une (`media_behind_may`,
`serve_aside` dans `kernel/main.c`). Sa manette lui répond, mais vide ; son
dessin est pris et laissé de côté, sans toucher à l'image. Son son est
refusé (rien n'est pris) tant qu'un autre programme est devant. Le même
service lui est rendu pendant que le panneau du bouton GUIDE est ouvert et
pendant qu'une image est montrée (`serve_media`). Aucun autre programme
n'y a droit : la liste de `behind_may` ne change pas.

### Ce qui reste

- Un programme à tous les droits n'est pas protégé, même confirmé.
- La protection n'est pas une garantie absolue : elle n'a été relue que
  par son auteur et essayée avec quelques tentatives choisies.
- Un programme sans droits peut encore gêner (son, image, longues
  demandes), sans pouvoir atteindre le reste.

## Ce que les essais sur PC couvrent, et ce qu'ils ne couvrent pas

M67 ajoute `tests/test_kept.py` : les fonctions de `main.c` qui font
passer un programme devant ou derrière sont exécutées contre un modèle du
reste ([VALIDATION.md](VALIDATION.md)). M66 joue les essais des pages,
des demandes et des tâches pour chacun des
deux programmes, et réécrit `tests/test_team_threads.py` : deux programmes
ensemble, avec de vrais fils, les vraies tables et des traductions
partagées par les deux fils d'un cœur. Le 2 décembre 2026, **cinquante
défauts volontaires** ont été essayés un par un et tous vus
([VALIDATION.md](VALIDATION.md)). Cela ne dit toujours rien du vrai
processeur. Les paragraphes suivants décrivent les versions précédentes.

M64 ajoute `tests/test_measures.py` (compteurs, textes, page des copies)
et complète `tests/test_team_threads.py`. Cette simulation **suppose
toujours que la minuterie marche** : elle vérifie seulement que les
mesures distinguent une tâche qui tourne encore d'un fil qui ne rend pas
la main.

M63 ajoute `tests/test_team.py` (les règles de `kernel/team.c` et la forme
de `main.c`) et `tests/test_team_threads.py`. Ce dernier prend dans
`kernel/main.c` les fonctions des tâches, telles quelles, et les exécute
avec **de vrais fils** de Windows. Le processeur est simulé de la façon la
plus défavorable : réglages et traductions partagés entre les deux fils
d'un cœur. Le 1er décembre 2026, sept protections ont été retirées une à
une, à la main : à chaque fois, l'essai a vu une règle enfreinte. Cela ne
dit rien du vrai processeur, ni de l'ordre dans lequel ses fils voient les
écritures des autres (un PC est plus strict).

M59 ajoute `tests/test_user.py`, vingt-cinq essais. Dix-sept font tourner
les contrôles eux-mêmes : chaque demande, chacune de ses adresses
remplacée tour à tour par dix mauvaises valeurs, les tailles qui
débordent, les textes sans fin, la mémoire prêtée puis rendue, les noms.
Huit ne regardent que la forme du code qui ne tourne que sur la console
(minuterie, registres, oubli des traductions, table du fil 0).

M58 ajoute deux essais sur la forme du code : tri des exceptions, et
interruptions traitées avant le lancement. Depuis M57 :

Vingt-neuf essais (`tests/test_vm.py`) depuis M57 : s'y ajoutent les
pages utilisateur (144 cas calculés par le texte de libxenon, comparés au
calcul en C), la table d'un fil sans droits (rien d'autre que ces pages),
le contrôle des adresses et des textes donnés par un programme, et la
forme du code d'entrée et de sortie (état problème, registres vidés,
refus d'un appel qui ne vient pas d'un programme sans droits). Cinq
essais de plus dans `tests/test_app.py` : le chargeur accepte un programme
lié plus haut et lui applique les mêmes contrôles, et GARDE compilé pour
le PC affiche ce qu'il doit.
Ce que cela ne prouve pas : l'état problème, l'appel système et les pages
de 64 Ko ne tournent que sur la console. Sur PC, GARDE ne tente rien
contre le noyau : cela n'a de sens que sur le processeur.

Seize essais (`tests/test_vm.py`) depuis M56 : la table (les mots des
appareils sont ceux de libxenon), 216 cas de calcul, la remise en état
registre par registre, la limite de traductions, et la forme de l'accès
aux appareils sous traduction. Le détail de la méthode :

Douze essais à l'origine (`tests/test_vm.py`). Le script contient un petit interprète
des instructions utilisées par les lignes de rechargement de libxenon ; il
fait passer **le texte de libxenon** dedans pour 160 cas (adresses,
valeurs proposées par le processeur) et garde les résultats
(`tests/vm_golden.json`). `kernel/vm.c` énonce le même calcul en C et doit
donner les mêmes trois valeurs pour chaque cas. S'y ajoutent : l'empreinte
du texte repris, la comparaison ligne à ligne de ce qui est donné à
l'assembleur avec ce que libxenon a écrit, la liste des registres nommés,
le contrôle que chaque registre gardé au début est bien remis à la fin,
et la routine de l'essai elle-même.

Ce que cela ne prouve pas : **rien sur le processeur**. Le fichier en
assembleur n'est pas exécuté sur PC, et la traduction non plus. L'interprète
est le mien : s'il se trompe sur une instruction, le calcul en C se trompe
avec lui, mais pas le texte de libxenon, qui est celui que le processeur
exécutera. C'est l'essai sur la console qui tranche.
