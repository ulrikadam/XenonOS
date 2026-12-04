# Menu à la manette (M6, complété en M7)

> Depuis M34 le menu principal s'affiche comme une grille de cases :
> voir [LANCEUR.md](LANCEUR.md). Ce qui suit décrit le menu de texte, qui
> existe toujours dessous et garde les mêmes entrées dans le même ordre.

> M7 ajoute l'entrée « FICHIERS DE LA CLE USB », décrite dans
> [FICHIERS.md](FICHIERS.md). Le reste de cette page est inchangé.
>
> Entrées ajoutées depuis : « ESSAI DU SON » (M10, [SON.md](SON.md)) et
> « ESSAI DU MODULE WIFI » (M16, [WIFI.md](WIFI.md)). Cette dernière demande
> une confirmation, comme l'écran d'erreur et l'extinction : elle envoie une
> question au module wifi interne et affiche sa réponse sous le menu.
> « RESEAUX WIFI » (M18) demande aussi une confirmation, puis affiche une
> page de résultats que B referme.
> « FICHIERS DU DISQUE » (M32, [DISQUE.md](DISQUE.md)) ouvre le même
> explorateur sur le disque du lecteur.
> « FICHIERS DU DISQUE DUR » (M36, [DISQUE-DUR.md](DISQUE-DUR.md)) ouvre
> le même explorateur sur le disque dur interne, en lecture seule.
> « ESSAI DES COEURS » (M27, [COEURS.md](COEURS.md)) ouvre tout de suite
> une page d'essai que B referme.

## Ce que fait M6

Après le démarrage, l'écran affiche un menu piloté par la manette :

```text
XENONOS M6

> ESSAI DE LA MANETTE
  INFORMATIONS
  ESSAI DE L'ECRAN D'ERREUR
  ETEINDRE LA CONSOLE

CROIX OU STICK GAUCHE : CHOISIR     A : VALIDER
```

| Entrée | Effet |
| --- | --- |
| Essai de la manette | Affiche les boutons pressés ; BACK et START ensemble pour revenir |
| Informations | Résultat du test mémoire, mode vidéo, état du processeur ; B pour revenir |
| Essai de l'écran d'erreur | Après confirmation, exécute une instruction invalide : le rapport rouge de M3 doit apparaître |
| Éteindre la console | Après confirmation, demande l'extinction au contrôleur d'alimentation |

Les messages USB (appareil branché, manette connectée, échecs) s'affichent
sous le menu et disparaissent au prochain redessin. La ligne du bas garde le
compteur, les gâchettes et les sticks.

## Fonctionnement

- `kernel/menu.c` ne contient que du texte et des décisions : il reçoit l'état
  de la manette et renvoie l'action à exécuter. Une action n'est déclenchée
  que par un **nouvel** appui : un bouton maintenu n'agit qu'une fois, et
  après une déconnexion de la manette il faut relâcher puis rappuyer. Les deux
  actions sans retour demandent une confirmation sur un écran séparé.
- La console gagne un mode « page » : retour en haut, réécriture, puis
  effacement du reste. Seules les cellules modifiées sont redessinées.
- **Voyant de la manette.** À la connexion, le noyau envoie la commande de
  voyant du premier joueur par le point de sortie de la manette (valeurs de
  `usbctrl.c` de libxenon : `00 00 08 42 …` pour le sans-fil, `01 03 02` pour
  le filaire). C'est le premier envoi de données vers un appareil USB.
- **Extinction.** `kernel/smc.c` envoie au contrôleur d'alimentation (SMC,
  registres `0xea001080` et `0xea001084`) le message `82 01`, comme
  `xenon_smc_power_shutdown` de libxenon. Rien de persistant n'est écrit.

## Limites

- Rapporté fonctionnel sur la console le 29 novembre 2026 (voir
  VALIDATION.md), sans détail par entrée.
- Si le voyant ne se fixe pas, la manette reste utilisable : seule l'entrée
  est nécessaire au menu.
- Si l'extinction échoue, le menu affiche un message et reste utilisable ;
  le bouton d'alimentation fonctionne toujours.
- Une seule manette, la première connectée.
