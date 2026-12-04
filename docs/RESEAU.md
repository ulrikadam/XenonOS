# Réseau filaire : journal et commandes (M14, complété en M15)

## Décision

L'utilisateur a demandé le wifi, puis choisi le 29 novembre 2026, après
explication, de commencer par l'Ethernet filaire (« Oui, l'Ethernet »). M14
apporte le minimum utile : le noyau envoie son journal au PC par le câble, et
le PC peut lui envoyer quelques commandes. Ce n'est pas un accès à Internet.

## Ce que le noyau fait sur le réseau, et rien d'autre

- Il prend l'adresse fixe **169.254.36.60** (plage « lien local », celle que
  Windows utilise seul sur un câble sans box). Pas de DHCP.
- Il répond aux demandes ARP et aux `ping` pour cette adresse.
- Il diffuse son journal en UDP, port **3600**, à tout le câble.
- Il accepte des commandes en UDP sur le port **3601**.

- Depuis M17, il envoie aussi chaque ligne du journal **directement à la
  machine dont il vient d'accepter une commande** (même port 3600), en plus
  de la diffusion. Raison : sur le réseau de l'utilisateur les diffusions se
  perdent en partie (voir « Limites »). Garde-fous : seulement vers une
  adresse privée ou « lien local » (`10.x`, `172.16`–`31.x`, `192.168.x`,
  `169.254.x`), seulement vers l'adresse matérielle d'où la commande est
  venue, et avec une durée de vie de 1 : un routeur qui recevrait ce
  datagramme le détruirait au lieu de le transmettre.

Il n'émet rien d'autre : aucune recherche de nom, aucune connexion, aucune
route. Il ne peut joindre que ce qui est sur le même câble.

**Exception décidée par l'utilisateur le 29 novembre 2026, pour le wifi
seulement** (« Oui, l'adresse ») : pendant un essai de connexion wifi lancé
à la manette, le noyau demande une adresse à la box par DHCP et répond aux
demandes ARP et aux `ping` pendant vingt secondes (voir
[WIFI.md](WIFI.md)). Le côté filaire décrit ici ne change pas : adresse
fixe, pas de DHCP.

**Depuis M24** (« Oui, sans câble », même jour), la liaison wifi reste
établie après la connexion, et le journal comme les commandes passent aussi
par elle, à l'adresse que la box a donnée. Le câble devient facultatif. Les
commandes gardent la même portée, et n'importe quelle machine du réseau
domestique peut toujours les envoyer. **Brancher la
console directement sur le PC** (prise Ethernet du PC, inutilisée quand le PC
est en Wi-Fi) : ainsi la console ne voit jamais Internet, y compris pendant
le démarrage du dashboard avant le lancement de XenonOS.

**Branchement retenu.** Le 29 novembre 2026, informé de ce qui précède,
l'utilisateur a choisi de laisser la console branchée sur sa box. Le journal
et les commandes passent alors par le réseau domestique (et par le Wi-Fi du
PC) : cela fonctionne, avec deux conséquences à connaître. Toute machine du
réseau domestique peut envoyer les commandes ci-dessous ; et un datagramme
peut se perdre en route, il faut donc relire l'écran (`TEXTE`) avant de
valider une action envoyée à distance.

## Le journal

Tout le texte « défilant » de la console (messages USB, manette, son,
résultats) est aussi mis en file et envoyé, une ligne par datagramme :
`XO nnnnn texte`, avec un numéro de ligne. Les écrans pleine page (menus,
explorateur) et la ligne d'état ne sont pas envoyés. La file garde les 48
dernières lignes : celles du démarrage partent dès que le câble est détecté.
Une ligne `VIVANT n S` est émise toutes les cinq secondes.

## Les commandes

| Commande | Effet |
| --- | --- |
| `PING` | Répond `PONG n S` |
| `INFO` | Version, durée de fonctionnement, état USB, programme en cours |
| `TEXTE` | Envoie le texte actuellement à l'écran, ligne par ligne (`E00 …`) |
| `SON` | Joue les quatre notes d'essai |
| `MANETTE hhhh [ms]` | Maintient des boutons (masque hexadécimal) pendant `ms` millisecondes (150 par défaut, 5000 au plus) |
| `USB` (M15) | Envoie ce que chaque appareil USB a répondu quand il a été identifié |

Masques de boutons : haut `0001`, bas `0002`, gauche `0004`, droite `0008`,
START `0010`, BACK `0020`, LB `0100`, RB `0200`, A `1000`, B `2000`, X `4000`,
Y `8000`. Ils s'ajoutent à la vraie manette.

**Réponse à `USB`.** Pour chaque appareil, en hexadécimal : une ligne
`U c p D …` (descripteur d'appareil, 18 octets ; `c` contrôleur, `p` port),
puis des lignes `U c p C ooo …` (descripteur de configuration à partir de
l'octet `ooo`, 32 octets par ligne, 192 au plus), et enfin `U FIN`. Ce sont
des données que l'appareil a déjà fournies au branchement : la commande ne
lui envoie rien. Elle sert à l'étude du module wifi ([WIFI.md](WIFI.md)).

**Commandes numérotées (M15).** Une commande peut commencer par `#n ` (`n` de
1 à 99999999), par exemple `#4521 MANETTE 0002`. Le noyau répond `RECU n`,
puis exécute la commande. Si la même commande numérotée arrive de nouveau, il
répond `RECU n DEJA FAIT` et ne l'exécute pas une seconde fois. L'expéditeur
peut donc répéter une commande jusqu'à voir l'accusé de réception, sans
risquer d'appuyer deux fois sur un bouton. **Depuis M83, le noyau retient
les seize derniers numéros** : jusqu'à M82 il ne retenait que le dernier, et
le 3 décembre 2026 deux copies renvoyées par le PC, encore en attente dans
une console occupée, sont arrivées après une commande plus récente et ont été
exécutées une seconde fois (deux appuis de trop). Le PC renvoie aussi ses
copies de plus en plus tard (0,6 puis 1 à 3 secondes), pour qu'il en attende
moins.

**Écrans privés (M20).** Quand l'écran montre le clavier de saisie ou la
liste des réseaux wifi, `TEXTE` ne renvoie pas son contenu mais la ligne
`E-- ECRAN PRIVE, NON TRANSMIS`. Les appuis `MANETTE` restent acceptés.

**Portée.** Ces commandes permettent ce que permet la manette, plus la
lecture du texte affiché et de l'identité des appareils USB : naviguer,
lancer un programme de la clé, éteindre.
Elles ne donnent accès ni à la mémoire ni aux fichiers. N'importe quelle
machine reliée au même câble peut les envoyer, sans mot de passe : c'est une
raison de plus pour un câble direct plutôt qu'un réseau partagé.

## Côté PC : `scripts/netlog.py`

```powershell
python scripts/netlog.py                 # écouter jusqu'à Ctrl+C
python scripts/netlog.py --seconds 60    # écouter une minute
python scripts/netlog.py PING            # envoyer une commande, voir la réponse
python scripts/netlog.py TEXTE
python scripts/netlog.py "MANETTE 0002"
python scripts/netlog.py USB
```

Le script n'utilise que la bibliothèque standard. Il écoute le port 3600 et
envoie les commandes en diffusion sur chaque interface du PC.

Depuis M15 il numérote chaque commande et la renvoie toutes les 0,6 seconde,
six fois au plus, jusqu'à l'accusé de réception. Il affiche
`# commande n recue par la console (envoi k)`, ou bien
`# AUCUN ACCUSE DE RECEPTION` (code de sortie 2) : dans ce cas la commande
n'a peut-être pas été exécutée. `--simple` envoie la commande une seule fois
et sans numéro, pour un noyau d'avant M15 (qui répond `COMMANDE INCONNUE` à
une commande numérotée).

**Pare-feu.** À la première écoute, Windows demande s'il faut autoriser
Python à recevoir des connexions. Il faut accepter, **en cochant aussi les
réseaux publics** : un câble direct sans box est classé « réseau non
identifié », donc public. Sans cela rien n'est reçu, sans message d'erreur.
Après le branchement, Windows met environ une minute à donner une adresse
169.254.x.x à la carte ; le journal est reçu ensuite.

## Matériel, d'après libxenon `1334a0ff…`

`drivers/lwip/xenon/netif/enet.c` : contrôleur à `0xea001400`, deux anneaux
de 16 descripteurs (émission, réception) dans la mémoire du noyau, lecture
par interrogation. `kernel/enet.c` reprend la même suite d'écritures de
registres, dans le même ordre ; le sens de la plupart des bits n'est
documenté nulle part où j'ai pu lire, rien n'a donc été « amélioré ».

Deux écarts assumés :

- **Adresse matérielle.** libxenon la lit dans la configuration de la
  console en mémoire flash. Le noyau ne lit pas la flash : il relit l'adresse
  que XeLL a déjà programmée dans le contrôleur, avant de le réinitialiser.
  Si elle est absente, une adresse locale inventée est utilisée. L'adresse
  n'est ni affichée ni écrite dans les documents.
- **Transmetteur (PHY).** XeLL l'a déjà sorti de réinitialisation ; le noyau
  ne touche pas aux lignes GPIO et ne le relance que si aucun câble n'est
  détecté. L'adresse du transmetteur dépend de la révision de la console :
  le noyau essaie les deux et garde celle qui répond.

## Limites

- M14 et les ajouts de M15 (commande `USB`, commandes numérotées) ont été
  observés sur la console le 29 novembre 2026 (voir
  [VALIDATION.md](VALIDATION.md)).
- **La fin des longues réponses se perdait parfois** (observé en M15 :
  au-delà de 5 à 8 lignes envoyées d'un coup), le trajet par la box et le
  Wi-Fi du PC ne suivant pas toujours. Depuis M16 le noyau n'envoie plus
  qu'une ligne toutes les 25 millisecondes (40 lignes par seconde) : une
  lecture d'écran prend un peu moins d'une seconde. **Ce remède n'a pas
  suffi** (observé en M16) : les sept premières lignes arrivent, les
  suivantes une sur deux environ. Tout se passe comme si un équipement du
  trajet limitait le nombre de diffusions (hypothèse). `python
  scripts/ecran.py` relit l'écran plusieurs fois et recolle les lignes.
  Depuis M17 chaque ligne est aussi envoyée directement au PC qui commande
  (voir plus haut). **Ce second remède fonctionne** (observé en M17) : une
  lecture d'écran complète arrive en une seule demande. Les deux copies
  d'une ligne ne suivent pas le même chemin et n'arrivent pas toujours dans
  le même ordre : le script écarte le doublon et remet les lignes en ordre,
  au prix de quelques dixièmes de seconde d'attente.
- Pas de DHCP, pas de TCP, pas d'Internet, et c'est voulu à ce stade.
- Le journal est en UDP : une ligne peut se perdre ; les numéros de ligne
  permettent au script de le signaler. Les commandes numérotées protègent
  les commandes, pas les réponses : une ligne de réponse perdue reste perdue,
  il faut alors redemander.
- Pendant une opération longue du noyau (lecture de la clé), le réseau
  n'est pas servi : les réponses peuvent attendre.
