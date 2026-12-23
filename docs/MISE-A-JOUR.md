# La mise à jour par internet (V1.87.0)

> V1.88.0 : `XENONOS\Programmes\RADIOS.TXT` (la liste de radios de
> l'utilisateur) n'est jamais dans le paquet : une mise à jour ne la remplace
> pas. Sans elle, la radio part de ses stations de départ.

Sur la demande de l'utilisateur (« avant de publier, je souhaite, par je ne
sais quelle méthode, pouvoir mettre à jour XenonOS via internet », puis « oui,
ce plan me convient », 23 décembre 2026).

## Pour s'en servir

**Système › Mise à jour** lance `MAJ.XOA`. Il demande à GitHub la
dernière version publiée, montre son numéro et sa taille, puis, sur **A**, la
télécharge et la donne au noyau, qui la vérifie et l'installe. Il faut une
connexion à internet (le câble ou le Wi-Fi) et Internet ouvert (Réglages ›
Réseau). Après « Mise à jour faite », on éteint puis on rallume la console.

Rien n'est demandé à internet sans qu'on le veuille : ni au démarrage, ni en
arrière-plan.

## Ce qui est mis à jour, et ce qui ne l'est jamais

- **Mis à jour** : le noyau `NOYAU.ELF` (l'ancien est gardé sous le nom
  `NOYAU-ANCIEN.ELF`) et tout ce qui est dans `XENONOS` (programmes,
  émulateurs, thèmes, langues, `INTERFACE.DAT`). Un nouvel émulateur ou un
  nouveau programme arrive tout seul : c'est un fichier de plus dans le paquet,
  son dossier est créé.
- **Jamais touchés** : les sauvegardes (`.SAV`), `xenon.elf` (le petit
  chargeur), `xell-2f.bin`, `BadUpdatePayload`, `Content`, les jeux et les
  fichiers de l'utilisateur. Rien n'est effacé.
- **Si la nouvelle version ne démarrait pas** : l'outil Windows
  `XenonOS-Cle` remet la clé d'aplomb (et `NOYAU-ANCIEN.ELF` est l'ancien
  noyau, à renommer `NOYAU.ELF` sur le PC).

## Pourquoi c'est sûr

- **Une signature.** Le paquet, `XenonOS-MAJ.xou`, porte la liste de ses
  fichiers (chacun avec sa taille et son empreinte SHA-256), et cette liste est
  signée en Ed25519 par la clé du projet. La partie secrète de la clé reste sur
  l'ordinateur de l'utilisateur (`work/cle-mise-a-jour`, jamais dans le
  dépôt ni sur GitHub) ; le noyau ne contient que la partie publique
  (`kernel/update.c`). Un paquet qui n'est pas signé par elle est refusé, même
  s'il vient de GitHub, de même qu'un fichier qui ne correspond pas à la liste,
  un chemin hors de `XENONOS` ou vers une sauvegarde, une version qui n'est pas
  plus récente.
- **Les rôles séparés.** `MAJ.XOA`, un programme sans droits, ne fait que
  télécharger (en https, par la connexion de Boussole et les autorités de
  `CACERT.PEM`). C'est le noyau qui vérifie et écrit (services 22 :
  `update_begin`, `update_part`, `update_check`, `update_install`). Tout est
  vérifié avant que le premier octet ne soit écrit.
- **Le noyau écrit `NOYAU.ELF` seulement pour une mise à jour vérifiée** :
  la protection de la clé ne s'ouvre que le temps de cette écriture
  (`xo_fatw_kernel_open`, `kernel/fat_write.c`). Chaque fichier est écrit sous
  un autre nom puis mis à sa place : une coupure laisse l'ancien ou le nouveau.
- **Ed25519** est vérifié par `kernel/sign.c`, d'après TweetNaCl (domaine
  public), avec son SHA-512 ; toutes ses constantes sont calculées à partir de
  leur définition (`scripts/maj.py`).

## Le paquet

`python scripts/maj.py paquet XenonOS-vX.Y.Z-USB.zip XenonOS-MAJ.xou --cle FICHIER`
le fait à partir du zip USB d'une version :

```
"XOMAJ001", la longueur de la liste (4 octets, gros-boutiste), la liste :
    version V1.87.0
    fichier <octets> <sha256 en hexadécimal> <chemin>      (un par fichier)
la signature Ed25519 de la liste (64 octets), puis chaque fichier à la suite.
```

Il est publié avec chaque version sous le nom fixe `XenonOS-MAJ.xou`, pour que
le lien de GitHub vers « le fichier de ce nom de la dernière version » le
trouve. `MAJ.XOA` en demande d'abord les 64 premiers Kio (la liste et sa
signature : le numéro de version, sans tout télécharger), puis le tout.

## La clé du projet

`python scripts/maj.py cle FICHIER` la fait (elle ne remplace jamais une clé
existante). **Il faut en garder une copie à l'abri** : sans elle, plus aucune
mise à jour par internet ne peut être signée (il resterait l'outil Windows).
`python scripts/maj.py publique FICHIER` redonne sa partie publique.

## Essais

`tests/test_v1870.py` : le vecteur d'essai de la RFC 8032, des signatures du
script acceptées et chaque changement refusé, le SHA-512 du noyau égal à
celui de Python ; un paquet lu dès sa tête ; installé en entier sur une clé
simulée (nouvel émulateur, ancien noyau gardé, rien d'effacé, les
sauvegardes intactes) ; refusé sans rien écrire quand un fichier est abîmé,
la version pas plus récente ou le paquet incomplet ; les chemins interdits
refusés même signés.
