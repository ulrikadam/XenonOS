# Le navigateur : Boussole, BOUSSOLE.XOA (V1.21.0, jalon M153 ; V1.22.0, jalon M154)

Jusqu'à V1.21.0 il s'appelait `NAVIGUE.XOA`. Le 7 décembre 2026,
l'utilisateur lui a choisi son nom, **Boussole**, et a demandé sa mise en
page (« j'arrive bien sur Google mais pas de mise en page », puis « oui
avec les images ») : c'est V1.22.0, plus bas.

## La demande

Le 6 décembre 2026 au soir : « ensuite tu vas travailler sur le https pour
ouvrir XenonOS au web et avoir un navigateur web léger ». À la question
posée : « Oui, après la vidéo (Recommandé) » : le réseau ouvert aux
programmes, vers n'importe quel site, seulement quand « Ouvrir Internet »
a été choisi à la manette (fermé à chaque allumage) ; télécharger
**BearSSL** (`bearssl-0.6.tar.gz`, bearssl.org, 765 094 octets, licence
MIT) ; puis un navigateur léger.

![Une page en https, le deuxième lien choisi (simulation sur PC)](images/apercu-navigateur-page.png)

*Simulation sur PC (`tests/test_navigue.py`), pas une photo de la console : la page d'accueil est dans
[apercu-navigateur-accueil.png](images/apercu-navigateur-accueil.png).*

## Ce qu'il montre

Le **texte, les liens, les images et les formulaires** des pages web, en
`http://` et en `https://` : titres, paragraphes, listes (puces et
numéros), citations, tableaux (une ligne par rangée), texte préformaté,
liens soulignés de la couleur de l'interface.

**La mise en page (V1.22.0)**, ce qu'une page peut dire sans feuille de
style :

- le texte **centré** ou mis **à droite** quand la page le demande
  (`<center>`, `align="center"`, `text-align` écrit dans la balise) ;
- ce que la page **cache** n'est pas montré (`hidden`, `display:none`,
  `visibility:hidden` écrits dans la balise), ni les cases à cocher hors
  d'un formulaire (des astuces de menus) ;
- deux liens collés l'un à l'autre (la page les espaçait par son style)
  reçoivent une espace ; une suite de `<br>` ne laisse qu'une ligne vide ;
  une ligne faite seulement d'espaces insécables disparaît ;
- le texte des attributs (images, boutons) est lu comme celui de la page :
  « [Next Page &gt;] » devient « [Next Page >] ».

**Les images (V1.22.0)** : les **PNG** et les **JPEG** de la page, lus par
les décodeurs du noyau (`kernel/png.c`, `kernel/jpeg.c`, compilés avec le
programme comme pour Pulsar), à la taille que la page leur donne, jamais
plus larges que la page, chaque point la moyenne de ceux qu'il couvre. Le
texte s'affiche d'abord ; les images arrivent ensuite **une par une**
(« Images 3 / 12 » en bas à droite), la page se remet en place quand la
taille d'une image n'était pas dite. 40 images au plus par page, 40 Mo au
plus pour elles. Les images « `data:` » (PNG, JPEG) sont lues sur place.
Ne sont pas montrés : GIF, WebP, SVG, AVIF, PNG entrelacé, JPEG
progressif ; leur texte de remplacement reste (« [logo] »). Les points
d'un pixel qui comptent les visites ne sont pas demandés.

**Les formulaires (V1.22.0)** : un champ se choisit comme un lien (LB/RB,
ou la souris) ; **A** ouvre le clavier pour y écrire (« Texte du champ »),
**START** valide. Quand le formulaire n'a qu'un champ, il est envoyé tout
de suite, comme avec la touche Entrée d'un PC ; sinon, A sur le bouton
l'envoie. Les cases et les boutons radio se cochent avec A. Envoyés : les
champs remplis, les champs cachés que la page a mis dans son formulaire,
les cases cochées et le bouton choisi, en `GET` (dans l'adresse) ou en
`POST`, comme la page le dit. Les listes déroulantes (`<select>`) et les
zones de texte (`<textarea>`) ne sont pas encore lues.

**Les endroits d'une page (V1.22.0)** : un lien « `#...` » (« Aller au
contenu » de Wikipédia) fait défiler la page jusqu'à l'élément de ce nom
(`id`, `<a name>`), aussi quand il mène à une autre page.

**La souris (V1.22.0)** : une flèche suit la souris ; montrer un lien le
choisit (son adresse s'affiche en bas), le **bouton gauche** l'ouvre (ou
choisit un champ, un bouton, une case, une touche du clavier à l'écran), le
**bouton droit** revient en arrière, la **molette** fait défiler.

**Rien d'autre** : ni styles (CSS) en dehors de ce qui est écrit dans les
balises, ni scripts (JavaScript), ni cookies, ni téléchargements. Une page
compressée (gzip) n'est pas lue (le navigateur demande
`Accept-Encoding: identity`, que la plupart des sites respectent). 8 Mo au
plus par page.

Les lettres sont celles du lecteur vidéo (Aileron, Latin-1) : les
caractères hors de Latin-1 sont remplacés par le plus proche (les
guillemets courbes par des droits, les tirets par « - », « € » par
« EUR ») ou par « ? ». Le texte est lu en UTF-8, ou en Latin-1 /
Windows-1252 quand la page le dit.

## Les boutons

| Bouton | Effet |
| --- | --- |
| Y | le clavier à l'écran : une adresse, ou des mots à chercher |
| LB / RB | le lien précédent, le suivant (la page défile jusqu'à lui) ; aussi les champs, boutons et cases |
| A | ouvrir le lien choisi ; écrire dans un champ ; envoyer par un bouton ; cocher une case |
| B | revenir à la page d'avant (ou arrêter un chargement) |
| X | recharger la page |
| Croix haut / bas, stick gauche | défiler |
| LT / RT | une page plus haut, plus bas |
| START | la page d'accueil |
| BACK | quitter |
| Souris | montrer choisit ; gauche ouvre ; droit revient ; molette défile |

**Le clavier** (Y) : la croix choisit une touche (AZERTY, chiffres et
signes des adresses, « MAJ », « Espace », « Effacer », « .com », « .fr »,
« https:// », « OK »), A la tape, X efface, Y met un espace, START valide,
B annule. Ce qui est tapé devient une adresse quand il a un point et pas
d'espace (« fr.wikipedia.org » devient « https://fr.wikipedia.org/ ») ;
sinon ce sont des **mots cherchés** avec DuckDuckGo Lite
(`https://lite.duckduckgo.com/lite/?q=...`), la version en texte du moteur.

**La page d'accueil** propose quelques sites qui se lisent bien en texte
(DuckDuckGo Lite, Wikipédia, NPR, CNN Lite, Hacker News, le premier site du
Web au CERN, en `http`, et la page de XenonOS sur GitHub) et dit combien
de certificats d'autorités ont été lus.

## Avant de l'utiliser

1. **Ouvrir Internet** à la manette : Réseau, « Ouvrir Internet », A. Le
   navigateur ne peut rien ouvrir sinon (« Internet est fermé »).
2. Copier `BOUSSOLE.XOA` dans le dossier **`APP`** de la clé (V1.22.0 ; à
   la racine, il marche aussi).
3. Pour les sites en `https://` (presque tous) : copier **`CACERT.PEM`** à
   côté de `BOUSSOLE.XOA`, dans `APP`. C'est la liste des autorités de certification
   de Mozilla, telle que le projet curl la publie
   (`https://curl.se/ca/cacert.pem`, licence MPL 2.0). Depuis le 7 décembre
   2026 (avec l'accord de l'utilisateur), elle est **dans le zip de la
   clé** : données du 3 décembre 2026, 113 autorités, 189 475 octets,
   l'empreinte que curl publie (THIRD_PARTY.md). Les autorités changent :
   une liste plus récente se prend au même endroit (le navigateur ne la
   télécharge jamais lui-même). Sans elle, seules les pages `http://`
   s'ouvrent ; le navigateur le dit.

## La sécurité de HTTPS

- **BearSSL 0.6** fait le TLS (1.0 à 1.2, les suites modernes : ECDHE,
  AES-GCM, ChaCha20-Poly1305), copié **sans modification** dans
  `apps/navigue/third_party/bearssl/` (l'empreinte de chacun de ses 294
  fichiers dans `third_party/BEARSSL-0.6-SHA256.txt`).
- **Le certificat du site est vérifié** contre les autorités de
  `CACERT.PEM`, pour le **nom** demandé, à **l'heure** de la console
  (l'horloge du contrôleur système, mise à l'heure par le tableau de bord ;
  jamais avant le 7 décembre 2026). Un certificat d'une autorité inconnue,
  d'un autre nom ou périmé est refusé avec une page qui le dit ; il n'y a
  **aucun moyen de passer outre**.
- **L'aléa** des clés vient du noyau (`net_random`, voir
  [RESEAU.md](RESEAU.md)) : la console n'a pas de générateur matériel
  connu ; c'est une réserve hachée par SHA-1, brassée par les instants des
  trames reçues, des tours du réseau et des demandes. C'est raisonnable,
  pas prouvé.
- TLS 1.3 n'est pas dans BearSSL 0.6 : un site qui n'accepte que TLS 1.3
  est refusé (« une version de TLS que la console ne connaît pas »).

## Ce qui est envoyé

À chaque page : la demande (`GET`, ou `POST` pour un formulaire qui le
demande), le nom du site, et ce que tout navigateur dit : ce qu'il accepte
(`text/html`, ou les images PNG et JPEG pour une image), les langues
(`fr,en`), « pas de compression », « Connection: close », et son nom
(« Mozilla/5.0 (compatible; XenonOS-Boussole/1.22) »). Un formulaire envoie
ce que l'utilisateur y a écrit et ce que la page y avait mis, rien
d'autre. **Rien sur
l'utilisateur** : ni cookie, ni page d'où l'on vient (`Referer`), ni
identifiant. Les recherches vont à DuckDuckGo, qui ne demande pas de
compte.

## Comment il est fait

| Fichier | Rôle |
| --- | --- |
| `main.c` | le programme : l'écran, la manette, l'historique (24 pages), le clavier, la page d'accueil |
| `url.c` | les adresses : lues, complétées contre la page (liens relatifs, « .. »), ce qui est tapé |
| `http.c` | une page : la demande HTTP/1.1, la réponse lue comme elle vient (sa longueur, en morceaux « chunked », jusqu'à la fin), cinq redirections au plus, 30 s de silence au plus |
| `flux.c` | la connexion : directe, ou TLS par BearSSL, sans jamais attendre ; les autorités lues dans `CACERT.PEM` |
| `html.c` | la page mise en lignes : balises, entités, UTF-8, mots coupés à la largeur de l'écran, liens numérotés ; depuis V1.22.0 les éléments ouverts (alignement, ce qui est caché), les formulaires, les endroits, la place des images |
| `images.c` | V1.22.0 : une image PNG ou JPEG lue et mise à sa taille ; les images `data:` |
| `icone.c` | V1.22.0 : son icône et son nom pour l'onglet Programmes (`scripts/make_icones.py`, jamais à la main) |
| `../video/libc*`, `toile.c`, `police.c` | la petite bibliothèque C et le dessin du lecteur vidéo, pris tels quels (`sources.txt`) |
| `third_party/bearssl` | BearSSL 0.6, inchangé : 277 fichiers C compilés sans rien de propre à un système (ni `/dev/urandom`, ni l'heure d'Unix, ni les instructions d'Intel ou de POWER8), en 32 bits, sans lecture de mots non alignés |

`BOUSSOLE.XOA` fait 428 Ko (391 Ko en V1.21.0) ; il emprunte jusqu'à
96 Mo au noyau pour les pages et leurs images.

## Les essais sur PC (`tests/test_navigue.py`)

Le programme entier compilé pour le PC (avec BearSSL), joué contre le faux
noyau des essais du lecteur, auquel la version 14 donne de **vraies
connexions** vers des serveurs web lancés sur le PC même (127.0.0.1), en
HTTP et en TLS (le `ssl` de Python), avec deux autorités et trois sites
d'essai faits par `tests/navigue/make_certs.sh` (clés d'essai seulement) :

- la page d'accueil, avec et sans `CACERT.PEM` ;
- une adresse tapée **au clavier à l'écran**, touche par touche ;
- une page en https (clé RSA) : son texte (accents, guillemets, entités,
  listes, image remplacée, `<noscript>` montré, script, style et
  commentaire cachés), ses liens choisis (RB) et ouverts (A), relatifs et
  absolus, le retour (B) ;
- un site à clé de courbe elliptique, une page en Latin-1, du texte brut
  en http ;
- une page en morceaux, une redirection, une boucle de redirections, une
  image refusée, une page 404 ;
- les certificats refusés : autorité inconnue, autre nom, périmé (l'horloge
  en 2040), pas de `CACERT.PEM` ;
- Internet fermé, un nom inconnu, une recherche (« xenon os » devient
  `...?q=xenon+os`) ;
- une longue page (3 000 liens) défilée, le lien choisi parmi ceux montrés ;
- les fichiers de BearSSL comparés à leur manifeste ;
- V1.22.0 : une page centrée et mise à droite (la place de chaque mot
  vérifiée), ses parties cachées absentes, deux liens collés espacés, six
  `<br>` qui ne laissent qu'une ligne, les attributs lus ; un formulaire
  envoyé en `GET` depuis le clavier, un autre en `POST` avec deux champs, une
  case et un bouton (ce que le serveur a reçu, octet pour octet) ; un lien
  vers un endroit de la page et vers celui d'une autre ; des images PNG,
  JPEG et `data:` montrées (leurs couleurs comptées sur l'écran), un GIF
  jamais demandé, une image absente qui rend son texte ; la souris qui
  montre, ouvre, revient et fait défiler ; 300 pages abîmées et 200 images
  abîmées lues sans faute, des en-têtes d'images qui annoncent trop refusés
  avant toute lecture.

**Avec la vraie liste** (le 7 décembre 2026, hors de la suite d'essais) : le
navigateur compilé pour le PC lit les 113 autorités de `CACERT.PEM`, refuse
le site d'essai (son autorité n'y est pas), et ouvre de vrais sites par de
vraies connexions du PC : `https://example.com/` (0,2 s) et
`https://fr.m.wikipedia.org/wiki/xbox_360`, redirigé vers fr.wikipedia.org
(546 Ko en 2,2 s, 1 039 liens), leurs certificats vérifiés.

## Limites, honnêtement

- **Rien de cela n'a encore tourné sur la console** : ni les connexions du
  noyau (V1.21.0), ni BearSSL sur le Xenon, ni la vitesse (une poignée de
  main TLS demande quelques dizaines de millisecondes de calcul sur un PC ;
  sur la console, peut-être une seconde).
- Beaucoup de sites modernes sont faits de JavaScript : ils s'afficheront
  vides ou presque. Les sites « lite » ou « text » de la page d'accueil
  sont choisis pour cela.
- Pas de cookies (pas de connexion à un compte), pas de téléchargements,
  pas de listes déroulantes dans les formulaires.
- **Google** s'affiche bien (son logo, sa page centrée, son champ), mais sa
  **recherche demande JavaScript** depuis 2025 : sans lui, Google répond
  seulement « Cliquez ici si vous n'avez pas été redirigé ». Pour chercher,
  **Y** puis des mots : DuckDuckGo Lite répond sans JavaScript (essayé le
  7 décembre 2026 depuis le PC : de vrais résultats).
- Pourquoi pas de JavaScript : un petit moteur existerait (QuickJS, MIT,
  environ 700 Ko), mais les sites s'en servent pour construire la page par
  le DOM et le CSS complets d'un navigateur moderne ; même avec lui, Google,
  YouTube ou Gmail ne marcheraient pas.
