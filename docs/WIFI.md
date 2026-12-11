# Wifi

**XenonOS rejoint les réseaux WPA2 par le module wifi interne de la console
et garde la liaison** (M22 à M24, puis M26, M102, M107 ; depuis V1.41.0, à
haute vitesse quand la clé y est). Ce document a commencé comme une étude :
le 29 novembre 2026, l'utilisateur a demandé « la gestion du wifi », a
d'abord choisi l'Ethernet (M14), puis a demandé d'étudier le wifi (« Oui,
étudie le wifi »), en sachant que l'issue était incertaine. Il dit ce qui a
été établi, par quelle source, dans l'ordre où cela s'est fait ; ce que le
pilote ne fait pas est à la fin.

## Ce que le noyau fait aujourd'hui

- **M13.** L'écran « INFORMATIONS » liste les appareils USB identifiés. Sur
  la console de l'utilisateur, lu par le réseau le 29 novembre 2026 :

  ```text
  USB1 PORT 1 : 0781:5581  CLE USB
  USB1 PORT 3 : 045E:0765  MODULE WIFI (NON GERE)
  USB1 PORT 4 : 045E:02A9  RECEPTEUR DES MANETTES
  ```

- **M15.** Le noyau garde ce que chaque appareil a répondu aux questions
  standard posées à tout appareil USB (descripteur d'appareil, 18 octets, et
  descripteur de configuration, 192 octets au plus), et l'envoie au PC en
  réponse à la commande réseau `USB` (voir [RESEAU.md](RESEAU.md)). C'est ce
  qui dira quelles voies de communication (« points de terminaison ») le
  module wifi propose réellement.

- **M16.** Entrée de menu « ESSAI DU MODULE WIFI », avec confirmation. Le
  noyau active alors le module (demande USB standard), ouvre sa voie de
  commande et lui pose **une** question, la commande `FUNC_INIT` de 12 octets
  (`CE FA 0D F0  A9 00 08 00  01 00 00 00`), puis lit jusqu'à trois réponses
  de 64 octets au plus, deux secondes d'attente chacune. Il affiche chaque
  réponse en hexadécimal et conclut :

  ```text
  MODULE WIFI : USB1 PORT 3
  MODULE WIFI : REPONSE 1, 12 OCTETS
    CEFA0DF0A980080001000000
  MODULE WIFI : MICROLOGICIEL EN MARCHE
  ```

  ou `PROGRAMME D'AMORCE, MICROLOGICIEL NON LANCE` (8 octets dont le premier
  mot vaut 1), `QUESTION ENVOYEE, AUCUNE REPONSE`, `REPONSE NON RECONNUE`,
  `ECHEC ACTIVATION / ENVOI / LECTURE` suivi d'un code, `ABSENT`, ou
  `VOIE DE COMMANDE INTROUVABLE`. (L'exemple ci-dessus vient du module
  simulé sur PC, pas de la console.)

- **M17.** La même entrée va plus loin : si, et seulement si, le programme
  d'amorce vient de répondre, le noyau envoie le message de lancement de 16
  octets (`MRVL`, puis un octet à 1), lit jusqu'à quatre messages (trois
  secondes d'attente chacun) en guettant l'événement 7 « initialisation
  terminée », puis renvoie `FUNC_INIT`, cette fois comme vraie commande, et
  attend sa réponse. Tous les messages échangés sont affichés (`ENVOI`,
  `RECU`), puis la conclusion : `PROGRAMME D'AMORCE, PUIS MICROLOGICIEL
  LANCE`, `INITIALISATION, RESULTAT 0000`, ou bien `LANCEMENT DEMANDE, NON
  CONFIRME`, `PAS DE REPONSE A L'INITIALISATION`, `MICROLOGICIEL DEJA EN
  MARCHE`. Si le micrologiciel tourne déjà, le message de lancement n'est
  pas envoyé.

- **M18.** Nouvelle entrée « RESEAUX WIFI », avec confirmation. Le noyau
  lance le micrologiciel si besoin, puis envoie au module, comme le pilote
  Linux : la lecture de ses caractéristiques (commande `0003`), la mise en
  marche de son récepteur (`0028`, valeur `00010013`), et quatre commandes de
  recherche (`0006`) couvrant les canaux 1 à 13. La recherche est
  **passive** : sur chaque canal le module écoute 200 millisecondes les
  balises que les box émettent d'elles-mêmes, et n'émet rien. Le résultat
  s'affiche sur une page : nom, canal, force du signal, type de sécurité,
  du plus fort au plus faible ; B revient au menu.

  ```text
  RESEAUX WIFI

  NOM                               CANAL  SIGNAL    SECURITE
  MAISON-TEST                        06    -48 DBM   WPA2
  (NOM CACHE)                        09    -62 DBM   WPA
  ```

  (Exemple tiré du module simulé.) Les noms s'affichent en majuscules, et
  les caractères hors ASCII en `?` : c'est la police du noyau.

Tant que ces entrées ne sont pas validées, le module est seulement identifié :
aucune donnée ne lui est envoyée au-delà des questions standard. Le
micrologiciel lancé ne reste en marche que jusqu'à l'extinction : rien n'est
écrit dans le module.

Répartition dans le code : `kernel/usb.c` ne fait que transporter des
messages de 64 octets au plus sur la voie de commande ; ce qui est dit au
module est décidé dans `kernel/wifi.c`.

## Ce que le module dit de lui-même (lu sur la console)

Lu par la commande `USB` le 29 novembre 2026, deux fois :

| Élément | Valeur |
| --- | --- |
| Identifiant | `045E:0765`, version `10.20` |
| Norme annoncée | USB 2.0 (relié ici en « pleine vitesse », 12 Mbit/s) |
| Configuration | une seule, alimentée par la console, 500 mA au plus |
| Interface | une seule, classe « constructeur » `FF/FF/FF` |
| Voies | six, toutes « en bloc », paquets de 64 octets : n° 1, 2 et 3, chacune en sortie et en entrée |

C'est exactement la disposition qu'attend le pilote Linux `mwifiex` décrit
plus bas : voie 1 pour les commandes et les événements, voies 2 et 3 pour
les données. Rien ne contredit donc les sources ; et le noyau sait déjà
conduire des voies « en bloc », puisque c'est ainsi qu'il lit la clé.

## Ce que disent les sources publiées

Pages consultées le 29 novembre 2026. Rien de ce qui suit n'a été vérifié sur
la console, sauf l'identifiant du module.

- **Le module.** Le module wifi interne de la Slim (modèle 1400) est décrit
  comme un Marvell 88W8786U sur USB 2.0, d'identifiant `045e:0765`
  (TechInfoDepot, « Microsoft Xbox 360 Slim Internal Wireless Module
  (1400) »). L'identifiant est confirmé sur la console (ci-dessus).
- **Aucun pilote dans libxenon ni XeLL** : leurs pilotes réseau ne concernent
  que l'Ethernet.
- **Un correctif Linux existe** : dépôt `Free60Project/linux-xbox360-wifi`,
  fichier `0001-mwifiex-xbox360-88w8786u.patch`, qui adapte le pilote Linux
  `mwifiex` à ce module. D'après ce correctif et son mode d'emploi :
  - le module **exécute le micrologiciel rangé dans sa propre mémoire** ;
    aucun fichier de micrologiciel n'est chargé depuis l'hôte ;
  - pour savoir dans quel état il est, l'hôte envoie une commande
    `FUNC_INIT` de 12 octets ; le programme d'amorce répond 8 octets dont le
    premier mot vaut 1, un micrologiciel déjà lancé répond par une réponse de
    commande ou un événement ;
  - si c'est le programme d'amorce, un message de 16 octets (`MRVL`, puis un
    octet à 1) lance le micrologiciel, qui répond par un accusé de 8 octets
    puis l'événement « initialisation terminée » (7) ;
  - mise en garde du correctif : ne jamais envoyer ce message `MRVL`, ni un
    paquet sans en-tête, à un micrologiciel déjà lancé — cela bloque sa voie
    de communication ;
  - ce micrologiciel ne connaît que l'ancienne commande de recherche de
    réseaux, et refuse la mise en veille et le réglage du mode de réseau ;
  - l'exemple du mode d'emploi passe par `wpa_supplicant` : la poignée de
    main WPA2 serait donc faite par l'hôte, pas par le module (déduction, le
    texte ne le dit pas expressément) ;
  - le mode d'emploi montre un journal de démarrage, mais **ne dit pas** si
    la recherche de réseaux, la connexion ou l'échange de données ont
    fonctionné. Le correctif n'a ni date ni auteur nommé.
- **Le protocole `mwifiex`** (sources Linux, branche principale,
  `drivers/net/wireless/marvell/mwifiex`) :
  - voies USB : n° 1 pour commandes et événements (en bloc ou en
    interruption, selon le descripteur), n° 2 pour les données, n° 3 pour une
    seconde voie d'émission ;
  - chaque message de la voie 1 commence par un mot de 4 octets, octet de
    poids faible en premier : `F00DFACE` commande ou réponse, `BEEFFACE`
    événement (suivi du numéro d'événement sur 4 octets) ; `BEADC0DE` marque
    les données ;
  - une commande : numéro (16 bits), taille (16), numéro d'ordre (16),
    résultat (16), puis ses paramètres ; la réponse reprend le numéro avec le
    bit `8000` ;
  - quelques numéros : `0003` caractéristiques du module (dont son adresse
    matérielle et sa version), `0006` recherche de réseaux, `0012`
    association, `004D` adresse matérielle, `005E` clés, `00A9`
    initialisation, `00AA` arrêt.

Un rapport de bogue du noyau Linux (211497) concerne un 88W8786U d'identifiant
générique `1286:203c` ; il ne dit rien du module de la console.

## Ce que cela change

Le premier obstacle redouté — trouver un micrologiciel diffusable — est
tombé : le module porte le sien, et XenonOS l'a lancé (M17). Le correctif
s'est montré exact sur tout ce qui a pu être vérifié jusqu'ici. Il reste un
travail long (recherche de réseaux, puis surtout la sécurité WPA2), mais
chaque étape est un essai précis, observable par le réseau.

## Étapes

1. **Examiner le module** (M15, fait le 29 novembre 2026) : lire ses
   descripteurs par la commande `USB`. Lecture seule.
2. **Sonder son état** (M16, fait le 29 novembre 2026) : ouvrir sa voie de
   commande, envoyer la commande `FUNC_INIT`, lire la réponse. **Résultat sur
   la console : le module répond 8 octets `01 00 00 00 00 00 00 00`.** C'est
   son programme d'amorce, et c'est exactement ce qu'annonçait le correctif :
   sa première affirmation vérifiable est confirmée. Le micrologiciel n'est
   donc pas lancé quand XenonOS démarre ; il faut le lancer (étape 3).
3. **Lancer le micrologiciel** (M17, fait le 29 novembre 2026) : message
   `MRVL` quand c'est le programme d'amorce qui répond, attente de
   l'événement 7, puis initialisation. **Résultat sur la console : accusé de
   réception `B2 AD A9 B3 01 01 00 00`, événement 7, puis réponse à
   l'initialisation avec le résultat 0. Le micrologiciel du module tourne
   sous XenonOS**, jusqu'à l'extinction. Redemandé aussitôt, le module
   répond comme micrologiciel et le noyau ne renvoie pas `MRVL`.
   Reste à lire les caractéristiques du module, ce qui demande des messages
   de plus de 64 octets (réserve de mémoire USB à agrandir). Sa réponse
   contient son adresse matérielle : à masquer.
4. **Chercher les réseaux** (M18, fait le 29 novembre 2026) : ancienne
   commande de recherche, en écoute seule, et affichage des noms.
   **Résultat sur la console : le micrologiciel (version 12.135.3.p43,
   capacités `00000BF3`, deux antennes) accepte les trois commandes telles
   que Linux les construit, et la recherche a entendu 8 réseaux**, sur les
   canaux 1, 6 et 11. Reste à confirmer par l'utilisateur, qui seul voit les
   noms : que son réseau y figure, et que 200 ms par canal suffisent.
5. **Se connecter** : association, puis WPA2. Demandé par l'utilisateur le
   29 novembre 2026 (« Oui, la connexion »), sans garantie d'aboutir.
   Découpage :
   - **5a. Les calculs** (M19, fait et testé sur PC) : `kernel/crypto.c`
     contient SHA-1, HMAC-SHA1, PBKDF2, la fonction de dérivation de la
     norme, AES-128 et l'enveloppement de clé AES, écrits d'après les
     spécifications publiques. La commande réseau `INFO` rapporte un
     autotest (`CHIFFREMENT : AUTOTEST 0`), pour vérifier les mêmes calculs
     sur le processeur de la console. Ce code n'est pas protégé contre les
     attaques par mesure de temps : il sert à rejoindre son propre réseau.
   - **5b. La poignée de main** (M22, fait le 29 novembre 2026 : **connexion
     WPA2 réussie sur la console**, clés acceptées par le module, cinq
     trames reçues ensuite, déconnexion faite). `kernel/wpa.c` tient le rôle de l'appareil
     dans l'échange à quatre messages : il reçoit le message 1, calcule les
     clés, envoie le message 2 avec la preuve qu'il connaît le mot de passe,
     vérifie la preuve de la box dans le message 3, en extrait la clé de
     groupe, et accuse réception par le message 4. Sur la page des réseaux,
     **A ouvre le clavier** pour le mot de passe, puis le noyau : calcule la
     clé maîtresse, s'associe, mène la poignée de main par la voie de
     données, remet les deux clés au module (commande `005E`), compte les
     trames reçues pendant trois secondes, et **se déconnecte**, car il ne
     sait encore rien faire de la liaison. X garde l'essai sans mot de passe.
     Seul le chiffrement AES (CCMP) est accepté, pour nos trames comme pour
     celles du groupe. Si la box ne répond pas à notre preuve, l'écran dit
     que le mot de passe est probablement faux.
     Le mot de passe, la clé maîtresse et les clés de session sont effacés
     dès qu'ils ont servi ; rien de tout cela n'est affiché ni journalisé.
   - **5c. L'association et la voie de données** (M21, écrit et testé sur PC
     contre un module simulé ; pas encore essayé sur la console). Sur la
     page des réseaux, la croix déplace un curseur et A lance un **essai
     d'association**, qui ne demande aucun mot de passe :
     1. commande d'association (`0012`) construite comme le fait Linux pour
        un réseau sans 802.11n : adresse de la box, nom, canal, débits
        communs, authentification ouverte, et notre offre de sécurité (WPA2,
        chiffrement CCMP, mot de passe partagé) ;
     2. attente, cinq secondes au plus, du premier message de sécurité que la
        box envoie d'elle-même à tout appareil associé, sur la voie de
        données (voie USB n° 2) ;
     3. déconnexion annoncée à la box (`0024`), quoi qu'il soit arrivé.
     **Le module émet cette fois**, vers la box choisie. Seuls sont proposés
     les réseaux à nom visible en WPA2-CCMP avec mot de passe. Les adresses
     matérielles restent dans `kernel/wifiscan.c` ; la liste et ses détails
     sont effacés en quittant la page.
   - **5d. Le mot de passe** : l'utilisateur a choisi le 29 novembre 2026 de
     le **saisir à la manette** à chaque fois (« Saisie à la manette »),
     plutôt que de le poser dans un fichier sur la clé. Rien n'est donc
     stocké. M20 apporte le clavier à l'écran (`kernel/keyboard.c`), pour
     l'instant sous la forme d'une entrée « ESSAI DU CLAVIER » qui ne garde
     rien : elle annonce seulement le nombre de caractères saisis.
     Le texte tapé s'affiche sur l'écran de la console, et nulle part
     ailleurs : la page n'est pas recopiée dans le journal réseau, et le
     noyau **refuse d'envoyer au PC un écran privé** (clavier, liste des
     réseaux) : la commande `TEXTE` répond alors `ECRAN PRIVE, NON
     TRANSMIS`. Le texte est effacé de la mémoire dès la validation ou
     l'annulation.
     La police du noyau n'ayant que des majuscules, les minuscules sont en
     blanc et les majuscules en couleur.
6. **Réseau** : décision de l'utilisateur le 29 novembre 2026 (« Oui,
   l'adresse »), après explication que le noyau émettrait alors de lui-même
   vers la box. M23 (fait le 29 novembre 2026 : **adresse obtenue de la
   box, et huit `ping` sur huit rendus par le wifi**) : une fois les clés installées, le noyau demande une adresse à
   la box par DHCP (une découverte, puis une demande ; quatre messages au
   plus), **n'accepte qu'une adresse privée**, puis tient la liaison vingt
   secondes en répondant aux demandes ARP et aux `ping` pour cette adresse,
   et se déconnecte. Rien d'autre n'est émis : ni nom de domaine, ni
   connexion, ni trafic vers Internet. Le côté filaire garde son adresse
   fixe et n'est pas concerné.

## Une liaison qui reste (M24)

Décision de l'utilisateur le 29 novembre 2026 (« Oui, sans câble ») : le
wifi devient une liaison durable, pour se passer du câble Ethernet. Écrit et
testé sur PC ; pas encore essayé sur la console.

- Après une connexion qui obtient une adresse, le noyau **reste connecté**.
  Il ne se fige plus : à chaque tour de sa boucle il regarde, sans attendre,
  si une trame est arrivée (`xo_usb_wifi_data_poll`), répond aux demandes
  ARP et aux `ping` pour son adresse, et traite les commandes reçues sur le
  port 3601, comme sur le câble.
- Chaque ligne du journal part aussi par le wifi : directement vers la
  machine qui commande s'il y en a une, en diffusion sinon. Si le câble est
  branché, elle part par les deux chemins ; `scripts/netlog.py` écarte le
  doublon.
- Une fois par seconde le noyau demande au micrologiciel s'il a un
  événement : c'est ainsi qu'il apprend que la box a coupé la liaison.
- Pour se déconnecter : ouvrir « RESEAUX WIFI » (ou « ESSAI DU MODULE
  WIFI »), qui déconnecte d'abord, ou éteindre la console.
- Sans adresse, la liaison n'est pas gardée : le noyau se déconnecte.

Limites connues : le mot de passe n'étant pas gardé, il faut le retaper à
chaque démarrage ; aucun trafic vers Internet n'est émis. Le bail d'adresse
est tenu à jour depuis M101 (voir [RESEAU.md](RESEAU.md)) et la clé de
groupe depuis M102 (plus bas).

## Un module qui ne prend plus les paquets (M93)

Vu sur la console le 3 décembre 2026 (M92) : la clé à l'avant, sur le même
contrôleur USB que le module wifi, copiée vers le disque dur pendant deux
minutes ; le module a cessé de prendre nos paquets, le journal s'est coupé,
et **tout est resté lent jusqu'au redémarrage**. Chaque ligne du journal
était envoyée deux fois, chaque envoi attendait jusqu'à une seconde, et un
envoi raté ne coupait jamais la liaison.

Depuis M93 :

- une ligne du journal n'attend pas plus de **200 ms** par envoi (une ligne
  perdue n'est pas grave) ; les autres envois gardent leur seconde ;
- **après 5 envois ratés de suite**, la liaison est déclarée perdue :
  « WIFI : LIAISON PERDUE (ENVOIS SANS REPONSE) », et plus rien n'est
  essayé ; un envoi qui passe remet le compte à zéro ;
- pas de reconnexion automatique (elle relit la clé et bloquerait quelques
  secondes, peut-être en pleine copie) : le menu wifi, ou le redémarrage.

`tests/test_wificonnect.py` : un module simulé qui cesse de prendre les
paquets (moins d'une seconde perdue en tout, puis rien), et quelques
envois ratés qui ne coupent pas la liaison.

## Réseaux retenus (M26)

Demande de l'utilisateur le 29 novembre 2026 : garder les paramètres pour se
reconnecter aux réseaux connus après un redémarrage. Cela remplace, pour les
réseaux qu'il choisit de retenir, le principe « rien n'est gardé ». Écrit et
testé sur PC ; pas encore essayé sur la console.

- **Ce qui est gardé** : pour chaque réseau, son nom et sa clé maîtresse de
  32 octets, dans le fichier `WIFI.SAV` à la racine de la clé USB (sept
  réseaux au plus, le plus ancien cède sa place). La clé maîtresse est ce
  que WPA2 calcule à partir du mot de passe et du nom ; **le mot de passe
  lui-même n'est jamais écrit** et ne peut pas en être retrouvé.
- **Ce que cela implique** : cette clé suffit à rejoindre le réseau, et elle
  n'est pas chiffrée (le noyau n'a aucun secret pour la chiffrer). Quiconque
  lit la clé USB peut donc rejoindre les réseaux retenus. Si la clé USB est
  perdue ou prêtée, changer le mot de passe du wifi sur la box.
- **Retenir** : après une connexion réussie qui reste établie, la page de
  résultat propose `Y : RETENIR CE RESEAU`. Rien n'est écrit sans cet appui.
- **Se reconnecter** : une fois par démarrage, dès que la clé USB est
  lisible, si des réseaux sont retenus, le noyau écoute (recherche passive)
  puis rejoint le plus fort de ceux qu'il connaît, sans rien demander.
- **Oublier** : entrée de menu « OUBLIER LES RESEAUX WIFI », avec
  confirmation, qui vide le fichier.
- **Écriture sur la clé** : par le même chemin gardé que les sauvegardes des
  programmes ([SAUVEGARDE.md](SAUVEGARDE.md)) : le fichier doit déjà
  exister, faire 512 octets, être vide ou être une sauvegarde XenonOS ; le
  noyau n'en réécrit que le contenu. Sans `WIFI.SAV` sur la clé, rien n'est
  retenu et un message le dit.

Le contenu du fichier n'est jamais affiché, journalisé ni envoyé ; seul le
nombre de réseaux retenus l'est.

## La clé de groupe renouvelée (M102)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M102 »).

La box chiffre ce qu'elle envoie à tout le monde (les diffusions : les
commandes du PC, les demandes ARP, les réponses de la box aux demandes
d'adresse) avec une clé commune, la **clé de groupe**. De temps en temps
(souvent toutes les heures ou tous les jours, selon la box) elle la change
et la donne à chaque appareil en deux messages, signés et chiffrés avec les
clés de la connexion. Jusqu'à M101 le noyau ne les lisait pas : après un
changement, il ne comprenait plus les diffusions, et la box finit en
général par couper un appareil qui ne répond pas.

- **Ce qui est gardé**, tant que la liaison tient : les deux clés de la
  connexion qui servent à lire et à signer ces messages, et le numéro du
  dernier message accepté. Ni le mot de passe, ni la clé maîtresse, ni la
  clé propre à la console. Tout est effacé dès que la liaison tombe, quelle
  qu'en soit la raison, et à la déconnexion. Jamais affiché ni noté.
- **Un nouveau message de la box** n'est pris que s'il porte un numéro plus
  grand que le dernier, et une signature juste ; la nouvelle clé (16
  octets, chiffrement AES comme à la connexion) est installée dans le
  module par la **même commande qu'à la connexion**, qui s'efface à
  l'extinction, puis effacée de la mémoire ; enfin le noyau répond à la box
  par l'accusé de réception prévu par la norme, comme `wpa_supplicant`.
- **Le journal** dit « WIFI : CLE DE GROUPE RENOUVELEE (n) » ; la page
  « RESEAU » montre « CLE DE GROUPE RENOUVELEE : n FOIS ». Un message mal
  signé, inutilisable, ou une box qui recommence les quatre messages de la
  connexion (la clé propre à la console : **non géré**) sont dits une fois
  par liaison, et ignorés. Si le module refuse la nouvelle clé, le noyau ne
  répond pas : la box recommence avec un nouveau numéro.

`tests/wpa_ap.py` (la box écrite en Python d'après la norme) sait
maintenant changer sa clé de groupe. `tests/test_wpa.py` : la nouvelle clé
prise et l'accusé accepté par la box ; un message répété ou plus ancien,
sans signature juste, changé en route, sans clé, avec une clé de 32
octets, avec un drapeau de trop ou de moins ; les quatre messages
recommencés ; l'oubli ; des trames abîmées. **Treize défauts volontaires**
sur `kernel/wpa.c`, chacun vu. `tests/test_wificonnect.py` : deux
changements de clé de suite pendant que la liaison répond, les messages
refusés (dits une fois), le module qui refuse la clé, rien après la
déconnexion. **Pas encore vu sur la console** : on ne sait pas quand la
box de l'utilisateur change sa clé (aucune séance wifi n'avait dépassé six
minutes avant M102).

## La reconnexion après une coupure (M107)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M107 »), point 3
de [A-FAIRE.md](A-FAIRE.md). Jusqu'à M106 le noyau ne rejoignait un réseau
retenu qu'une fois, au démarrage.

- **Une coupure venue d'ailleurs est comptée** (`xo_wifi_losses`) : la box
  coupe la liaison, le module ne prend plus les paquets (cinq envois ratés)
  ou n'est plus là, la box ne donne plus d'adresse. **Jamais** une
  déconnexion voulue (« RESEAUX WIFI », « OUBLIER LES RESEAUX WIFI », une
  nouvelle connexion à la main).
- **Le noyau réessaie tout seul**, de la même façon qu'au démarrage
  (`wifi_reconnect` : les réseaux retenus de `WIFI.SAV`, l'écoute, jusqu'à
  trois bornes connues), **de plus en plus espacé** : 10 s, 30 s, 1 min,
  2 min, 5 min, 10 min, 20 min, 30 min (environ 69 minutes en tout), puis il
  abandonne et le dit (« WIFI : RECONNEXION ABANDONNEE »).
- **Seulement quand cela ne gêne pas** : sur le menu principal ou la page
  « RESEAU », jamais pendant un programme, une copie, une lecture longue,
  ni sur les pages du wifi ; un essai fige l'écran quelques secondes
  (l'écoute). S'il est l'heure ailleurs, l'essai attend le retour sur le
  menu. Il s'arrête si le wifi a été rejoint à la main entre-temps, ou s'il
  n'y a plus de réseau retenu (ou plus de clé).
- **Y sur la page « RESEAU »**, le wifi coupé, relance la reconnexion tout
  de suite (et le calendrier depuis le début).
- Aucune commande nouvelle n'est envoyée au module : celles de la
  connexion. Le journal dit chaque étape (« NOUVEL ESSAI DE RECONNEXION
  DANS 10 S », « ESSAI DE RECONNEXION 1 », « RECONNECTE APRES LA COUPURE »).

`tests/test_wifiretry.py` : les quatre coupures comptées, la déconnexion
voulue jamais, le calendrier et sa fin ; **sept défauts volontaires** sur
`kernel/wifiscan.c`, chacun vu ; la forme de `kernel/main.c` (où et quand
les essais sont faits). **Pas encore vu sur la console.**

## Le module à haute vitesse (V1.41.0)

Demandé par l'utilisateur le 9 décembre 2026 (« est-ce que l'on gère bien à
100 % la puce wifi ? », puis « Oui, prépare-le »). Le module est un appareil
USB 2.0 rapide (480 Mbit/s) ; jusqu'à V1.40.1 le noyau le menait par le
contrôleur ordinaire, à 12 Mbit/s, environ 1 Mo/s au plus (500 Ko/s mesurés
avec le NAS).

- **Quand** : quand la clé passe à haute vitesse sur le contrôleur qui porte
  aussi le module (sur la console de l'utilisateur, clé à l'avant, au
  démarrage). Le module reste alors sur le contrôleur rapide, nommé 2, à
  512 octets par paquet ; le journal dit `MODULE WIFI : HAUTE VITESSE,
  PAQUETS DE 512 OCTETS`. Sans clé rapide sur ce contrôleur, rien ne change.
- **Comment** : ses données sont lues par une file qui reste liée au
  contrôleur, quatre lectures armées à tout moment ; ses commandes et ses
  trames partent chacune en un seul transfert. Le reste du pilote (le
  micrologiciel, la recherche, la connexion, les clés) reçoit toujours les
  messages par 64 octets, comme avant : il ne change pas.
- **Retour** : un module qui ne répond rien à haute vitesse est rendu au
  contrôleur ordinaire et interrogé de nouveau (`MODULE WIFI : RIEN A HAUTE
  VITESSE, RETOUR A 12 MBIT/S`) ; un module dont la description ne convient
  pas aussi (`MODULE WIFI : RENDU AU CONTROLEUR ORDINAIRE`).
- **La clé** débranchée laisse le module rapide ; rebranchée, elle est lue à
  la vitesse ordinaire jusqu'au prochain démarrage.
- **Sur la console (V1.41.0, 9 décembre)** : la haute vitesse marche (722 Ko/s
  depuis le NAS, 530 avant), mais le module s'est arrêté au bout de trois
  minutes d'un film, sans plus répondre à rien, jusqu'au redémarrage.
- **V1.41.1** (« il faut absolument garder la vitesse rapide ») : le module
  est lu comme le lit Linux (`mwifiex`, `usb.h` et `decl.h`) : six lectures
  de 4 Ko toujours armées sur ses données, des lectures toujours armées sur
  ses commandes et ses événements, ses événements pris dès qu'ils arrivent
  (jusque-là une fois par seconde au plus : ils pouvaient s'accumuler dans
  le module). Le journal dit toutes les 5 s `WIFI RAPIDE 5S : n TROP
  GRANDES, n EVENEMENTS, DERNIER xxxx, n EN RETARD`.
- **Sur la console (V1.41.1)** : pire. 25 s après le menu, tout le
  contrôleur rapide (le module et la clé) s'est arrêté, avec une interruption
  d'un numéro inattendu.
- **V1.41.2** (« règle-moi ce foutu problème de wifi instable et lent ») :
  retour à la façon de la V1.41.0, qui avait tenu au repos (une seule file,
  pour les données, six lectures de 4 Ko ; les réponses et les événements lus
  à la demande ; plus de demande d'état au module), et ce qui l'avait très
  probablement arrêtée, soigné : une lecture est armée **en deux temps** (ses
  pointeurs d'abord, puis son état seul), comme le fait Linux, pour qu'un
  contrôleur qui la lit en deux fois ne prenne jamais « fin de liste » avec
  « prête » ; et la file est surveillée et relancée toute seule (`WIFI RAPIDE
  5S : ... FILE DES LECTURES RELANCEE n FOIS`).
- **Sur la console (V1.41.2)** : 26 s au menu et 1 min 30 de film, puis la
  liaison perdue sur une erreur franche d'un transfert avec le module ; le
  film arrêté en 3 s, le contrôleur rapide et la clé toujours en marche.
- **V1.41.3** : une telle erreur est écrite d'abord (`USB RAPIDE : ERREUR
  code voie fois`, puis l'état du contrôleur et de la file pris avant de rien
  fermer), puis la liaison est **reprise sur place** : la configuration du
  module choisie de nouveau, la file rouverte (`MODULE WIFI : VOIES
  REPRISES`), trois fois de suite au plus.
- **Sur la console (V1.42.0, le 10 décembre 2026)** : 5 min 10 s de film,
  puis le contrôleur rapide arrêté sur une « erreur du système hôte » : son
  registre de la file suivante valait `B7D1C5A0`, qui n'est aucune de nos
  files. La clé, sur le même contrôleur, est partie avec lui ; le module est
  revenu seul à 12 Mbit/s. D'où vient cette adresse n'est pas connu.
- **V1.42.1** : trois faiblesses du pilote corrigées (`kernel/ehci.c`). La
  file de travail n'est plus réécrite sur place : **deux files, utilisées
  tour à tour**, pour qu'un contrôleur qui repasse par celle qu'on vient de
  retirer la trouve telle quelle (avant, il pouvait envoyer une commande de
  la clé au module). Les liens partent d'une seule écriture. Un contrôleur
  arrêté est reconnu tout de suite. Et si la panne revient, quatre lignes de
  plus : `USB RAPIDE : PCI / TETES / TRAVAIL / BAS`. La lecture des
  événements du module, une fois par seconde, ne fige plus le noyau des
  dizaines de millisecondes.
- **Sur la console (V1.42.1)** : 15 minutes de film sans erreur USB. Le film
  saccade toujours : 8 % de segments hors d'ordre.
- **V1.43.0, la réception** : pendant qu'un envoi attend que le module prenne
  la trame, le noyau lit maintenant les trames que le module a pour lui
  (avant, rien n'était lu, les six lectures se remplissaient, et le module
  ne prenait plus rien : chacun attendait l'autre, jusqu'à une seconde).
  Elles sont gardées dans l'ordre, douze d'office puis 128 Ko prêtés. Toutes
  les trames arrivées sont prises à chaque tour (huit au plus). Et deux
  lignes disent ce qui est rejeté ou attend : `WIFI 5S : PIRE ENVOI n MS, n
  RATES, PLEINES n, GARDEES n` et `WIFI 5S : TRAMES COURTES n, SOMMES FAUSSES
  n`. Ce que fait le vrai module quand on ne le lit pas est déduit du
  journal, pas observé.
- **Sur la console (V1.43.0)** : 15 minutes de film, aucune trame courte,
  aucune somme fausse, aucun envoi de plus de 46 ms, aucune connexion
  lâchée. Les trames qui manquent (6,8 % de segments hors d'ordre) se
  perdent donc avant le noyau, dans l'air ou dans le module ; le film
  saccade toujours. La V1.44.0 ne touche pas au Wi-Fi : elle
  aide le TCP à se remettre plus vite d'une perte
  ([LECTEUR-RESEAU.md](LECTEUR-RESEAU.md)).
- **Un module qui se tait** (à toute vitesse, V1.41.2) : quand une connexion
  attend (quatre de ses trames parties, rien revenu depuis 3 s ; jamais au
  repos), le noyau lui demande ses caractéristiques, deux fois ; sans réponse,
  `WIFI : LIAISON PERDUE (LE MODULE NE REPOND PLUS)` et l'état du contrôleur
  rapide en cinq lignes (`USB RAPIDE : ETAT / PRISES / FILE / LECTURES`) ; les
  lectures du NAS échouent au lieu d'attendre.

## Ce que le pilote ne fait pas (9 décembre 2026)

- **802.11n** : l'association est construite comme pour un réseau sans
  802.11n, donc au plus les débits du 802.11g (54 Mbit/s sur l'air).
- **D'autres sécurités** : seuls les réseaux WPA2 avec AES (CCMP), à nom
  visible et avec mot de passe, sont rejoints ; pas les réseaux ouverts,
  WEP, WPA ancien (TKIP), WPA3, ni les réseaux cachés ; une box qui
  redemande la clé propre à la console n'est pas suivie.
- **La connexion au démarrage** fige le menu 4 à 12 s (la « façon 2 »
  choisie, un menu utilisable pendant la connexion, n'est pas faite).
- **Un envoi est attendu** jusqu'à ce que le module l'ait pris.
- **Veille du module** : son micrologiciel la refuse.
- La recherche écoute seulement, canaux 1 à 13 (voulu), et les réseaux
  retenus ne sont pas chiffrés dans `WIFI.SAV`.

## Limites que le noyau s'impose

- N'envoyer au module que des commandes dont l'effet disparaît à
  l'extinction. **Ne jamais écrire dans sa mémoire** : aucune commande de
  téléchargement ou de mise à jour de micrologiciel, aucune écriture de
  réglages permanents (adresse matérielle, zone géographique, étalonnage).
- Ne jamais envoyer le message `MRVL` sans avoir d'abord établi que c'est le
  programme d'amorce qui répond.
- Ne jamais afficher ni noter l'adresse matérielle du module, ni la clé du
  réseau wifi, ni la liste des réseaux voisins dans les documents.
  Concrètement (M18) : les adresses matérielles, celle du module comme
  celles des box voisines, servent à distinguer les réseaux puis sont
  effacées sans sortir de `kernel/wifiscan.c` ; les noms des réseaux ne vont
  qu'à l'écran ; le journal réseau ne reçoit que le canal, le signal, la
  sécurité et la longueur du nom.
- Recherche en écoute seule. Une recherche active (le module interroge les
  box) ne sera pas ajoutée sans demande expresse.
- Le module n'émet que pour s'associer au réseau que l'utilisateur a pointé
  lui-même dans la liste, après avoir demandé à « tester le wifi » le 29
  novembre 2026. Ne jamais s'associer à un réseau choisi par le programme.
- Dire clairement, à chaque étape, ce qui est observé sur la console et ce
  qui ne l'est pas.

## Sources

- TechInfoDepot, « Microsoft Xbox 360 Slim Internal Wireless Module (1400) ».
- `github.com/Free60Project/linux-xbox360-wifi` (mode d'emploi et correctif).
- Linux, `drivers/net/wireless/marvell/mwifiex` : `usb.c`, `usb.h`, `main.h`,
  `decl.h`, `fw.h`.
- Bugzilla du noyau Linux, rapport 211497.

## Une liaison perdue (V1.46.0, M178)

- Après ses huit essais (10 s, 30 s, 1 min, 2, 5, 10, 20 puis 30 min), la
  reconnexion n'abandonne plus : un essai toutes les demi-heures.
- Elle se fait aussi pendant qu'un programme qui se sert du réseau est ouvert
  (les connexions des programmes, le lecteur réseau), aux mêmes moments ;
  jusqu'ici seulement depuis le menu ou la page Réseau. Un programme qui ne
  se sert pas du réseau n'est pas retenu pour cela.
- Limite : un film lu sur le NAS s'arrête quand la liaison tombe (la lecture
  rend « fin »), même si la liaison revient ensuite.
- Le module à haute vitesse dont le contrôleur s'arrête, ou dont la prise est
  coupée, revient au contrôleur ordinaire ([USB.md](USB.md)) ; la liaison est
  alors perdue et rejointe comme ci-dessus, à la vitesse ordinaire.

Sur la console : rien encore.