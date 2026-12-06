# Étude du démarrage — 29 novembre 2026

## Décision pour le matériel rapporté

**Le choix a changé : l'utilisateur prévoit la mise à jour officielle
séparément et demande maintenant le premier affichage du noyau.**
La mise à jour n'a pas été effectuée ni observée par l'agent.
Son dashboard annoncé, 17349, ne satisfait pas le prérequis 17559 du
[BadUpdate amont](https://github.com/grimdoomer/Xbox360BadUpdate).
Nous n'avons pas établi de méthode équivalente pour 17349 respectant toutes
les contraintes. Cette absence de parcours vérifié n'est pas une preuve
qu'aucune autre méthode n'existe.

Le fait qu'un exploit soit temporaire ne rend pas sa mise à jour préalable
temporaire. La contrainte sans écriture NAND/eFuses reste appliquée à XenonOS ;
la mise à jour officielle préalable constitue un choix distinct de l'utilisateur.
Les mécanismes d'anti-retour impliquent des compteurs liés aux
eFuses ; nous n'affirmons pas avoir audité les changements précis de chaque
fusible pour la transition 17349 → 17559.
[Documentation Free60 sur les eFuses](https://free60.org/Hardware/Fusesets/).

## Parcours étudié, conditionnel

Console **déjà** en 17559 → BadUpdate, éventuellement déclenché par ABadAvatar
→ FreeMyXe → XeLL chargé en mémoire → ELF XenonOS.

Depuis M121 (4 décembre 2026, sur la seconde clé de l'utilisateur), sans
l'écran bleu : FreeMyXe → la première partie de XeLL, inchangée → le petit
chargeur de XenonOS → `NOYAU.ELF` ([DEMARRAGE-SANS-XELL.md](DEMARRAGE-SANS-XELL.md)).

Cette chaîne est documentée par [Free60](https://free60.org/Hacks/Bad_Update_Hack/).
Elle n'a pas été exécutée ici. BadUpdate annonce une exécution non persistante
et doit être relancé après extinction. [ABadAvatar](https://github.com/shutterbug2000/ABadAvatar)
change le point d'entrée via les avatars ; ce n'est ni un noyau ni un chargeur
ELF. Ses données d'avatars sont un prérequis distinct : si elles manquent,
ne pas transformer automatiquement leur installation en étape autorisée.

[FreeMyXe](https://github.com/FreeMyXe/FreeMyXe) prévoit explicitement le lancement
de XeLL et demande de rester déconnecté du réseau Xbox et d'Internet avant
l'exploitation. Le guide Free60 est moins restrictif sur Ethernet après XeLL :
aucun réseau n'est nécessaire au présent jalon, donc aucun branchement réseau
n'est proposé. Le README actuel de FreeMyXe prévoit un fichier XeLL externe ;
il faut examiner le contenu exact de la version retenue, sans supposer qu'une
archive quelconque contient tout.

XeUnshackle est une autre application de patches. Nous n'en avons pas besoin
pour ce jalon, ni d'un ensemble de patches destiné aux jeux. Le noyau n'utilise
aucun des services de ces applications une fois lancé.

## XeLL et la contrainte NAND

XeLL ne doit pas être assimilé à un chargeur garanti en lecture seule :
le [projet amont](https://github.com/Free60Project/xell-reloaded) documente des
fonctions de mise à jour et de flash. Le code `source/lv2/file.c` examiné
contient un chemin vers `try_rawflash`.

Avant tout essai futur : examiner les binaires exacts et tous les supports
que XeLL peut rechercher ; exclure notamment `updflash.bin`, `updxell.bin`,
les configurations de démarrage inconnues et les outils de flash.
Une sélection de fichiers prudente ne constitue pas un audit complet du
chargeur. Une garantie forte exigera une version auditée où ces chemins sont
absents, compilée et validée séparément. Rien de cela n'a été flashé ici.

## Informations à relever ensuite, sans modifier la console

- Dashboard de la seconde Slim et de la Fat, si elles peuvent être allumées
  avec leur alimentation correctement identifiée.
- Caractéristiques des alimentations et étiquettes des consoles ; ne pas
  publier les numéros de série, CPU keys ou DVD keys.
- Pour une éventuelle console déjà en 17559 : présence des données d'avatars
  et choix précis des versions de la chaîne de lancement.

Une console compatible pourrait permettre l'essai du noyau. Cela ne prouve
pas qu'aucun composant du dashboard ou de la chaîne
tierce n'effectue une écriture persistante ; ce point reste à vérifier pour
une interprétation globale et absolue de la contrainte.
