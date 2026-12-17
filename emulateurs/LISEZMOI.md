# Les émulateurs de XenonOS

*In English: the game console emulators of XenonOS. Each one is a XenonOS program (`.XOA`), started
by the Games section with the game you chose on your USB key. They come ready-made in the USB
archive of each release, and the sources here rebuild them. The documentation is in French. No
game, no ROM and no BIOS is provided.*

Ce sont des programmes XenonOS ordinaires (`.XOA`). L'onglet **Jeux** les lance et leur donne le
jeu choisi sur la clé. Depuis la V1.82.1, ils sont dans ce dépôt, avec XenonOS, et dans l'archive
USB de chaque version. Ils étaient avant dans un dépôt à part, XenonOS-Emulateurs.

> **Aucun jeu, aucune ROM, aucun BIOS n'est fourni.** Les fichiers `GAME.*` et `DEMO.*` sont de
> petites démos écrites pour ces émulateurs. Utilisez seulement des jeux que vous avez le droit
> d'utiliser.

## Les émulateurs

| Dossier | Console | Programme | Cœur | Licence | Jeux de la collection de l'auteur qui jouent sur PC | Sur la console |
| --- | --- | --- | --- | --- | --- | --- |
| [`nes`](nes/LISEZMOI.md) | NES | XNES 1.3 | écrit pour XenonOS | GPL-2.0 | 326 sur 365 | marche très bien, pleine vitesse |
| [`snes`](snes/LISEZMOI.md) | Super Nintendo | XSNES 0.11 | écrit pour XenonOS | GPL-2.0 | 462 sur 569 | la 0.10 marche, à améliorer un peu ; la 0.11 (dessin sur trois fils) pas encore essayée |
| [`mastersystem`](mastersystem/LISEZMOI.md) | Master System, Game Gear, SG-1000 | SMS.XOA | SMS Plus GX | GPL-2.0 ou ultérieure, BSD-3 | 256 sur 273 | marche très bien, 300 images sur 300 à 60 Hz |
| [`megadrive`](megadrive/LISEZMOI.md) | Mega Drive | MD.XOA | module Mega Drive de Mednafen 1.32.1, ymfm, CrabEmu | GPL-2.0 ou ultérieure, BSD-3 | 455 sur 561 | marche très bien, 249 images sur 249 à 50 Hz |
| [`gameboy`](gameboy/LISEZMOI.md) | Game Boy, Game Boy Color | GB.XOA | Gambatte (version libretro) | GPL-2.0 | 846 sur 963 | marche très bien, toutes les images montrées |
| [`playstation`](playstation/LISEZMOI.md) | PlayStation | PS1.XOA | écrit pour XenonOS | GPL-2.0 | 2 sur 2 essayés | **en cours** : un jeu se joue, à 44 % de la vitesse |

« Jouent » : le jeu démarre et son image change pendant un essai automatique d'environ 40 s. Les
autres restent le plus souvent sur une pause ou un menu qui attend une touche. Les essais sur PC se
font dans le simulateur du kit de XenonOS ; ce qui a été vu sur la console est noté à part. Aucun
nom de jeu n'est jamais écrit.

Tous ces émulateurs :
- montrent l'image par la puce graphique, sans lissage, agrandie du plus grand nombre entier qui
  tient dans l'écran (Réglages › Émulateurs de XenonOS change la taille, le lissage et les
  touches, console par console) ;
- jouent le son de la console ;
- tiennent la vitesse de la console (50 images par seconde pour un jeu européen), sauf la
  PlayStation pour l'instant ;
- gardent la partie en quittant, puis la reprennent (pas encore la PlayStation) ;
- écrivent toutes les 5 s une ligne de mesure dans le journal de XenonOS.

**Pas encore ici :**
- **la Nintendo 64** : N64.XOA, un portage de mupen64-360, tourne à pleine vitesse sur la console,
  mais ses formes 3D sont en morceaux en 1080p. Il est mis de côté, et il n'est pas publié : la
  licence d'une partie de son dessin, reprise de mupen64-360, n'est écrite nulle part ;
- la Game Boy Advance et les Game & Watch.

## Installer sur la clé USB

L'archive `XenonOS-vX.Y.Z-USB.zip` de la page des versions contient déjà les émulateurs, rangés où
le noyau les cherche :

```
APP\Emulator\NES\XNES.XOA
APP\Emulator\SNES\XSNES.XOA
APP\Emulator\Mastersystem\SMS.XOA    (et DEMO.SMS)
APP\Emulator\Megadrive\MD.XOA        (et DEMO.MD)
APP\Emulator\gb\GB.XOA               (et DEMO.GB)
APP\Emulator\gbc\GB.XOA              (le même programme)
APP\Emulator\PS1\PS1.XOA             (posez votre BIOS à côté de lui)
```

Rangez ensuite vos jeux dans `Games\Emulator\<marque>\<console>\`, par exemple
`Games\Emulator\Nintendo\SNES\` ou `Games\Emulator\Sony\PS1\`, en fichiers ou en `.zip`. Le nom du
dossier de la console dit au noyau quel émulateur prendre : `NES`, `SNES`, `MASTERSYSTEM`,
`MEGADRIVE`, `GB`, `GBC` ou `PS1` (majuscules ou minuscules) ; celui de la marque est libre.
L'onglet **Jeux** montre les plateformes, les consoles, puis les jeux ; A lance le jeu avec son
émulateur.

Le noyau cherche l'émulateur à côté des jeux, puis dans `APP\Emulator\<dossier de la console>`,
puis dans `APP\Emulator`, puis dans `APP`.

## Construire

Windows x64 et Python 3.11 ou plus récent. À la racine du dépôt, une fois :
`python scripts\bootstrap.py` (Zig 0.14.1, vérifié). Puis :

```powershell
cd emulateurs\mastersystem
python construire.py                         # -> port\build\SMS.XOA
cd ..\megadrive
python construire.py                         # -> port\build\MD.XOA (environ une minute)
cd ..\gameboy
python construire.py                         # -> port\build\GB.XOA

cd ..\nes
python ..\..\sdk\xoa.py build XNES           # -> build\XNES.XOA
cd ..\snes
python ..\..\sdk\xoa.py build XSNES          # -> build\XSNES.XOA
cd ..\playstation\port
python ..\..\..\sdk\xoa.py build PS1         # -> build\PS1.XOA
```

Ces commandes redonnent, **octet pour octet**, les programmes de l'archive USB et ceux qui ont été
essayés sur la console : SMS `189caaae`, MD `bf0c859f`, GB `c99c6a36`, XSNES `3709e1ae`, PS1
`b4003625`. Une exception : XNES. Celui de l'archive (`d6eff80b`, essayé sur la console) a été
construit avec le kit de XenonOS V1.36.0, avec lequel la commande le redonne exactement ; le kit de
ce dépôt donne `afeb1497`, le même code rangé autrement, pas encore essayé sur la console. Le
détail est dans le `LISEZMOI.md` de chaque dossier.

## Licences

Le tout est publié sous la **GPL-2.0**, comme XenonOS (voir [LICENSE](../LICENSE)). Les fichiers
repris d'autres projets gardent leur licence et leurs auteurs, dans leur en-tête et dans le
`LISEZMOI.md` de chaque dossier :

| Projet repris | Licence | Où |
| --- | --- | --- |
| SMS Plus GX (Charles MacDonald, Eke-Eke), YM2413 de MAME | GPL-2.0 ou ultérieure | `mastersystem` |
| Z80 de MAME | BSD-3-Clause | `mastersystem` |
| PSG SN76489 de CrabEmu (Lawrence Sebald) | GPL-2.0 | `mastersystem`, `megadrive` |
| Module Mega Drive de Mednafen 1.32.1 (d'après Genesis Plus de Charles MacDonald), son 68000 | GPL-2.0 ou ultérieure | `megadrive` |
| Z80 de Fuse (Philip Kendall) | GPL-2.0 ou ultérieure | `megadrive` |
| ymfm (Aaron Giles) | BSD-3-Clause | `megadrive` |
| Gambatte (Sindre Aamås), ajouts de libretro | GPL-2.0 | `gameboy` |

XNES, XSNES et PS1.XOA sont écrits pour XenonOS. Seules sont reprises les licences GPL-2.0,
GPL-2.0 ou ultérieure, MIT, BSD et ISC. Ont été écartés, entre autres : Genesis Plus GX, PicoDrive
et le SMS Plus d'origine (licences non commerciales), les parties du son de Mednafen sous LGPL, le
rééchantillonneur de Gambatte-libretro sous GPLv3.

## Comment ils sont faits

XNES et XSNES ont été écrits à l'origine avec ChatGPT pour l'auteur de XenonOS. Ils ont ensuite été
repris et améliorés, comme les portages des autres émulateurs et l'émulateur PlayStation, avec un
assistant de programmation par IA. L'auteur décide de ce qui est fait, essaie sur sa console et lit
le journal. Rien n'est présenté comme marchant sur la console sans y avoir été vu.

## Marques

Nintendo, NES, Super Nintendo, Nintendo 64, Game Boy, Sega, Master System, Game Gear, SG-1000, Mega
Drive, Sony, PlayStation, Xbox et Xbox 360 sont des marques de leurs propriétaires. Ce projet n'est
ni affilié à aucun d'eux, ni approuvé par eux.
