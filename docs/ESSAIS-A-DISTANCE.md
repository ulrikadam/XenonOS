# Essais joués à distance (`scripts/essai.py`)

Demandé par l'utilisateur le 2 décembre 2026 (« tu pourrais pas écrire un
programme ou des scripts pour que tu puisses lancer tes tests à
distance ? », puis « Script d'essais »). Un outil du PC : **le noyau ne
change pas**.

## Ce qu'il fait

Il joue un essai écrit à l'avance dans un petit fichier
(`scripts/essais/*.json`) : appuis sur la manette, lecture de l'écran,
attente de lignes dans le journal. À chaque étape, il vérifie que la
console fait et montre ce qui est attendu ; à la première surprise, il
s'arrête et n'appuie plus sur rien. Il écrit un compte rendu.

```text
python scripts/essai.py scripts/essais/sante.json --noyau M77
python scripts/essai.py scripts/essais/sante.json --verifier
python scripts/essai.py FICHIER --journal JOURNAL.txt --rapport RAPPORT.txt
```

- `--noyau` : il refuse de commencer si l'écran ne montre pas ce noyau.
- `--verifier` : il vérifie seulement le fichier ; rien n'est envoyé.
- `--journal` : il garde le journal reçu pendant l'essai.

Il écoute lui-même le journal : l'écoute habituelle doit être arrêtée
avant (un seul écouteur à la fois).

## Ses règles, qu'aucun fichier d'essai ne peut changer

- **Deux commandes seulement** quittent le PC, celles qui existaient déjà :
  l'appui d'une touche (« MANETTE ») et la lecture du texte de l'écran
  (« TEXTE »). Rien d'autre, aucun réglage, aucune écriture.
- **Une touche à la fois**, parmi la croix, START, BACK, LB, RB, A, B, X
  et Y. **Jamais GUIDE**, jamais deux touches ensemble.
- **Avant chaque appui, il relit l'écran** et vérifie que c'est bien celui
  que l'essai attend. Si quelqu'un a bougé la manette entre-temps, il le
  voit et s'arrête.
- **Jamais A** sur « ESSAI DE L'ECRAN D'ERREUR », « ETEINDRE LA CONSOLE »,
  « OUBLIER LES RESEAUX WIFI », « ESSAI DE LA MANETTE » (on n'en sort
  qu'avec deux touches ensemble) ni sur un programme de la clé (`.XOA`).
- Sur les écrans de confirmation des trois premiers, **seul B**.
- **Ni X, ni Y, ni START** sur les pages des fichiers du disque dur, de la
  clé USB et du disque (elles proposent d'écrire sur le disque dur, M88 à
  M92 ; START d'effacer ou de déplacer, M97 ; X de mesurer le disque et,
  depuis M99, d'en demander la vitesse la plus haute), ni Y sur « CD AUDIO »
  (depuis M105 il copie une piste sur le disque dur), et **seul B** sur
  les écrans « ECRIRE SUR LE DISQUE DUR » : écrire, et régler le lecteur,
  sont pour l'utilisateur.
- **Le verrou des commandes du PC doit être ouvert** (M108) : fermé à chaque
  démarrage, l'utilisateur l'ouvre à la manette (page « RESEAU », BACK)
  avant de dire « prends la main » ; fermé, la console ne répond qu'à PING
  et l'essai s'arrête dès la première lecture de l'écran.
- **Ni Y, ni A, ni START, ni BACK** sur la page « RESEAU » (BACK fermerait le
  verrou sous l'essai, M108 ; Y redemande les
  adresses, M101 ; A cherche un nom et, depuis M104, lit une page hors de
  la maison ; START ouvre Internet, M103), et **seul B** sur « OUVRIR
  INTERNET ? ». De toute façon
  le noyau refuse d'ouvrir Internet sur un appui venu du PC.
- **Jamais A** sur « FOND ANIME », « ANIMATIONS DES PAGES » (M124),
  « COULEUR DE L'INTERFACE » ni « VEILLE » (V1.0.0) : chaque appui réécrit
  `REGLAGES.SAV` sur la clé, c'est à l'utilisateur ; ni sur un programme de
  la section Programmes (« LANCER … »). Depuis V1.0.0, l'Atelier est en
  septième place des Réglages et Multimédia a cinq cartes : le chemin vers
  « INFORMATIONS ET ESSAIS » passe par plus d'appuis sur BAS.
- **Rien du tout quand un programme est devant** (TACHES : ses touches Y,
  X et START sont pour l'utilisateur seulement).
- Il ne part **que du menu principal**, et seulement du noyau annoncé.
  Depuis M124, le menu principal a sept sections (LB et RB pour passer de
  l'une à l'autre) : l'outil reconnaît le menu à son aide « LB RB :
  SECTIONS », et pour « choisir » une entrée il parcourt la section
  (BAS), puis passe à la suivante (RB), sept au plus. Les essais des pages
  d'information sont rangés dans l'**Atelier** (Réglages › Atelier) : un
  essai y va avec `choisir ATELIER` puis `choisir INFORMATIONS ET ESSAIS`,
  et en revient par B, B.
  Juste après le démarrage, les messages écrits sous le menu le font
  remonter et cachent son titre : quand l'aide propre au menu principal
  est à l'écran, il appuie sur BAS puis HAUT pour le redessiner (le
  curseur revient où il était), puis vérifie de nouveau.
- Au plus 80 appuis et quinze minutes par essai.
- Les adresses du réseau et les adresses matérielles sont masquées dans
  ce qu'il affiche. Un écran privé n'est jamais lu (le noyau le refuse
  déjà).

L'agent ne le lance que lorsque l'utilisateur a dit « prends la main », et
pas pendant que l'utilisateur se sert de la manette. Ce qui demande un geste
(le bouton d'éjection, par exemple) est écrit comme une **consigne** : il
la dit, l'utilisateur la fait.

## Les essais écrits

| Fichier | Ce qu'il vérifie | Geste de l'utilisateur |
| --- | --- | --- |
| `sante.json` | Contrôle de santé après une nouvelle version : minuterie à 100, 100 signaux sur 100, noyau « INTACTS », retour au menu | aucun |
| `alimentation.json` | L'essai de M76 et M77 : le gestionnaire d'alimentation servi par interruption, ni coupure ni numéro inattendu | deux appuis sur éjection pendant les dix secondes |
| `continu.json` | L'interrupteur de M78 : en marche, vingt secondes, arrêté à la demande, des messages lus, aucun autre numéro | deux appuis sur éjection pendant les vingt secondes |
| `demarrage.json` | Après un démarrage avec M79 : le service en marche tout seul, sans appui sur Y, aucun arrêt ni numéro inattendu | aucun |
| `remettre.json` | Remet en marche avec Y le service arrêté « POUR UN ESSAI » : à jouer après `sante.json` (son essai des signaux l'arrête) | aucun |
| `pont.json` | L'essai de M80 : la ligne du disque dur reliée au fil 0 puis remise comme avant ; à suivre de `remettre.json` | aucun |
| `disque.json` | L'essai de M81 : le disque dur regardé (contrôle lu, une identification, la ligne vidée puis remise) ; à suivre de `remettre.json` | aucun |
| `disque-irq.json` | L'essai de M82 : le disque dur servi par interruption, neuf commandes, au moins une demande comptée, rien d'inattendu ; à suivre de `remettre.json` | aucun |
| `disque-continu-marche.json` | M84 : le disque dur relié au service en continu (LB) ; depuis M85, seulement après un arrêt (au démarrage, il est déjà relié : l'essai s'arrête sans appui) | ensuite, se servir du disque dur, puis le dire |
| `disque-continu-arret.json` | M84 : ce que le disque a compté, aucun autre numéro, puis l'interrupteur arrêté | aucun |
| `disque-demarrage.json` | M85, M86 : le disque dur relié au démarrage, ce qu'il a compté avant toute lecture ; rien n'est appuyé sur la page | ensuite, se servir du disque dur, puis le dire ; puis `disque-continu-arret.json` |

## Ce qui est vérifié sur PC

`tests/test_essai.py` (19 tests) fait jouer les deux essais à une fausse
console qui répond comme le menu du noyau, y compris le menu recouvert
au démarrage, et vérifie les règles une par une : A
refusé sur « ETEINDRE LA CONSOLE », curseur bougé par quelqu'un juste
avant un appui, écrans de confirmation, programme devant, mauvais noyau,
console qui ne répond plus, limite d'appuis, adresses masquées, fichiers
mal écrits refusés, et aucune autre commande que les deux permises.

Ce que la fausse console ne prouve pas : le comportement de la vraie.

## Sur la vraie console

Le 2 décembre 2026, avec M77, sur « prends la main » de l'utilisateur :

1. une **lecture de l'écran seule** : complète en 0,7 seconde ;
2. un premier **contrôle de santé**, juste après un redémarrage : l'outil
   a vu que le menu principal était recouvert par les messages du
   démarrage, s'est arrêté **sans rien appuyer**, et a montré l'écran ;
3. le cas a été ajouté (BAS puis HAUT, avec son test), et le **contrôle
   de santé a réussi en entier** : 12 appuis, minuterie à 100, 100
   signaux sur 100 de 0 à 1 µs, « NOYAU : 2018 KO DE LIBRES, INTACTS »,
   retour au menu, aucune coupure.

4. puis l'**essai du gestionnaire d'alimentation** (`alimentation.json`),
   l'utilisateur appuyant deux fois sur éjection à « EN COURS » :
   **réussi**, 7 appuis. Les mêmes nombres que son essai à la main une
   demi-heure plus tôt : 12 interruptions, 5 messages, 7 sans message,
   6 acquittées, état `10000000` avant et `0` après, horloge 1, aucune
   coupure. L'essai se refait donc à l'identique.

## Une faiblesse vue le 3 décembre 2026 (M82)

Pendant `remettre.json`, deux commandes ont été exécutées une seconde
fois : la console, occupée, avait encore des copies renvoyées par le PC,
arrivées après une commande plus récente, et le noyau ne retient que le
numéro de la dernière. Deux appuis de trop en ont résulté (la page
Mémoire et son essai de distribution, sans danger). L'outil s'est arrêté
à la surprise suivante, comme prévu. **Corrigé dans M83** : le noyau retient
les seize derniers numéros, et l'outil renvoie ses copies de plus en plus
tard. Vérifié sur la console le même jour : 70 commandes, 46 copies
refusées, aucune exécutée deux fois. Pas d'essai à distance sur un noyau
d'avant M83.

## Ce qui reste pour l'utilisateur

Démarrer la console (sans le câble, à brancher une fois XenonOS à l'écran),
copier un nouveau noyau sur la clé, et faire les gestes physiques. Un
chargeur par le réseau, qui éviterait de déplacer la clé, est une autre
décision, pas encore prise.
