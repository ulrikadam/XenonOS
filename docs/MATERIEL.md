# Le matériel de la console : ce que le noyau en gère (M39)

Le 30 novembre 2026 l'utilisateur a demandé, avant d'ajouter d'autres
formats de fichiers, de « gérer tout le matériel à 100 % : cpu, gpu, ram,
etc. ». Ce document dit où on en est, pièce par pièce, et dans quel ordre
avancer. Il sera tenu à jour à chaque jalon.

## L'inventaire à l'écran (M39)

Page « Informations », puis **X** : la console dit elle-même de quoi elle
est faite. Tout est lu, rien n'est réglé.

| Ligne | D'où vient l'information |
| --- | --- |
| Processeur | son registre de version (une instruction) ; le nom de la génération en est déduit |
| Carte | version du processeur et révision du pont PCI |
| Puce graphique | son numéro, dans ses registres de description |
| Image | ce que XeLL a réglé avant de lancer le noyau |
| Câble | question 0x0F au contrôleur d'alimentation (lecture seule) |
| Températures | question 0x07 au même contrôleur |
| Lecteur, disque dur | les mêmes questions que leurs pages (« qui es-tu ») |
| Appareils internes | registres de description : pont, puce graphique, deux ports SATA, quatre fonctions USB |

La génération de la carte n'est connue qu'à moitié : distinguer une
Trinity d'une Corona demande d'interroger la puce de sortie vidéo, ce que
le noyau ne fait pas. Le détail de chaque appareil (identité, genre) part
dans le journal réseau.

Seuls les registres de description que le code de référence (libxenon)
touche lui-même sont lus. Ceux du réseau, du son, de la mémoire flash et
du contrôleur d'alimentation existent, mais leur adresse n'est pas dans
ce code : elle n'est pas devinée.

**X** sur cette page lance l'**essai de la mémoire** : 416 Mo (de 32 Mo à
448 Mo), par morceaux de 16 Mo confiés aux fils libres du processeur.
Chaque mot est écrit avec une valeur tirée de sa place, relu, puis de
même avec tous ses bits inversés. Ne sont pas testés : le noyau et ses
images (les 32 premiers Mo), la zone où XeLL réside et l'image de l'écran
(au-delà de 448 Mo). La taille de la mémoire elle-même n'est pas mesurée :
512 Mo sur toutes les consoles de ce modèle.

## État, pièce par pièce

« Géré » veut dire : le noyau s'en sert vraiment. « Laissé » : le noyau
vit avec ce que XeLL a réglé avant lui.

| Pièce | Géré aujourd'hui | Pas géré |
| --- | --- | --- |
| **Processeur** (M55 à M59 : traduction d'adresses par un bouton, et programmes « protégés » sans droits, [PROTECTION.md](PROTECTION.md) ; confirmé sur la console avec M59) | les 6 fils, un répartiteur de tâches, repos par indices ; depuis M40 : calcul à virgule et vectoriel allumés, minuterie par interruption (dès le démarrage depuis M41) ; M41 et M42 : vrai sommeil des six fils, qui fonctionne mais ne refroidit pas la console (éteint par défaut) | interruptions des appareils ([EXCEPTIONS.md](EXCEPTIONS.md)), vitesse et tension ; un noyau entièrement en 64 bits reste de côté. Depuis M61 : copies en 64 bits ([COEURS.md](COEURS.md)) ; M63 : programmes sur plusieurs fils (3,31 fois plus vite avec quatre fils, mesuré sur un calcul) |
| **Mémoire** | zones fixes ; essai de 416 Mo ; M44 : carte des zones vérifiée au démarrage, 192 Mo distribués à la demande, au noyau comme aux programmes ([MEMOIRE.md](MEMOIRE.md)) | mesure de la taille (rien ne la donne : elle vient du modèle), protection entre programmes (demande la traduction d'adresses) |
| **Puce graphique** | l'image telle que XeLL l'a réglée ; dessin par le processeur ; M46 : image affichée et retour d'image lus, cadence mesurée, dessins montrés entre deux images ([PUCE-GRAPHIQUE.md](PUCE-GRAPHIQUE.md)) ; M48 : première étape de la 3D, à l'essai ([3D.md](3D.md)) | changement de définition, toute accélération (2D, 3D), vidéo |
| **Son** | sortie stéréo 48 kHz | réglages de sortie, entrée micro |
| **USB** | vitesse normale (12 Mbit/s) : manettes avec et sans fil, clavier, clé, module wifi ; M43 et M43B : la clé à haute vitesse (480 Mbit/s), à la demande ; mesuré le 30 novembre 2026 sur une prise arrière : 13 170 Ko par seconde contre 725 ; M44 : toute seule au démarrage quand la clé est sur une prise arrière | haute vitesse au démarrage clé à l'avant, et pour autre chose que la clé, souris, concentrateurs, casques, Kinect, unités mémoire |
| **Lecteur de disque** | CD et DVD de données, CD audio | ouverture du tiroir, DVD vidéo, disques de jeu (exclus par règle) |
| **Disque dur** | lecture seule | écriture (exclue tant que l'utilisateur ne la demande pas), transferts rapides |
| **Réseau par câble** | oui | — |
| **Wifi** | écoute, connexion WPA2, adresse automatique | WPA3, réseaux d'entreprise |
| **Contrôleur d'alimentation** | extinction, températures, câble ; M45 : horloge lue, bouton d'alimentation, télécommande et tiroir écoutés ([ALIMENTATION.md](ALIMENTATION.md)) | tout ce qui est un ordre : réglage de l'horloge, voyants, ouverture du tiroir, redémarrage, **ventilateurs** |
| **Mémoire flash** | jamais touchée, par règle | — |
| **Sortie vidéo** | laissée | choix de la définition et du mode |

## Ordre proposé

1. **Inventaire** (M39, ce jalon) : savoir ce qu'il y a dans chaque console.
2. **Processeur, les fondations**, en trois temps :
   - M40 : calcul à virgule et vectoriel allumés ; minuterie par
     interruption, à l'essai ([EXCEPTIONS.md](EXCEPTIONS.md)) ;
   - ensuite, si l'essai est bon : minuterie allumée dès le démarrage,
     puis vrai sommeil des fils qui attendent, réveillés par elle ;
   - enfin les interruptions des appareils (USB, retour d'image), qui
     demandent de savoir parler au contrôleur d'interruptions.
3. **USB à haute vitesse** : la clé vingt à trente fois plus rapide
   (mesuré : dix-huit fois, voir [VALIDATION.md](VALIDATION.md)). Reste :
   le passage dès le démarrage, la clé à l'avant, des lectures plus grosses.
4. **Mémoire** : carte des zones, distribution à la demande (M44, voir
   [MEMOIRE.md](MEMOIRE.md)). La taille n'est pas mesurable : elle vient
   du modèle. La protection entre programmes est un autre chantier.
5. **Contrôleur d'alimentation, le reste** : ce qui se lit est fait en
   M45 (horloge, boutons, télécommande, tiroir). Ce qui s'ordonne
   (voyants, tiroir, horloge) attend une demande expresse.
6. **Puce graphique** : définition, retour d'image, puis accélération.
   C'est de loin le plus gros morceau ; libxenon contient un pilote 3D qui
   sert de référence.

« 100 % » ne sera pas atteint partout : la puce graphique n'est
documentée que par le travail d'amateurs, et certaines pièces (Kinect,
protection des disques de jeu) ne le sont pas du tout.

## Ce qui demande une décision de l'utilisateur

- **Ventilateurs** : le noyau peut en prendre la commande, mais une
  erreur fait surchauffer la console. Aujourd'hui le contrôleur les règle
  seul, et c'est sûr. À ne faire que sur demande expresse.
- **Vitesse et tension du processeur** : même remarque.
- **Écriture sur le disque dur** : exclue jusqu'ici.
- **Registres de la puce graphique** : un mauvais réglage donne un écran
  noir jusqu'au redémarrage, sans dégât connu.

## Relevé sur une console (30 novembre 2026)

| Élément | Valeur lue |
| --- | --- |
| Version du processeur | `00710800` (Vejle) |
| Révision du pont PCI | `60` |
| Puce graphique | `5841` |
| Câble | code `1F` : HDMI, aucun câble analogique |
| Pont PCI | `1414:5800`, genre `0604`, révision `60` |
| Contrôleur du disque dur | `1414:5803`, genre `0106` |
| USB 0, vitesse normale | `1414:5804`, genre `0C0310`, révision `0F` |
| USB 0, haute vitesse | `1414:5805`, genre `0C0320`, révision `01` |
| Mémoire, 32 à 448 Mo | 0 erreur, 0,84 seconde |
| État du processeur au démarrage | `MSR 00001000` : calcul à virgule éteint, mode 32 bits |

Les lignes de la puce graphique, du lecteur et du second contrôleur USB
n'ont pas atteint le PC ; laquelle des deux consoles a été relevée n'est
pas établi.
