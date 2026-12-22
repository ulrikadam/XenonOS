"""GC.XOA : ce que coûtent les appareils sur le PC (par demi-image émulée), l'image, la lecture des commandes GX."""
import ctypes
import time

import numpy

from outils import AI, DSP, PI, SI, VI
from sec_gx import bp, cp
from sec_vi import image_xfb, ntsc

FOIS_CONSOLE = 17                       # le Xenon fait ce C environ 17 fois plus lentement (mesuré pour PS1.XOA)


def machine_occupee(c):
    """Tout ce qui a un temps tourne : VI (deux interruptions), SI (4 canaux), son (AI DMA), compteur de l'AI,
    tâche du DSP qui reçoit des courriers, horloge de l'EXI."""
    c.machine()
    ntsc(c)
    c.w(VI + 0x30, 0x100101AE)
    c.w(VI + 0x34, 0x11080001)
    for port in range(4):
        c.lib.m_pad(port, 1, 0x0100, 0x80808080, 0)
    c.w(SI + 0x30, (0x10 << 16) | (0x05 << 8) | 0xF0)
    c.charge(0x00400000, bytes(4000 * 32))
    c.w(AI + 0x00, 0x43)                                # son à 32 kHz, compteur en marche
    c.w(DSP + 0x30, 0x0040, 2)
    c.w(DSP + 0x36, 0x8000 | 4000, 2)
    c.w(DSP + 0x0A, 0, 2)                               # le DSP démarre sa ROM
    c.w(PI + 0x04, 0)


def essai(c):
    c.titre("Coût sur le PC")
    machine_occupee(c)
    for _ in range(6):
        c.lib.m_frame()
    champs = 600
    debut = time.perf_counter()
    for _ in range(champs):
        c.lib.m_frame()
        c.banc.sound(c.lib, 4096)
    duree = time.perf_counter() - debut
    par_champ = duree / champs * 1e6
    c.verifie(par_champ < 1000, "appareils : %.1f µs par demi-image émulée (son pris à chaque fois)" % par_champ)
    c.mesure("appareils et boucle de m_frame : %.1f µs par demi-image sur le PC (%s), soit %.2f %% de 16,7 ms ; "
             "console estimée : ~%.0f µs (x%d)" % (par_champ, c.nom, par_champ / 16683 * 100, par_champ * FOIS_CONSOLE,
                                                  FOIS_CONSOLE))

    c.machine()
    ntsc(c)
    c.charge(0x00300000, image_xfb().tobytes())
    c.w(VI + 0x1C, 0x10000000 | (0x00300000 >> 5))
    c.w(VI + 0x24, 0x10000000 | ((0x00300000 + 1280) >> 5))
    sept = (ctypes.c_uint32 * 7)()
    c.lib.m_picture(sept)
    rangee = (ctypes.c_uint32 * 640)()
    fois = 20
    debut = time.perf_counter()
    for _ in range(fois):
        for y in range(480):
            c.lib.m_row(y, rangee)
    image = (time.perf_counter() - debut) / fois * 1e3
    c.mesure("image 640 x 480 en couleurs (gc_vi_row, 480 appels de Python) : %.2f ms sur le PC ; console estimée "
             "~%.0f ms par image" % (image, image * FOIS_CONSOLE))

    morceau = bytearray()
    morceau += cp(0x50, 1 << 9) + cp(0x60, 1) + cp(0x70, 0x9 | (1 << 21) | (4 << 22))
    for k in range(64):
        morceau += bytes([0x90]) + (12).to_bytes(2, "big") + bytes(12 * 20) + bp(0x30 + (k & 15), k)
    flux = bytes(morceau) * 64
    c.lib.m_reset()
    debut = time.perf_counter()
    for _ in range(4):
        c.lib.m_gx_feed(flux, len(flux))
    gx = 4 * len(flux) / (time.perf_counter() - debut) / 1e6
    c.mesure("lecture des commandes GX (dessins et registres BP) : %.0f Mo/s sur le PC, ~%.0f Mo/s estimés sur la "
             "console" % (gx, gx / FOIS_CONSOLE))
    rangees = numpy.ctypeslib.as_array(rangee)
    c.verifie(int(rangees.max()) <= 0xFFFFFF, "les mesures ont tourné (image, GX)")
