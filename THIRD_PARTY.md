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
script). Les pictogrammes, le fond animé et le logo sont propres à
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
