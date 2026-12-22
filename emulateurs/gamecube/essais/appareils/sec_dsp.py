"""GC.XOA : essais de l'interface du DSP (boîtes aux lettres, remplaçant du DSP, ARAM, son) et de l'AI."""
import wave
import zlib

import numpy

from outils import (AI, DSP, PI, SORTIE, C_AI_BLOCKS, C_AI_MADE, C_AR_BYTES, C_AR_DMAS, C_CAUSE, C_DSP_STATE,
                    C_FROM_DSP, C_IRQ, C_MAILS_IN, C_MAILS_OUT, C_TO_DSP, C_UCODE_CRC, C_UCODES, INT_AI, INT_DSP)

ROM_READY, TASK_INIT = 0x8071FEED, 0xDCD10000
BOOT = [0x80F3A001, 0x80F3C002, 0x80F3A002, 0x80F3B002, 0x80F3D001]   # IRAM_MRAM, IRAM_ADDR, IRAM_LENGTH, DRAM, START
CSR = DSP + 0x0A
RES, PIINT, HALT, AIDINT, AIDINTMSK, ARINT, ARINTMSK, DSPINT, DSPINTMSK, BUSY, INIT_CODE, INIT = (
    1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048)


def courrier(c, mail, attendre=True):
    """Un courrier au DSP (0x00 puis 0x02) ; attendu pris 1 000 cycles plus tard."""
    c.w(DSP + 0x00, mail >> 16, 2)
    c.w(DSP + 0x02, mail, 2)
    if attendre:
        c.avance(1000)


def boite(c):
    """La boîte du DSP vers le processeur : (haut, bas) lus dans l'ordre, le bas la vide."""
    haut = c.r(DSP + 0x04, 2)
    return haut, c.r(DSP + 0x06, 2)


def aram_dma(c, mm, ar, compte):
    c.w(DSP + 0x20, mm >> 16, 2)
    c.w(DSP + 0x22, mm, 2)
    c.w(DSP + 0x24, ar >> 16, 2)
    c.w(DSP + 0x26, ar, 2)
    c.w(DSP + 0x28, compte, 4)                          # 0x28 puis 0x2A : le transfert part


def lit32(c, adresse):
    return (c.r(adresse, 2) << 16) | c.r(adresse + 2, 2)


def essai(c):
    c.titre("DSP : la ROM et sa poignée de main")
    c.machine()
    c.egal((c.r(CSR, 2), c.compte(C_DSP_STATE)), (HALT, 0), "au départ : HALT, arrêté")
    c.w(CSR, 0, 2)
    c.egal(c.compte(C_DSP_STATE), 1, "HALT effacé : la ROM tourne")
    c.avance(9999)
    c.egal(c.r(DSP + 0x04, 2) >> 15, 0, "pas de courrier 9 999 cycles après")
    c.avance(1)
    c.egal(boite(c), (ROM_READY >> 16, ROM_READY & 0xFFFF), "0x8071FEED au bout de 10 000 cycles")
    c.egal(c.r(DSP + 0x04, 2), 0x0071, "lu : la boîte vidée (bit 15 à 0)")
    c.egal((c.compte(C_MAILS_OUT), c.r(CSR, 2) & DSPINT), (1, 0), "un courrier posté, sans interruption")

    c.titre("DSP : une tâche démarrée par les cinq paires")
    code = numpy.random.default_rng(5).integers(0, 256, 4096, dtype=numpy.uint8).tobytes()
    c.charge(0x00100000, code)
    c.w(CSR, DSPINTMSK, 2)
    c.w(PI + 0x04, INT_DSP, 4)
    valeurs = [0x80100000, 0x0000, len(code), 0, 0x0010]
    c.w(DSP + 0x00, BOOT[0] >> 16, 2)
    c.w(DSP + 0x02, BOOT[0], 2)
    c.egal(c.r(DSP + 0x00, 2) >> 15, 1, "courrier écrit : plein")
    c.avance(999)
    c.egal(c.r(DSP + 0x00, 2) >> 15, 1, "toujours plein 999 cycles après")
    c.avance(1)
    c.egal(c.r(DSP + 0x00, 2) >> 15, 0, "pris au bout de 1 000 cycles")
    courrier(c, valeurs[0])
    for commande, valeur in list(zip(BOOT, valeurs))[1:-1]:
        courrier(c, commande)
        courrier(c, valeur)
    c.w(DSP + 0x00, BOOT[4], 4)                         # 32 bits : la moitié haute puis la basse
    c.avance(1000)
    c.egal(c.compte(C_DSP_STATE), 1, "encore la ROM avant la valeur de START")
    courrier(c, valeurs[4])
    c.egal((c.compte(C_DSP_STATE), c.compte(C_UCODES), c.compte(C_MAILS_IN)), (2, 1, 10), "tâche lancée, 10 courriers pris")
    c.egal(c.compte(C_UCODE_CRC), zlib.crc32(code) & 0xFFFFFFFF, "somme du microcode = zlib.crc32 des 4 096 octets")
    c.avance(100000 - 1)                                # START pris à la fin de courrier()
    c.egal(c.r(CSR, 2) & DSPINT, 0, "pas encore d'annonce 99 999 cycles après START")
    c.avance(1)
    c.egal((c.r(CSR, 2) & DSPINT, c.compte(C_CAUSE) & INT_DSP, c.compte(C_IRQ)), (DSPINT, INT_DSP, 1),
           "GC_DSP_TASK_INIT avec DSPINT et la ligne du PI")
    c.egal(boite(c), (TASK_INIT >> 16, TASK_INIT & 0xFFFF), "la boîte : 0xDCD10000")
    c.w(CSR, DSPINTMSK | DSPINT, 2)
    c.egal((c.r(CSR, 2) & DSPINT, c.compte(C_IRQ)), (0, 0), "DSPINT effacé (1 écrit) : la ligne retombe")
    sortis = c.compte(C_MAILS_OUT)
    courrier(c, 0x12345678)
    c.avance(1000000)
    c.egal((c.compte(C_MAILS_IN), c.compte(C_MAILS_OUT)), (11, sortis), "tâche : courrier pris, pas de réponse")
    c.w(CSR, PIINT | DSPINTMSK, 2)
    c.egal(c.r(CSR, 2) & PIINT, 0, "PIINT écrit : lu 0")

    c.titre("DSP : le démarrage du système (__OSInitAudioSystem)")
    c.machine()
    c.w(CSR, 0x08AC | RES, 2)
    csr = c.r(CSR, 2)
    c.egal((csr & RES, csr & HALT, csr & INIT, c.compte(C_DSP_STATE)), (0, HALT, INIT, 0), "RES lu 0 aussitôt, HALT, bit 11")
    c.w(CSR, csr & ~INIT, 2)
    csr = c.r(CSR, 2)
    c.egal((csr & INIT, csr & INIT_CODE), (0, 0), "bit 11 effacé, bit 10 à 0")
    for k in range(2):
        aram_dma(c, 0x00110000 + 32 * k, 32 * k, 32)
        c.egal(c.r(CSR, 2) & (BUSY | ARINT), BUSY, "ARAM %d : occupé, pas encore ARINT" % k)
        attente = 0
        while not c.r(CSR, 2) & ARINT and attente < 10000:
            c.avance(1)
            attente += 1
        c.egal(attente, 100 + 6 * 32, "ARAM %d : ARINT après 100 + 6 x 32 cycles" % k)
        c.w(CSR, c.r(CSR, 2), 2)                        # relu puis écrit : ARINT effacé
        c.egal(c.r(CSR, 2) & (ARINT | BUSY), 0, "ARAM %d : ARINT effacé, plus occupé" % k)
    c.w(CSR, c.r(CSR, 2) & ~HALT, 2)
    attente = 0
    while not c.r(DSP + 0x04, 2) & 0x8000 and attente < 100:
        c.avance(1000)
        attente += 1
    c.egal((attente, boite(c)), (10, (ROM_READY >> 16, ROM_READY & 0xFFFF)), "HALT effacé : le courrier de la ROM")
    c.w(CSR, c.r(CSR, 2) | HALT | RES, 2)
    c.egal((c.compte(C_DSP_STATE), c.compte(C_FROM_DSP), c.compte(C_TO_DSP), c.r(CSR, 2) & (RES | HALT)),
           (0, 0, 0, HALT), "arrêté et remis à zéro : boîtes vides")
    c.w(CSR, c.r(CSR, 2) & ~HALT, 2)
    c.avance(10000)
    c.egal(boite(c)[0], 0x8071, "puis le démarrage d'une tâche retrouve la ROM")

    essai_aram(c)
    essai_son(c)
    essai_ai(c)


def essai_aram(c):
    c.titre("ARAM : aller et retour")
    c.machine()
    donnees = numpy.random.default_rng(6).integers(0, 256, 4096, dtype=numpy.uint8).tobytes()
    c.charge(0x00200000, donnees)
    c.w(CSR, HALT | ARINTMSK, 2)
    c.w(PI + 0x04, INT_DSP, 4)
    aram_dma(c, 0x80200000, 0x00010000, 4096)
    c.egal(c.r(CSR, 2) & BUSY, BUSY, "transfert en cours : occupé")
    c.avance(100 + 6 * 4096 - 1)
    c.egal(c.r(CSR, 2) & (BUSY | ARINT), BUSY, "occupé jusqu'au dernier cycle")
    c.avance(1)
    c.egal((c.r(CSR, 2) & (BUSY | ARINT), c.compte(C_IRQ)), (ARINT, 1), "fini : ARINT et la ligne")
    c.egal(c.aram(0x00010000, 4096), donnees, "MEM1 vers ARAM : octets égaux")
    c.egal((lit32(c, DSP + 0x20), lit32(c, DSP + 0x24), lit32(c, DSP + 0x28)), (0x00201000, 0x00011000, 0),
           "adresses avancées, longueur 0")
    c.w(CSR, HALT | ARINTMSK | ARINT, 2)
    aram_dma(c, 0x00300000, 0x00010000, 0x80000000 | 4096)
    c.avance(100 + 6 * 4096)
    c.egal(c.lit(0x00300000, 4096), donnees, "ARAM vers MEM1 : octets égaux")
    c.egal(lit32(c, DSP + 0x28), 0x80000000, "sens gardé, longueur 0")
    c.egal((c.compte(C_AR_DMAS), c.compte(C_AR_BYTES)), (2, 8192), "deux transferts, 8 192 octets")
    c.charge(0x017FFFE0, b"\x5A" * 32)
    aram_dma(c, 0x017FFFE0, 0x00020000, 64)
    c.avance(100 + 6 * 64)
    c.egal(c.aram(0x00020000, 64), b"\x5A" * 32 + b"\x00" * 32, "bord de MEM1 : seulement ce qui est dedans")
    aram_dma(c, 0x00300000, 0x00FFFFE0, 64)
    c.avance(100 + 6 * 64)
    c.egal(c.aram(0x00FFFFE0, 32), donnees[:32], "bord de l'ARAM : seulement ce qui est dedans")
    c.egal(lit32(c, DSP + 0x24), 0x01000020, "l'adresse de l'ARAM garde 26 bits : 0x00FFFFE0 + 64 = 0x01000020")

    # La taille de l'ARAM comme ARInit du SDK la cherche : 8 x 0xDEADBEEF écrits à 16 Mio + 0, puis relus. Sans
    # extension rien n'est gardé là : on relit des zéros, et le début de l'ARAM n'est pas touché (pas de miroir).
    c.titre("ARAM : au-delà de 16 Mio (la sonde d'ARInit)")
    debut = c.aram(0, 64)
    c.charge(0x00310000, bytes.fromhex("DEADBEEF") * 8)
    aram_dma(c, 0x00310000, 0x01000000, 32)
    c.avance(100 + 6 * 32)
    c.egal(lit32(c, DSP + 0x24), 0x01000020, "écrit à 16 Mio : l'adresse avancée à 0x01000020")
    c.charge(0x00320000, b"\x77" * 32)
    aram_dma(c, 0x00320000, 0x01000000, 0x80000000 | 32)
    c.avance(100 + 6 * 32)
    c.egal(c.lit(0x00320000, 32), bytes(32), "relu à 16 Mio : des zéros")
    c.egal(c.aram(0, 64), debut, "le début de l'ARAM intact")
    c.charge(0x00330000, b"\x66" * 64)
    aram_dma(c, 0x00330000, 0x00FFFFE0, 0x80000000 | 64)
    c.avance(100 + 6 * 64)
    c.egal(c.lit(0x00330000, 64), donnees[:32] + bytes(32), "lu à cheval sur 16 Mio : le dedans, puis des zéros")
    # L'espace de 26 bits fait le tour à 64 Mio : 64 octets écrits depuis 0x03FFFFE0, 32 dans le vide, 32 au début.
    c.charge(0x00340000, bytes(range(100, 164)))
    aram_dma(c, 0x00340000, 0x03FFFFE0, 64)
    c.avance(100 + 6 * 64)
    c.egal(c.aram(0, 64), bytes(range(132, 164)) + debut[32:], "le tour des 64 Mio : la suite au début de l'ARAM")
    c.egal(lit32(c, DSP + 0x24), 0x00000020, "l'adresse a fait le tour : 0x00000020")
    c.egal((c.compte(C_AR_DMAS), c.compte(C_AR_BYTES)), (8, 8192 + 64 + 64 + 32 + 32 + 64 + 64),
           "huit transferts, les octets demandés comptés")


def source_son(trames):
    """Une seconde à 32 kHz : à droite 440 Hz (premier échantillon), à gauche 660 Hz (second)."""
    t = numpy.arange(trames) / 32000.0
    droite = numpy.round(12000 * numpy.sin(2 * numpy.pi * 440 * t)).astype(numpy.int16)
    gauche = numpy.round(6000 * numpy.sin(2 * numpy.pi * 660 * t)).astype(numpy.int16)
    octets = numpy.empty((trames, 2), dtype=">i2")
    octets[:, 0], octets[:, 1] = droite, gauche
    return octets.tobytes(), gauche, droite


def frequence(signal, taux):
    spectre = numpy.abs(numpy.fft.rfft(signal.astype(numpy.float64)))
    return int(numpy.argmax(spectre)) * taux / len(signal)


def essai_son(c):
    c.titre("Son : AI DMA (une seconde à 32 kHz)")
    c.machine()
    octets, gauche, droite = source_son(32000)
    c.charge(0x00400000, octets)
    c.w(AI + 0x00, 0x40, 4)
    c.egal(c.lib.m_sound_rate(), 32000, "AICR bit 6 : 32 kHz")
    c.w(CSR, HALT | AIDINTMSK, 2)
    c.w(PI + 0x04, INT_DSP, 4)
    c.w(DSP + 0x30, 0x0040, 2)
    c.w(DSP + 0x32, 0x0000, 2)
    c.w(DSP + 0x36, 0x8000 | 4000, 2)
    t0 = c.horloge()
    c.egal((c.r(CSR, 2) & AIDINT, c.compte(C_AI_BLOCKS), c.compte(C_IRQ), c.r(DSP + 0x3A, 2)), (AIDINT, 1, 1, 4000),
           "lecture lancée : AIDINT aussitôt, 4 000 morceaux")
    c.w(CSR, HALT | AIDINTMSK | AIDINT, 2)
    pris = []
    while c.horloge() - t0 < 4000 * 121500 - 8000000:
        c.avance(8000000)
        pris.append(c.banc.sound(c.lib)[1])
    c.avance(4000 * 121500 - 1 - (c.horloge() - t0))
    c.egal((c.compte(C_AI_BLOCKS), c.r(CSR, 2) & AIDINT), (1, 0), "un cycle avant la fin : toujours le premier bloc")
    c.avance(1)
    c.egal((c.compte(C_AI_BLOCKS), c.r(CSR, 2) & AIDINT, c.compte(C_AI_MADE)), (2, AIDINT, 32000),
           "fin du bloc : le suivant pris, AIDINT, 32 000 trames")
    taux, reste = c.banc.sound(c.lib)
    pris.append(reste)
    son = numpy.concatenate(pris)
    c.egal(son.shape, (32000, 2), "32 000 trames prises par l'hôte")
    c.verifie(numpy.array_equal(son[:, 0], gauche) and numpy.array_equal(son[:, 1], droite),
              "chaque échantillon égal à la source (gauche = le second, droite = le premier)")
    c.egal((frequence(son[:, 1], taux), frequence(son[:, 0], taux)), (440.0, 660.0), "fréquences : 440 Hz et 660 Hz")
    chemin = SORTIE / "son_440.wav"
    c.banc.write_wav(chemin, taux, son)
    with wave.open(str(chemin), "rb") as f:
        c.egal((f.getnchannels(), f.getframerate(), f.getnframes()), (2, 32000, 32000), "WAV : stéréo, 32 kHz, 1 s")
    c.w(DSP + 0x36, 0, 2)
    faites = c.compte(C_AI_MADE)
    c.avance(1000000)
    c.egal(c.compte(C_AI_MADE), faites, "lecture arrêtée : plus rien")

    c.titre("Son : blocs courts, AIDINT à chacun, anneau plein, 48 kHz")
    c.w(DSP + 0x36, 0x8000 | 10, 2)
    blocs = []
    for k in range(4):
        blocs.append((c.compte(C_AI_BLOCKS), c.r(CSR, 2) & AIDINT))
        c.w(CSR, HALT | AIDINTMSK | AIDINT, 2)
        c.avance(10 * 121500)
    debut = blocs[0][0]
    c.egal(blocs, [(debut + k, AIDINT) for k in range(4)], "un bloc de 10 morceaux : AIDINT à chacun")
    c.banc.sound(c.lib)
    c.w(DSP + 0x36, 0, 2)
    c.w(DSP + 0x36, 0x8000 | 2000, 2)
    c.avance(2000 * 121500)
    taux, son = c.banc.sound(c.lib)
    c.egal(len(son), 8192, "16 000 trames sans les prendre : les 8 192 dernières gardées")
    c.verifie(numpy.array_equal(son[:, 1], droite[16000 - 8192:16000]), "ce sont bien les plus récentes")
    c.w(DSP + 0x36, 0, 2)
    c.w(AI + 0x00, 0x00, 4)
    c.egal(c.lib.m_sound_rate(), 48000, "AICR bit 6 à 0 : 48 kHz")
    c.w(DSP + 0x36, 0x8000 | 3, 2)
    faites = c.compte(C_AI_MADE)
    c.avance(81000 - 1)
    c.egal(c.compte(C_AI_MADE), faites, "48 kHz : pas de trame avant 81 000 cycles")
    c.avance(1)
    c.egal(c.compte(C_AI_MADE), faites + 8, "48 kHz : 8 trames au bout de 81 000 cycles")
    c.w(DSP + 0x36, 0, 2)
    c.w(DSP + 0x36, 0x8000, 2)
    blocs = c.compte(C_AI_BLOCKS)
    c.avance(1000000)
    c.egal((c.compte(C_AI_BLOCKS), c.compte(C_AI_MADE)), (blocs, faites + 8), "longueur 0 : rien ne joue")


def essai_ai(c):
    c.titre("AI : le compteur d'échantillons (AISCNT, AIIT)")
    c.machine()
    c.w(PI + 0x04, INT_AI, 4)
    c.w(AI + 0x0C, 4800, 4)
    c.w(AI + 0x00, 0x07, 4)                             # PSTAT, 48 kHz, AIINTMSK
    t0 = c.horloge()
    c.avance(1000000)
    c.egal(c.r(AI + 0x08, 4), 1000000 // 10125, "48 kHz : AISCNT = cycles / 10 125")
    c.avance(4800 * 10125 - 1 - (c.horloge() - t0))
    c.egal((c.r(AI + 0x00, 4) & 8, c.r(AI + 0x08, 4)), (0, 4799), "AIINT pas encore à 4 799")
    c.avance(1)
    c.egal((c.r(AI + 0x00, 4) & 8, c.r(AI + 0x08, 4), c.compte(C_CAUSE) & INT_AI, c.compte(C_IRQ)),
           (8, 4800, INT_AI, 1), "AIINT à AIIT = 4 800, la ligne monte")
    c.w(AI + 0x00, 0x0F, 4)
    c.egal((c.r(AI + 0x00, 4) & 8, c.compte(C_IRQ)), (0, 0), "AIINT effacé (1 écrit)")
    c.w(AI + 0x00, 0x27, 4)
    c.egal(c.r(AI + 0x08, 4), 0, "SCRESET : le compteur à 0")
    c.w(AI + 0x00, 0x05, 4)                             # 32 kHz
    c.avance(1000000)
    c.egal(c.r(AI + 0x08, 4), 2000000 // 30375, "32 kHz : AISCNT = 2 x cycles / 30 375")
    c.w(AI + 0x0C, c.r(AI + 0x08, 4) + 10, 4)
    c.w(AI + 0x00, 0x15, 4)                             # AIINTVLD : pas d'interruption
    c.avance(1000000)
    c.egal(c.r(AI + 0x00, 4) & 8, 0, "AIINTVLD : AIIT dépassé sans interruption")
    c.w(AI + 0x00, 0x04, 4)
    avant = c.r(AI + 0x08, 4)
    c.avance(1000000)
    c.egal(c.r(AI + 0x08, 4), avant, "PSTAT à 0 : le compteur s'arrête")
