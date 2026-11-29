# Console texte et écran d'erreur (M3)

## Pourquoi

Jusqu'à M2, une faute du processeur laissait l'écran figé sans explication :
le processeur partait dans les anciens gestionnaires de XeLL, qui ne sont plus
valides une fois notre noyau lancé. Avant d'écrire un pilote USB pour la
manette, le noyau doit pouvoir dire où et pourquoi il s'est arrêté.

## Console texte

`kernel/console.c` gère une grille de caractères dessinée dans le framebuffer
hérité : lignes qui défilent, retour à la ligne automatique, six couleurs,
nombres décimaux et hexadécimaux, et une ligne d'état fixe en bas (le compteur).
Seules les cellules dont le contenu change sont redessinées. Une marge de 5 %
est laissée de chaque côté, car les téléviseurs rognent parfois les bords.

| Largeur de l'image | Échelle | Exemple |
| --- | --- | --- |
| 1280 et plus | 3 | 1280×720 : 64 colonnes, 23 lignes + état |
| 640 à 1279 | 2 | 640×480 : 48 colonnes, 23 lignes + état |
| moins de 640 | 1 | 320×240 : 48 colonnes, 23 lignes + état |

Les minuscules sont affichées en majuscules ; un caractère sans dessin
apparaît comme un rectangle. `kernel/screen.c` compose l'écran de démarrage,
la ligne du compteur et le rapport d'exception. Ces trois fichiers n'accèdent
à aucun matériel et sont exécutés tels quels par les tests PC.

## Vecteurs d'exception

Base vérifiée dans libxenon `1334a0ff…` : `startup_from_xell.S` règle
`HRMOR = 1 << 63`, `drivers/elf/elf_run.S` ne le modifie pas avant de lancer
l'ELF, et `devkitxenon/app.lds` place la section `.except` au début de l'image
(adresse virtuelle `0x80000000`, soit le début de la RAM). Les vecteurs
d'exception du processeur sont donc en RAM physique, de `0x100` à `0x17ff`,
aux mêmes adresses de mode réel que celles que le noyau utilise déjà.

Après le premier affichage, le noyau copie dans chaque emplacement de vecteur
(tous les `0x80` octets de `0x100` à `0x1780`) trois instructions :
sauver r3, charger le numéro du vecteur, sauter à `xo_exception_entry`
(saut absolu, vérifié dans l'ELF par `verify_elf.py`). Les lignes de cache
sont ensuite publiées (`dcbst`, `icbi`). **Seule de la RAM est écrite** :
aucun registre de périphérique, aucune mémoire persistante.

`arch/powerpc/vectors.S` enregistre alors le vecteur, SRR0, SRR1, DAR, DSISR,
LR, CTR, r0, r1, r3, r4 et PIR, repasse en mode réel 32 bits sur une pile
séparée de 8 Kio, puis `xo_crash_main` affiche le rapport sur fond rouge et
arrête le noyau. Une seconde exception pendant le rapport arrête simplement
le processeur, sans effacer le premier rapport.

Toute exception est fatale : il n'y a ni reprise, ni interruptions (elles
restent masquées), ni pile d'appels affichée.

## Version d'essai

`build/xenon-crashtest.elf` est le même noyau avec une faute volontaire : il
affiche cinq lignes numérotées par seconde (le défilement devient visible vers
la cinquième seconde), puis exécute une instruction invalide à dix secondes.
Résultat attendu : écran rouge « EXCEPTION 00000700 », « PROGRAMME », et une
adresse SRR0 de la forme `00000000 001xxxxx`. Ce fichier sert uniquement à
vérifier le rapport d'erreur sur la console ; il se copie sous le nom
`xenon.elf` le temps de l'essai.

## Limites

- Non exécuté sur console au moment de la rédaction : l'emplacement réel des
  vecteurs et l'entrée en exception ne sont établis que par lecture des sources.
- Si cette hypothèse était fausse, l'essai de faute laisserait l'écran figé
  sur les lignes d'essai au lieu de passer au rouge ; le noyau normal, lui,
  ne serait pas affecté tant qu'aucune faute ne survient.
- Les cinq autres threads matériels n'ont pas leur propre pile d'exception ;
  ils sont à l'arrêt et une faute de leur part n'est pas attendue.
- Les valeurs sont celles du premier niveau d'exception ; une erreur machine
  peut laisser des registres peu fiables.
