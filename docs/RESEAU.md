# Réseau filaire : journal et commandes (M14, complété en M15)

## Décision

L'utilisateur a demandé le wifi, puis choisi le 29 novembre 2026, après
explication, de commencer par l'Ethernet filaire (« Oui, l'Ethernet »). M14
apporte le minimum utile : le noyau envoie son journal au PC par le câble, et
le PC peut lui envoyer quelques commandes. Ce n'est pas un accès à Internet.

## Ce que le noyau fait sur le réseau, et rien d'autre

- Il prend l'adresse fixe **169.254.36.60** (plage « lien local », celle que
  Windows utilise seul sur un câble sans box). **Depuis M101**, dès que le
  câble est branché, il demande aussi une adresse à la box (DHCP) et la
  prend si elle est privée ; l'adresse fixe reste celle du câble tant
  qu'aucune box ne répond (voir plus bas).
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
route. Il ne peut joindre que ce qui est sur le même câble. **Une seule
exception depuis M103** : quand l'utilisateur ouvre Internet à la manette,
la recherche de l'adresse d'un seul nom, et depuis M104 la lecture d'une
seule page de ce nom (plus bas). **Depuis V1.21.0**, Internet ouvert, les
programmes y ont aussi accès (« Internet pour les programmes », plus
bas).

**Exception décidée par l'utilisateur le 29 novembre 2026, pour le wifi
seulement** (« Oui, l'adresse ») : pendant un essai de connexion wifi lancé
à la manette, le noyau demande une adresse à la box par DHCP et répond aux
demandes ARP et aux `ping` pendant vingt secondes (voir
[WIFI.md](WIFI.md)). Le côté filaire gardait alors son adresse fixe ;
depuis M101 il demande aussi la sienne.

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

## L'adresse donnée par la box, et le bail tenu à jour (M101)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui » à l'annonce de M101),
première marche vers les titres des CD audio. **Rien ne sort encore de la
maison** : ni passerelle, ni recherche de nom, ni connexion.

- **Le câble demande son adresse à la box.** Dès que le câble est vu
  branché (au plus une seconde après), le noyau envoie une demande DHCP,
  comme le wifi depuis novembre. Il ne prend l'adresse offerte que si elle
  est privée (`10.x`, `172.16`–`31.x`, `192.168.x`). Le journal le dit :
  « RESEAU : ADRESSE DONNEE PAR LA BOX 192.168.0.x, BAIL n S ». En
  attendant, et si aucune box ne répond (quatre demandes à deux secondes
  d'écart, puis « RESEAU : PAS DE BOX SUR LE CABLE »), il garde l'adresse
  fixe 169.254.36.60 : un câble branché directement sur le PC marche comme
  avant. Débranché, le câble revient à l'adresse fixe.
- **Le bail est tenu à jour**, sur le câble comme sur le wifi. Une box
  prête une adresse pour un temps (souvent un jour). À la moitié de ce
  temps, le noyau la redemande : la même adresse, sans nommer la box, comme
  après un redémarrage ; puis toutes les dix secondes tant que la box ne
  répond pas. Au bout du bail sans réponse, ou si la box refuse, l'adresse
  est rendue et redemandée depuis le début, deux secondes après un refus.
  Quatre refus de suite, ou quatre demandes sans réponse, et le noyau
  renonce : le câble revient à l'adresse fixe, le wifi se déconnecte
  (« WIFI : LA BOX NE DONNE PLUS D'ADRESSE »). Avant M101, une liaison wifi
  gardée plus longtemps que son bail pouvait perdre son adresse sans le
  savoir.
- **Pendant qu'il redemande depuis le début**, le wifi n'a pas d'adresse :
  il ne répond à personne et son journal attend (sans cela, il serait parti
  avec l'adresse du câble).
- **La page « RESEAU »** (« INFORMATIONS », X pour la page du matériel,
  puis **RB**) montre pour le câble et pour le wifi : l'adresse et d'où
  elle vient (la box, ou fixe), le bail, le temps avant la prochaine
  demande, l'adresse de la box ; depuis M102, pour le wifi, combien de fois
  la clé de groupe a été renouvelée ([WIFI.md](WIFI.md)). Elle rappelle « INTERNET : FERME. RIEN NE
  SORT DE LA MAISON. ». **X** relit la page ; **Y** redemande les adresses
  tout de suite. Les essais à distance n'appuient jamais Y sur cette page :
  l'adresse de la console pourrait changer au milieu de l'essai.
- Le noyau demande aussi à la box l'adresse de son **serveur de noms** et
  la garde, sans s'en servir : elle ne servira que si l'utilisateur ouvre
  un jour l'accès à Internet (étape M103 du plan).
- Ce que la box reçoit : l'adresse matérielle de la console (celle que le
  tableau de bord Xbox lui présente déjà) et rien d'autre, ni nom de
  machine ni identifiant.
- Les outils du PC n'ont rien à changer : `scripts/netlog.py` écoute sur
  toutes les adresses et envoie ses commandes en diffusion.

Le client est une suite de petits pas sans attente (`xo_dhcp_step`, dans
`kernel/net.c`), appelée à chaque tour de la boucle et pour chaque trame
reçue. `tests/test_net.py` : le client pas à pas face à une box écrite en
Python indépendamment ; les réponses ignorées (autre transaction, autre
appareil, adresse publique, autre adresse que celle offerte) ; les quatre
essais ; le bail redemandé à la moitié, puis toutes les dix secondes, rendu
au bout ; les refus ; l'horloge qui fait le tour (après 49,7 jours) ; les
baux trop longs (comptés au plus 23 jours) ; des réponses abîmées ;
l'adresse du câble (ARP, ping, commandes, journal). **Quinze défauts
volontaires** sur `kernel/net.c`, chacun vu. `tests/test_wificonnect.py` :
le bail du wifi redemandé à la moitié, perdu puis retrouvé, une box muette,
une box qui refuse. **Essayé le 4 décembre 2026 par l'utilisateur,
réussi** : la box a donné au câble une adresse pour un jour ; la page
« RESEAU » montre le câble et le wifi ; Y redemande et garde la même
adresse ; câble débranché, le noyau revient à l'adresse fixe et le dit
par le wifi. **Pas encore vu** : un renouvellement arrivé de lui-même à la
moitié d'un bail (douze heures), une box qui refuse ou se tait.

## L'interrupteur INTERNET et la recherche d'un nom (M103)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M103 »), deuxième
marche vers les titres des CD audio.

- **L'interrupteur.** Sur la page « RESEAU », START demande « OUVRIR
  INTERNET ? » ; A ouvre, B annule. Internet est **fermé à chaque
  démarrage** ; START le referme tout de suite, l'extinction aussi.
  **Seule la manette l'ouvre** : si l'appui sur A vient du PC (commande
  `MANETTE`), le noyau refuse et le dit à l'écran et au journal (« INTERNET :
  OUVERTURE REFUSEE (APPUI VENU DU PC) »). Les essais à distance n'appuient
  jamais sur A, START ni Y sur cette page, et seulement sur B à la question.
- **Un seul nom : `gnudb.gnudb.org`**, le service des titres des CD (étape
  M105). La liste est écrite dans `kernel/dns.c` ; tout autre nom est
  refusé par le noyau lui-même, d'où que vienne la demande.
- **Par où.** Par le câble s'il a une adresse de la box, sinon par le wifi.
  La question va au serveur de noms que la box a donné avec l'adresse
  (M101), en passant par la box s'il n'est pas sur le réseau de la maison.
  Pour joindre la box, le noyau lui demande son adresse matérielle (une
  question ARP) : jusqu'ici il ne faisait qu'y répondre.
- **La réponse** n'est prise que si elle vient du serveur interrogé, de son
  port 53, vers notre port, avec le bon numéro (tiré au hasard à chaque
  recherche) et notre question recopiée ; les alias sont suivis (huit au
  plus) ; seule une **adresse publique** est gardée. Une question ARP par
  seconde, trois fois ; la question du nom toutes les deux secondes, trois
  fois ; puis le noyau dit pourquoi il n'a rien trouvé.
- **A** sur la page, Internet ouvert, cherche le nom et affiche son
  adresse et le temps pris ; le journal dit « INTERNET : GNUDB.GNUDB.ORG A
  L'ADRESSE …, EN … MS PAR LE CABLE » (ou la raison).
- **Ce qui sort de la maison** : la question « quelle est l'adresse de
  gnudb.gnudb.org ? », vers le serveur de noms de la box. Rien d'autre : ni
  connexion (étape M104), ni rien qui concerne l'utilisateur.

Le seul code qui envoie au-delà de la maison est `kernel/inet.c` (avec les
trames de `kernel/net.c` qu'il est seul à utiliser), piloté par
`kernel/main.c` ; le wifi lui passe chaque trame reçue
(`xo_wifi_on_frame`). `tests/test_dns.py` : le nom de la liste et ceux qui
n'y sont pas ; la question octet par octet ; des réponses écrites à part
d'après la norme (lettres de toute casse, pointeurs, alias jusqu'à huit, des
adresses privées, d'autres sortes d'enregistrements, les refus du serveur,
une réponse coupée, des réponses illisibles ou en boucle, abîmées au
hasard) ; la recherche entière face à une box simulée (la question ARP, des
réponses ARP d'autres machines, des réponses d'autres serveurs, d'autres
ports, abîmées, d'un autre numéro, les trois essais, un serveur au-delà de
la box, la fermeture) ; **dix-neuf défauts volontaires** sur
`kernel/net.c`, `kernel/dns.c` et `kernel/inet.c`, chacun vu.
`tests/test_menu.py` : la question et ses boutons ; `tests/test_essai.py` :
les règles des essais à distance ; `tests/test_wificonnect.py` : le passage
des trames par le wifi. **Essayé le 4 décembre 2026 par l'utilisateur,
réussi** : Internet ouvert à la manette, `gnudb.gnudb.org` trouvé en 8 ms
par le câble, à la même adresse que celle que le PC trouve, puis refermé
par START. **Pas encore vu** : la recherche par le wifi, une box ou un
serveur de noms qui ne répond pas.

## La connexion et la page (M104)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M104 »),
troisième marche vers les titres des CD audio.

- **Une connexion (TCP) ouverte par la console seulement**, Internet
  ouvert : vers l'adresse trouvée pour `gnudb.gnudb.org`, port 80, par la
  box. Une à la fois. La console **n'attend jamais de connexion venue de
  l'extérieur** : une demande d'ouverture vers elle est ignorée, sans
  réponse.
- **Une page de la liste**, écrite dans `kernel/http.c` : `/~cddb/cddb.cgi`
  **sans aucun paramètre**, en HTTP/1.0, le programme nommé « XenonOS ».
  Rien sur l'utilisateur. gnudb répond « 500 Command syntax error. » : ce
  refus prouve tout le chemin (le nom, la connexion, la demande, la
  réponse).
- **La réponse** n'est prise que de cette adresse et de ce port vers le
  nôtre, morceau après morceau dans l'ordre (un morceau en avance est
  laissé, le serveur le renvoie), avec le bon total de contrôle ; une
  réinitialisation n'est crue qu'à notre place exacte ; 8 Ko gardés au
  plus (au-delà la console coupe) ; dix secondes au plus ; l'ouverture et
  la demande envoyées trois fois au plus, à une seconde d'écart. La page en
  garde le statut (« HTTP 200 »), la taille de ce qui suit les en-têtes et
  la première ligne, en capitales et en caractères affichables seulement.
- **A** sur la page « RESEAU », Internet ouvert, cherche le nom puis lit la
  page ; la page et le journal disent par exemple « HTTP 200, 26 OCTETS EN
  95 MS » puis la première ligne. Si le serveur de noms n'est pas la box,
  le noyau demande aussi l'adresse matérielle de la box avant d'ouvrir.

**Pour les titres des CD (étape M105), une décision de l'utilisateur.**
Vu le 4 décembre 2026 depuis le PC : gnudb refuse toute demande qui ne
porte pas une **adresse électronique valide** dans son champ « hello »
(« 500 Unknown application / developer email »), et peut bloquer les
programmes qui s'identifient mal ; il demande aussi aux développeurs de se
présenter à son adresse. Rien de tel n'est envoyé tant que l'utilisateur
n'a pas choisi. **Décision du 4 décembre 2026** : « Pas de titres pour
l'instant » ; gnudb est mis de côté, aucune adresse n'est envoyée.

`tests/test_http.py` : la connexion entière face à un serveur écrit à part
d'après la norme (l'ouverture et sa plus grande taille de morceau ; des
réponses d'ailleurs, d'un autre port, abîmées, à une autre ouverture ; une
ouverture vers nous ; un morceau en avance ; une réinitialisation ailleurs
qu'à notre place ; la place restante dite ; notre fin ; le refus ; le
silence ; la demande renvoyée ; une réponse trop longue, trop lente, coupée,
qui n'est pas une page ; la box cherchée quand le serveur de noms est
ailleurs ; la fermeture) ; la demande octet par octet ; la lecture prudente
des réponses ; des morceaux et des réponses abîmés au hasard ; **dix-neuf
défauts volontaires** sur `kernel/tcp.c`, `kernel/http.c`, `kernel/inet.c`
et `kernel/net.c`, chacun vu. **Essayé le 4 décembre 2026 par
l'utilisateur, réussi** : par le câble, « HTTP 200, 27 OCTETS EN 247 MS »
et « 500 COMMAND SYNTAX ERROR. », les mêmes 27 octets que gnudb envoie au
PC pour cette page. **Pas encore vu** : la page par le wifi, un serveur qui
refuse, se tait ou coupe.

## Internet pour les programmes (V1.21.0, jalon M153)

**La demande** (6 décembre 2026 au soir) : « ensuite tu vas travailler sur
le https pour ouvrir XenonOS au web et avoir un navigateur web léger » ; à
la question posée, « Oui, après la vidéo (Recommandé) » : le réseau ouvert
aux programmes, vers n'importe quel site, seulement quand « Ouvrir
Internet » a été choisi à la manette (fermé à chaque allumage).

- **Les services de la version 14** (`include/xo_app.h`) : `net_open` (un
  nom ou une adresse écrite, un port), `net_state`, `net_send`,
  `net_receive`, `net_close`, plus `net_random` (des octets imprévisibles,
  pour les clés) et `clock_utc` (l'heure de l'horloge du contrôleur
  système, message 0x04 en lecture seule, comme M14). Rien n'attend : le
  programme regarde l'état entre deux images.
- **Seulement Internet ouvert.** Fermé (START sur la page RESEAU, ou
  l'extinction), chaque connexion finit aussitôt (« XO_NET_CLOSED ») et
  plus rien ne part.
- **Seulement des adresses publiques** (`xo_dns_public`) : un programme ne
  joint jamais une machine du réseau domestique, ni la box elle-même, même
  si un serveur de noms lui en donnait l'adresse.
- **Quatre connexions à la fois** (`kernel/sock.c`, pur comme `tcp.c`),
  ouvertes par la console seulement ; elle n'en accepte aucune venue de
  l'extérieur. Chacune garde 64 Kio de ce qui arrive et 16 Kio de ce qui
  part, empruntés au distributeur à la première connexion et rendus quand
  aucune ne sert plus et qu'aucun programme ne tourne. Les morceaux reçus
  sont pris dans l'ordre (un morceau en avance est laissé, ce qu'on attend
  est redit, il revient) ; les nôtres, 1 360 octets au plus, renvoyés depuis
  le premier non reçu, l'attente doublée jusqu'à 8 s, huit fois au plus ;
  une réinitialisation n'est crue qu'à notre place exacte ; une fin (FIN)
  aussi.
- **Les noms** : n'importe quel nom valide (lettres, chiffres, traits
  d'union, 253 caractères au plus) est demandé au serveur de noms de la
  box, trois fois au plus ; une adresse écrite (« 93.184.215.14 ») n'est
  demandée à personne.
- **Le programme qui finit** voit ses connexions coupées (une
  réinitialisation chacune). Un autre programme ne peut ni lire, ni écrire,
  ni fermer celles d'un autre.
- **Le journal** dit qu'un programme ouvre une connexion, **jamais vers
  quoi**. XenonOS porte les octets : **ce qui part est ce que le programme
  donne**, rien sur l'utilisateur n'y est ajouté.
- **L'aléa** : la console n'a pas de générateur matériel connu. `net_random`
  donne un hachage SHA-1 d'une réserve brassée à chaque trame reçue (câble
  et Wi-Fi), à chaque tour du réseau et à chaque demande, avec les instants
  de l'horloge du processeur (50 MHz), les appuis et le compteur des
  demandes ; jamais la réserve elle-même, rebrassée après chaque don.
  C'est honnête mais pas prouvé : à améliorer si une source matérielle se
  trouve.

`tests/test_v1210.py` : le code des connexions compilé pour le PC, face à
une box, un serveur de noms et des serveurs écrits à part d'après les
normes : une page dans chaque sens (200 Ko reçus, 22 Ko envoyés en
plusieurs fois) ; la fenêtre tenue quand le programme ne lit pas, puis
rouverte ; des morceaux perdus (l'ouverture, des données) renvoyés ; des
morceaux dans le désordre, la fin comprise ; des trames d'ailleurs, d'un
autre port, abîmées, une réinitialisation à l'aveugle, une ouverture vers
nous ; chaque façon de finir (refus, silence, nom inconnu, adresse privée,
nom impossible, pas de réponse du serveur de noms ni de la box) ; une
réponse ARP non demandée ; l'interrupteur, le changement de chemin, les
propriétaires, quatre au plus, la fin d'un programme. **Pas encore vu** :
rien de cela n'a tourné sur la console.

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

## Le verrou des commandes du PC (M108)

Choisi par l'utilisateur le 4 décembre 2026 (« Oui, écris M108 »), point 4
de [A-FAIRE.md](A-FAIRE.md). Jusqu'à M107, toute machine du réseau de la
maison pouvait envoyer les commandes ci-dessus, et donc appuyer sur les
boutons à la place de l'utilisateur.

- **Le verrou est fermé à chaque démarrage.** Fermé, la console ne répond
  qu'à **PING** (« es-tu allumée ? ») : ni lecture de l'écran (TEXTE), ni
  boutons (MANETTE), ni son (SON), ni état (INFO), ni USB. Elle le dit au
  journal, une fois par seconde au plus (« COMMANDE DU PC REFUSEE : VERROU
  FERME »). **Le journal, lui, sort toujours**, comme avant.
- **Seule la manette l'ouvre** : sur la page « RESEAU », **BACK** ; un
  appui venu du PC n'ouvre jamais. **BACK** de nouveau le referme tout de
  suite (et lâche un appui du PC en cours) ; l'extinction aussi. La page
  dit « COMMANDES DU PC : FERMEES » ou « OUVERTES ».
- Pour que Claude pilote les essais à distance (« prends la main »),
  l'utilisateur ouvre d'abord le verrou à la manette. Les essais à distance
  n'appuient jamais sur BACK sur la page « RESEAU ».

La décision est prise par `xo_command_allowed` (`kernel/netlog.c`), avant
que la commande ne fasse quoi que ce soit (pas même d'adresser le journal à
celui qui l'envoie). `tests/test_remotelock.py` : ce qui passe, verrou fermé
et ouvert ; **quatre défauts volontaires**, chacun vu ; la forme de
`kernel/main.c` (le verrou d'abord, ouvert seulement à la manette, fermé au
démarrage). Sur la console (4 décembre 2026, M110) : l'ouverture à la
manette vue (« COMMANDES DU PC : OUVERTES A LA MANETTE ») ; la fermeture
et le refus d'une commande **pas encore essayés**.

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
- Pas d'Internet au-delà d'un seul nom (M103) et d'une seule page de ce nom
  (M104), quand l'utilisateur l'a ouvert à la manette ; c'est voulu à ce
  stade.
- Le journal est en UDP : une ligne peut se perdre ; les numéros de ligne
  permettent au script de le signaler. Les commandes numérotées protègent
  les commandes, pas les réponses : une ligne de réponse perdue reste perdue,
  il faut alors redemander.
- Pendant une opération longue du noyau (lecture de la clé), le réseau
  n'est pas servi : les réponses peuvent attendre.

## Internet au démarrage et l'heure (V1.29.0, M161)

La demande (7 décembre 2026) : « si tu me garantis que l'on ne craint pas de
piratage, il faut ouvrir de base Internet et synchroniser l'horloge ». Zéro
risque ne peut pas être garanti ; son choix : « Ouvert, réglable ».

- **Réglages › Réseau › Internet au démarrage** : oui au départ. Au
  démarrage, dès que le câble ou le Wi-Fi a reçu son adresse de la box, la
  sortie vers Internet s'ouvre comme si A avait été appuyé sur « Ouvrir
  Internet ? ». Non : elle reste fermée, et s'ouvre à la main comme avant.
  Gardé dans `REGLAGES.SAV` (version 6, treizième octet). Un appui venu du PC
  ne change pas ce réglage.
- **L'heure** : une fois ouverte, le noyau demande l'heure à `pool.ntp.org`
  (NTP, RFC 5905). La question fait 48 octets : la version du protocole et un
  nombre tiré au hasard, rien d'autre (ni l'heure de la console, ni rien
  qui la nomme). La réponse n'est prise que de l'adresse trouvée, port 123,
  si elle rend ce nombre, vient d'un serveur et dit être à l'heure. Trois
  questions deux secondes d'écart, trois essais une minute d'écart au plus.
- **L'heure est gardée en mémoire** : les secondes depuis 1970 au moment où
  la console a démarré. L'horloge de la console (celle du contrôleur
  système) n'est jamais écrite : sans Internet, au démarrage suivant, c'est
  de nouveau la sienne. La barre du haut (heure de Paris, heure d'été comprise)
  et `clock_utc` des programmes s'en servent.
- **Ce qu'Internet ouvert permet** : le noyau ne demande que deux noms
  (gnudb.gnudb.org, pool.ntp.org) ; les programmes (services 14) peuvent ouvrir
  des connexions vers les adresses publiques. La console n'accepte aucune
  connexion venue de l'extérieur, et la box reste entre elle et Internet.

## Le câble redemande son adresse (V1.46.0, M178)

Quand la box ne répondait pas à quatre demandes (8 secondes), le câble
restait sans adresse jusqu'à ce qu'on le débranche, ou qu'on appuie sur Y
dans la page Réseau. Une box allumée après la console, ou plus lente qu'elle
à démarrer, le laissait ainsi. Maintenant la demande repart toutes les
30 secondes (`XO_DHCP_AGAIN_MS`), aussi longtemps qu'il le faut. L'adresse
fixe 169.254.36.60 sert en attendant, comme avant.

Sur la console : rien encore.

## La météo (V1.78.0)

Quand un lieu est choisi dans Réglages › Langue et région, le noyau demande
le temps qu'il y fait au service **Open-Meteo** (`open-meteo.com` : sans
compte, sans clé, en HTTP simple ; données sous CC BY 4.0, dit à l'écran).
Il le fait par une des connexions des programmes, sous un propriétaire à
lui, une demande à la fois, sans jamais attendre.

Ce qui part de la console, et rien d'autre :

- le **nom tapé**, une fois, à `geocoding-api.open-meteo.com`, pour trouver
  le lieu (le nom trouvé et ses coordonnées sont gardés dans
  `REGLAGES.SAV`) ;
- sa **latitude et sa longitude**, à quatre décimales, à
  `api.open-meteo.com`, toutes les demi-heures.

Rien n'est demandé sans lieu, quand Internet est fermé, ni pendant qu'un
programme tourne. Un service qui ne répond pas est réessayé deux minutes
plus tard (un lieu cherché : trois essais, puis une note à l'écran). Après
trois heures sans réponse, la barre ne montre plus la météo. Le journal dit
« METEO : LUE » ou pourquoi non, jamais le lieu. Vider le lieu arrête tout.

Sur la console : rien encore.

## Les titres des CD audio : MusicBrainz (V1.80.0)

Quand un CD audio est dans le lecteur, le noyau demande ses titres à
**MusicBrainz** (`musicbrainz.org`) : sans compte, sans clé, en HTTP simple
(son service répond sans chiffrement aussi ; vérifié depuis le PC le
16 décembre 2026). Une seule demande par disque ; un disque déjà demandé
n'est pas redemandé tant que la console reste allumée.

Ce qui part de la console, et rien d'autre :

- l'**identifiant du disque** (la somme que MusicBrainz calcule de sa table
  des pistes) et cette **table** (où commence chaque piste, la même pour
  tous ceux qui ont ce CD), pour retrouver un disque proche quand
  l'identifiant n'est pas connu ;
- « XenonOS/1.80.0 » comme nom du programme qui demande. MusicBrainz
  préfère qu'un programme donne aussi un moyen de le joindre (une adresse,
  une page) : rien de tel n'est envoyé.

Rien n'est demandé sans CD audio, quand Internet est fermé, ou quand
Réglages › Son › « Titres des CD (Internet) » dit non. Un service occupé
est redemandé 3 secondes plus tard, pendant une minute (V1.80.1) ; une
connexion qui échoue, 30 secondes plus tard, trois fois au plus. Le journal dit
« TITRES TROUVES », « DISQUE INCONNU » ou pourquoi non, jamais les titres.

Sur la console : rien encore.
