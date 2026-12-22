"""GC.XOA : essais du lecteur (DI), des manettes (SI) et de l'interface externe (EXI : SRAM, horloge, UART)."""
import struct

import numpy

from outils import (DI, EXI, MEM1, PI, SI, SORTIE, C_CAUSE, C_DI_BYTES, C_DI_COMMANDS, C_DI_ERRORS, C_DI_READS,
                    C_EXI_TRANSFERS, C_IRQ, C_RTC, C_SI_POLLS, C_SI_TRANSFERS, C_TTY, INT_DI, INT_EXI, INT_SI, be32)

ERR_NO_DISC, ERR_COMMAND, ERR_RANGE = 0x01023A00, 0x00052000, 0x00052100
CPU_HZ = 486000000
envois = {"di": 0, "exi": 0}            # commandes et transferts lancés par l'essai (les comptes attendus)


# ---------------------------------------------------------------- DI

def commande(c, c0, c1=0, c2=0, mar=0, longueur=0, cr=3):
    envois["di"] += 1
    c.w(DI + 0x08, c0)
    c.w(DI + 0x0C, c1)
    c.w(DI + 0x10, c2)
    c.w(DI + 0x14, mar)
    c.w(DI + 0x18, longueur)
    c.w(DI + 0x1C, cr)


def erreur_lue(c, attente):
    """La commande 0xE0 : ce que le lecteur rapporte (IMM)."""
    commande(c, 0xE0000000, cr=1)
    c.avance(attente)
    c.w(DI + 0x00, c.r(DI + 0x00) | 0x54)               # les interruptions effacées, masques gardés
    return c.r(DI + 0x20)


def essai_di(c):
    c.titre("DI : le lecteur")
    envois["di"] = 0
    c.machine()
    rng = numpy.random.default_rng(7)
    disque = bytearray(rng.integers(0, 256, 1 << 20, dtype=numpy.uint8).tobytes())
    disque[0:8] = b"ZZZE01\x00\x00"
    chemin = SORTIE / "disque_appareils.iso"
    chemin.write_bytes(bytes(disque))
    c.lib.m_disc(None)
    c.egal(c.r(DI + 0x04) & 1, 1, "pas de disque : le couvercle est ouvert (CVR bit 0)")
    c.egal(c.lib.m_disc(str(chemin).encode()), 1 << 20, "un disque de 1 Mo")
    c.egal(c.r(DI + 0x04) & 1, 0, "disque mis : couvercle fermé")
    c.lib.m_disc_timing(10000, 1000)
    c.w(DI + 0x00, 0x2A)                                # les trois masques
    c.w(PI + 0x04, INT_DI)
    commande(c, 0xA8000000, 0x8000 >> 2, 0x4000, 0x00500000, 0x4000)
    attente = 10000 + 1000 * 16
    c.avance(attente - 1)
    c.egal((c.r(DI + 0x1C) & 1, c.r(DI + 0x00) & 0x10), (1, 0), "lecture : TSTART tenu jusqu'au dernier cycle")
    c.avance(1)
    c.egal((c.r(DI + 0x1C) & 1, c.r(DI + 0x00) & 0x10, c.compte(C_CAUSE) & INT_DI, c.compte(C_IRQ)), (0, 0x10, INT_DI, 1),
           "fin : TCINT, la ligne monte (10 000 + 1 000 x 16 Ko cycles)")
    c.egal(c.lit(0x00500000, 0x4000), bytes(disque[0x8000:0xC000]), "16 Ko lus à 0x8000 égaux au fichier")
    c.egal((c.r(DI + 0x14), c.r(DI + 0x18)), (0x00504000, 0), "MAR avancé, LENGTH à 0")
    c.egal((c.compte(C_DI_READS), c.compte(C_DI_BYTES)), (1, 0x4000), "une lecture, 16 Ko")
    c.w(DI + 0x00, 0x3A)
    c.egal(c.compte(C_IRQ), 0, "TCINT effacé : la ligne retombe")
    for decalage, voulu, longueur in ((0x12340, 0x1000, 0x800), (0x40, 0x60, 0x60), (0xFFFE0, 0x20, 0x20)):
        commande(c, 0xA8000000, decalage >> 2, voulu, 0x00520000, longueur)
        n = min(voulu, longueur)
        c.avance(10000 + 1000 * ((n + 1023) // 1024))
        c.w(DI + 0x00, 0x3A)
        c.egal((c.lit(0x00520000, n), c.r(DI + 0x14), c.r(DI + 0x18)),
               (bytes(disque[decalage:decalage + n]), 0x00520000 + (n & ~31), (longueur - n) & ~31),
               "lecture de %#x octets à %#x (LENGTH %#x)" % (voulu, decalage, longueur))
    for c0, c1, c2 in ((0xA8400000, 0x12345, 0), (0xA8000040, 0, 0x20)):
        commande(c, c0, c1, c2, 0x00530000, 0x20)
        c.avance(11000)
        c.w(DI + 0x00, 0x3A)
        c.egal(c.lit(0x00530000, 0x20), bytes(disque[0:0x20]), "l'identité du disque (%#x)" % c0)
    commande(c, 0xA8000000, 0x100 >> 2, 4, cr=1)
    c.avance(10000)
    c.w(DI + 0x00, 0x3A)
    c.egal(c.r(DI + 0x20), struct.unpack(">I", disque[0x100:0x104])[0], "sans DMA : 4 octets dans IMM")
    commande(c, 0x12000000, 0, 0x20, 0x00540000, 0x20)
    c.avance(10000)
    c.w(DI + 0x00, 0x3A)
    c.egal(c.lit(0x00540000, 0x20), bytes([0, 0, 0, 2, 0x20, 2, 4, 2]) + bytes(24), "0x12 : l'identité du lecteur")
    erreurs = c.compte(C_DI_ERRORS)
    commande(c, 0xA8000000, (0x100000 - 0x10) >> 2, 0x20, 0x00550000, 0x20)
    c.avance(11000)
    c.egal((c.r(DI + 0x00) & 0x14, c.compte(C_DI_ERRORS)), (0x04, erreurs + 1), "au-delà de la fin : DEINT, pas TCINT")
    c.egal(erreur_lue(c, 10000), ERR_RANGE, "0xE0 rapporte 0x00052100")
    c.egal(erreur_lue(c, 10000), 0, "puis plus rien")
    commande(c, 0x55000000, cr=1)
    c.avance(10000)
    c.egal(erreur_lue(c, 10000), ERR_COMMAND, "commande inconnue : 0x00052000")
    commande(c, 0xA8000000, 0, 0x40, MEM1 - 0x20, 0x40)
    c.avance(11000)
    c.egal(erreur_lue(c, 10000), ERR_RANGE, "hors de MEM1 : 0x00052100")
    commande(c, 0xE2000000, cr=1)
    c.avance(10000)
    c.egal(c.r(DI + 0x20), 0, "0xE2 : IMM 0")
    c.w(DI + 0x00, 0x7E)
    c.lib.m_disc_timing(1000000, 0)
    c.charge(0x00560000, b"\xEE" * 32)
    commande(c, 0xA8000000, 0, 0x20, 0x00560000, 0x20)
    c.avance(1000)
    c.w(DI + 0x00, 0x2B)                                # BRK
    c.egal((c.r(DI + 0x00) & 0x55, c.r(DI + 0x1C) & 1), (0x40, 0), "BRK : BRKINT, la commande lâchée")
    c.egal(c.compte(C_CAUSE) & INT_DI, INT_DI, "BRKINT avec son masque : la ligne du DI")
    c.avance(2000000)
    c.egal((c.r(DI + 0x00) & 0x14, c.lit(0x00560000, 32)), (0, b"\xEE" * 32), "rien lu, rien fini après le BRK")
    c.w(DI + 0x00, 0x6A)
    c.lib.m_disc_timing(10000, 1000)
    c.lib.m_disc(None)
    commande(c, 0xA8000000, 0, 0x20, 0x00560000, 0x20)
    c.avance(11000)
    c.egal(erreur_lue(c, 10000), ERR_NO_DISC, "sans disque : 0x01023A00")
    c.egal(c.compte(C_DI_COMMANDS), envois["di"], "%d commandes comptées" % envois["di"])


# ---------------------------------------------------------------- SI

def essai_si(c):
    c.titre("SI : les manettes")
    c.machine()
    boutons = 0x0100 | 0x1000                           # A, START
    c.lib.m_pad(0, 1, boutons, 0x90 | 0x70 << 8 | 0x80 << 16 | 0x81 << 24, 0x10 | 0x20 << 8)
    c.w(SI + 0x30, (0x10 << 16) | (0x05 << 8) | 0xC0)  # canaux 0 et 1
    c.w(SI + 0x00, 0x00400300)
    c.w(SI + 0x0C, 0x00400300)
    c.w(SI + 0x34, 0x08000000)                          # RDSTINTMSK
    c.w(PI + 0x04, INT_SI)
    sondages = c.compte(C_SI_POLLS)
    c.lib.m_frame()
    haut = ((boutons | 0x80) << 16) | 0x90 << 8 | 0x70
    bas = 0x80 << 24 | 0x81 << 16 | 0x10 << 8 | 0x20
    c.egal((c.compte(C_SI_POLLS), c.r(SI + 0x38), c.r(SI + 0x34) >> 28 & 1, c.compte(C_IRQ)),
           (sondages + 1, 0x20280000, 1, 1), "demi-image : canaux sondés, RDST, NOREP du canal 1, RDSTINT")
    c.egal((c.r(SI + 0x04), c.r(SI + 0x08)), (haut, bas), "INBUFH/L du canal 0 : boutons, sticks, gâchettes")
    c.egal((c.r(SI + 0x38), c.r(SI + 0x34) >> 28 & 1), (0x00280000, 1), "INBUFH lu : RDST du canal 0 effacé")
    c.egal(c.r(SI + 0x10), 0x80000000, "canal 1 sans manette : ERRSTAT")
    c.egal((c.r(SI + 0x38), c.r(SI + 0x34) >> 28 & 1, c.compte(C_IRQ)), (0x00080000, 0, 0), "plus de RDST : RDSTINT retombe")
    c.w(SI + 0x38, 0x00080000)
    c.egal(c.r(SI + 0x38), 0, "NOREP effacé (1 écrit)")
    c.w(SI + 0x34, 0x40000000)                          # TCINTMSK
    c.w(SI + 0x80, 0x00000000)
    c.w(SI + 0x34, 0x40000000 | 1 << 16 | 3 << 8 | 0 << 1 | 1)
    t0 = c.horloge()
    c.avance(14000 - 1)
    c.egal((c.r(SI + 0x34) & 0x80000001), 1, "identité : en cours jusqu'au dernier cycle")
    c.avance(14000 - (c.horloge() - t0))
    c.egal((c.r(SI + 0x34) & 0x80000001, c.compte(C_CAUSE) & INT_SI), (0x80000000, INT_SI),
           "fin après 10 000 + 1 000 x 4 octets : TCINT")
    c.egal(c.r(SI + 0x80), 0x09000000, "la réponse : 09 00 00")
    c.w(SI + 0x34, 0xC0000000)
    c.egal(c.compte(C_IRQ), 0, "TCINT effacé")
    c.w(SI + 0x80, 0x40030000)
    c.w(SI + 0x34, 0x40000000 | 3 << 16 | 8 << 8 | 1)
    c.avance(10000 + 1000 * 11)
    c.egal((c.r(SI + 0x80), c.r(SI + 0x84)), (haut, bas), "commande 0x40 : les deux mots du sondage")
    c.w(SI + 0x80, 0x41000000)
    c.w(SI + 0x34, 0xC0000000 | 1 << 16 | 10 << 8 | 1)
    c.avance(10000 + 1000 * 11)
    reponse = b"".join(struct.pack(">I", c.r(SI + 0x80 + 4 * k)) for k in range(3))[:10]
    c.egal(reponse, bytes([0x11, 0x80, 0x90, 0x70, 0x80, 0x81, 0x10, 0x20, 0, 0]), "commande 0x41 : l'origine, 10 octets")
    c.w(SI + 0x80, 0x00AABBCC)
    c.w(SI + 0x34, 0xC0000000 | 1 << 16 | 1 << 8 | 1)
    c.avance(10000 + 1000 * 2)
    c.egal(c.r(SI + 0x80), 0x09AABBCC, "INLNGTH 1 : un seul octet de réponse écrit")
    c.w(SI + 0x34, 0xC0000000 | 1 << 16 | 3 << 8 | 2 << 1 | 1)
    c.avance(10000 + 1000 * 4)
    c.egal((c.r(SI + 0x34) >> 29 & 1, c.r(SI + 0x38) & 0x0800), (1, 0x0800), "canal 2 sans manette : COMERR, NOREP")
    c.w(SI + 0x81, 0xAB, 1)
    c.egal(c.r(SI + 0x80) & 0x00FF0000, 0x00AB0000, "un octet écrit dans le tampon")
    c.egal(c.compte(C_SI_TRANSFERS), 5, "5 transferts")
    c.lib.m_frame()
    c.egal(c.compte(C_SI_POLLS), sondages + 2, "un sondage par demi-image")


# ---------------------------------------------------------------- EXI

def sram_attendue(langue):
    s = bytearray(64)
    s[0x12], s[0x13] = langue, 0x2C
    mots = [struct.unpack(">H", bytes(s[i:i + 2]))[0] for i in range(0x0C, 0x14, 2)]
    s[0:2] = struct.pack(">H", sum(mots) & 0xFFFF)
    s[2:4] = struct.pack(">H", sum(m ^ 0xFFFF for m in mots) & 0xFFFF)
    return bytes(s)


def exi_transfert(c, canal, cr, attente):
    envois["exi"] += 1
    c.w(EXI + 0x14 * canal + 0x0C, cr)
    c.avance(attente)
    c.w(EXI + 0x14 * canal, c.r(EXI + 0x14 * canal) | 0x8)     # TCINT effacé


def selectionne(c, canal, appareil):
    c.w(EXI + 0x14 * canal, (0x80 << appareil if appareil < 3 else 0) | 0x30 | 0x4)


def ipl_commande(c, mot):
    """L'appareil 1 du canal 0 sélectionné à nouveau, puis sa commande (4 octets écrits)."""
    selectionne(c, 0, 3)
    selectionne(c, 0, 1)
    c.w(EXI + 0x10, mot)
    exi_transfert(c, 0, 0x35, 300)


def essai_exi(c):
    c.titre("EXI : SRAM, horloge, UART")
    temps = 0x12345678
    envois["exi"] = 0
    c.machine(langue=2, temps=temps)
    attendue = sram_attendue(2)
    c.egal(bytes(c.lib.m_sram(i) for i in range(64)), attendue, "SRAM par défaut : langue 2, 0x2C, sommes justes")
    c.w(PI + 0x04, INT_EXI)
    selectionne(c, 0, 1)
    c.w(EXI + 0x10, 0x20000100)
    c.w(EXI + 0x0C, 0x35)
    envois["exi"] += 1
    c.avance(299)
    c.egal(c.r(EXI + 0x0C) & 1, 1, "commande de 4 octets : en cours 299 cycles")
    c.avance(1)
    c.egal((c.r(EXI + 0x0C) & 1, c.r(EXI) & 8, c.compte(C_IRQ)), (0, 8, 1), "fin après 100 + 50 x 4 : TCINT, la ligne")
    c.w(EXI, c.r(EXI) | 8)
    c.w(EXI + 0x04, 0x00600000)
    c.w(EXI + 0x08, 64)
    exi_transfert(c, 0, 0x03, 100 + 50 * 64)
    c.egal(c.lit(0x00600000, 64), attendue, "SRAM lue par DMA (64 octets) égale à l'attendue")
    ipl_commande(c, 0x20000100)
    exi_transfert(c, 0, 0x31, 300)
    premier = c.r(EXI + 0x10)
    exi_transfert(c, 0, 0x31, 300)
    c.egal((premier, c.r(EXI + 0x10)), struct.unpack(">II", attendue[0:8]), "SRAM lue en immédiat, 4 octets puis 4")
    ipl_commande(c, 0x800040 << 6)
    exi_transfert(c, 0, 0x31, 300)
    premier = c.r(EXI + 0x10)
    exi_transfert(c, 0, 0x31, 300)
    c.egal((premier, c.r(EXI + 0x10)), struct.unpack(">II", attendue[60:64] + attendue[0:4]), "SRAM : le décalage tourne sur 64")
    ipl_commande(c, 0x20000000)
    exi_transfert(c, 0, 0x31, 300)
    c.egal(c.r(EXI + 0x10), temps + c.horloge() // CPU_HZ, "l'horloge lue")
    c.avance(2 * CPU_HZ)
    c.egal(c.compte(C_RTC), temps + c.horloge() // CPU_HZ, "deux secondes plus tard : +2")
    ipl_commande(c, 0xA0000000)
    c.w(EXI + 0x10, 0x01020304)
    exi_transfert(c, 0, 0x35, 300)
    c.egal(c.compte(C_RTC), 0x01020304, "l'horloge écrite")
    ipl_commande(c, 0xA0000100)
    neuve = bytes(range(64))
    c.charge(0x00610000, neuve)
    c.w(EXI + 0x04, 0x00610000)
    c.w(EXI + 0x08, 64)
    exi_transfert(c, 0, 0x07, 100 + 50 * 64)
    c.egal(bytes(c.lib.m_sram(i) for i in range(64)), neuve, "SRAM écrite par DMA")
    total = c.compte(C_TTY)
    ipl_commande(c, 0xA0010000)
    for morceau in (b"Bonj", b"our\n"):
        c.w(EXI + 0x10, struct.unpack(">I", morceau)[0])
        exi_transfert(c, 0, 0x35, 300)
    c.w(EXI + 0x10, 0x07000000)
    exi_transfert(c, 0, 0x05, 150)
    c.egal((c.lib.m_tty()[-8:], c.compte(C_TTY)), (b"Bonjour\n", total + 8), "UART : le texte, sans l'octet 0x07")
    selectionne(c, 1, 0)
    c.w(EXI + 0x14 + 0x10, 0xFFFFFFFF)
    exi_transfert(c, 1, 0x31, 300)
    c.egal((c.r(EXI + 0x14 + 0x10), c.r(EXI + 0x14) & 0x1000), (0, 0), "canal 1 : pas de carte (lit 0, EXT à 0)")
    c.egal(c.compte(C_EXI_TRANSFERS), envois["exi"], "%d transferts comptés" % envois["exi"])
    c.machine(langue=9)
    c.egal(c.lib.m_sram(0x12), 0, "langue hors de 0 à 5 : 0")


def essai(c):
    essai_di(c)
    essai_si(c)
    essai_exi(c)
