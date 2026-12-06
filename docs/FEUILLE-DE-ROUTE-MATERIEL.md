# Vers tout le matériel : la feuille de route (après V1.0.0)

Demandée par l'utilisateur le 5 décembre 2026 : « esque le cpu ram et gpu
et gérer a 100% ??? », puis « continue le développement pour intégrer à
100% le matériel ». Le point fait ce jour-là : les trois marchent, aucun
n'est exploité à fond. Voici la suite, en trois voies, chaque étape étant
un jalon annoncé, écrit seulement sur décision de l'utilisateur. Les
étapes qui écrivent dans le matériel d'une façon nouvelle demandent en
plus son accord exprès (règles d'`AGENTS.md`), et suivent toujours le code
de libxenon, de XeLL ou de Linux : rien n'est deviné.

## Où l'on en est (V1.0.0)

| | Ce qui marche | Ce qui manque |
| --- | --- | --- |
| **Processeur** (3 cœurs, 6 fils) | Les 6 fils démarrent et travaillent ; le noyau sur le fil 0, les 5 autres pour le dessin (6 bandes), la clé du wifi, le décodage des images, les programmes et leurs tâches ([COEURS.md](COEURS.md)) ; repos et sommeil des fils ; protection de la mémoire ([PROTECTION.md](PROTECTION.md)) ; la minuterie, le gestionnaire d'alimentation et le disque dur servis par interruption ([EXCEPTIONS.md](EXCEPTIONS.md)) | Le lecteur de disque, le son, le réseau, l'USB et l'écran sont encore interrogés en boucle ; le noyau ne se sert pas du calcul vectoriel ; deux programmes au plus. **Écrit en V1.9.0 (M138), pas encore essayé sur la console** : le lecteur, l'USB, le réseau et l'écran par interruption, le fil 0 au repos jusqu'à la suivante, le calcul vectoriel pour les copies ; le son reste interrogé (aucune source : Linux lui-même n'en reçoit pas) |
| **Mémoire** (512 Mo) | Tout est réparti et déclaré ([MEMOIRE.md](MEMOIRE.md)) ; 416 Mo essayés à chaque démarrage ; 192 Mo prêtés à la demande | 224 Mo réservés en permanence aux images PNG et JPEG ; les 64 Mo du haut laissés à XeLL et à l'écran |
| **Puce graphique** | L'écran réglé par XenonOS ; la 3D en sept étapes, confirmée sur la console, offerte aux programmes ([3D.md](3D.md)) | L'interface dessinée par le processeur ; deux programmes de dessin (« shaders ») seulement ; la définition de départ ; une recopie de l'image à chaque fois |

## Voie 1 : la mémoire (sans écriture nouvelle dans le matériel)

1. **Fait en M126 (V1.1.0), pas encore essayé sur la console.** Les zones
   des images à la demande : les 224 Mo (et 2 Mo sans emploi) font partie
   du distributeur, qui passe de 192 à 418 Mo ; une image y emprunte ses
   trois zones le temps d'être lue et montrée. Les programmes empruntent
   toujours dans les 192 Mo du haut, la fenêtre que leurs pages peuvent
   montrer. La page Mémoire de l'Atelier est dessinée en jauges.
2. **Les 64 Mo du haut** : **commencé en M126**, en les regardant
   seulement (une somme de chaque mégaoctet chaque minute, le journal dit
   combien ont changé). **V1.10.0** : jamais un changement en aucune
   séance ; les 32 Mo sous l'écran sont prêtés (le distributeur passe à
   450 Mo), les 32 Mo à partir de l'écran restent regardés. Rien n'y sera écrit sans preuve qu'ils ne servent
   plus, puis une décision de l'utilisateur.

## Voie 2 : la puce graphique

1. **Échanger deux images au lieu de recopier** : l'interface redessine
   toute l'image à chaque fois depuis V1.0.0, et c'est exactement le cas
   où l'échange gagne ([PUCE-GRAPHIQUE.md](PUCE-GRAPHIQUE.md)) : environ
   3 ms par image de moins. C'est l'écriture de M47 (`xo_gpu_show`),
   employée à chaque image : **accord exprès** nécessaire.
2. **Écrit en M127 (V1.2.0), réussi sur la console le 5 décembre 2026**
   (fond fidèle à 1 près, transparence, 30 images en 32 ms, soit environ
   1 ms par image contre 20 ms au processeur) : un essai
   dans l'Atelier, la puce pour l'interface.** Elle dessine le fond de
   l'interface dans l'image cachée, puis un carré à moitié transparent
   par-dessus ; le noyau relit, compare et chronomètre
   ([3D.md](3D.md), étape 8). Ce qu'il dira (fidélité, transparence,
   temps) décidera de la façon de dessiner l'interface avec la puce.
   Lancé par un bouton, jamais au démarrage.
3. **L'interface composée par la puce** : **écrit en V1.8.0 (M137),
   réussi sur la console le 5 décembre 2026** (dessin 3 à 5 ms au lieu de
   15, charge 3 à 6 %) (l'accord exprès de l'utilisateur, « ok
   pour tout ») : la puce mise en route au démarrage, le fond en demi-taille
   agrandi par elle, la face sur un calque posé par elle seulement quand
   elle change, l'image écrite par elle dans l'image affichée
   ([3D.md](3D.md), étape 9).
4. **D'autres programmes de dessin** : il faudrait les écrire dans le
   langage de la puce sans l'outil d'origine (XNA 3.0) ; une étude à part,
   sans promesse.
5. **Une autre définition (1080 lignes)** : **aucune source** (vérifié le
   6 décembre 2026 : libxenon s'arrête à 720 lignes, XeLL aussi, Linux
   garde le mode trouvé). **V1.10.0** ajoute une batterie d'essais qui ne
   change jamais l'écran (le téléviseur, la mémoire, le dessin, la puce) ;
   les réglages eux-mêmes attendent une vraie source. **V1.11.0** : le
   petit chargeur relève, sans rien écrire, ce que le tableau de bord laisse
   dans la puce vidéo et la puce graphique (la méthode de Dumpana) : réglé
   en 1080p, il donnera la source qui manque. **Fait le 6 décembre 2026**
   (le tableau de bord sort un vrai 1080p avec une image 1280×720 agrandie).
   **V1.12.0** : l'essai du 1080p, avec retour tout seul au 720p.

## Voie 2 bis : l'USB, à 100 % (demandé le 5 décembre 2026)

« Le souci de wifi vient des ports usb, il faut absolument les gérer à
100 % ». Fait en V1.5.3 : les écritures longues sur la clé par 16
secteurs, le Wi-Fi servi pendant une longue copie et rejoint s'il est
perdu. À venir, chaque étape annoncée et essayée :

**Écrit en V1.6.0 (M135), pas encore essayé sur la console** : la cause
des coupures trouvée et corrigée (le Wi-Fi par trames entières), puis les
étapes 1 et 2 ci-dessous.

1. **La haute vitesse automatique pour la clé à l'avant**, où elle partage
   son contrôleur avec le Wi-Fi et le récepteur des manettes (M43B l'a fait
   à la demande, sur la page de l'USB) : 600 Ko/s deviendraient 13 Mo/s.
2. **Le module Wi-Fi remis en route sans redémarrer** quand il n'entend
   plus rien (vu après la sauvegarde de V1.5.2).
3. **Les autres appareils** : un hub USB, plusieurs manettes, une souris.
4. **L'USB par interruption**, avec les autres appareils (voie 3).

## Voie 3 : le processeur et les interruptions

L'ordre choisi par l'utilisateur le 2 décembre 2026 (« faire les choses
dans l'ordre pour que tout soit maîtrisé à 100 % ») continue : après le
pont et le disque dur, **le lecteur de disque**, puis le son, le réseau
câblé, l'USB et **l'écran** (le retour d'image servi par interruption :
plus d'attente active avant de montrer une image). Chaque appareil passe
par les mêmes étapes : regarder sans rien changer, un essai court, en
continu, au démarrage ; chaque écriture nouvelle avec l'accord exprès de
l'utilisateur, d'après le pilote de Linux 2.6.24 déjà lu.

- **V1.14.0** : un hub, une souris (pointeur et clic) et jusqu'à quatre
  manettes ([USB.md](USB.md)) ; le 1080p gardé au démarrage (Réglages ›
  Résolution).
- **Le lecteur de disque : écrit en M128 (V1.3.0), essayé sur la console
  le 6 décembre 2026 (avec V1.13.0) : réussi** (9 commandes, 17
  interruptions). Un essai dans l'Atelier qui regarde et sert le lecteur le
  temps de neuf commandes, puis remet tout ([EXCEPTIONS.md](EXCEPTIONS.md),
  étape 7). En continu depuis V1.9.0 (la table des appareils) : 34
  interruptions comptées pendant la lecture d'un DVD le même jour.

Ensuite, si utile : le calcul vectoriel dans le dessin (quatre points à la
fois), plus de deux programmes à la fois.

## Ce qui ne sera pas fait

- La vitesse du processeur, les tensions, le ventilateur, les voyants :
  la console les gère seule ; exclus sans demande expresse.
- La NAND, les eFuses, l'hyperviseur, les jeux, la clé du lecteur, Xbox
  Live : exclus par les règles du projet.
- « 100 % » au sens strict : certaines parties de la puce graphique ne
  sont documentées nulle part de façon sûre ; on s'arrête où les sources
  s'arrêtent.
