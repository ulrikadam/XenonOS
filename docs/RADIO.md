# La radio par internet (V1.88.0)

Sur la demande de l'utilisateur (« dans l'onglet Multimédia il faut créer un
lecteur de radio via le web », puis « annuaire plus la liste », 23 décembre
2026). Le programme est `RADIO.XOA`, dans `XENONOS\Programmes` ; il s'ouvre par
**Multimédia › Radio**.

## Les listes

| Onglet | Ce qu'il montre |
| --- | --- |
| Ma liste | les stations de `RADIOS.TXT`, à côté de `RADIO.XOA` |
| France | les stations françaises les plus écoutées de l'annuaire libre radio-browser.info |
| Monde | les plus écoutées de l'annuaire, tous pays |
| Genres | 18 genres (pop, rock, jazz, classique, info...) ; A ouvre les plus écoutées du genre |

`RADIOS.TXT` se modifie sur le PC : une station par ligne, `Nom | adresse`
(http ou https, MP3 ou AAC). Les lignes qui commencent par `#` sont ignorées.
Le fichier livré contient sept stations publiques de Radio France. **Une mise
à jour ne le remplace jamais** (ni le paquet signé, ni l'outil Windows) : c'est
la liste de l'utilisateur. Sans le fichier, la radio part de ces sept stations.

De l'annuaire, la radio ne garde que ce qu'elle sait jouer : MP3, AAC, AAC+,
pas le HLS. Elle ne demande l'annuaire qu'à l'ouverture d'un onglet qui en
vient.

## Les boutons

| Bouton | Effet |
| --- | --- |
| haut, bas | choisir une station ; gauche, droite : une page |
| A | écouter la station choisie (ou la mettre en pause si c'est elle qui joue) |
| X | pause, reprise (une radio en direct reprend où elle en est) |
| LB, RB | l'onglet précédent, le suivant |
| LT, RT | le volume, en dix crans |
| B | retour au menu, **la radio continue** ; sans station qui joue, B ferme la radio |
| GUIDE | depuis le menu : revenir à la radio, pause, station suivante, précédente, arrêter |

## Comment elle marche

- Deux connexions à la fois (le flux de la station, l'annuaire), celle de
  Boussole (`apps/navigue/flux.c`, BearSSL) compilée deux fois (`flux2.c`) ;
  les certificats de `CACERT.PEM`. La partie réseau est seule dans
  `apps/radio/reseau.c` : les redirections, les morceaux (« chunked »), les
  titres en cours (ICY, `Icy-MetaData`), les listes `.m3u` et `.pls`.
- Les décodeurs de Pulsar : minimp3 pour le MP3, faad2 pour l'AAC et le
  HE-AAC (l'écran affiche alors la mention de faad2, comme la GPL le demande).
- Trois secondes du flux sont gardées avant d'être entendues : les pauses du
  Wi-Fi passent sans coupure. Une station coupée est rappelée trois fois, à
  deux secondes d'intervalle.
- `RADIO.SAV` garde le volume, l'onglet et la dernière station (une
  sauvegarde vierge de 512 octets est livrée dans `XENONOS\Sauvegardes`).
- Internet fermé : « Internet est fermé : A pour l'ouvrir » (le service
  `net_ask_open` de la version 23).
- Rien de ce qui vient d'une station ou de l'annuaire n'est cru : chaque
  longueur est vérifiée, chaque boucle finit.
- Derrière le menu, le noyau la sert comme Pulsar (le son, les ordres du
  guide), et en plus ses connexions.

## Vérifié

- Sur le PC, sur le vrai internet (le programme compilé pour le PC) : France
  Inter (MP3), FIP (AAC), Europe 1 (https, en morceaux), NRJ Hits (HE-AAC,
  titres ICY), Skyrock, la liste France de l'annuaire et sa première station.
- `tests/test_v1880.py` : des stations servies sur le PC (MP3 avec titres,
  en morceaux, derrière une redirection, une liste `.m3u` ou `.pls`), le HLS
  refusé, une station absente (404), l'annuaire en TLS et ce qu'il en garde,
  un annuaire abîmé, internet fermé, les genres.
- Sur la console (23 décembre 2026) : « ça fonctionne » ; la radio continue
  derrière le menu.
