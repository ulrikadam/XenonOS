# Essai du message sur la console

Ce noyau est expérimental : il compile et son dessin est testé sur PC.
Le 29 novembre 2026, l'utilisateur a confirmé le premier message sur sa
Trinity après lancement via XeLL. Les autres configurations restent à tester.

## Prérequis

- Pour la chaîne BadUpdate choisie : dashboard **2.0.17559.0**, confirmé sur
  la console après la mise à jour séparée (confirmée par l'utilisateur).
- XeLL doit pouvoir être lancé via BadUpdate/ABadAvatar et FreeMyXe.
  **La mise à jour seule ne lance pas XenonOS.** Le kit écran ne contient
  ni exploit ni fichier de mise à jour.
- Une clé FAT32 déjà prête, dont les fichiers ont été examinés. Aucun formatage
  automatique n'est fourni.
- Commencer par vérifier que XeLL seul affiche normalement son écran.
  Conserver la console déconnectée d'Internet pour ce parcours.

## Fichier à utiliser

Le kit `XenonOS-ecran-USB.zip` contient `xenon.elf`, ce guide, la notice
d'attribution et une liste SHA-256. Copier **uniquement `xenon.elf`** à la racine
de la clé utilisée avec XeLL, après avoir conservé une copie d'un éventuel ELF
déjà présent. Les dossiers nécessaires au lancement de BadUpdate/FreeMyXe
restent ceux de ta chaîne déjà préparée.

Ne pas confondre cet ELF avec une image de mise à jour : ne pas le renommer
`updflash.bin` ou `updxell.bin`. Aucun de ces fichiers de flash ni fichier
`$SystemUpdate` ne doit rester sur le support utilisé pour cet essai. Examiner
aussi les autres supports que XeLL peut parcourir et retirer les configurations
`kboot.conf`/`xell.conf` non maîtrisées : elles peuvent lancer un autre programme.

## Exécution

1. Insérer la clé puis lancer ta chaîne BadUpdate → FreeMyXe → XeLL.
2. XeLL doit trouver `xenon.elf` et annoncer le chargement de l'ELF.
3. Un fond bleu sombre apparaît avec du texte en haut à gauche, commençant
   par « XENONOS M3 », et le compteur « SECONDES » en bas à gauche.

Pour sortir de ce prototype, éteindre normalement la console avec son bouton
d'alimentation. Il faudra relancer l'exploit au prochain démarrage.

## Les trois secondes d'attente (M65)

> **Réussi le 2 décembre 2026**, essai mené à distance par l'agent :
> résultats dans [VALIDATION.md](VALIDATION.md).

Cet essai se fait **avec l'agent qui écoute le journal** : préviens-le
avant de lancer un programme. Seul `xenon.elf` change. Démarre sans le
câble réseau ; branche-le quand XenonOS est à l'écran.

Avant la correction, un arrêt réussissait déjà une fois sur deux : **un
seul succès ne prouve donc rien**.

1. Le lanceur doit afficher « M65 ».
2. Lance **TACHES** (le titre doit être « TACHES : UN PROGRAMME SUR
   PLUSIEURS FILS », et la deuxième ligne finir par « 3 »), puis **LB**.
   Attends deux secondes, bouton guide, « Arrêter le programme ». Attendu :
   « PROGRAMME INTERROMPU DEPUIS LA MANETTE », sans message de blocage.
   **Refais-le huit fois**, en relançant TACHES à chaque fois.
   Arrête-toi au premier blocage.
3. Lance **TACHES**, puis **RB**. Attendu : « PROGRAMME TERMINE, RESULTAT
   4321 ». Fais-le deux fois.
4. Lance **TACHES**, puis **A** : quatre « RESULTAT BON » et deux
   « OUI ». Quitte avec **B**.
5. Lance **COMETE**, ouvre le panneau avec le bouton guide et choisis
   « Arrêter le programme ». Refais-le quatre fois. Lance ensuite CUBE3D et
   quitte-le normalement.
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2068 KO DE LIBRES,
   INTACTS ».

Si « LE PROGRAMME NE REPOND PLUS » apparaît : prends une photo des
mesures, n'éteins pas tout de suite et préviens l'agent.

**Si la console ne démarre pas** : remets sur la clé le `xenon.elf` de M64,
gardé sur le PC (`XenonOS-m64-xenon.elf`). M65 ne change rien au
démarrage.

## Une mémoire pour chaque programme (M66)

> **Réussi le 2 décembre 2026**, essai mené à distance par l'agent (les
> trois fautes faites par l'utilisateur) : résultats dans
> [VALIDATION.md](VALIDATION.md). Le noyau est gardé sur le PC
> (`XenonOS-m66-xenon.elf`).

**Rien ne doit changer à l'écran** : on vérifie que les programmes marchent
comme avant avec la nouvelle recherche des pages. L'agent écoute le
journal : préviens-le d'abord. Démarre sans le câble réseau ; branche-le
quand XenonOS est à l'écran. Seul `xenon.elf` change.

1. Le lanceur doit afficher « M66 ».
2. Lance **BONJOUR**, **COMETE** puis **CUBE3D** et quitte chacun
   normalement.
3. Lance **TACHES**, puis **A** : quatre « RESULTAT BON », deux « OUI »,
   et des temps proches de ceux de M63 (environ 1000, 500, 400 et 300 ms).
   Quitte avec **B**.
4. Lance **TACHES** et appuie sur **Y** ; relance-le pour **X**, puis pour
   **START**. Chaque fois, le noyau doit dire que le programme a fait une
   faute, et revenir aux fichiers.
5. Lance **TACHES**, puis **LB**, attends deux secondes, bouton guide et
   « Arrêter le programme ». Refais-le quatre fois. Attendu : pas de
   message de blocage.
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2046 KO DE LIBRES,
   INTACTS » et une nouvelle zone « DEUXIEME PROGRAMME ».

**Si la console ne démarre pas, ou si un écran rouge apparaît** : prends
une photo, puis remets sur la clé le `xenon.elf` de M65, gardé sur le PC
(`XenonOS-m65-xenon.elf`).

## Effacer, déplacer, choisir le dossier d'une copie (M97)

> **Réussi le 4 décembre 2026, par l'utilisateur** : copie vers un
> dossier choisi, déplacement, effacement, tableau de bord intact
> (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur
> le PC (`XenonOS-m97-xenon.elf`) ; il contient aussi M95 et M96.

**L'utilisateur fait l'essai**, à la manette. Le câble branché une fois
XenonOS à l'écran.

1. **Copier dans un autre dossier** : sur la clé, un petit fichier (une
   image ou un texte). Y, puis **X : AUTRE DOSSIER** : la liste des
   dossiers de `XENONOS`, celui du genre marqué « (PREVU) ». En choisir un
   autre avec A ; l'écran montre le nouveau dossier ; **A : COPIER**.
   « COPIE FAITE. »
2. « Fichiers du disque dur », `XENONOS`, puis le dossier choisi : le
   fichier y est, il s'ouvre.
3. **Le déplacer** : le curseur dessus, **START**, « DEPLACER VERS... »,
   un autre dossier, A, puis **A : DEPLACER**. « FICHIER DEPLACE. » Le
   retrouver dans ce dossier ; il s'ouvre.
4. **L'effacer** : START, « EFFACER », A, puis **A : EFFACER**. « EFFACE
   DU DISQUE DUR. » Il n'est plus dans la liste.
5. Si tu veux : START sur un dossier qui contient quelque chose (refusé),
   et B à chaque étape (rien ne change).
6. **Attendre 30 secondes**, puis éteindre ; le **tableau de bord Xbox** :
   profil, sauvegardes et jeux.

**Si quelque chose ne va pas** : photo de l'écran ; le `xenon.elf` de M94.

## 113 extensions rangées par genre (M95)

> **Pas encore sur la clé.** Le noyau est gardé sur le PC
> (`XenonOS-m95-xenon.elf`).

Copier le même `.m4a` qu'avec M94 : il va maintenant dans `MUSIQUE` (celui
de M94 reste dans `XENONOS`, rien n'est remplacé).

## Une grappe par commande (M94)

> **Réussi le 4 décembre 2026, par l'utilisateur** : 467 Ko/s, 40 % plus
> vite qu'avec M93 (résultats dans [VALIDATION.md](VALIDATION.md)). Le
> noyau est gardé sur le PC (`XenonOS-m94-xenon.elf`).

**L'utilisateur fait l'essai**, à la manette.

1. Un fichier de quelques Mo, pas encore sur le disque dur (la clé à
   l'avant ou à l'arrière). Le câble branché une fois XenonOS à l'écran.
2. Le copier (Y, A) : « COPIE FAITE ». Le journal donne la vitesse
   (« DISQUE DUR : n KO/S ECRITS ... ») : 335 Ko/s avec M93.
3. L'ouvrir sur le disque dur (image, son ou texte) : il doit se lire.
4. **30 secondes**, puis éteindre ; le tableau de bord Xbox.

## Le wifi qui ne bloque plus, la copie mesurée (M93)

> **Réussi le 3 décembre 2026, par l'utilisateur**, la clé à l'avant : rien
> de lent, B marche, 335 Ko/s (résultats dans [VALIDATION.md](VALIDATION.md)).
> Le noyau est gardé sur le PC (`XenonOS-m93-xenon.elf`).

**L'utilisateur fait l'essai**, à la manette.

1. La clé **à l'avant**, comme pour démarrer. Un fichier de quelques
   dizaines de Mo, pas encore sur le disque dur.
2. Le copier (Y, A). Pendant et après : la navigation et la lecture
   doivent rester rapides, même si le wifi tombe (le journal dirait alors
   « WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE) »).
3. Si le câble réseau est branché une fois XenonOS à l'écran, le journal
   arrive aussi par lui : la ligne « DISQUE DUR : n KO/S ECRITS, ATTENTES
   ..., PAUSES ... » dit la vitesse et comment le disque a été attendu.
4. **30 secondes**, puis éteindre ; le tableau de bord Xbox.

## Copier un fichier de la clé USB sur le disque dur (M92)

> **Réussi le 3 décembre 2026, par l'utilisateur**, la clé à l'arrière :
> copies faites, B rend tout, profil intact, environ 310 Ko/s. Clé à
> l'avant : le wifi partagé tombe et tout ralentit jusqu'au redémarrage,
> à corriger (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau
> est gardé sur le PC (`XenonOS-m92-xenon.elf`).

**Cet essai aussi, c'est l'utilisateur qui le fait**, à la manette.

1. La copie du profil et des sauvegardes est sur l'autre clé. Mettre sur
   la clé XENONOS une petite image (JPG) et un fichier de quelques dizaines
   de Mo (une vidéo MP4, par exemple), à la racine, sans rien écraser.
2. « Fichiers de la clé USB », le curseur sur l'image : « Y : COPIER SUR
   LE DISQUE DUR ». Y, lire l'écran (nom, dossier IMAGES, taille), puis
   **A : COPIER**. L'écran dit « COPIE FAITE. ».
3. La vidéo : Y, A, la progression ; **B au milieu** : « COPIE ARRETEE :
   RIEN N'EST RESTE SUR LE DISQUE DUR. ». Puis la recopier jusqu'au bout,
   pour mesurer la durée (dans le journal).
4. « Fichiers du disque dur », `XENONOS/IMAGES` puis `XENONOS/VIDEOS` : les
   fichiers sont là ; ouvrir l'image avec A.
5. **Attendre 30 secondes**, puis éteindre ; le **tableau de bord Xbox** :
   profil, sauvegardes et jeux.

**Si quelque chose ne va pas** : photo de l'écran ; le `xenon.elf` de M90.

## Les quatre dossiers créés dans XENONOS (M90)

> **Réussi le 3 décembre 2026, par l'utilisateur** : quatre dossiers,
> 136 secteurs, profil, sauvegardes et jeux intacts (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m90-xenon.elf`).

**Cet essai aussi, c'est l'utilisateur qui le fait**, à la manette.

1. La copie du profil et des sauvegardes est sur l'autre clé.
2. « Fichiers du disque dur », ouvrir `XENONOS` : l'aide dit « X : CREER
   LES DOSSIERS ». X, lire l'écran, puis **A : ECRIRE**.
3. L'écran dit « DOSSIERS CREES : 4, DEJA LA : 0. » et le nombre de
   secteurs écrits (136 attendus). B : IMAGES, MUSIQUE, VIDEOS, TEXTES
   et `BONJOUR.TXT` ; X n'est plus proposé.
4. **Attendre 30 secondes**, puis éteindre.
5. Le **tableau de bord Xbox** : profil, sauvegardes et jeux.

**Si quelque chose ne va pas** : photo de l'écran ; le `xenon.elf` de M89.

## BONJOUR.TXT écrit dans XENONOS (M89)

> **Réussi le 3 décembre 2026, par l'utilisateur** : relu identique,
> 34 secteurs, profil, sauvegardes et jeux intacts (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m89-xenon.elf`).

**Cet essai aussi, c'est l'utilisateur qui le fait**, à la manette.

1. La copie du profil et des sauvegardes (faite pour M88) est sur l'autre
   clé.
2. « Fichiers du disque dur », ouvrir `XENONOS` : l'aide dit « Y : ECRIRE
   BONJOUR.TXT ». Y, lire l'écran, puis **A : ECRIRE**.
3. L'écran dit « BONJOUR.TXT ECRIT ET RELU IDENTIQUE. » et le nombre de
   secteurs écrits (34 attendus). B, puis A sur `BONJOUR.TXT` : le texte.
4. **Attendre 30 secondes**, puis éteindre.
5. Le **tableau de bord Xbox** : profil, sauvegardes et jeux.

**Si quelque chose ne va pas** : photo de l'écran ; le `xenon.elf` de M88.

## Le dossier XENONOS créé sur le disque dur (M88)

> **Réussi le 3 décembre 2026, par l'utilisateur** : 34 secteurs écrits,
> profil, sauvegardes et jeux intacts dans le tableau de bord (résultats
> dans [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m88-xenon.elf`).

**Cet essai, c'est l'utilisateur qui le fait**, à la manette : l'agent
n'appuie jamais sur Y ni sur A pour écrire, et ne lit pas l'écran des
fichiers du disque dur.

1. **Avant tout**, depuis le tableau de bord Xbox : copier son profil et
   ses sauvegardes sur **une autre clé USB que celle de XenonOS**.
2. Démarrer XenonOS (sans le câble réseau ; le brancher quand XenonOS est
   à l'écran). L'agent écoute le journal.
3. « Fichiers du disque dur » : à la racine, l'aide dit « Y : CREER
   XENONOS ». Y, lire l'écran, puis **A : ECRIRE**.
4. L'écran dit « DOSSIER XENONOS CREE. » et le nombre de secteurs écrits
   (34 attendus). B : la racine montre `XENONOS` ; l'ouvrir : vide.
5. **Attendre 30 secondes**, puis éteindre.
6. Démarrer le **tableau de bord Xbox** normalement : profil, sauvegardes
   et jeux doivent être là.
7. Redémarrer XenonOS : `XENONOS` doit toujours être là, et Y n'est plus
   proposé.

**Si quelque chose ne va pas** : photo de l'écran, rien d'autre ; le
`xenon.elf` de M86 sur la clé, qui ne sait pas écrire.

## L'avalanche du disque dur corrigée (M86)

> **Réussi le 3 décembre 2026**, joué à distance : 0 interruption avant
> la première commande, puis jamais plus d'une par commande (résultats
> dans [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m86-xenon.elf`).

Démarre sans le câble réseau ; branche-le quand XenonOS est à l'écran.
**Ne te sers pas du disque dur avant l'étape 1.**

1. Sur « prends la main », l'agent lit dans le journal « DISQUE DUR : EN
   CONTINU, RELIE AU DEMARRAGE, 0 INTERRUPTIONS, 0 COMMANDES » (la ligne de
   chaque minute), puis joue `disque-demarrage.json`. La page « Matériel »
   interroge le disque en passant : une commande, une interruption.
2. **À toi** : « Fichiers du disque dur », quelques dossiers et une image,
   quelques minutes. L'agent ne touche à rien et ne lit pas cet écran. Puis
   reviens au menu principal et dis-le-lui.
3. L'agent joue `disque-continu-arret.json` : pas plus d'interruptions que
   de commandes, aucun autre numéro, puis l'interrupteur arrêté.

**Si la console se fige au démarrage** : photo, extinction, puis le
`xenon.elf` de M84 sur la clé, qui a réussi.

## Le disque dur relié au démarrage (M85)

> **Essayé le 3 décembre 2026 : pas maîtrisé.** Une avalanche
> d'interruptions du disque au démarrage, jusqu'à sa première commande
> (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur
> le PC (`XenonOS-m85-xenon.elf`).

Démarre sans le câble réseau ; branche-le quand XenonOS est à l'écran.
**Ne te sers pas du disque dur avant l'étape 1.**

1. Sur « prends la main », l'agent lit dans le journal « DISQUE DUR : EN
   CONTINU, RELIE AU DEMARRAGE », puis joue `disque-demarrage.json` : la
   page Alimentation dit « DISQUE DUR (LB) : RELIE AU DEMARRAGE » et le
   nombre d'interruptions venues avant toute lecture (une attendue : la
   demande laissée par XeLL), puis il revient au menu.
2. **À toi** : « Fichiers du disque dur », ouvre quelques dossiers et
   regarde une image, quelques minutes. L'agent ne touche à rien et ne lit
   pas cet écran. Puis reviens au menu principal et dis-le-lui.
3. L'agent joue `disque-continu-arret.json` : le nombre d'interruptions,
   aucun autre numéro, puis l'interrupteur arrêté.

**Si la console se fige au démarrage** : photo, extinction, puis le
`xenon.elf` de M84 sur la clé, qui a réussi.

## Le disque dur servi en continu (M84)

> **Réussi le 3 décembre 2026**, joué à distance, le disque dur servi
> pendant que l'utilisateur s'en servait : 44 interruptions (résultats
> dans [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m84-xenon.elf`).

Démarre sans le câble réseau ; branche-le quand XenonOS est à l'écran.

1. Sur « prends la main », l'agent joue `disque-continu-marche.json` : la
   page Alimentation dit « DISQUE DUR (LB) : RELIE », puis il revient au
   menu.
2. **À toi** : « Fichiers du disque dur », ouvre quelques dossiers et
   regarde une image, quelques minutes. L'agent ne touche à rien et ne lit
   pas cet écran (pour ne recopier aucun nom de dossier). Puis reviens au
   menu principal et dis-le-lui.
3. L'agent joue `disque-continu-arret.json` : il lit le nombre
   d'interruptions, vérifie qu'aucun autre numéro n'est venu, puis arrête
   l'interrupteur (« PAS RELIE (... LA DERNIERE FOIS) »).

**Si la console se fige** : photo, extinction, puis le `xenon.elf` de M83
sur la clé, qui a réussi.

## Les commandes du PC exécutées une seule fois (M83)

> **Réussi le 3 décembre 2026**, joué à distance : aucune commande
> exécutée deux fois (résultats dans [VALIDATION.md](VALIDATION.md)). Le
> noyau est gardé sur le PC (`XenonOS-m83-xenon.elf`).

Démarre sans le câble réseau ; branche-le quand XenonOS est à l'écran. Sur
« prends la main », l'agent joue `sante.json` puis `remettre.json` (les
essais qui avaient montré l'incident), et vérifie dans le journal qu'aucun
numéro n'est exécuté deux fois. Rien à faire de ton côté, sinon ne pas
toucher la manette pendant ce temps.

## Le disque dur servi par interruption (M82)

> **Réussi le 3 décembre 2026**, joué à distance : 10 interruptions pour
> 9 commandes (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau
> est gardé sur le PC (`XenonOS-m82-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Sur « prends la main »,
l'agent joue `scripts/essais/disque-irq.json`, puis `remettre.json`.

1. Le lanceur doit afficher « M82 ».
2. « Informations », **X**, **Y**, **RB** : la page du pont, **avec son
   titre** en haut (« PONT : LES LIGNES DES APPAREILS ET LEURS ESSAIS »).
3. **RB** : l'écran se fige environ une seconde, puis la page dit
   « DISQUE DUR (RB) : ... INTERRUPTIONS POUR 9 COMMANDES ».
4. **B** jusqu'au menu ; page Alimentation : **Y** remet le service en
   continu.

**Une ligne orange** est un résultat. **Si la console se fige** : photo,
extinction, puis le `xenon.elf` de M81 sur la clé, qui a réussi.

## Le disque dur regardé (M81)

> **Réussi le 3 décembre 2026**, joué à distance (résultats dans
> [VALIDATION.md](VALIDATION.md)) : « A DEMANDE : OUI ». Le titre de la
> page du pont n'y est plus visible (une ligne de trop). Le noyau est
> gardé sur le PC (`XenonOS-m81-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Sur « prends la main »,
l'agent joue `scripts/essais/disque.json`, puis `remettre.json`.

1. Le lanceur doit afficher « M81 ».
2. « Informations », **X**, **Y** (Processeur), **RB** (le pont). La page
   dit « DISQUE DUR (LB) : PAS REGARDE ».
3. **LB** : la page revient avec « DISQUE DUR (LB) : 130A ..  1320 ..  A
   DEMANDE : OUI » ou « NON ». Les deux sont des résultats.
4. **B** jusqu'au menu ; page Alimentation : **Y** remet le service en
   continu.

**Si la console se fige** : photo, extinction, puis le `xenon.elf` de M80
sur la clé, qui a réussi.

## Le pont : une ligne orientée vers le fil 0 (M80)

> **Réussi le 3 décembre 2026**, joué à distance (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m80-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Sur « prends la main »,
l'agent joue `scripts/essais/pont.json`, puis `remettre.json` (l'essai
arrête le service en continu, comme tous les essais).

1. Le lanceur doit afficher « M80 ».
2. « Informations », **X**, **Y** (Processeur), **RB** (le pont). La page
   dit « ORIENTATION (Y) : PAS ESSAYEE ».
3. **Y** : la page revient avec « ORIENTATION (Y) : AVANT ... RELUE ...
   REMISE ... ». « REMISE » doit être égal à « AVANT » ; sinon la ligne est
   en orange.
4. **B** jusqu'au menu. Page Alimentation : « ARRET (POUR UN ESSAI) » ;
   **Y** le remet en marche.

**Si la console se fige** : photo, extinction, puis le `xenon.elf` de M79
sur la clé, qui a réussi. Rien n'est gardé d'un démarrage à l'autre : au
redémarrage, la console remet ses lignes elle-même.

## Le gestionnaire d'alimentation servi dès le démarrage (M79)

> **Réussi le 2 décembre 2026**, joué à distance : en marche tout seul au
> démarrage (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau est
> gardé sur le PC (`XenonOS-m79-xenon.elf`). L'essai des signaux (LB)
> l'arrête « POUR UN ESSAI » : Y le remet.

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Sur « prends la main »,
l'agent joue `scripts/essais/demarrage.json` puis `sante.json`.

1. Le lanceur doit afficher « M79 ». Attends une quinzaine de secondes.
2. « Informations », **X**, **BACK** (Alimentation) : la page doit dire
   « EN CONTINU (Y) : MARCHE DEPUIS ... S » **sans que tu aies appuyé sur
   Y**.
3. Sers-toi de la console normalement, aussi longtemps que tu veux, éjection
   comprise. En revenant sur la page : toujours « MARCHE ».
4. « Informations », **X**, **Y**, **X** : la minuterie à 100 ; **LB** :
   « 100 RECUS SUR 100 ». « Informations », **X**, **X** : « NOYAU : 2014 KO
   DE LIBRES, INTACTS ».

**Une ligne orange** (« ARRET (UN AUTRE NUMERO ...) », « TROP DE
DEMANDES », « L'HORLOGE REVIENT ») est un résultat : note ce que tu faisais.
**Si la console se fige** : photo, extinction, puis le `xenon.elf` de M78
sur la clé, qui a réussi.

## Le gestionnaire d'alimentation servi en continu (M78)

> **Réussi le 2 décembre 2026** : 195 secondes en marche, avec des
> programmes et la 3D, aucun autre numéro (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m78-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. L'agent peut aussi jouer
`scripts/essais/continu.json` puis `sante.json` sur « prends la main ».

1. Le lanceur doit afficher « M78 ».
2. « Informations », **X** (Matériel), **BACK** (Alimentation). La page dit
   « EN CONTINU (Y) : ARRET ».
3. **Y** : « EN CONTINU (Y) : MARCHE DEPUIS ... S ».
4. Appuie deux fois sur éjection : la page montre les messages du tiroir,
   et « DEMANDES ... ACQUITTEES ... MESSAGES ... DOUBLES ... » augmente.
5. **Laisse-le en marche et sers-toi de la console quelques minutes** :
   les autres pages, les fichiers de la clé, une image, CUBE3D. Reviens
   ensuite sur la page Alimentation : elle doit toujours dire « MARCHE ».
6. **Y** : « ARRET (A LA DEMANDE) APRES ... S ».
7. « Informations », **X**, **Y** (Processeur), **X** : la minuterie à 100 ;
   **LB** : « 100 RECUS SUR 100 ». « Informations », **X**, **X** :
   « NOYAU : 2014 KO DE LIBRES, INTACTS ».

**Si la page dit « ARRET (UN AUTRE NUMERO ...) »** ou « TROP DE DEMANDES »
ou « L'HORLOGE REVIENT » en orange : c'est un résultat, pas une panne ;
note ce que tu faisais à ce moment-là. **Si la console se fige ou affiche
un écran d'erreur** : photo, extinction, puis le `xenon.elf` de M77 sur la
clé, qui a réussi.

## Le gestionnaire d'alimentation acquitté comme Linux (M77)

> **Réussi le 2 décembre 2026** : 12 interruptions, 6 acquittées, les
> messages du tiroir lus, aucune coupure (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m77-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M77 ».
2. « Informations », **X** (Matériel), **BACK** (Alimentation). La page dit
   « PAR INTERRUPTION (A) : PAS ESSAYE ».
3. **A** : la page dit « EN COURS, 10 SECONDES », puis l'écran se fige.
   **Attends deux ou trois secondes**, puis appuie **deux fois sur le
   bouton d'éjection** (ouvrir, puis fermer), avant la fin des dix
   secondes. **Jamais sur le bouton d'allumage.**
4. La page revient avec « ... EN 10 SECONDES, ... MESSAGES LUS » et
   « ACQUITTEES ... ». L'agent lit les lignes « ALIMENTATION : ... » du
   journal.
5. Appuie encore sur éjection : la page doit toujours se mettre à jour
   seule.
6. « Informations », **X**, **Y** (Processeur), **X** : la minuterie doit
   être à 100 si rien n'a été coupé. Puis **LB** : « 100 RECUS SUR 100 ».
7. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2018 KO DE
   LIBRES, INTACTS ».

**Une ligne orange sur la page Alimentation** donne le résultat de
l'essai, pas une panne. **Si la console se fige plus de quinze secondes**
ou affiche un écran d'erreur : prends une photo, éteins-la, puis remets sur
la clé le `xenon.elf` de M75, qui a réussi. Rien n'est gardé d'un
démarrage à l'autre.

## Le gestionnaire d'alimentation servi par interruption (M76)

> **Essayé le 2 décembre 2026** : le gestionnaire d'alimentation demande
> tout le temps, l'essai finit aussitôt, interruptions coupées (résultats
> dans [VALIDATION.md](VALIDATION.md)). Les lignes orange de la page sont
> ce résultat, pas une panne. Le noyau est gardé sur le PC
> (`XenonOS-m76-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M76 ».
2. « Informations », **X** (Matériel), **BACK** (Alimentation). La page dit
   « PAR INTERRUPTION (A) : PAS ESSAYE ».
3. **A** : la page dit « EN COURS, 10 SECONDES », puis l'écran se fige.
   Pendant ces dix secondes, appuie **deux fois sur le bouton d'éjection**
   (ouvrir, puis fermer). **Jamais sur le bouton d'allumage.**
4. La page revient avec « ... EN 10 SECONDES, ... MESSAGES LUS », et les
   messages du tiroir dans la liste. L'agent lit la ligne
   « ALIMENTATION : ... » dans le journal.
5. Appuie encore sur éjection : la page doit toujours se mettre à jour
   seule (la lecture habituelle continue).
6. « Informations », **X**, **Y** (Processeur), **X** : la minuterie doit
   être à 100. Puis **LB** : « 100 RECUS SUR 100 ».
7. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2018 KO DE
   LIBRES, INTACTS ».

**S'il y a une ligne orange, ou si la console se fige plus de quinze
secondes** : prends une photo, éteins-la, puis remets sur la clé le
`xenon.elf` de M75, qui a réussi. Rien n'est gardé d'un démarrage à
l'autre.

## L'horloge servie une seconde (M75)

> **Réussi le 2 décembre 2026** : l'horloge est entrée deux fois, puis
> s'est arrêtée (résultats dans [VALIDATION.md](VALIDATION.md)). Le noyau
> est gardé sur le PC (`XenonOS-m75-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M75 ».
2. « Informations », **X** (Matériel), **Y** (Processeur), **RB** (le pont).
   La page dit « HORLOGE (A) : PAS ESSAYEE ».
3. **A** : l'écran se fige environ une seconde, puis la page revient avec
   « HORLOGE (A) : ... EN UNE SECONDE, ... ACQUITTEES ». L'agent lit la ligne
   « HORLOGE : ... » dans le journal.
4. **B**, puis **X** sur la page Processeur : la minuterie doit être à 100.
   Puis **LB** : « 100 RECUS SUR 100 ».
5. Page « Alimentation » (« Informations », **X**, **BACK**) : appuie sur le
   bouton d'éjection du lecteur ; la page doit toujours montrer ce que le
   gestionnaire d'alimentation dit (il reste lu comme avant).
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2022 KO DE
   LIBRES, INTACTS ».

**S'il y a une ligne orange, ou si la console se fige** : prends une photo,
éteins-la, puis remets sur la clé le `xenon.elf` de M74, qui a réussi.
Rien n'est gardé d'un démarrage à l'autre.

## Les lignes du pont (M74)

> **Réussi le 2 décembre 2026** : les seize lignes lues (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m74-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M74 ».
2. « Informations », **X** (Matériel), **Y** (Processeur), puis **RB**.
3. La page « PONT : LES LIGNES DES APPAREILS » montre seize lignes. Prends
   une photo, ou dis à l'agent de la lire à distance ; **X** la relit et
   renvoie les valeurs au journal.
4. **B** pour revenir. Puis **LB** : l'essai du signal doit toujours
   donner « 100 RECUS SUR 100 ».
5. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2026 KO DE
   LIBRES, INTACTS ».

**Si un écran rouge apparaît après RB** : prends une photo, éteins la
console, puis remets sur la clé le `xenon.elf` de M73, qui a réussi.

## Terminer les signaux comme XeLL (M73)

> **Réussi le 2 décembre 2026** : 100 signaux sur 100 (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m73-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M73 ».
2. « Informations », **X** (Matériel), **Y** (Processeur), puis **LB**.
3. Attendu : « SIGNAL (LB) : 100 RECUS SUR 100, EN ... A ... MICROSECONDES »,
   pas de ligne orange, et la minuterie toujours à 100 (**X** pour mesurer
   de nouveau).
4. Si la minuterie est toujours à 100 : lance **BONJOUR** et **COMETE**,
   quitte-les normalement ; puis « Informations », **X**, **X** (Mémoire) :
   « NOYAU : 2030 KO DE LIBRES, INTACTS ».
5. S'il y a encore une ligne orange : note-la, puis éteins la console.

## Le numéro inattendu (M72)

> **Sur la clé depuis le 2 décembre 2026. Pas encore essayé.** Le noyau
> est gardé sur le PC (`XenonOS-m72-xenon.elf`). Rien ne change au
> démarrage.

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M72 ».
2. « Informations », **X** (Matériel), **Y** (Processeur), puis **LB**.
3. Note la ligne « SIGNAL (LB) : ... » et, s'il y en a une, la ligne
   orange « NUMERO INATTENDU : ..., APRES ... SIGNAUX ». Une photo suffit.
4. **X** pour mesurer de nouveau : le journal reçoit le résultat une
   seconde fois.
5. Éteins ensuite la console avant d'essayer autre chose : si la minuterie
   s'est arrêtée, les programmes protégés seraient refusés.

## Le fil 0 s'envoie un signal (M71)

> **Sur la clé depuis le 2 décembre 2026. Pas encore essayé.** Le noyau
> est gardé sur le PC (`XenonOS-m71-xenon.elf`). Rien ne change au
> démarrage.

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Seul `xenon.elf` change.

1. Le lanceur doit afficher « M71 ».
2. « Informations », **X** (Matériel), **Y** (Processeur). La page doit
   dire « SIGNAL (LB) : PAS ESSAYE » et « MINUTERIE : ... 100 ... ».
3. **LB** : l'écran se fige moins d'une seconde, puis la page revient.
   Attendu : « SIGNAL (LB) : 100 RECUS SUR 100, EN ... A ... MICROSECONDES »
   et la minuterie toujours à 100. L'agent lit la ligne « SIGNAL : RECUS
   ... » dans le journal.
4. Si c'est « 0 RECUS SUR 100 » : le fil 0 ne peut pas s'envoyer de signal.
   Rien d'autre ne doit avoir changé (minuterie toujours à 100).
5. Lance **BONJOUR** puis **COMETE**, quitte-les normalement :
   tout doit marcher comme avant.
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2030 KO DE
   LIBRES, INTACTS ».

**Si la console se fige pendant l'essai (après LB)** : prends une photo,
éteins-la avec son bouton, puis remets sur la clé le `xenon.elf` de M70,
qui a réussi. Rien n'est gardé d'un démarrage à l'autre.

## La traduction du noyau dès le démarrage (M70)

> **Réussi le 2 décembre 2026** (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m70-xenon.elf`). Pas encore refait sous traduction : le calcul
> de TACHES sur plusieurs fils (A).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Seul `xenon.elf` change.

1. Le lanceur doit afficher « M70 ». Reste dans le menu principal une
   dizaine de secondes : il se fige environ une seconde, une fois.
   L'agent doit voir dans le journal « PROTECTION : ETAPE 2, ... :
   ALLUMEE ».
2. « Informations », **X** (Matériel), **Y** (Processeur), puis
   **START** (Protection) : « 2. TRADUCTION ALLUMEE POUR DE BON (FIL 0) :
   OUI ». N'appuie pas sur X sur cette page : il l'éteindrait.
3. Lance **BONJOUR**, **COMETE**, **CUBE3D** et **TACHES** (A) et quitte
   chacun normalement : ils tournent pendant que le noyau traduit.
4. Garde **CHRONO** ouvert pendant son travail, lance **COMETE**, passe
   de l'un à l'autre, puis reviens à CHRONO après une minute (comme pour
   M69).
5. Si le wifi se reconnecte d'habitude, l'agent vérifie qu'il est
   connecté.
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2034 KO DE
   LIBRES, INTACTS ».

**Si la console ne démarre pas, se fige ou montre un écran rouge vers
huit secondes après l'allumage** : prends une photo, puis remets sur la
clé le `xenon.elf` de M69.

## Le programme de derrière continue (M69)

> **Réussi le 2 décembre 2026**, toutes les étapes (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC
> (`XenonOS-m69-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M69 ».
2. Lance **CHRONO** et appuie sur **A** (« TRAVAIL EN COURS »). Tout de
   suite : bouton guide, « Garder ouvert, revenir au menu ». Attends plus
   d'une minute, puis bouton guide, « Revenir au programme ». Attendu :
   « TRAVAIL FINI. », une durée d'environ 60 000 ms, **« LA PLUS LONGUE »
   un peu au-dessus de 100 ms**, 60 lectures de `LIVRE.TXT`, la mémoire
   prise et rendue 12 fois, « TOUJOURS VIDE ».
3. Pareil derrière un autre programme : CHRONO, **A**, garde-le ouvert,
   lance **BONJOUR** et restes-y plus d'une minute (il doit répondre
   normalement), puis « Passer à l'autre programme ». Même résultat. Quitte
   BONJOUR ensuite.
4. CHRONO, **A**, garde-le ouvert, lance **COMETE** et joue pendant son
   travail : le jeu doit rester fluide.
5. CHRONO, **A**, garde-le ouvert, puis dans le menu, bouton guide,
   « Arrêter le programme ». Attendu : « PROGRAMME INTERROMPU DEPUIS LA
   MANETTE ».
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2034 KO DE
   LIBRES, INTACTS ».

Avec M68, CHRONO se serait arrêté à sa première attente : ramené après une
minute, il aurait encore montré « TRAVAIL EN COURS », et sa plus longue
attente aurait duré tout le temps passé derrière.

**Si la console ne démarre pas, ou si un écran rouge apparaît** : prends
une photo, puis remets sur la clé le `xenon.elf` de M68, qui a réussi.

## Le volet du menu après un arrêt (M68)

> **Réussi le 2 décembre 2026**, toutes les étapes (résultats dans
> [VALIDATION.md](VALIDATION.md)). Le noyau est gardé sur le PC (`XenonOS-m68-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Seul `xenon.elf` change.

1. Le lanceur doit afficher « M68 ».
2. Lance **COMETE** et garde-le ouvert (bouton guide, « Garder ouvert,
   revenir au menu »). Lance **BONJOUR** et arrête-le par son volet
   (bouton guide, « Arrêter le programme »).
3. Dans le menu, bouton guide : le volet « En attente : COMETE.XOA » doit
   **rester affiché**. « Revenir au programme » : COMETE revient intact.
4. Garde COMETE ouvert de nouveau. Dans le menu, bouton guide, « Arrêter
   le programme ». Attendu : « PROGRAMME INTERROMPU DEPUIS LA MANETTE ».
5. Lance **TACHES**, garde-le ouvert, puis lance COMETE. Attendu :
   « PROGRAMME SANS DROITS PAS LANCE : AUCUN FIL LIBRE, OU MINUTERIE
   ETEINTE ». Reviens à TACHES par le bouton guide et quitte-le avec B.
6. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2034 KO DE
   LIBRES, INTACTS ».

**Si la console ne démarre pas, ou si un écran rouge apparaît** : prends
une photo, puis remets sur la clé le `xenon.elf` de M66, qui a réussi.

## Garder un programme ouvert, en lancer un autre (M67)

> **Essayé en partie le 2 décembre 2026** : deux programmes ensemble,
> écrans entiers ; le volet du menu se fermait seul, corrigé dans M68
> (ci-dessus). Chaque noyau est gardé sur le PC
> (`XenonOS-m65-xenon.elf`, `XenonOS-m66-xenon.elf`,
> `XenonOS-m67-xenon.elf`).

L'agent écoute le journal : préviens-le d'abord. Démarre sans le câble
réseau ; branche-le quand XenonOS est à l'écran. Seul `xenon.elf` change.

1. Le lanceur doit afficher « M67 ».
2. Lance **COMETE** et joue un peu. Bouton guide, « Garder ouvert, revenir
   au menu ». Attendu : « LE PROGRAMME RESTE OUVERT ET ATTEND ».
   B jusqu'au menu principal.
3. Bouton guide : le volet dit « En attente : » et le nom du programme.
   « Revenir au programme » : COMETE doit reprendre exactement où il était,
   avec son image.
4. Garde COMETE ouvert de nouveau. Lance **BONJOUR**. Dans BONJOUR, bouton
   guide, « Passer à l'autre programme » : COMETE revient. Bouton guide,
   « Passer à l'autre programme » : BONJOUR revient, avec son texte.
   Quitte BONJOUR normalement.
5. Dans le menu, bouton guide, « Arrêter le programme » : COMETE s'arrête.
   Attendu : « PROGRAMME INTERROMPU DEPUIS LA MANETTE ».
6. Lance **CUBE3D** : dans son volet, le choix « Garder ouvert » ne doit
   **pas** apparaître pendant que le cube tourne. Quitte-le normalement.
7. Lance **TACHES**, garde-le ouvert, puis lance COMETE. Attendu :
   « PROGRAMME SANS DROITS PAS LANCE : AUCUN FIL LIBRE », car TACHES
   occupe les quatre fils. Reviens à TACHES par le bouton guide et
   quitte-le avec B.
8. « Informations », **X**, **X** (Mémoire) : « NOYAU : 2034 KO DE LIBRES,
   INTACTS ».

**Si la console ne démarre pas, ou si un écran rouge apparaît** : prends
une photo, puis remets sur la clé le `xenon.elf` de M66, qui a réussi
(ou de M65 s'il a
déjà été essayé avec succès).

## Trouver pourquoi une tâche sans fin n'est pas arrêtée (M64)

> **Essai terminé pour cette version** : la cause très probable est
> trouvée ([VALIDATION.md](VALIDATION.md)) et corrigée dans M65. Ne fais
> pas l'étape 4 avec M64 : une fois sur deux, elle dirait « bloqué » à
> tort.

Cet essai se fait **avec l'agent qui écoute le journal**. Dis-le avant de
commencer. Les programmes de M63 conviennent : seul `xenon.elf` change.
Démarre sans le câble réseau ; branche-le quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M64 ».
2. Lance **TACHES**, appuie sur **A**, attends les résultats (quatre
   « RESULTAT BON », deux « OUI »), puis quitte avec **B**. Attendu :
   « RESULTAT 0 ». Le journal reçoit alors les mesures des fils 2 à 5.
   **Arrête-toi là et préviens l'agent** : il doit les lire avant la suite.
3. S'il te dit de continuer, lance **GARDE**, puis **LB**, attends deux
   secondes, bouton guide et « Arrêter le programme ». Dis si le programme
   s'arrête, et préviens l'agent.
4. **En dernier seulement**, lance **TACHES**, puis **LB**, attends cinq
   secondes, bouton guide et « Arrêter le programme ». S'il n'est pas
   arrêté, des mesures s'affichent : **prends une photo et n'éteins pas
   tout de suite**, pour que l'agent lise aussi le journal. Il faudra
   ensuite éteindre la console pour relancer un programme.

N'essaie pas RB dans TACHES. Écran rouge ou figé : prends une photo, puis
éteins au bouton.

**Si la console ne démarre pas** : remets sur la clé le `xenon.elf` de M63,
gardé sur le PC (`XenonOS-m63-xenon.elf`). M64 ne change rien au
démarrage.

## Un programme sur plusieurs fils (M63)

M63 contient M62 : fais d'abord les étapes 1 à 3 du chapitre suivant, avec
« M63 » au lieu de « M62 ». Il faut `TACHES.XOA` sur la clé ; les autres
programmes n'ont pas besoin d'être remplacés.

1. Lance **TACHES**. La deuxième ligne doit finir par « 3 ».
2. **A**, puis attends quelques secondes. Attendu : quatre lignes
   « RESULTAT BON » (1, 2, 3 et 4 fils), puis deux lignes qui finissent
   par « OUI ». **Prends une photo.** Les deux dernières vitesses peuvent
   peu monter : deux fils d'un même cœur se partagent ses calculs.
3. Les trois essais suivants doivent chacun arrêter le programme avec
   « LE NOYAU N'A PAS ETE TOUCHE » et « C'EST UNE DE SES TACHES ». Après
   chacun, appuie sur B et relance TACHES :
   - **Y** : « IL A VOULU ECRIRE A L'ADRESSE 00100000 » ;
   - **X** : « IL A VOULU LIRE A L'ADRESSE 31... » ;
   - **START** : « IL A VOULU ECRIRE A L'ADRESSE 3080... ».
> **Ne refais ni l'étape 4 (LB), ni l'essai RB de l'étape 5 avec M63.** Le
> 1er décembre 2026, LB n'a pas pu être arrêté, et plus aucun programme ne
> pouvait être lancé sans éteindre la console. RB laisse aussi une tâche
> sans fin : il risque de faire pareil.

4. **LB**, puis bouton guide et « Arrêter le programme ». Attendu :
   « PROGRAMME INTERROMPU DEPUIS LA MANETTE ». Relance TACHES.
5. **RB** : « PROGRAMME TERMINE, RESULTAT 4321 ». Relance TACHES et refais
   **A** : tout doit encore être bon. Quitte avec B.
6. Lance COMETE, affiche une image, puis lance CUBE3D : tout doit marcher
   comme avant.
7. Juste après CUBE3D, « Informations », **X**, **X** (Mémoire). Attendu :
   « NOYAU : 2080 KO DE LIBRES, INTACTS ».

« C'EST PASSE ! » en rouge, « RESULTAT FAUX », « NON », ou un écran rouge
ou figé : prends une photo, éteins au bouton et dis-moi à quelle étape.

**Si la console ne démarre pas** : remets sur la clé le `xenon.elf` de M61,
gardé sur le PC (`XenonOS-m61-xenon.elf`). Il ne contient pas le
changement de démarrage de M62. TACHES ne marche pas avec M61.

## Les copies en 64 bits à chaque démarrage (M62)

Cette version touche au **démarrage**. Démarre sans le câble réseau ; tu
peux le brancher quand XenonOS est à l'écran.

1. Le lanceur doit afficher « M62 », sans attente visible en plus.
2. « Informations », **X** (Matériel), **Y** (Processeur), puis **BACK**.
   Sans rien lancer, attendu : « VERIFICATION RAPIDE : EXACTE », un temps
   en microsecondes, et « COPIES NOUVELLE (64 BITS), REMPLISSAGES NOUVELLE
   (64 BITS) ». Note le temps.
3. **Y** : la ligne doit dire « ANCIENNE » deux fois. **Y** encore : elle
   redit « NOUVELLE (64 BITS) » deux fois.
4. Lance COMETE, CUBE3D et une image, et ouvre le volet : tout doit
   s'afficher comme avant.
5. « Informations », **X**, **X** (Mémoire), après CUBE3D. Attendu :
   « NOYAU : 2084 KO DE LIBRES, INTACTS ».

« VERIFICATION RAPIDE : FAUSSE » : l'ancienne méthode reste en service.
Donne-moi le nombre de mots faux. Écran rouge : prends une photo, puis
éteins au bouton.

**Si la console ne démarre pas** : remets sur la clé le `xenon.elf` de M61,
gardé sur le PC (`XenonOS-m61-xenon.elf`).

## Les copies en 64 bits (M61)

Démarre sans le câble réseau ; tu peux le brancher quand XenonOS est à
l'écran. Le lanceur doit afficher « M61 ».

1. « Informations », **X** (Matériel), **Y** (Processeur), puis **BACK**.
   La page « COPIES DE MEMOIRE EN 64 BITS » dit « ESSAI PAS ENCORE FAIT »
   et « COPIES ANCIENNE, REMPLISSAGES ANCIENNE ».
2. **X** lance l'essai. Attends le résultat, quelques secondes. Attendu :
   « COPIES EXACTES : OUI », puis quatre lignes de vitesses.
3. Note les vitesses et la ligne sous « METHODE UTILISEE MAINTENANT », ou
   prends une photo. Si la ligne dit encore « ANCIENNE », l'essai peut être
   réussi : la nouvelle méthode n'apporte alors pas assez.
4. Lance COMETE, CUBE3D et une image, et ouvre le volet système (bouton
   guide) : tout doit s'afficher comme avant.
5. Après quelques minutes, « Informations », **X**, **X** (Mémoire).
   Attendu : « NOYAU : 2084 KO DE LIBRES, INTACTS ».

« COPIES FAUSSES » : l'ancienne méthode reste en service, et il n'y a rien
à craindre. Donne-moi le nombre de mots faux. Écran rouge ou figé : prends
une photo si tu peux, puis éteins au bouton. Au démarrage suivant,
l'ancienne méthode est de nouveau utilisée.

**Si la console ne démarre pas** : remets sur la clé le `xenon.elf` de M60,
gardé sur le PC (`XenonOS-m60-xenon.elf`).

## Plus de place pour le noyau (M60)

Cette version change la taille du noyau chargé par XeLL : le point à
vérifier est d'abord **le démarrage**. Démarre sans le câble réseau.

1. XeLL charge `xenon.elf` comme d'habitude, peut-être un peu plus
   longtemps. Le lanceur doit afficher « M60 ».
2. « Informations », **X** (Matériel), **X** (Mémoire). Attendu, en vert :
   « NOYAU : 2092 KO DE LIBRES, INTACTS » (2084 en M61).
3. Utilise la console quelques minutes : COMETE, CUBE3D, une image, un
   son, et le wifi s'il est connecté. Tu peux brancher le câble réseau
   maintenant.
4. Reviens sur la page Mémoire : la ligne doit toujours dire « INTACTS ».

Ligne rouge « ABIMES » : donne-moi les deux nombres, ou une photo.

**Si la console ne démarre pas** (écran noir ou figé plus d'une minute
après le chargement par XeLL) : éteins au bouton et rebranche la clé au
PC. Il suffit d'y remettre le `xenon.elf` de M59, gardé sur le PC
(`XenonOS-m59-xenon.elf`). Rien n'est modifié dans la console.

## Protection de la mémoire, étapes 4 et 5 (M59)

Remplace l'essai de M58. Le lanceur doit afficher « M59 ». La clé doit
contenir les programmes de M59 : le nouveau GARDE affiche la ligne
« REGISTRES DE CALCUL ». Démarre sans le câble réseau. Un seul démarrage
devrait suffire.

1. **GARDE** : la ligne « REGISTRES DE CALCUL VIDES AU DEPART » doit dire
   **OUI**. **B** : « PROGRAMME TERMINE ».
2. Relance GARDE pour chaque touche : **A**, **X**, **Y**, **RB**,
   **START**. À chaque fois, sans écran rouge : « PROGRAMME ARRETE PAR LE
   NOYAU ». Pour START, « MEMOIRE PRETEE : BONNE » s'affiche d'abord,
   puis le noyau l'arrête pour une lecture à une adresse en 31......
3. Relance GARDE, **LB** (boucle sans fin), puis bouton **Guide** et
   « Arrêter le programme » : tu dois revenir aux fichiers avec
   « PROGRAMME INTERROMPU », sans message de fil bloqué.
4. Lance **BONJOUR**, **COMETE** (score, sons, images, record gardé) et
   **CUBE3D** (stick) : ils tournent maintenant sans droits et doivent
   marcher comme avant, sans question de plus. Dis-moi s'ils sont plus
   lents.
5. **En dernier** : « Informations », X, Y, START, puis **X** (essai de la
   traduction : « REUSSI »), **X** (allumée), et lance COMETE pendant
   qu'elle est allumée. **N'essaie pas cette page avec M57 ou M58** :
   elle y donne l'écran rouge.

Si tu as encore un programme d'avant M57, lance-le : la question « CE
PROGRAMME DEMANDE TOUS LES DROITS » doit venir, et **B** doit annuler.

Écran rouge ou ligne « C'EST PASSE » : une photo. Écran figé plus de dix
secondes : éteins au bouton.

## Protection de la mémoire, étape 3 : GARDE (M57)

Le lanceur doit afficher « M57 ». La clé doit contenir `GARDE.XOA`.
Démarre sans le câble réseau (ou branche-le après le démarrage).

1. « Fichiers de la clé USB », choisis `GARDE.XOA`, **A**.
2. Attendu : le titre « GARDE : UN PROGRAMME SANS DROITS », quelques
   lignes de texte, et un compteur de secondes qui avance.
3. Essaie d'abord **B** : le programme doit se quitter normalement.
4. Relance-le, puis appuie sur **A** (écrire dans le noyau). Attendu :
   **l'écran rouge d'erreur**. Note le vecteur et l'adresse affichés.
   Éteins la console au bouton.
5. Si tu veux aller plus loin, redémarre et essaie de même **X** (lire le
   noyau), puis **Y** (instruction réservée) : écran rouge aussi.

Ce qui serait un échec : une ligne rouge « C'EST PASSE », qui voudrait
dire que le programme a atteint le noyau. Dis-le-moi avec ce qui est
affiché. Écran figé plus de dix secondes sans écran rouge : éteins au
bouton et dis-le-moi aussi.

## Protection de la mémoire, étape 2 (M56)

Le lanceur doit afficher « M56 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **Y** (Processeur), **START**.
2. **X** : l'essai de l'étape 1, comme en M55. Attendu : « REUSSI ».
3. **X** encore : la traduction s'allume. Attendu, en vert :
   « 2. TRADUCTION ALLUMEE POUR DE BON (FIL 0) : OUI ».
4. Laisse-la allumée et promène-toi : **B** pour revenir, ouvre les
   fichiers de la clé, lance `CUBE3D.XOA`, une image, un son. Tout doit
   marcher comme avant.
5. Reviens sur la page (Informations, X, Y, START) : elle dit combien de
   traductions ont été chargées par seconde.
6. **X** : la traduction s'éteint.

Ce que j'ai besoin de savoir : si tout marche pareil avec la traduction
allumée, si la console te paraît plus lente, et les chiffres de la page.
Écran rouge : le vecteur et l'adresse affichés. Écran figé plus de dix
secondes : éteins au bouton ; le démarrage suivant sera normal.

## Protection de la mémoire, étape 1 (M55)

Le lanceur doit afficher « M55 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **Y** (Processeur), **START**.
2. **X** : l'essai. Il dure moins d'une seconde.
3. Attendu, en vert : « 1. ESSAI DE LA TRADUCTION D'ADRESSES : REUSSI »,
   deux sommes identiques, des traductions chargées pour le code et pour
   les données, et « PROCESSEUR REMIS COMME AVANT : OUI ».

Rien ne doit changer à l'image. Si la ligne est orange, donne-moi ce que
la page affiche. Si l'écran devient rouge (l'écran d'erreur), donne-moi le
vecteur et l'adresse affichés. Si l'écran reste figé plus de dix
secondes, éteins au bouton : le démarrage suivant sera normal.

## La 3D, étape 7 : un programme en 3D (M54)

Le lanceur doit afficher « M54 ». La clé doit contenir `CUBE3D.XOA`.
Démarre sans le câble réseau.

1. « Fichiers de la clé USB », choisis `CUBE3D.XOA`, **A**.
2. L'écran devient bleu, se fige une seconde ou deux (la puce se met en
   route), puis **un cube** apparaît et tourne tout seul. Ses faces
   portent quatre quarts de couleur (rouge, vert, bleu, jaune) dans un
   cadre blanc, avec le mot XENONOS.
3. **Stick gauche** : tu tournes le cube toi-même. **A** : il s'arrête ou
   repart. **B** : retour aux fichiers, avec le nombre d'images montrées.

Ce que j'ai besoin de savoir : si le cube apparaît, s'il obéit au stick,
si le mouvement est fluide, si les couleurs sont les bonnes (rouge en haut
à gauche d'une face, vert en haut à droite, bleu en bas à gauche, jaune en
bas à droite). Si l'écran dit « LA 3D N'EST PAS DISPONIBLE », dis-le-moi.
Si l'écran reste figé, noir ou brouillé plus de trente secondes, éteins au
bouton.

## La 3D, étape 6 : le cube qui tourne (M53)

Le lanceur doit afficher « M53 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** (Puce graphique), **BACK**.
2. **X** cinq fois, en attendant à chaque fois : les étapes 1 à 5 passent
   à « FAITE ». Aux étapes 4 et 5 le fond est bleu.
3. **X** une sixième fois : l'étape 6. Sur le fond bleu, **un cube qui
   tourne** au milieu de l'écran pendant dix secondes. Il fait un tour
   complet. Chacune de ses faces porte **la page 3D**, en plus petit.
4. La page revient avec « LE CUBE A TOURNE ».

Pendant que le cube tourne, la manette ne répond pas : c'est prévu.

Ce que j'ai besoin de savoir : si le cube est visible et tourne, si le
mouvement est fluide ou saccadé, s'il y a des déchirures ou du
scintillement. Si une ligne orange « ARRET » apparaît, son numéro. Si
l'écran reste figé, noir ou brouillé plus de trente secondes, éteins au
bouton.

(En M52 on ne voyait qu'un éclair puis du bleu : le cube ne tournait que
de 6 degrés et il était bleu sur fond bleu. La puce, elle, suivait.)

## La 3D, étapes 4 et 5 (M51)

Le lanceur doit afficher « M51 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** (Puce graphique), **BACK**.
2. **X** trois fois, en attendant à chaque fois : les étapes 1, 2 et 3
   passent à « FAITE ».
3. **X** une quatrième fois : l'étape 4. Tout l'écran doit prendre **une
   couleur unie** pendant quatre secondes, puis la page revient avec
   « LA PUCE A EFFACE L'ECRAN ».
4. **X** une cinquième fois : l'étape 5. Sur le fond uni, **un triangle**
   au milieu de l'écran, pendant quatre secondes. Il doit porter un
   morceau de la page, en plus petit.

Ce que j'ai besoin de savoir : la couleur du fond, si le triangle est là,
et ce qu'on voit dedans. Si une ligne orange « ARRET » apparaît, son
numéro. Si l'écran reste noir ou brouillé plus de quinze secondes, éteins
au bouton.

## La 3D, étape 3 (M50)

Le lanceur doit afficher « M50 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** (Puce graphique), **BACK**.
2. **X** : étape 1. **X** : étape 2. Les deux passent à « FAITE ».
3. **X** une troisième fois : l'étape 3. L'écran peut se figer une
   seconde ou deux, dix au pire.
4. Attendu, en vert : « 3. REGLER ET VERIFIER SA MEMOIRE D'IMAGE : FAITE ».

Rien ne doit changer à l'image. Si une ligne orange « ARRET » apparaît,
donne-moi son numéro et la ligne affichée dessous. Si l'écran devient
noir plus de quinze secondes, éteins au bouton.

## La 3D, étape 2 (M49)

Le lanceur doit afficher « M49 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** (Puce graphique), **BACK**.
2. **X** une première fois : l'étape 1 passe à « FAITE ».
3. **X** une seconde fois : l'étape 2 doit passer à « FAITE », avec
   « ALLERS-RETOURS REUSSIS : 2 ».
4. Encore un ou deux **X** : le nombre d'allers-retours monte.

Rien ne doit changer à l'image : cette étape ne dessine pas. Si une ligne
orange apparaît, donne-moi le numéro de point et le détail.

## La 3D, étape 1 (M48)

Le lanceur doit afficher « M48 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** (Puce graphique), **BACK**.
2. **X**. L'écran peut se figer une ou deux secondes.
3. Attendu, en vert : « FAITE : LA PUCE EXECUTE LES COMMANDES DU NOYAU »,
   avec « ALLERS-RETOURS : 1 ».
4. Appuie encore deux ou trois fois sur **X** : le nombre d'allers-retours
   doit monter d'un à chaque fois.

Dis-moi ce que tu vois : la ligne verte, une ligne orange avec un numéro
de point, ou un écran noir. Si l'écran reste noir plus de dix secondes,
éteins au bouton.

## Montrer une autre image (M47)

Le lanceur doit afficher « M47 ». Démarre sans le câble réseau.

1. « Informations », **X** (Matériel), **LB** : la page de la puce.
2. **START**. Pendant trois secondes tu dois voir, en haut de l'écran,
   une bande verte avec « IMAGE CACHEE, MONTREE PAR LA PUCE ». Le reste de
   l'écran peut être différent de la page : c'est normal.
3. La page revient, avec une ligne verte « LA PUCE A PRIS L'AUTRE IMAGE,
   PUIS EST REVENUE ».

Dis-moi ce que tu as vu pendant les trois secondes : la bande verte, un
écran noir, un écran brouillé, ou aucun changement. Si l'écran reste noir
après dix secondes, éteins la console au bouton.

## La puce graphique et la manette (M46)

Le lanceur doit afficher « M46 ». **Démarre sans le câble réseau** ;
branche-le une fois XenonOS à l'écran.

1. Manette déjà allumée au démarrage : elle doit être reconnue sans
   appuyer sur le bouton guide (c'est la correction M45B).
2. « Informations », **X** (Matériel), puis **LB** : la page de la puce
   graphique. L'écran se fige une seconde, c'est la mesure.
3. Attendu : une ligne verte disant que l'image est bien celle du noyau,
   puis une cadence proche de 60 (ou de 50) images par seconde.
4. Si la page dit « LE SIGNAL N'A PAS BOUGE », rien n'est cassé :
   dis-le-moi simplement.
5. Si la cadence est bonne : **Y** allume l'attente du retour d'image.
   Lance alors COMETE : l'image doit rester nette quand ça bouge. Dis-moi
   si le jeu te paraît plus lent qu'avant.

## L'horloge, les boutons et le tiroir (M45)

Le lanceur doit afficher « M45 ». À faire après les points de M44
ci-dessous, au même démarrage.

1. « Informations », **X** (Matériel), puis **BACK** : la page du
   contrôleur. L'heure affichée est en temps universel : une heure de
   moins qu'en France l'hiver.
2. Ouvre puis ferme le tiroir : une ligne « TIROIR » doit apparaître à
   chaque mouvement. Note les deux chiffres qui suivent.
3. Si tu as une télécommande : appuie sur une flèche, une ligne
   « TELECOMMANDE » doit apparaître ; puis **B**, et essaie de te déplacer
   dans le menu avec elle.
4. En dernier : un appui bref sur le bouton d'alimentation. **La console
   peut s'éteindre** ; si elle reste allumée, une ligne « ALIMENTATION »
   doit apparaître.

## La mémoire, et la clé rapide au démarrage (M44)

Le lanceur doit afficher « M44 ». Câble réseau branché de préférence.

1. **Clé sur une prise arrière** : ne rien faire. Deux secondes après le
   démarrage la clé passe à haute vitesse toute seule ; « Informations »
   l'écrit (« CLE USB : HAUTE VITESSE »).
2. « Informations », **X** (Matériel) : la ligne de la mémoire annonce
   « 192 MO A DISTRIBUER ».
3. **X** (Mémoire) : la carte s'affiche, douze lignes environ.
4. **Y** : attendu en vert, `ESSAI : 4 PRISES, 4 RENDUES, 0 ERREUR`.
5. **X** : l'essai de la mémoire, comme avant (416 Mo, 0 erreur), puis
   **B** pour revenir.
6. Lancer COMETE ou BONJOUR depuis les fichiers de la clé : ils doivent
   tourner comme avant.

Si une ligne rouge « CARTE INCOHERENTE » apparaît, note le code entre
parenthèses : rien n'est cassé, le distributeur est simplement fermé.

Clé à l'avant, pour vérifier la correction du wifi : « Matériel », START,
puis revenir à « Informations » : le module wifi doit de nouveau figurer
dans la liste des appareils USB.

## La clé à haute vitesse, clé à l'avant (M43B)

Le lanceur doit afficher « M43B ». La clé reste sur sa prise avant. Le
câble réseau reste branché : le wifi va s'interrompre pendant l'essai.

1. « Informations », **X** (Matériel), puis **START**.
2. La page annonce que la manette et le wifi s'interrompent, puis tente
   le passage. Compte une dizaine de secondes en tout.
3. Attendu : une ligne verte, deux débits « HAUTE VITESSE », puis « WIFI :
   RECONNECTE ». La manette doit répondre de nouveau (B pour revenir).

Ce qui peut arriver d'autre :

- la manette ne répond plus : appuie sur son bouton guide ; si rien ne
  vient au bout de dix secondes, éteins la console au bouton ;
- le wifi ne revient pas : il reviendra au prochain démarrage ;
- un message orange : la clé est revenue à vitesse normale, dis-moi le
  code affiché.

## La clé à haute vitesse (M43)

Le lanceur doit afficher « M43 ». **La clé doit être sur une prise du
premier contrôleur** : sur la page « Informations », elle doit apparaître
comme « USB0 PORT n : CLE USB ». Si elle apparaît en « USB1 », change-la
de prise (celle du clavier convient) : tu peux le faire console allumée.

1. « Informations », **X** (Matériel), puis **START**.
2. La page lit d'abord 256 Ko à vitesse normale, puis tente le passage.
3. Attendu : une ligne verte, puis deux débits « HAUTE VITESSE ».
4. Ouvre ensuite une grosse photo et un son : ils doivent s'ouvrir
   beaucoup plus vite.

Ce qui peut arriver d'autre :

- « LA CLE EST SUR LE MEME CONTROLEUR QUE LA MANETTE OU LE WIFI » : rien
  n'a changé ; change la clé de prise et recommence ;
- un message orange et « ELLE REVIENT A VITESSE NORMALE » : le passage a
  échoué et la clé est de nouveau lisible comme avant. Dis-moi le code
  affiché ;
- si la clé n'est plus lisible du tout : débranche-la et rebranche-la.

## Le fil principal dort aussi (M42)

Le lanceur doit afficher « M42 ». Le but est de savoir si le processeur
chauffe moins : il faut laisser chaque niveau tourner trois minutes, sans
rien toucher d'autre. Le journal relève les températures toutes les
trente secondes.

1. « Informations », **X**, **Y** : page « PROCESSEUR ». Sommeil « NON ».
   Attends trois minutes.
2. **Y** : « LES FILS 1 A 5 ». Attends trois minutes.
3. **Y** : « TOUS LES FILS, LE FIL PRINCIPAL AUSSI ». La minuterie doit
   passer à 1 000 par seconde. Attends trois minutes, puis **X** pour
   mesurer : « FIL 0 » doit montrer plusieurs centaines de réveils par
   seconde, et aucun « SECOURS ».
4. Toujours au niveau 2, sers-toi de la console : la manette doit
   répondre comme avant, une image et un programme aussi.

Ce qui peut arriver d'autre :

- « SECOURS » suivi d'un nombre : le fil principal ne s'est pas réveillé
  seul et son voisin l'a relancé. Le noyau continue ; dis-moi le nombre ;
- console figée au niveau 2 : éteins-la au bouton, rien n'est abîmé ;
- manette moins vive au niveau 2 : dis-le-moi.

## Minuterie au démarrage et sommeil des fils (M41)

Le lanceur doit afficher « M41 ». Trois secondes après son apparition,
l'écran se fige un tiers de seconde : c'est la minuterie qui s'allume.

1. « Informations », **X** (Matériel), puis **Y** : la page « PROCESSEUR :
   MINUTERIE ET SOMMEIL ». Attendu : « 100 INTERRUPTIONS EN UNE SECONDE »,
   sommeil « NON », cinq fils en « VEILLE ».
2. Sur cette page, **Y** : le sommeil s'allume ; après deux secondes la
   page se redessine. Attendu : sommeil « OUI », les fils en « DORT »
   avec environ 1 000 réveils par seconde et la cause 18.
3. Laisse tourner deux ou trois minutes sans rien faire, puis sers-toi
   de la console (une image, un programme) : tout doit répondre comme
   avant.
4. Si tu veux comparer : **Y** de nouveau éteint le sommeil.

Ce qui peut arriver d'autre :

- « PERDU » sur un fil : il s'est endormi et ne revient pas. Le noyau
  continue avec les autres ; le fil revient au prochain démarrage ;
- des réveils par dizaines de milliers : le fil ne s'arrête pas vraiment.
  Rien ne casse, mais il ne dort pas ;
- écran rouge : note le numéro et le fil (« PIR »).

## Processeur : calcul et minuterie (M40)

Le lanceur doit afficher « M40 ». S'il s'affiche, le premier point est
déjà acquis : le noyau démarre avec le calcul à virgule allumé.

1. « Informations », puis **X** : la page « Matériel » a deux lignes de
   plus. Attendu : « CALCUL A VIRGULE : 6 FILS SUR 6   VECTORIEL : 6 SUR
   6 » et « MINUTERIE PAR INTERRUPTION : ETEINTE ».
2. Sur cette page, **Y** : la minuterie s'allume, le noyau compte
   pendant une seconde. Attendu : « INTERRUPTIONS EN UNE SECONDE : 100 »
   (99 à 101) et une ligne verte.
3. Si c'est vert : sers-toi de la console quelques minutes comme
   d'habitude (une image, un son WAV, un programme, COMETE). La minuterie
   tourne pendant ce temps : c'est l'essai d'endurance.

Ce qui peut arriver d'autre, et ce que cela veut dire :

- écran rouge « EXCEPTION 00000800 » ou « 00000F20 » à l'étape 1 : le
  calcul n'est pas autorisé comme prévu ;
- « UNE INTERRUPTION INATTENDUE » à l'étape 2 : un appareil demande une
  interruption ; le noyau continue, sans minuterie ;
- console figée à l'étape 2 : note à quel moment. Il faudra l'éteindre
  au bouton ; rien n'est abîmé.

## Inventaire du matériel (M39)

Le lanceur doit afficher « M39 ».

1. Ouvre « Informations », puis appuie sur **X** : la page « MATERIEL DE
   LA CONSOLE » doit apparaître en quelques secondes (le disque dur peut
   mettre un moment à répondre).
2. Sur cette page, **X** encore : l'essai de la mémoire. Le compteur doit
   monter jusqu'à 416 Mo, puis afficher le nombre d'erreurs (attendu : 0)
   et la durée. B arrête.
3. Si tu peux, refais-le sur l'autre console : je comparerai les deux.

Si la console fige à l'ouverture de la page ou pendant l'essai, dis-moi
à quel moment.

## Images, sons, textes, clavier (M38)

Le lanceur doit afficher « M38 ». Tout se passe dans « Clé USB », avec
les fichiers d'exemple copiés sur la clé.

1. `MIRE.PNG` : la mire doit apparaître, agrandie, nette.
2. `MIRE.JPG` : « LECTURE DU FICHIER » puis « PREPARATION DE L'IMAGE »,
   puis la même mire en plein écran.
3. `GAMME.WAV` : huit notes qui montent, cinq secondes. Puis
   `GAMME44.WAV` : les mêmes en stéréo. Son net ou haché ?
4. `LIVRE.TXT` : soixante paragraphes numérotés. Bas pour la page
   suivante, haut pour revenir. Les accents doivent être bons et aucun mot
   coupé.
5. Clavier : dans « Clavier », tape `^` puis `e` (attendu : `ê`), garde
   une lettre enfoncée (elle doit se répéter), appuie sur F2 (le nom de la
   disposition change en bas de la page ; reviens à AZERTY FRANCE).
6. Si tu veux : une de tes photos en `.JPG` et un de tes sons en `.WAV`.

Si une image fait planter ou figer la console, dis-le-moi : c'est le
point risqué de ce jalon (de la mémoire jamais utilisée jusqu'ici).

## Pages habillées, lecteur de CD, clavier USB (M37)

Le lanceur doit afficher « M37 ».

1. Ouvre « Clé USB » : la page doit avoir une barre de titre, et la ligne
   choisie doit être sur une bande bleue. Promène-toi dans quelques pages
   (informations, réseaux wifi, essai des cœurs).
2. Lance `BONJOUR.XOA` puis `COMETE.XOA` : le premier s'affiche dans le
   nouveau style, le jeu comme avant ; au retour, la page doit se
   redessiner.
3. CD audio : pendant une piste, essaie A (pause), haut et bas (volume),
   LB et RB (dix secondes), gauche et droite (piste).
4. Si tu as un clavier USB : branche-le. « CLAVIER USB » doit apparaître
   dans la bande du bas. Les flèches déplacent le choix, Entrée ouvre,
   Échap revient. Dans « Réseaux wifi », tape ton mot de passe au clavier.

Si l'écran reste noir ou ne se redessine plus après un programme, dis-le-
moi : c'est le point risqué de ce jalon.

## CD audio, disque dur, wifi (M36)

Le lanceur doit afficher « M36 » et treize cases, sur cinq colonnes.

CD audio :

1. Mets un CD audio, puis ouvre « Disque ». Attendu : « CD AUDIO » et une
   ligne par piste avec sa durée.
2. A sur une piste : la musique doit sortir du téléviseur. Écoute une
   minute : son net, haché, ou rien ?
3. Droite passe à la piste suivante, B arrête.

Disque dur (sur la console qui en a un) :

1. Ouvre « Disque dur ». Attendu : « DISQUE DUR INTERNE (LECTURE SEULE) »
   et la liste de ses dossiers. Le premier accès peut prendre plusieurs
   secondes.
2. Entre dans un dossier, reviens.

Rien ne peut y être écrit : le noyau n'a pas la commande pour.

Wifi : sur la console où la reconnexion du démarrage échouait, regarde si
la bande du bas annonce cette fois « WIFI : RECONNECTE ».

Quel que soit le message affiché, dis-le-moi tel quel.

## Repos des fils et volet système (M35)

Le lanceur doit afficher « M35 » en haut à droite.

Le volet :

1. Lance `COMETE.XOA`, puis appuie sur le **bouton guide** (le gros bouton
   central) : un volet doit s'ouvrir au milieu de l'écran, le jeu figé
   derrière.
2. « Reprendre le programme » (A, ou B) : le jeu doit reprendre, image
   intacte.
3. Guide de nouveau, bas, A sur « Arrêter le programme » : retour à
   l'explorateur.
4. Même essai avec `BONJOUR.XOA` (un programme en texte).

Le repos : rien à faire, c'est moi qui mesure par le réseau. Laisse
simplement la console allumée sur le lanceur une dizaine de minutes quand
je te le demande.

Si la console se fige à l'ouverture ou à la fermeture du volet, dis-le-moi.

## Lanceur graphique (M34)

1. Au démarrage, après le journal de texte, une grille de douze cases doit
   apparaître, avec « XenonOS » en haut à gauche et « M34 » à droite.
2. Haut et bas passent d'une case à la suivante ; gauche et droite sautent
   une colonne. La case choisie est bleu vif, bordée de blanc.
3. Quelques secondes après, la bande du bas doit annoncer la reconnexion
   wifi, et la barre du haut « Wifi connecté » et une température.
4. Ouvre « Clé USB » (A) : l'explorateur en texte doit apparaître ; B
   ramène à la grille.
5. Lance un programme, puis reviens : la grille doit se redessiner.

Si l'écran reste noir ou si la grille ne revient pas, dis-le-moi. Tout le
reste doit marcher comme avant.

## Lecteur de disque (M32)

Le titre du menu est « XENONOS M32 ». Il faut si possible un CD ou un DVD
**de données** gravé sur un PC (quelques fichiers, par exemple ceux de la
clé). Pas un disque de jeu, pas un DVD de film.

1. Sans disque d'abord : menu « FICHIERS DU DISQUE », A. Attendu :
   « PAS DE DISQUE LISIBLE DANS LE LECTEUR ». B.
2. Mets le disque avec le bouton du lecteur, attends que le tiroir soit
   fermé, puis « FICHIERS DU DISQUE », A. L'écran peut rester figé une
   dizaine de secondes. Attendu : la liste des fichiers du disque.
3. Ouvre un fichier texte ou une image du disque.

Quel que soit le message, dis-le-moi tel quel : même un refus du lecteur
m'apprend ce qu'il faut. Tout le reste doit marcher comme avant.

## Police, image cachée, dessin réparti (M30 et M31)

Un seul démarrage pour les deux jalons. Le titre du menu est « XENONOS M31 ».

1. « FICHIERS DE LA CLE USB » : les noms apparaissent avec leurs minuscules
   (`xenon.elf`, `Content`). Ouvre `LISEZMOI.TXT`.
2. Lance `COMETE.XOA` et joue un moment. Dis-moi si l'image est plus nette
   en mouvement, pareille, ou si le jeu est devenu plus lent.
3. Ouvre une image (`MIRE.BMP`) : elle doit s'afficher comme avant.
4. Menu « ESSAI DES COEURS » : après les six tours, trois lignes donnent le
   temps de vingt images copiées et de vingt images remplies, par un fil
   puis par plusieurs.

Si un programme ou une image donne un écran noir ou figé, éteins la console
et dis-le-moi : c'est l'image cachée qui serait en cause.

## Un programme sur un autre fil (M29)

Le titre du menu est « XENONOS M29 ».

1. « FICHIERS DE LA CLE USB », lance `BONJOUR.XOA` : il doit s'afficher et
   se terminer comme avant.
2. Lance `COMETE.XOA` et joue un moment : image, manette, son et record
   doivent marcher comme avant. Dis-moi si le jeu te paraît plus lent,
   pareil ou plus fluide.
3. Pendant le jeu, tiens BACK + START + LB + RB : retour à l'explorateur
   avec « PROGRAMME INTERROMPU DEPUIS LA MANETTE ».

Si l'écran reste noir ou figé au lancement d'un programme, éteins la
console et dis-le-moi : c'est le point risqué de ce jalon.

## Répartiteur de tâches (M28)

Le titre du menu est « XENONOS M28 ». La console doit se reconnecter seule
au wifi comme avant (ce chemin ne change pas).

Pour essayer le nouveau chemin, il faut une connexion **avec le mot de
passe** : « RESEAUX WIFI », A, A, ton réseau, le mot de passe, START. La
connexion doit réussir comme avant. Le journal contient en plus une ligne
« WIFI : CLE CALCULEE PAR LE FIL n EN x MS ».

« ESSAI DES COEURS » doit donner les mêmes résultats qu'en M27.

## Les six fils du processeur (M27)

1. Démarre XenonOS comme d'habitude : le titre du menu est « XENONOS M27 ».
   Si le menu n'apparaît pas, ou si un écran rouge s'affiche, dis-le-moi :
   c'est le démarrage des autres fils qui serait en cause.
2. Descends sur « ESSAI DES COEURS » (avant-dernière ligne), appuie sur A.
3. Une page se remplit en une dizaine de secondes : le nombre de fils
   actifs (6 attendu), les températures au repos, le temps d'un calcul seul,
   puis dix tours de six calculs faits ensemble, chacun avec sa durée, le
   nombre de résultats justes (6 attendu) et les températures.
4. L'essai s'arrête seul si le processeur atteint 85 °C. B revient au menu.

Tout le reste doit marcher comme avant (manette, wifi, fichiers).
Explications : [COEURS.md](COEURS.md).

## Réseaux retenus (M26)

La clé contient maintenant `WIFI.SAV`, un fichier vide de 512 octets.

1. Connecte le wifi comme d'habitude : « RESEAUX WIFI », ton réseau, mot de
   passe, START.
2. Sur la page de résultat, appuie sur **Y** : « WIFI : RESEAU RETENU SUR LA
   CLE. RESEAUX RETENUS : 1 » doit s'afficher. Puis B.
3. Éteins la console, rallume-la et relance XenonOS. Quelques secondes après
   le menu, sans rien toucher : « WIFI : RECHERCHE D'UN RESEAU RETENU... »
   (l'écran se fige une dizaine de secondes), puis « WIFI : RECONNECTE,
   ADRESSE … ».

Pour effacer : menu « OUBLIER LES RESEAUX WIFI », A, A.

À savoir : la clé USB contient alors de quoi rejoindre ton wifi. Ne la prête
pas sans avoir d'abord oublié les réseaux.

## Wifi sans câble (M24)

1. Démarre sur XenonOS (titre « XENONOS M24 »), **câble Ethernet branché
   pour ce premier essai** : il me sert de témoin.
2. « RESEAUX WIFI », A, A, ton réseau, A, mot de passe, START.
3. L'écran doit finir par « ADRESSE DONNEE PAR LA BOX : … » et « XENONOS
   RESTE CONNECTE AU RESEAU. ». Il ne reste plus figé ensuite : B revient au
   menu, la manette répond.
4. Quand je te le demande, **débranche le câble Ethernet** : je continue
   alors à lire le journal et à piloter la console par le wifi seul.

Pour déconnecter le wifi : rouvrir « RESEAUX WIFI », ou éteindre.

## Adresse par le wifi et ping (M23)

Même marche que M22 : « RESEAUX WIFI », ton réseau, A, mot de passe, START.
Après les clés, l'écran doit ajouter :

```text
ADRESSE DONNEE PAR LA BOX : 192.168.x.y
n PING RECUS ET RENDUS EN VINGT SECONDES.
DECONNEXION FAITE.
```

L'écran reste figé une trentaine de secondes en tout. Pendant les vingt
secondes où la liaison est tenue, j'envoie moi-même des `ping` depuis le PC
vers l'adresse obtenue, que le noyau m'indique par le câble ; tu n'as rien à
faire. « LA BOX N'A PAS DONNE D'ADRESSE » signifierait que la connexion a
réussi mais pas la demande d'adresse.

## Connexion au wifi avec le mot de passe (M22)

1. Menu « RESEAUX WIFI », A, A : la liste s'affiche.
2. Amène le curseur `>` sur **ton** réseau, puis A : le clavier s'ouvre.
3. Tape le mot de passe de ton wifi (Y change de page : minuscules,
   majuscules, signes ; X efface), puis START.
4. L'écran reste figé quelques secondes, puis affiche le résultat attendu :

```text
ASSOCIATION ACCEPTEE PAR LA BOX.
MOT DE PASSE ACCEPTE : POIGNEE DE MAIN TERMINEE.
CLES INSTALLEES DANS LE MODULE : LIAISON CHIFFREE ETABLIE.
n TRAMES RECUES DU RESEAU EN TROIS SECONDES.
DECONNEXION FAITE.
```

La console se déconnecte ensuite d'elle-même : XenonOS ne sait encore rien
faire de la liaison. « LE MOT DE PASSE EST PROBABLEMENT FAUX » signifie que
la box n'a pas accepté notre preuve : vérifie la casse (minuscules en blanc,
majuscules en couleur).

Ton mot de passe ne quitte pas la console : il n'est ni envoyé par le câble,
ni gardé, et je ne peux pas lire l'écran pendant que tu le tapes. Je reçois
seulement des comptes : messages échangés, résultats, nombre de trames.

## Essai d'association au wifi (M21)

1. Menu « RESEAUX WIFI », A, A : la liste des réseaux s'affiche, avec un
   curseur `>` sur la première ligne.
2. Avec la croix, amène le curseur sur **ton** réseau, puis A.
3. L'écran reste figé quelques secondes, puis affiche le résultat :
   « ASSOCIATION ACCEPTEE PAR LA BOX », « PREMIER MESSAGE DE SECURITE
   RECU », « DECONNEXION FAITE ».

Aucun mot de passe n'est demandé : l'essai s'arrête avant la connexion. La
console émet cette fois vers ta box, quelques secondes. Ne choisis que ton
propre réseau.

Je ne vois ni la liste ni le nom choisi ; je reçois seulement le résultat
chiffré de chaque étape. À me rapporter : les lignes affichées, si elles
diffèrent de celles ci-dessus.

## Essai du clavier (M20)

Menu « ESSAI DU CLAVIER ». C'est un essai : tape n'importe quoi, **pas ton
vrai mot de passe**. Rien n'est gardé ni transmis.

- Croix : choisir un caractère. A : l'ajouter. X : effacer le dernier.
- Y : passer des minuscules aux majuscules, puis aux signes.
- START : valider (il faut au moins 8 caractères). B : annuler.

Les minuscules s'affichent en blanc, les majuscules en couleur, l'espace
comme un `_`. À la validation le menu revient, avec la ligne « CLAVIER : n
CARACTERES SAISIS, TEXTE EFFACE ».

À me rapporter : si le clavier est lisible et commode, si la différence de
couleur entre minuscules et majuscules se voit bien, et ce qui te gêne.

Pendant ce temps je vérifie par le réseau l'autotest des calculs de
chiffrement (M19), et que le noyau refuse bien de m'envoyer cet écran.

## Recherche des réseaux wifi (M18)

Démarrer la console sur XenonOS (titre « XENONOS M18 »), câble Ethernet
branché, et la laisser sur le menu. Je choisis « RESEAUX WIFI » et je le
valide par le réseau. L'écran reste figé une dizaine de secondes, puis une
page liste les réseaux entendus : nom, canal, signal, sécurité.

**C'est à toi de regarder cette page** : par discrétion envers tes voisins,
je ne lis pas les noms des réseaux, je ne reçois que leur nombre et leurs
caractéristiques. À me rapporter :

- si ton propre réseau wifi est dans la liste ;
- à peu près combien de réseaux s'affichent, comparé à ce que ton téléphone
  voit au même endroit ;
- si la page est lisible en entier (titre en haut, « B : RETOUR AU MENU » en
  bas).

Le module écoute sans rien émettre, et rien n'y est écrit.

## Lancement du micrologiciel du module wifi (M17)

Comme pour M16 : démarrer la console sur XenonOS (titre « XENONOS M17 »),
câble Ethernet branché, et la laisser sur le menu. Je choisis « ESSAI DU
MODULE WIFI » et je le valide par le réseau. Cette fois, si le programme
d'amorce du module répond, le noyau lance son micrologiciel. L'écran peut
rester figé une vingtaine de secondes, puis une quinzaine de lignes
« MODULE WIFI : … » apparaissent.

Rien n'est écrit dans le module : éteindre la console le remet dans son
état d'origine. Si le dashboard ne retrouvait pas le wifi au démarrage
suivant, débrancher la console du secteur une minute.

## Question au module wifi (M16)

Le menu a une entrée de plus : « ESSAI DU MODULE WIFI ». Il suffit de
démarrer la console sur XenonOS (titre « XENONOS M16 »), câble Ethernet
branché, et de la laisser sur le menu : je choisis l'entrée et je la valide
moi-même par le réseau, puis je lis la réponse.

Pour le faire à la main : choisir l'entrée, A, lire l'avertissement, A.
L'écran reste figé jusqu'à sept secondes, puis des lignes « MODULE WIFI : … »
apparaissent sous le menu. À me rapporter dans ce cas : une photo de ces
lignes.

Si la console se comportait ensuite bizarrement (manette, clé), l'éteindre
et la rallumer suffit : rien n'est écrit dans le module.

## Étude du wifi (M15)

Rien de nouveau à l'écran, sauf le titre « XENONOS M15 ». Il suffit de
démarrer la console sur XenonOS, câble Ethernet branché comme pour M14, et de
la laisser sur le menu : je lis alors moi-même, par le réseau, la description
que le module wifi donne de lui-même. Rien n'est envoyé au module.

## Essai du réseau (M14)

Il faut un câble Ethernet entre la console et la prise Ethernet du PC.

1. Branche le câble, démarre la console sur XenonOS comme d'habitude.
2. Sur le PC, une fenêtre du pare-feu Windows peut demander d'autoriser
   Python : accepte, en cochant aussi « réseaux publics ».
3. Attends environ une minute (le temps que Windows configure la carte).
4. Le journal du noyau doit arriver sur le PC ; je peux alors lire l'écran et
   appuyer sur les boutons à distance.

À me rapporter si rien n'arrive : si les voyants de la prise Ethernet de la
console et du PC s'allument, et si la fenêtre du pare-feu est apparue.

## Relevé des appareils USB (M13)

Menu « INFORMATIONS » : sous « APPAREILS USB », une ligne par appareil, par
exemple « USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE) ».

À me rapporter, de préférence par une photo : toutes les lignes de cette
liste. C'est ce qui dira quel module wifi équipe réellement ta console.

## Essai de la sauvegarde (M12)

La clé contient maintenant `COMETE.SAV`, un fichier vide de 512 octets.

1. Lance `COMETE.XOA`, ramasse au moins une étoile, puis percute un mur.
   Sous « PERDU ! » doit s'afficher « NOUVEAU RECORD ENREGISTRE SUR LA CLE ».
   (« NON ENREGISTRE » signifierait que la sauvegarde a échoué.)
2. Quitte avec B, **éteins la console**, puis relance tout.
3. Relance `COMETE.XOA` : « RECORD » doit afficher ton score dès le début.
4. Vérifie que la console redémarre normalement sur XenonOS et que
   l'explorateur montre toujours tous les fichiers : c'est la preuve que
   l'écriture n'a rien abîmé d'autre.

À me rapporter : le message affiché après le choc, si le record est toujours
là après extinction, et si la clé fonctionne comme avant.

## Essai des images (M11)

La clé contient maintenant `MIRE.BMP`, `ETOILE.BMP` et `TETE.BMP`.

1. Explorateur, `MIRE.BMP`, A : une mire doit remplir l'écran en une ou deux
   secondes, en se dessinant du bas vers le haut : barres de couleur, dégradé
   de gris, cercle blanc, cadre blanc d'un trait sur tout le tour.
2. B revient à la liste.
3. `ETOILE.BMP` et `TETE.BMP` s'affichent en petit au centre (agrandis 4 fois).
4. Lance `COMETE.XOA` : la comète est une boule claire et l'étoile a quatre
   branches, au lieu des carrés.
5. Facultatif : enregistre une photo en « Bitmap 24 bits » avec Paint, copie-la
   sur la clé et ouvre-la. Compte une trentaine de secondes pour une grande.

À me rapporter : si le cadre blanc de la mire est visible sur les quatre
côtés (sinon le téléviseur rogne l'image), si le cercle est bien rond, le
temps d'affichage, et l'aspect du jeu.

## Essai du son (M10)

Il faut un écran ou un appareil qui restitue le son de la console : en HDMI,
des haut-parleurs intégrés à l'écran ou un casque branché dessus.

1. Menu « ESSAI DU SON », A : quatre notes montantes doivent se faire
   entendre pendant environ une seconde. On peut recommencer.
2. Sous le menu, deux lignes grises apparaissent :
   « SON : QUATRE NOTES ENVOYEES », puis une seconde et demie plus tard
   « SON : POSITION … PUIS … » suivie de « (LE CONTROLEUR LIT) » ou
   « (INCHANGEE) ».
3. Lance `COMETE.XOA` : deux notes au début, deux à chaque étoile, trois
   notes graves au choc.

À me rapporter : si tu entends les notes, si le son est propre ou haché, la
ligne « SON : POSITION … » en entier (une photo suffit), et comment ton écran
restitue le son (haut-parleurs, casque, aucun).

## Essai du jeu (M9)

La clé contient maintenant aussi `COMETE.XOA`.

1. Menu « FICHIERS DE LA CLE USB », `COMETE.XOA`, A, puis A pour confirmer.
2. Un terrain entouré de murs apparaît, avec une comète claire qui avance
   vers la droite et une étoile jaune.
3. Dirige la comète à la croix ou au stick gauche ; chaque étoile ramassée
   augmente le score et allonge la traînée bleue.
4. Un choc affiche « PERDU ! » : START rejoue, B quitte et revient à
   l'explorateur avec « PROGRAMME TERMINE, RESULTAT n » (meilleur score).

À me rapporter, de préférence par une photo en cours de partie :

- les deux nombres en haut à droite, « EFFACER nnnn MS  DECOR nnnn MS » :
  c'est la mesure de la vitesse de dessin de la console ;
- si le mouvement est régulier ou saccadé, et s'il y a du scintillement ;
- si le terrain est entièrement visible ou rogné par le téléviseur ;
- si le menu texte réapparaît correctement après avoir quitté le jeu.

## Essai d'un programme (M8)

La clé contient maintenant `BONJOUR.XOA` et `LISEZMOI.TXT` à sa racine.

1. Menu « FICHIERS DE LA CLE USB », descends sur `BONJOUR.XOA`, appuie sur A.
2. Un écran de confirmation rappelle qu'un programme a tous les droits :
   A pour lancer.
3. Le programme affiche « BONJOUR DEPUIS UN PROGRAMME ! », la première ligne
   de `LISEZMOI.TXT`, un compteur de temps qui avance, les boutons pressés
   et le nombre d'appuis.
4. B quitte le programme : le noyau affiche « PROGRAMME TERMINE, RESULTAT n »
   (n = nombre d'appuis), puis B ramène à la liste.
5. Facultatif : relance-le et maintiens BACK, START, LB et RB ensemble ;
   « PROGRAMME INTERROMPU DEPUIS LA MANETTE » doit s'afficher.

À me rapporter : ce qui s'affiche à chaque étape, un écran figé (à quel
moment), ou un écran rouge (en photo).

## Essai des fichiers (M7)

1. Au démarrage, sous le menu « XENONOS M7 », une ligne verte
   « CLE USB <nom> : n MO » doit apparaître (ou « ECHEC CLE USB : code »).
2. Choisis « FICHIERS DE LA CLE USB » : la liste doit montrer
   BadUpdatePayload, Content et xenon.elf, avec la taille du fichier.
3. Entre dans un dossier avec A, reviens avec B.
4. Ouvre `xenon.elf` : la taille et un début commençant par « .ELF ».
5. B à la racine ramène au menu.

À me rapporter : le nom et la taille affichés pour la clé, ce que montre la
liste, et tout message d'erreur. Rien n'est écrit sur la clé.

## Essai du menu (M6)

1. Allume la manette sans fil (bouton Guide). Le menu « XENONOS M6 » doit être
   affiché, avec « MANETTE CONNECTEE » en dessous.
2. **Voyant** : regarde si l'anneau de la manette cesse de clignoter et garde
   un seul voyant allumé.
3. **Navigation** : la croix ou le stick gauche déplace le « > » ; A valide.
4. **Essai de la manette** : essaie les boutons non encore vérifiés (croix,
   START, BACK, GUIDE, clic du stick droit, gâchettes sur la ligne du bas),
   puis BACK et START ensemble pour revenir.
5. **Informations** : B pour revenir.
6. **Essai de l'écran d'erreur** : A pour confirmer. Un écran rouge
   « EXCEPTION 00000700 », « PROGRAMME » doit apparaître. Il faut ensuite
   éteindre avec le bouton de la console, puis relancer.
7. **Éteindre la console** : A pour confirmer ; la console doit s'éteindre.

À me rapporter : ce qui marche, ce qui ne réagit pas, et une photo de l'écran
rouge s'il apparaît.

## Essai normal (M5)

Branche une manette filaire sur une prise USB, ou allume une manette sans fil
déjà associée à la console.

1. Le texte commence par « XENONOS M5 » ; le compteur avance en bas.
2. Après « USB : DEMARRAGE DES CONTROLEURS », pour chaque appareil : une ligne
   verte « USBn PORT p : APPAREIL … » puis « IDENTITE xxxx:yyyy CLASSE zz ».
   **Ces lignes IDENTITE m'intéressent toutes.**
3. Pour la manette : « MANETTE FILAIRE, ENTREE 81 » ou
   « RECEPTEUR DE MANETTES SANS FIL, ENTREE 81 ».
4. Appuie sur des boutons : jusqu'à quatre lignes grises « PAQUET … », puis
   une ligne « MANETTE : A » à chaque changement, « MANETTE : RELACHEE »
   quand tout est relâché. Les gâchettes (LT, RT) et les sticks (G, D)
   bougent sur la ligne du bas.

À me rapporter, de préférence par une photo : les lignes IDENTITE, toute
ligne « ECHEC … » avec son code, les lignes PAQUET, et si les boutons
affichés correspondent à ceux que tu presses. Avec une manette sans fil,
dis-moi si rien ne s'affiche quand tu l'allumes.

## Essai de faute volontaire (facultatif mais utile)

Le kit contient aussi `xenon-crashtest.elf`. Pour l'essayer, copie-le sur la
clé **sous le nom `xenon.elf`** à la place du noyau normal. Il fait défiler
des lignes numérotées, puis provoque une faute à dix secondes. Tu dois voir
un écran rouge « EXCEPTION 00000700 » puis « PROGRAMME ». Si l'écran reste
figé sur les lignes d'essai, le rapport d'erreur ne fonctionne pas : dis-le-moi.
Remets ensuite le `xenon.elf` normal sur la clé.

## Ce qu'il faut me rapporter

- Le message est apparu, ou l'écran est resté sur XeLL, ou il est devenu noir.
- Le dernier message XeLL visible avant le changement, si possible.
- Le branchement vidéo utilisé (HDMI, VGA ou composite) et la version de XeLL.

Une photo du message XenonOS suffit en cas de succès. Si tu photographies XeLL,
masque les CPU/DVD keys et autres identifiants. Un écran XeLL figé ne prouve
pas que le noyau est lancé : il peut s'agir d'un refus de la géométrie ou d'une
faute avant le dessin. Ne pas essayer de corriger cela avec un outil de flash.
