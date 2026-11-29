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
