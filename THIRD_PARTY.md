# Attribution du calcul d'adresse vidéo

Le calcul de disposition des pixels Xenos dans `kernel/video.c` est adapté du
fichier `libxenon/drivers/console/console.c`, version
`1334a0ff48c467974b84cdf5927352196cc33eab`. Le reste du pilote de texte et la petite
police sont propres à ce prototype. Aucune bibliothèque libxenon n'est liée.

Notice amont applicable à cette adaptation :

Copyright 2009 Georg Lukas <georg@op-co.de>

All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright
  notice, this list of conditions and the following disclaimer.
* Redistributions in binary form must reproduce the above copyright
  notice, this list of conditions and the following disclaimer in the
  documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.

Le fichier amont mentionne également son adaptation à libxenon par
Felix Domke <tmbinc@elitedvb.net>.

# Autres sources

XenonOS est publié sous licence GPL-2.0 (voir `LICENSE`). Les éléments
suivants ont servi de référence ; aucun de ces fichiers n'est copié ni lié,
**sauf le code 3D de libxenon décrit dans la section suivante**.

- **libxenon** (Free60, licence BSD à trois clauses, version
  `1334a0ff48c467974b84cdf5927352196cc33eab`) : adresses des contrôleurs et
  suites d'écritures de registres reprises dans le même ordre pour
  l'Ethernet (`drivers/lwip/xenon/netif/enet.c`), le son, le contrôleur
  d'alimentation et le démarrage USB ; formes des rapports de manette.
  Copyright (c) 2009, free60.org. USB Stack Copyright (c) 2000-2005, Broadcom
  Corporation.
- **Free60Project/linux-xbox360-wifi** : séquence de démarrage du module
  wifi interne (question `FUNC_INIT`, message `MRVL`, événement 7).
- **Linux, pilote `mwifiex`** (GPL-2.0) : formats des messages du
  micrologiciel Marvell (commandes, recherche, association, clés, en-têtes
  des trames). Le pilote de XenonOS a été écrit d'après ces formats.
- Spécifications publiques : OpenHCI 1.0a, EHCI 1.0, USB Mass Storage
  Bulk-Only, FAT, IEEE 802.11, FIPS 180 et 197, RFC 2104, 2131, 3394, 8018.

# Code de libxenon repris tel quel (3D depuis M48, traduction d'adresses depuis M55)

Pour la puce graphique, XenonOS ne suit pas seulement libxenon : il en
**contient des parties, non modifiées**, apportées par des scripts
(`scripts/xe_from_libxenon.py`, `scripts/xe_draw_from_libxenon.py`,
`scripts/vm_from_libxenon.py`) depuis
la version `1334a0ff48c467974b84cdf5927352196cc33eab` :

- `kernel/xe_ucode.c` : le microcode de la puce (`drivers/xenos/ucode.c`) ;
- `kernel/xe.c`, entre ses repères `GENERATED` : des fonctions de
  `drivers/xenos/xe.c` ;
- `kernel/xe_edram.c`, sous son repère : `drivers/xenos/edram.c` ;
- `kernel/xe_draw.c`, entre ses repères `LIBXENON-BEGIN` et
  `LIBXENON-END` : des déclarations de `drivers/xenos/xe.h`, une fonction
  de `xe_internal.h` et une soixantaine de fonctions de `xe.c` ; plus les
  deux programmes de dessin, le format de sommets, le cube et les appels de
  l'exemple `devkitxenon/examples/xenon/graphics/cube` ;
- `arch/powerpc/vm_libxenon.inc` (depuis M55, `scripts/vm_from_libxenon.py`) :
  des lignes de `startup/xenon/startup_from_xell.S` et de
  `drivers/ppc/except.S`, pour la traduction d'adresses ;
- `apps/cube3d/main.c` : le cube de ce même exemple ;
  `apps/cube3d/g3d_math.h` : les calculs de matrices de cet exemple
  (`engine.c`, `xee.c`), réécrits sans bibliothèque.

libxenon et ses exemples sont sous licence BSD. Notice de libxenon
(`libxenon/LICENSE`), applicable à ces parties :

```text
Copyright (c) 2009, free60.org
USB Stack Copyright (c) 2000,2001,2002,2003,2005, Broadcom Corporation

All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the copyright holder nor the names of its
      contributors may be used to endorse or promote products derived
      from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY free60.org ''AS IS'' AND ANY
EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL free60.org BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE
```

## Démarrer sans XeLL (M111, M114, M118)

- `kernel/xenos_init.c` (M111) contient, entre ses marques LIBXENON-BEGIN et
  LIBXENON-END, du texte de libxenon (licence BSD, notice ci-dessus) :
  `drivers/xenos/xenos.c`, les tables des modes, des fonctions de
  `xenon_smc.c`, `xb360.c` et `xenon_gpio.c`, et `drivers/xenos/xenos_edid.c`,
  lui-même issu de Linux (DRM) sous licence MIT/X11 : sa notice de
  copyright et de permission est gardée telle quelle dans le fichier.
- `kernel/atainit.c` (M114) **suit** l'ordre et les valeurs de
  `drivers/diskio/ata.c` de libxenon, issu de GRUB sous GPL version 3 ou
  suivante, **sans en recopier le texte** : XenonOS est sous GPL-2.0.
- Le petit chargeur (M118, `loader/loader.c`, `arch/powerpc/loader_start.S`)
  **suit** l'ordre des écritures de `usb_shutdown` (`drivers/usb/usbmain.c`)
  et la façon dont `elf_run` (`drivers/elf/elf_run.S`) lâche les fils, de
  libxenon (licence BSD, notice ci-dessus), avec son propre texte.
- L'image de 256 Kio (M120, `scripts/xell_image.py`) porte, inchangés, les
  16 premiers Kio du `xell-2f.bin` livré avec FreeMyXe 1.2.1 : la première
  partie de XeLL Reloaded (projet Free60, construite depuis la version
  b1bb00b, dont le source est dans `work/xell-reloaded`). La copie locale de
  ce source ne contient pas de fichier de licence : l'image n'est faite que
  pour la clé de l'utilisateur, jamais publiée ni mise dans les archives.

## Les lettres de l'interface (M124)

Les lettres de l'interface (`kernel/ui_assets.c`, faites par
`scripts/make_ui_assets.py`) sont dessinées d'après **Aileron Regular**,
de Sora Sagano (dotcolon.net), version 1.102, telle que Pillow
l'embarque (`ImageFont.load_default`). La police dit elle-même
« No Rights Reserved » : elle est versée au domaine public (CC0). Rien
n'est demandé en retour ; la mention est gardée par politesse.

La copie de Pillow n'a pas de lettres accentuées : XenonOS les compose
lui-même (la lettre simple d'Aileron et un accent dessiné en formes par le
script). Elle n'a qu'une graisse : les grandes lettres fines de la V1.76.0
sont les mêmes lettres, amincies par le script (dessinées quatre fois plus
grandes, un point et demi retiré à chaque bord du trait). Les pictogrammes, le fond animé et le logo sont propres à
XenonOS.

Avant M124, la police Cascadia Mono de Windows avait été essayée : sa
licence, dans la version livrée avec Windows, est celle de Microsoft et
non la SIL OFL ; elle n'est donc utilisée nulle part.

## Les décodeurs de Pulsar, PULSAR.XOA (LECTEUR.XOA de V1.15.0 à V1.21.1)

Le lecteur de sons (`apps/lecteur`, `docs/LECTEUR.md`) contient trois
décodeurs écrits par d'autres, **copiés sans aucune modification** dans
`apps/lecteur/third_party/` (téléchargés le 6 décembre 2026 avec l'accord
de l'utilisateur ; empreintes SHA-256 vérifiées par `tests/test_v1150.py`).
Chacun est compilé dans un fichier à lui (`mp3.c`, `flac.c`, `ogg.c`) ; seuls
des réglages du préprocesseur choisissent leurs options. Aucun n'entre dans
le noyau.

- **minimp3** (lieff/minimp3, `minimp3.h`) : MPEG audio, couches I, II et
  III. Licence **CC0 1.0** (domaine public), texte complet dans
  `apps/lecteur/third_party/minimp3-LICENSE.txt`. Options :
  `MINIMP3_NO_SIMD`.
- **dr_flac** (mackron/dr_libs, `dr_flac.h`, version 0.13.5) : FLAC. Au
  choix du lecteur, **domaine public (Unlicense)** ou MIT-0 ; XenonOS prend
  le domaine public. Options : `DR_FLAC_NO_STDIO`, `DR_FLAC_NO_SIMD`,
  `DR_FLAC_NO_WCHAR`, `DR_FLAC_NO_OGG`.
- **stb_vorbis** (nothings/stb, `stb_vorbis.c`, version 1.25) : Ogg
  Vorbis. Au choix, **MIT** ou **domaine public (Unlicense)** ; XenonOS
  prend le domaine public. Options : `STB_VORBIS_NO_STDIO`,
  `STB_VORBIS_NO_PULLDATA_API`.

Ces trois licences sont compatibles avec la GPL-2.0 de XenonOS. La petite
bibliothèque C dont ils ont besoin (`apps/lecteur/libc.c` et
`apps/lecteur/libc/`), le reste du lecteur et les sons d'exemple
(`apps/lecteur/sons/`, faits par `scripts/make_sounds.py` à partir de la
gamme synthétique de `scripts/make_assets.py`) sont propres à XenonOS.
L'AAC (faad2, GPL-2.0 ou suivante) et l'Opus (libopus, BSD) ne sont pas
téléchargés : chacun demandera son propre accord.

### L'AAC du lecteur (V1.16.0)

Ajoutés le 6 décembre 2026, avec l'accord de l'utilisateur (« Oui, avec
l'AAC »), **copiés sans aucune modification** dans
`apps/lecteur/third_party/` (empreintes vérifiées par `tests/test_v1160.py`) :

- **faad2** (knik0/faad2, version 2.11.4, `third_party/faad2/` : sa
  bibliothèque `libfaad`, son en-tête `neaacdec.h`, `COPYING`, `AUTHORS`,
  `README`) : le décodeur AAC (AAC-LC, HE-AAC, HE-AAC v2). Licence **GNU
  GPL version 2 ou suivante** (texte complet dans
  `third_party/faad2/COPYING`), compatible avec la GPL-2.0 de XenonOS.
  Copyright (C) 2003-2005 M. Bakker, Nero AG. Comme ses fichiers le
  demandent (section 2c de la GPL version 2), le lecteur affiche pendant la
  lecture d'un AAC :
  « Code from FAAD2 is copyright (c) Nero AG, www.nero.com ». Compilé tel quel (ses avertissements tus pour lui seul),
  avec `HAVE_INTTYPES_H`, `HAVE_STRING_H`, `HAVE_MEMCPY` et
  `PACKAGE_VERSION="2.11.4"` (`apps/lecteur/sources.txt`).
- **minimp4** (lieff/minimp4, `minimp4.h`) : la lecture des boîtes MP4 (les
  fichiers `.M4A`). Licence **CC0 1.0** (domaine public), texte dans
  `third_party/minimp4-LICENSE.txt`.

Le lecteur emprunte aussi au noyau ses décodeurs PNG et JPEG
(`kernel/png.c`, `kernel/jpeg.c`, propres à XenonOS) pour les pochettes, et
ses lettres sont celles de l'interface (Aileron, CC0, ci-dessus), à d'autres
tailles (`scripts/make_lecteur_assets.py`).

## Le lecteur vidéo, Cinéma : CINEMA.XOA (VIDEO.XOA de V1.19.0 à V1.21.1)

Ajouté dans la nuit du 6 au 7 décembre 2026, avec l'accord de l'utilisateur
(« FFmpeg 9.1 », choisi parmi les propositions), **copié sans aucune
modification** dans `apps/video/third_party/ffmpeg/` : 755 fichiers de
**FFmpeg 9.1** (`ffmpeg-9.1.tar.xz`, ffmpeg.org, 12 557 532 octets, SHA-256
`1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433`) : les
fichiers C que le lecteur compile et les en-têtes qu'ils incluent, avec
`LICENSE.md`, `COPYING.LGPLv2.1`, `CREDITS` et `RELEASE`. L'empreinte de
chacun est dans `apps/video/third_party/FFMPEG-9.1-SHA256.txt`, vérifiée par
`tests/test_v1190.py`. Depuis V1.20.0, un fichier de plus de la même
archive, `libavutil/ppc/float_dsp_altivec.c` (le calcul vectoriel des
nombres à virgule), lui aussi inchangé.

Licence : **GNU LGPL version 2.1 ou suivante** (texte complet dans
`third_party/ffmpeg/COPYING.LGPLv2.1`), compatible avec la GPL-2.0 de
XenonOS. FFmpeg a été configuré sans `--enable-gpl` ni `--enable-version3` :
aucune de ses parties GPL ou (L)GPL version 3 n'est utilisée. Copyright des
auteurs de FFmpeg (`CREDITS`, et l'en-tête de chaque fichier).

Ce qui est à XenonOS dans `apps/video/` : le lecteur lui-même, sa petite
bibliothèque C, `ffstubs.c`, et `ffconfig/`, écrit par le `configure` de
FFmpeg puis retouché par nous (la ligne de configuration sans les chemins
du PC, deux réglages coupés, la variante pour les essais sur PC). Ses lettres
sont celles de l'interface (Aileron, CC0, ci-dessus), à d'autres tailles
(`scripts/make_video_assets.py`). Les vidéos d'essai (`tests/videos`) et de
démonstration sont faites par `scripts/make_video_samples.py` à partir de la
mire et des sons de synthèse de FFmpeg : aucune œuvre de personne.

## Le navigateur, Boussole : BOUSSOLE.XOA (NAVIGUE.XOA de V1.21.0 à V1.21.1)

Ajouté dans la nuit du 6 au 7 décembre 2026, avec l'accord de l'utilisateur
(« Oui, après la vidéo »), **copié sans aucune modification** dans
`apps/navigue/third_party/bearssl/` : **BearSSL 0.6** (`bearssl-0.6.tar.gz`,
bearssl.org, 765 094 octets, SHA-256
`6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14`), de
Thomas Pornin, sous **licence MIT** (`third_party/bearssl/LICENSE.txt`) :
ses fichiers `src/` et `inc/`, `LICENSE.txt` et `README.txt`, 294 en tout,
l'empreinte de chacun dans `apps/navigue/third_party/BEARSSL-0.6-SHA256.txt`,
vérifiée par `tests/test_navigue.py`. Le navigateur prend aussi la petite
bibliothèque C et le dessin du lecteur vidéo (code de XenonOS). Les
certificats d'essai (`tests/navigue/`) sont faits par
`tests/navigue/make_certs.sh` : des clés d'essai, qui ne protègent rien.
**`CACERT.PEM`**, la liste des autorités de certification de Mozilla telle
que le projet curl la publie (`https://curl.se/ca/cacert.pem`), sous
**Mozilla Public License 2.0** (dite dans son en-tête) : téléchargée le 7
décembre 2026 avec l'accord de l'utilisateur (« Oui, télécharge-le »),
**sans modification** : données de Mozilla du 3 décembre 2026, 113
autorités, 189 475 octets, SHA-256
`e356a5219f234da64b8589947e3a6f1ed9fc0906358c8d354d804bf3c0ff2f12`, la même
que `https://curl.se/ca/cacert.pem.sha256`. Elle est dans le zip de la clé,
pas dans les sources ; une version plus récente se prend au même endroit.

## Météo : Open-Meteo (V1.78.0)

La météo de la barre du haut est demandée au service **Open-Meteo**
(`https://open-meteo.com`), sans compte ni clé. Ses données sont sous
**Creative Commons Attribution 4.0 (CC BY 4.0)** : XenonOS le dit à l'écran,
dans chaque langue, là où le lieu se choisit (« Météo : données d'Open-Meteo
(open-meteo.com, CC BY 4.0) »). L'accès gratuit du service est prévu pour un
usage non commercial. Aucun code d'Open-Meteo n'est dans XenonOS :
`kernel/weather.c` écrit les deux demandes et lit les deux réponses. Ce qui
est envoyé est dit dans `docs/RESEAU.md`.

## Titres des CD : MusicBrainz (V1.80.0)

Les titres des CD audio sont demandés au service web de **MusicBrainz**
(`https://musicbrainz.org`), sans compte ni clé. Les données utilisées
(titres, artistes, albums) font partie de ses données principales, placées
dans le **domaine public (CC0)** ; XenonOS le dit quand même à l'écran
(« Titres : MusicBrainz »). Le service demande au plus une demande par
seconde et un nom de programme clair : XenonOS en fait une par disque et se
nomme « XenonOS/<version> ». Aucun code de MusicBrainz n'est dans XenonOS :
`kernel/cdinfo.c` calcule l'identifiant du disque d'après la méthode publiée
par MusicBrainz, écrit la demande et lit la réponse. Ce qui est envoyé est
dit dans `docs/RESEAU.md`.

## Les émulateurs : dossier `emulateurs/` (V1.82.1)

Depuis la V1.82.1, les sources des émulateurs sont dans ce dépôt, dossier
`emulateurs/`, et les programmes prêts dans l'archive USB (`APP/Emulator`).
Ils étaient publiés avant dans un dépôt à part, XenonOS-Emulateurs. Le tout
est sous GPL-2.0. Les fichiers repris d'autres projets gardent leur licence et
leurs auteurs, dans leur en-tête et dans le `LISEZMOI.md` de chaque dossier ;
le tableau est dans `emulateurs/LISEZMOI.md` :

- `emulateurs/mastersystem` : SMS Plus GX (Charles MacDonald, Eke-Eke) et le
  YM2413 de MAME, GPL-2.0 ou ultérieure ; le Z80 de MAME, BSD-3-Clause ; le
  PSG SN76489 de CrabEmu (Lawrence Sebald), GPL-2.0.
- `emulateurs/megadrive` : le module Mega Drive de Mednafen 1.32.1 (d'après
  Genesis Plus de Charles MacDonald) et son 68000, GPL-2.0 ou ultérieure ; le
  Z80 de Fuse (Philip Kendall), GPL-2.0 ou ultérieure ; ymfm (Aaron Giles),
  BSD-3-Clause ; le PSG de CrabEmu, GPL-2.0.
- `emulateurs/gameboy` : Gambatte (Sindre Aamås) et les ajouts de libretro,
  GPL-2.0.
- `emulateurs/nes` (XNES), `emulateurs/snes` (XSNES), `emulateurs/playstation`
  (PS1.XOA), et depuis la V1.84.0 `emulateurs/gamecube` (GC.XOA) et
  `emulateurs/xbox` (XBOX.XOA) : écrits pour XenonOS, GPL-2.0. Les trois
  derniers, sans code repris d'un autre émulateur, suivent des descriptions
  publiques du matériel : psx-spx (la PlayStation) ; le manuel du PowerPC
  750CL d'IBM, YAGCD et WiiBrew (la GameCube) ; les manuels d'Intel et les
  pages de xboxdevwiki sur le noyau, les XBE, XDVDFS et l'EEPROM (la Xbox). Les programmes d'essai de la GameCube et de la Xbox sont
  écrits ici aussi ; aucun IPL, aucun BIOS, aucun noyau de console n'est
  fourni ni demandé par eux.

Aucun jeu, aucune ROM ni aucun BIOS n'est fourni ; les fichiers `GAME.*` et
`DEMO.*` sont de petites démos écrites pour ces émulateurs. N64.XOA n'est pas
publié : une partie de son dessin, reprise de mupen64-360, n'a pas de licence
écrite.

## La signature des mises à jour (V1.87.0)

`kernel/sign.c` vérifie les signatures Ed25519 des paquets de mise à jour
(docs/MISE-A-JOUR.md). Son arithmétique (le corps à 2^255 − 19 en seize
morceaux de 16 bits, l'addition des points, la réduction modulo l'ordre du
groupe) suit **TweetNaCl** (Daniel J. Bernstein, Wesley Janssen, Tanja Lange,
Peter Schwabe, Matthew Dempsky, Sjaak Smetsers), placé dans le **domaine
public** par ses auteurs ; elle est réécrite pour le noyau, aucun fichier n'est
copié. Ses constantes et celles de SHA-512 sont calculées par
`scripts/maj.py`, qui signe en suivant la RFC 8032. `MAJ.XOA` reprend
la connexion https de Boussole et donc BearSSL 0.6 (MIT), ci-dessus, tel quel.
