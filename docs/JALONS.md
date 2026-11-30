# Jalons

Chaque jalon a été compilé et testé sur PC, puis essayé sur une Xbox 360 Slim
« Trinity ». La colonne de droite dit ce qui a réellement été constaté sur la
console, et comment. Le détail de chaque essai est dans
[VALIDATION.md](VALIDATION.md).

| Jalon | Contenu | État sur la Trinity de l'utilisateur |
| --- | --- | --- |
| M1 | Premier message à l'écran | Confirmé le 29 novembre 2026 |
| M2 | Compteur de secondes | Confirmé le 29 novembre 2026 (« il avance ») |
| M3 | Console texte défilante, rapport d'exception | Texte et compteur confirmés le 29 novembre 2026 ; rapport d'exception non essayé |
| M4 | Détection des appareils USB | Confirmé par photo le 29 novembre 2026 |
| M5 | Identification des appareils, lecture de la manette | **Échec sur console** : aucun appareil ne répond (photo du 29 novembre 2026) |
| M5.1 | M5 corrigé, avec diagnostic à l'écran et contrôle PCI | Manette sans fil lue : confirmé par photo le 29 novembre 2026 |
| M6 | Menu à la manette, voyant, écran d'erreur à la demande, extinction | Confirmé le 29 novembre 2026 (« tout fonctionne ») |
| M7 | Lecture seule de la clé USB : FAT32, explorateur de fichiers | Confirmé le 29 novembre 2026 (« fichiers affichés ») |
| M8 | Chargement et lancement de programmes `.XOA` depuis la clé | Confirmé le 29 novembre 2026 (« il fonctionne ») |
| M9 | Dessin graphique pour les programmes, jeu `COMETE.XOA` | Confirmé le 29 novembre 2026 (« il est fluide ») |
| M10 | Son : notes, essai dans le menu, bruitages du jeu | Confirmé le 29 novembre 2026 (« j'entends ») |
| M11 | Images BMP : visionneuse, service pour les programmes, dessins du jeu | Confirmé le 29 novembre 2026 (« tout s'affiche ») |
| M12 | Sauvegarde : réécriture d'un fichier `.SAV` existant, record du jeu | Confirmé le 29 novembre 2026 (« record gardé »), clé contrôlée depuis le PC |
| M13 | Liste des appareils USB dans « INFORMATIONS » (dont le module wifi, non géré) | Observé par le réseau le 29 novembre 2026 |
| M14 | Ethernet : journal du noyau vers le PC, commandes depuis le PC | Observé depuis le PC le 29 novembre 2026 |
| M15 | Étude du wifi, étape 1 : description des appareils USB lue par le réseau ; commandes numérotées avec accusé de réception | Observé depuis le PC le 29 novembre 2026 ; la fin des longues réponses se perd parfois en route |
| M16 | Étude du wifi, étape 2 : une question au module wifi (« dans quel état es-tu ? ») depuis le menu ; journal réseau espacé | Observé depuis le PC le 29 novembre 2026 : le module répond, c'est son programme d'amorce ; le journal perd encore des lignes |
| M17 | Étude du wifi, étape 3 : lancement du micrologiciel du module depuis le menu ; journal envoyé aussi directement au PC | Observé depuis le PC le 29 novembre 2026 : **le micrologiciel du module tourne**, initialisation acceptée ; le journal arrive entier |
| M18 | Étude du wifi, étape 4 : recherche des réseaux en écoute seule, page de résultats | Observé depuis le PC le 29 novembre 2026 : 8 réseaux entendus ; l'utilisateur confirme que son réseau y figure |
| M19 | Étude du wifi, étape 5a : calculs cryptographiques de WPA2, autotest | Autotest bon sur la console, lu depuis le PC le 29 novembre 2026 |
| M20 | Clavier à l'écran pour le mot de passe (essai) ; écrans privés non transmis au PC | Refus de transmission observé le 29 novembre 2026 ; l'utilisateur juge le clavier suffisant pour l'instant |
| M21 | Étude du wifi, étape 5c : choix d'un réseau dans la liste, essai d'association sans mot de passe, voie de données | Observé depuis le PC le 29 novembre 2026 : association acceptée par une box, premier message de sécurité reçu, déconnexion faite |
| M22 | Étude du wifi, étape 5b : mot de passe au clavier, poignée de main WPA2, clés remises au module, puis déconnexion | Observé depuis le PC le 29 novembre 2026 : **connexion WPA2 réussie**, clés acceptées, 5 trames reçues, déconnexion faite |
| M23 | Étude du wifi, étape 6 : adresse demandée à la box (DHCP), réponse au ping pendant vingt secondes | Observé depuis le PC le 29 novembre 2026 : adresse obtenue, **8 ping sur 8 rendus par le wifi** |
| M24 | Wifi durable : la liaison reste établie, le journal et les commandes passent par elle, le câble devient facultatif | Observé le 29 novembre 2026 : liaison gardée, ping et commandes par le wifi ; **le journal ne passe pas par le wifi** |
| M25 | Correction USB et compteurs de diagnostic pour le journal par le wifi | Observé avec M26 le 29 novembre 2026 : **le journal passe par le wifi**, aucun envoi échoué |
| M26 | Réseaux wifi retenus sur la clé (`WIFI.SAV`), reconnexion au démarrage, oubli | Observé le 29 novembre 2026 : réseau retenu, **reconnexion seule au démarrage** ; l'oubli a été observé avec M28 |
| M27 | Les cinq autres fils du processeur entrent dans le noyau et font un calcul d'essai ; lecture des températures ([COEURS.md](COEURS.md)) | Observé depuis le PC le 29 novembre 2026 : **6 fils actifs, six calculs ensemble en 573 ms contre 337 ms pour un seul**, températures lues |
| M28 | Répartiteur de tâches : le noyau confie un travail au fil libre le mieux placé ; la clé du wifi est calculée par un autre fil pendant l'échange avec la box | Observé depuis le PC le 29 novembre 2026 : **clé calculée par le fil 2, connexion réussie** ; durée du calcul non relevée |
| M29 | Un programme lancé depuis la clé tourne sur un autre fil ; ses demandes (écran, manette, son, fichiers) sont exécutées par le fil du noyau, qui reste vivant | Observé depuis le PC le 30 novembre 2026 : **programmes lancés sur les fils 2 puis 3**, texte affiché par le noyau ; vitesse du jeu non mesurée |
| M30 | Police complète (minuscules, signes, accents français) ; dessin dans une image cachée, recopiée à l'écran une fois complète | Observé depuis le PC le 30 novembre 2026 : image cachée utilisable, programme lancé ; aspect à l'écran rapporté par l'utilisateur seulement |
| M31 | Effacement et copie d'image répartis sur les fils libres, avec mesure dans « ESSAI DES COEURS » | Observé depuis le PC le 30 novembre 2026 : **copie d'image 1,7 à 2,1 fois plus rapide à cinq fils ; remplissage sans gain** |
| M32 | Lecteur de disque en lecture seule : CD et DVD de données (ISO 9660, noms longs Joliet) dans l'explorateur ([DISQUE.md](DISQUE.md)) | Observé depuis le PC le 30 novembre 2026 (M32B) : **CD de données lu et listé, sans échange de clé** ; CD audio refusé comme il se doit ; DVD non essayé |
| M33 | (réservé : disque dur interne en lecture seule, en attente d'une décision de l'auteur) | Non commencé |
| M34 | Lanceur graphique : grille de douze cases à pictogrammes, barre d'état, bande de messages ([LANCEUR.md](LANCEUR.md)) | Rapporté par l'utilisateur le 30 novembre 2026 : **la grille s'affiche et tout fonctionne** ; le noyau vu en M34 depuis le PC |
| M35 | Repos des fils qui attendent (indices au processeur, sans sommeil) ; volet système sur le bouton guide pendant un programme | Rapporté par l'utilisateur le 30 novembre 2026, sur la console Corona : **le volet s'ouvre** ; repos mesuré : **processeur 4 à 6 °C plus frais** en trois minutes |
