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
suivants ont servi de référence ; aucun de ces fichiers n'est copié ni lié.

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

