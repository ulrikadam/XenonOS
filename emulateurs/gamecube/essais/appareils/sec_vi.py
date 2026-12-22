"""GC.XOA : essais de l'interface vidéo (vi.c) : temps, interruptions, image YUV vers couleurs."""
import ctypes

import numpy

from outils import (MEM1, PI, VI, C_CAUSE, C_FIELD, C_FIELDS, C_HALF_LINE, C_IRQ, INT_VI, SORTIE)


def demi_lignes(vtr, vto, vte):
    """Les demi-lignes de chaque demi-image, d'après la formule du plan (bornées 2 à 2000 ; 525 sans ACV)."""
    equ, acv = vtr & 0xF, (vtr >> 4) & 0x3FF
    if not acv:
        return 525, 525
    def borne(n):
        return max(2, min(2000, n))
    impaire = 3 * equ + (vto & 0x3FF) + 2 * acv + ((vto >> 16) & 0x3FF)
    paire = 3 * equ + (vte & 0x3FF) + 2 * acv + ((vte >> 16) & 0x3FF)
    return borne(impaire), borne(paire)


def ntsc(c):
    c.w(VI + 0x00, 0x0F06, 2)
    c.w(VI + 0x04, 0x476901AD, 4)
    c.w(VI + 0x0C, 0x00030018, 4)
    c.w(VI + 0x10, 0x00020019, 4)
    c.w(VI + 0x48, 0x2850, 2)
    c.w(VI + 0x02, 0x0001, 2)


def debut_de_trame(c):
    """Jusqu'au début de la demi-image 0 (demi-ligne 0, au cycle près)."""
    for _ in range(4):
        c.lib.m_frame()
        if c.compte(C_HALF_LINE) == 0:
            return
    c.verifie(False, "début de trame introuvable")


def int_di(c, n):
    return (c.r(VI + 0x30 + 4 * n, 4) >> 31) & 1


def couleurs(y, u, v):
    """BT.601 en entiers exacts, comme le plan le dit (numpy, int64)."""
    cc, d, e = y.astype(numpy.int64) - 16, u.astype(numpy.int64) - 128, v.astype(numpy.int64) - 128
    def niveau(x):
        return numpy.minimum(numpy.where(x < 0, 0, x) >> 8, 255)
    r = niveau(298 * cc + 409 * e + 128)
    g = niveau(298 * cc - 100 * d - 208 * e + 128)
    b = niveau(298 * cc + 516 * d + 128)
    return (r << 16) | (g << 8) | b


def attendu(trame, ligne, debut, largeur):
    """Les points [debut, debut + largeur) d'une ligne d'octets YUV 4:2:2 (Y0 U Y1 V)."""
    x = numpy.arange(debut, debut + largeur)
    paire = (x // 2) * 4
    y = trame[ligne, paire + 2 * (x & 1)]
    return couleurs(y, trame[ligne, paire + 1], trame[ligne, paire + 3])


def image_xfb(largeur=640, hauteur=480):
    """Un XFB d'essai : noir, blanc, barres de couleur, dégradés, puis des octets quelconques."""
    rng = numpy.random.default_rng(1218)
    t = numpy.zeros((hauteur, largeur * 2), dtype=numpy.uint8)
    t[0:60, 0::2] = 16
    t[0:60, 1::2] = 128
    t[60:120, 0::2] = 235
    t[60:120, 1::2] = 128
    barres = [(180, 128, 128), (162, 44, 142), (131, 156, 44), (112, 72, 58), (84, 184, 198), (65, 100, 212),
              (35, 212, 114), (16, 128, 128)]
    for p in range(largeur // 2):
        y, u, v = barres[p * 8 // (largeur // 2)]
        t[120:240, 4 * p:4 * p + 4] = (y, u, y, v)
    for ligne in range(240, 360):
        xs = numpy.arange(largeur)
        t[ligne, (xs // 2) * 4 + 2 * (xs & 1)] = 16 + xs * 219 // (largeur - 1)
        t[ligne, (numpy.arange(largeur // 2)) * 4 + 1] = numpy.arange(largeur // 2) * 255 // (largeur // 2 - 1)
        t[ligne, (numpy.arange(largeur // 2)) * 4 + 3] = (ligne * 7) & 0xFF
    t[360:480] = rng.integers(0, 256, size=(hauteur - 360, largeur * 2), dtype=numpy.uint8)
    return t


def compare_lignes(c, trame, lignes, debut, largeur, quoi):
    rangee = (ctypes.c_uint32 * max(largeur, 1))()
    mauvaises = []
    for y, ligne in enumerate(lignes):
        c.lib.m_row(y, rangee)
        obtenu = numpy.ctypeslib.as_array(rangee)[:largeur].astype(numpy.int64)
        if not numpy.array_equal(obtenu, attendu(trame, ligne, debut, largeur)):
            mauvaises.append(y)
    c.verifie(not mauvaises, quoi, "%d lignes fausses, la première %s" % (len(mauvaises), mauvaises[:1]))


def essai(c):
    c.titre("VI : le temps (NTSC 480i)")
    c.machine()
    ntsc(c)
    impaire, paire = demi_lignes(0x0F06, 0x00030018, 0x00020019)
    c.egal((impaire, paire), (525, 525), "formule des demi-lignes (Python) : 525 et 525")
    c.egal(c.lib.m_vi_field_cycles(), 429 * 36 * impaire, "durée d'une demi-image : 429 x 36 x 525 cycles")
    # DI0 : ligne 1, seconde moitié (HCT 430 > HLW 429) : demi-ligne 1 ; DI1 : ligne 264, première moitié : 526.
    c.w(VI + 0x30, 0x100101AE, 4)
    c.w(VI + 0x34, 0x11080001, 4)
    c.w(PI + 0x04, INT_VI, 4)
    debut_de_trame(c)
    c.w(VI + 0x30, 0x1001, 2)                          # sonnées pendant l'attente : effacées
    c.w(VI + 0x34, 0x1108, 2)
    c.egal((int_di(c, 0), int_di(c, 1), c.compte(C_IRQ)), (0, 0, 0), "DI0 et DI1 effacées, ligne basse")
    t0 = c.horloge()
    demi = 429 * 36
    c.avance(demi - 1)
    c.egal(int_di(c, 0), 0, "DI0 pas encore levée un cycle avant la demi-ligne 1")
    c.avance(1)
    c.egal((int_di(c, 0), c.compte(C_HALF_LINE)), (1, 1), "DI0 levée en entrant dans la demi-ligne 1")
    c.egal((c.compte(C_CAUSE) & INT_VI, c.compte(C_IRQ)), (INT_VI, 1), "VI : cause et ligne du processeur")
    c.w(VI + 0x30, 0x9001, 2)
    c.egal(int_di(c, 0), 1, "écrire 1 dans INT le laisse")
    c.w(VI + 0x30, 0x1001, 2)
    c.egal((int_di(c, 0), c.compte(C_IRQ)), (0, 0), "écrire 0 dans INT l'efface, la ligne retombe")
    c.avance(3 * demi + 1000 - (c.horloge() - t0))
    dpv, dph = c.r(VI + 0x2C, 2), c.r(VI + 0x2E, 2)
    c.egal((dpv, dph), (1 + 3 // 2, 1 + (demi + 1000) // 36), "DPV et DPH (ligne 2, 457 horloges)")
    c.avance(525 * demi - 1 - (c.horloge() - t0))
    c.egal((c.compte(C_FIELD), c.compte(C_HALF_LINE)), (0, 524), "encore la demi-image 0 juste avant 525")
    champs = c.compte(C_FIELDS)
    c.avance(1)
    c.egal((c.compte(C_FIELD), c.compte(C_FIELDS)), (1, champs + 1), "la demi-image 1 commence à 525")
    c.avance(526 * demi - 1 - (c.horloge() - t0))
    c.egal(int_di(c, 1), 0, "DI1 pas encore levée avant la demi-ligne 526")
    c.avance(1)
    c.egal((int_di(c, 1), c.compte(C_HALF_LINE)), (1, 526), "DI1 levée en entrant dans la demi-ligne 526")
    c.w(VI + 0x34, 0x1108, 2)
    avant = c.horloge()
    c.lib.m_frame()
    c.egal((c.horloge() - avant, c.compte(C_HALF_LINE), int_di(c, 0), int_di(c, 1)), ((1050 - 526) * demi, 0, 0, 0),
           "de 526 au début de la trame suivante, sans interruption en chemin")
    # Cinq trames de m_frame : DI0 levée à chaque début de demi-image 1, DI1 à chaque début de demi-image 0.
    erreurs = []
    for k in range(10):
        avant, champs = c.horloge(), c.compte(C_FIELDS)
        if not c.lib.m_frame():
            erreurs.append("m_frame a rendu 0")
        if c.compte(C_FIELDS) != champs + 1:
            erreurs.append("champs %d" % k)
        if c.horloge() - avant != 525 * demi:
            erreurs.append("durée %d" % (c.horloge() - avant))
        champ = c.compte(C_FIELD)
        attendus = (1, 0) if champ == 1 else (0, 1)
        if (int_di(c, 0), int_di(c, 1)) != attendus:
            erreurs.append("trame %d : DI %s au lieu de %s" % (k, (int_di(c, 0), int_di(c, 1)), attendus))
        c.w(VI + 0x30, 0x1001, 2)
        c.w(VI + 0x34, 0x1108, 2)
    c.verifie(not erreurs, "10 demi-images : une chacune, DI0 et DI1 une fois par trame", "; ".join(erreurs[:3]))

    c.titre("VI : d'autres réglages")
    c.w(VI + 0x0C, 0x00040018, 4)
    c.w(VI + 0x10, 0x00040018, 4)
    c.w(VI + 0x02, 0x0005, 2)
    debut_de_trame(c)
    impaire, paire = demi_lignes(0x0F06, 0x00040018, 0x00040018)
    avant = c.horloge()
    c.lib.m_frame()
    c.egal((c.horloge() - avant, impaire), (impaire * demi, 526), "non entrelacé : 526 demi-lignes par demi-image")
    c.egal(c.lib.m_vi_field_cycles(), paire * demi, "non entrelacé : durée de la demi-image suivante")
    # PAL : HLW 432, VTR 0x11F5, VTO 0x00020023, VTE 0x00010024 ; puis l'horloge de 54 MHz.
    c.w(VI + 0x00, 0x11F5, 2)
    c.w(VI + 0x04, 0x4B6A01B0, 4)
    c.w(VI + 0x0C, 0x00020023, 4)
    c.w(VI + 0x10, 0x00010024, 4)
    impaire, paire = demi_lignes(0x11F5, 0x00020023, 0x00010024)
    debut_de_trame(c)
    avant = c.horloge()
    c.lib.m_frame()
    c.egal(c.horloge() - avant, impaire * 432 * 36, "autre réglage : %d demi-lignes de 432 x 36 cycles" % impaire)
    c.w(VI + 0x6C, 1, 2)
    c.egal(c.lib.m_vi_field_cycles(), paire * 432 * 18, "VICLK 54 MHz : demi-lignes deux fois plus courtes")
    c.w(VI + 0x6C, 0, 2)
    c.w(VI + 0x02, 0x0000, 2)
    champs = c.compte(C_FIELDS)
    for _ in range(3):
        c.lib.m_frame()
    c.egal(c.compte(C_FIELDS), champs + 3, "VI éteinte : les demi-images comptent toujours")
    c.egal(c.lib.m_picture((ctypes.c_uint32 * 7)()), 0, "VI éteinte : pas d'image")
    c.w(VI + 0x00, 0x0006, 2)
    c.egal(c.lib.m_vi_field_cycles(), 432 * 36 * 525, "ACV 0 : 525 demi-lignes")

    essai_image(c)


def essai_image(c):
    c.titre("Image : XFB YUV 4:2:2 vers couleurs")
    c.machine()
    ntsc(c)
    haut = 0x00300000
    trame = image_xfb()
    c.charge(haut, trame.tobytes())
    c.w(VI + 0x1C, 0x10000000 | (haut >> 5), 4)
    c.w(VI + 0x24, 0x10000000 | ((haut + 1280) >> 5), 4)
    sept = (ctypes.c_uint32 * 7)()
    c.egal(c.lib.m_picture(sept), 1, "une image montrée")
    c.egal(tuple(sept), (haut, haut + 1280, 2560, 0, 640, 480, 1), "haut, bas, pas, saut, largeur, hauteur, entrelacée")
    compare_lignes(c, trame, range(480), 0, 640, "480 lignes entrelacées égales à la formule, point pour point")
    image = c.banc.picture(c.lib)
    if image is not None:
        image.save(SORTIE / "image_xfb.png")
    c.w(VI + 0x1C, 0x13000000 | (haut >> 5), 4)
    c.lib.m_picture(sept)
    c.egal((sept[3], sept[4]), (3, 636), "XOF 3 : 3 points sautés, 636 montrés")
    compare_lignes(c, trame, range(480), 3, 636, "XOF 3 : chaque point pris dans sa paire")
    c.w(VI + 0x1C, haut, 4)
    c.w(VI + 0x24, haut + 0x500, 4)
    c.lib.m_picture(sept)
    c.egal((sept[0], sept[1]), (haut, haut + 0x500), "sans POFF : adresses en octets")
    c.w(VI + 0x02, 0x0005, 2)
    c.w(VI + 0x48, 0x2828, 2)
    c.w(VI + 0x24, 0, 4)
    c.egal(c.lib.m_picture(sept), 1, "non entrelacée : montrée")
    c.egal(tuple(sept), (haut, haut, 1280, 0, 640, 240, 0), "non entrelacée : 240 lignes, bas = haut")
    compare_lignes(c, trame, range(240), 0, 640, "non entrelacée : 240 lignes égales à la formule")
    c.w(VI + 0x02, 0x0001, 2)
    c.w(VI + 0x48, 0x3250, 2)
    c.w(VI + 0x24, haut + 1280, 4)
    c.lib.m_picture(sept)
    c.egal(sept[4], 720, "WPL 50 (800 points) : 720 au plus")
    c.w(VI + 0x48, 0x2850, 2)
    fin = MEM1 - 0x10000
    c.w(VI + 0x1C, 0x10000000 | (fin >> 5), 4)
    c.w(VI + 0x24, 0x10000000 | ((fin + 1280) >> 5), 4)
    c.egal(c.lib.m_picture(sept), 0, "image qui sortirait de MEM1 : refusée")
    c.w(VI + 0x1C, 0x10000000 | (haut >> 5), 4)
    c.w(VI + 0x24, 0x10000000 | ((MEM1 - 1280 * 200) >> 5), 4)
    c.egal(c.lib.m_picture(sept), 0, "demi-image du bas hors de MEM1 : refusée")
    c.w(VI + 0x00, 0x0006, 2)
    c.egal(c.lib.m_picture(sept), 0, "ACV 0 : pas d'image")
