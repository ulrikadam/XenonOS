"""GC.XOA : essais du processeur graphique reçu et compté (hw_gx.c) : CP, PE, la FIFO et ses commandes."""
import numpy

from outils import (CP, MEM1, PE, PI, WGP, C_BURSTS, C_CAUSE, C_COMMANDS, C_COPIES, C_CP_LOADS, C_DRAWS, C_FIFO_WP,
                    C_FINISHES, C_GX_BYTES, C_INDEX_LOADS, C_IRQ, C_LISTS, C_NOPS, C_TOKEN, C_TOKENS, C_UNKNOWN,
                    C_VERTICES, C_XF_LOADS, C_XFB_COPIES, C_BP_LOADS, INT_PE_FINISH, INT_PE_TOKEN, be16, be32)

COMPTES = [("commands", C_COMMANDS), ("draws", C_DRAWS), ("vertices", C_VERTICES), ("cp_loads", C_CP_LOADS),
           ("xf_loads", C_XF_LOADS), ("index_loads", C_INDEX_LOADS), ("bp_loads", C_BP_LOADS), ("lists", C_LISTS),
           ("nops", C_NOPS), ("unknown", C_UNKNOWN), ("tokens", C_TOKENS), ("finishes", C_FINISHES),
           ("copies", C_COPIES), ("xfb_copies", C_XFB_COPIES)]
LISTE = 0x00680000                      # où la liste d'affichage est rangée dans MEM1
TABLEAUX = 0x00650000                   # les tableaux des chargements indexés


# ---------------------------------------------------------------- les commandes, octet par octet

def cp(adresse, valeur):
    return bytes([0x08, adresse]) + be32(valeur)


def xf(adresse, mots):
    return b"\x10" + be32(((len(mots) - 1) << 16) | adresse) + b"".join(be32(m) for m in mots)


def indexe(n, index, nombre, vers):
    return bytes([0x20 + 8 * n]) + be32((index << 16) | ((nombre - 1) << 12) | vers)


def appel(adresse, taille):
    return b"\x40" + be32(adresse) + be32(taille)


def bp(registre, valeur):
    return b"\x61" + be32((registre << 24) | (valeur & 0xFFFFFF))


# ---------------------------------------------------------------- la taille d'un sommet (règles du plan)

COULEUR = [2, 3, 4, 2, 3, 4, 4, 4]


def composante(f):
    return 1 if f < 2 else 2 if f < 4 else 4


def indice(m):
    return {2: 1, 3: 2}.get(m, 0)


def taille_sommet(cpr, vat):
    bas, haut = cpr[0x50], cpr[0x60]
    a, b, c = cpr[0x70 + vat], cpr[0x80 + vat], cpr[0x90 + vat]
    t = bin(bas & 0x1FF).count("1")
    m = (bas >> 9) & 3
    t += (3 if a & 1 else 2) * composante((a >> 1) & 7) if m == 1 else indice(m)
    m = (bas >> 11) & 3
    if m == 1:
        t += (9 if (a >> 9) & 1 else 3) * composante((a >> 10) & 7)
    else:
        t += indice(m) * (3 if ((a >> 9) & 1 and (a >> 31) & 1) else 1)
    for k in range(2):
        m = (bas >> (13 + 2 * k)) & 3
        t += COULEUR[(a >> (14 + 4 * k)) & 7] if m == 1 else indice(m)
    places = [(a, 21, 22), (b, 0, 1), (b, 9, 10), (b, 18, 19), (b, 27, 28), (c, 5, 6), (c, 14, 15), (c, 23, 24)]
    for n, (mot, bit, forme) in enumerate(places):
        m = (haut >> (2 * n)) & 3
        t += (2 if (mot >> bit) & 1 else 1) * composante((mot >> forme) & 7) if m == 1 else indice(m)
    return t


# ---------------------------------------------------------------- le modèle

class Modele:
    def __init__(self, memoire, depart):
        self.memoire = memoire          # {adresse: octets} : ce que l'essai a mis dans MEM1
        self.bp, self.cpr, self.xf, self.xfr = (list(t) for t in depart)
        self.masque = 0xFFFFFF
        self.n = {nom: 0 for nom, _ in COMPTES}
        self.jeton = 0
        self.pe = 0
        self.remplis = []

    def lire(self, adresse, n):
        if adresse < 0 or adresse + n > MEM1:
            return None
        for debut, octets in self.memoire.items():
            if debut <= adresse and adresse + n <= debut + len(octets):
                return octets[adresse - debut:adresse - debut + n]
        return bytes(n)

    def ecrit_xf(self, a, v):
        if a < 0x800:
            self.xf[a] = v
        elif 0x1000 <= a < 0x1060:
            self.xfr[a - 0x1000] = v

    def ecrit_bp(self, mot):
        r, v = mot >> 24, mot & 0xFFFFFF
        if r == 0xFE:
            self.bp[0xFE] = self.masque = v
            return
        self.bp[r] = (self.bp[r] & ~self.masque) | (v & self.masque)
        self.masque = 0xFFFFFF
        if r == 0x45:
            self.n["finishes"] += 1
            self.pe |= 8
        elif r in (0x47, 0x48):
            self.jeton = self.bp[r] & 0xFFFF
            self.n["tokens"] += 1
            if r == 0x48:
                self.pe |= 4
        elif r == 0x52:
            if self.bp[0x52] & 0x4000:
                self.n["xfb_copies"] += 1
                self.remplis.append(tuple(self.bp[k] for k in (0x4A, 0x4B, 0x4D, 0x4F, 0x50)))
            else:
                self.n["copies"] += 1

    def flux(self, d, liste=False):
        """Comme le lecteur : chaque commande comptée à son code ; son effet seulement quand elle est entière
        (une liste coupée perd sa dernière commande)."""
        i = 0
        def mot(k):
            return int.from_bytes(d[k:k + 4], "big")
        while i < len(d):
            op = d[i]
            i += 1
            self.n["commands"] += 1
            reste = len(d) - i
            if op in (0x00, 0x44):
                self.n["nops"] += 1
            elif op == 0x48:
                pass
            elif op == 0x08:
                self.n["cp_loads"] += 1
                if reste < 5:
                    return
                a = d[i]
                a = 0x50 if a >> 4 == 5 else 0x60 if a >> 4 == 6 else a
                self.cpr[a] = mot(i + 1)
                i += 5
            elif op == 0x10:
                self.n["xf_loads"] += 1
                if reste < 4:
                    return
                h = mot(i)
                i += 4
                for k in range(((h >> 16) & 15) + 1):
                    if len(d) - i < 4:
                        return
                    self.ecrit_xf((h & 0xFFFF) + k, mot(i))
                    i += 4
            elif op in (0x20, 0x28, 0x30, 0x38):
                self.n["index_loads"] += 1
                if reste < 4:
                    return
                h, n = mot(i), (op - 0x20) >> 3
                i += 4
                debut = (self.cpr[0xAC + n] & 0x03FFFFFF) + (h >> 16) * self.cpr[0xBC + n]
                for k in range(((h >> 12) & 15) + 1):
                    octets = self.lire((debut + 4 * k) & 0xFFFFFFFF, 4)
                    if octets is not None and (h & 0xFFF) + k < 0x800:
                        self.xf[(h & 0xFFF) + k] = int.from_bytes(octets, "big")
            elif op == 0x40:
                if reste < 8:
                    return
                adresse, taille = mot(i) & 0x03FFFFFF, mot(i + 4)
                i += 8
                self.n["lists"] += 1
                if not liste and adresse < MEM1:
                    self.flux(self.lire(adresse, min(taille, MEM1 - adresse)), liste=True)
            elif op == 0x61:
                self.n["bp_loads"] += 1
                if reste < 4:
                    return
                self.ecrit_bp(mot(i))
                i += 4
            elif 0x80 <= op < 0xC0:
                self.n["draws"] += 1
                if reste < 2:
                    return
                nombre = int.from_bytes(d[i:i + 2], "big")
                i += 2
                self.n["vertices"] += nombre
                i += nombre * taille_sommet(self.cpr, op & 7)
            else:
                self.n["unknown"] += 1


# ---------------------------------------------------------------- le flux d'essai

FORMES = [  # (VCD bas, VCD haut, VAT A, VAT B, VAT C, taille comptée à la main ou None)
    (1 << 9, 0, 0x9, 0, 0, 12),
    ((3 << 9) | (1 << 11) | (1 << 13), 1, (1 << 10) | (5 << 14) | (1 << 21) | (4 << 22), 0, 0, 17),
    (0x1FF | (1 << 9) | (2 << 11) | (3 << 15), 0, (3 << 1) | (1 << 9) | (1 << 31), 0, 0, 18),
    ((1 << 11) | (1 << 13) | (1 << 15), (2 << 4) | (1 << 14), (1 << 9) | (3 << 10) | (4 << 18), 0, 0, 25),
    (1 << 9, 0x5555, (1 << 21) | (2 << 22), 1 | (3 << 1) | (1 << 10) | (1 << 18) | (4 << 19), (1 << 5) | (1 << 6) | (2 << 15) | (1 << 23) | (7 << 24), 32),
]


def flux_essai(rng, tableaux):
    morceaux = [b"\x00\x00\x00", b"\x44", b"\x48"]
    for n in range(4):                                  # les tableaux 12 à 15 : base et pas
        morceaux.append(cp(0xAC + n, 0x80000000 | (TABLEAUX + 0x1000 * n)))
        morceaux.append(cp(0xBC + n, 0x20 + 4 * n))
    morceaux += [xf(0x0000, list(range(1, 13))), xf(0x0400, [0x11111111 * k for k in range(16)]),
                 xf(0x07FE, [0xA1, 0xA2, 0xA3, 0xA4]), xf(0x1000, [0xB0 + k for k in range(8)]),
                 xf(0x105E, [0xC1, 0xC2, 0xC3]), xf(0x2000, [0xD1])]
    for n in range(4):
        morceaux.append(indexe(n, 3 + n, 1 + 5 * n, 0x300 + 0x20 * n))
    morceaux.append(indexe(0, 0xFFFF, 16, 0x7F8))       # en partie hors de XF : le reste perdu
    for r in rng.choice([k for k in range(0xF0) if k not in (0x45, 0x47, 0x48, 0x52)], 20, replace=False):
        morceaux.append(bp(int(r), int(rng.integers(0, 1 << 24))))
    morceaux += [bp(0x20, 0x123456), bp(0xFE, 0x00FF00), bp(0x20, 0xABCDEF), bp(0x21, 0x654321)]
    for k, (bas, haut, a, b, c, _) in enumerate(FORMES):
        vat = k % 8
        morceaux += [cp(0x50 + k, bas), cp(0x60 + 2 * k, haut), cp(0x70 + vat, a), cp(0x80 + vat, b), cp(0x90 + vat, c)]
        for prim in (0x80, 0x90, 0xB8):
            morceaux.append(("dessin", prim, vat, int(rng.integers(0, 12))))
    for k in range(12):
        vat = int(rng.integers(0, 8))
        morceaux += [cp(0x50, int(rng.integers(0, 1 << 17))), cp(0x60, int(rng.integers(0, 1 << 16))),
                     cp(0x70 + vat, int(rng.integers(0, 1 << 32))), cp(0x80 + vat, int(rng.integers(0, 1 << 32))),
                     cp(0x90 + vat, int(rng.integers(0, 1 << 32)))]
        morceaux.append(("dessin", 0x98 + 8 * (k % 5), vat, int(rng.integers(0, 9))))
    morceaux += [appel(LISTE, len(tableaux["liste"])), appel(0x80000000 | LISTE, 64), appel(0x01FFFFE0, 64)]
    morceaux += [bytes([op]) for op in (0x01, 0x09, 0x18, 0x50, 0x60, 0x70, 0xC0, 0xFF)]
    morceaux += [bp(0x47, 0x1234), bp(0x48, 0xBEEF), bp(0x45, 0), bp(0x52, 0x0000),
                 bp(0x4A, 638 | (9 << 10)), bp(0x4B, 0x00800000 >> 5), bp(0x4D, 40), bp(0x4F, 0x00C8), bp(0x50, 0x6432),
                 bp(0x52, 0x4000)]
    return morceaux


def assemble(morceaux, modele_cpr):
    """Les dessins aléatoires ont leurs sommets d'après les registres tels qu'ils seront à ce moment."""
    sortie = bytearray()
    for m in morceaux:
        if isinstance(m, tuple):
            _, op, vat, nombre = m
            taille = taille_sommet(modele_cpr, vat)
            sortie += bytes([op | vat]) + be16(nombre) + bytes((7 * j) & 0xFF for j in range(nombre * taille))
        else:
            sortie += m
            if m[0] == 0x08:
                a = m[1]
                modele_cpr[0x50 if a >> 4 == 5 else 0x60 if a >> 4 == 6 else a] = int.from_bytes(m[2:6], "big")
    return bytes(sortie)


# ---------------------------------------------------------------- les essais

def liste_affichage():
    """Une liste à nous : ses propres réglages de sommets (12 octets chacun), un appel imbriqué (compté, ignoré)."""
    return (b"\x00" + cp(0x50, 1 << 9) + cp(0x60, 0) + cp(0x77, 0x9) + xf(0x0500, [0xE1, 0xE2])
            + bp(0x30, 0x0BCDEF) + b"\x87" + be16(3) + bytes(36) + appel(LISTE, 16) + b"\x48\xEE" + bp(0x47, 0x777)
            + b"\x00" * 5)


def etat(c):
    """Les registres rangés par les commandes : BP, CP, XF, registres XF."""
    m = c.lib.m_gx
    return ([m(0, i) for i in range(256)], [m(1, i) for i in range(256)], [m(2, i) for i in range(0x800)],
            [m(3, i) for i in range(0x60)])


def comptes(c):
    return {nom: c.compte(k) for nom, k in COMPTES}


def prepare(c, tableaux):
    for adresse, octets in tableaux.items():
        if adresse != "liste":
            c.charge(adresse, octets)
    c.charge(LISTE, tableaux["liste"])


def essai(c):
    rng = numpy.random.default_rng(1219)
    tableaux = {TABLEAUX + 0x1000 * n: rng.integers(0, 256, 0x1000, dtype=numpy.uint8).tobytes() for n in range(4)}
    tableaux["liste"] = liste_affichage()
    memoire = {k: v for k, v in tableaux.items() if k != "liste"}
    memoire[LISTE] = tableaux["liste"]

    c.titre("GX : la taille d'un sommet (VCD, VAT)")
    c.machine()
    for k, (bas, haut, a, b, cc, main) in enumerate(FORMES):
        cpr = [0] * 256
        cpr[0x50], cpr[0x60], cpr[0x75], cpr[0x85], cpr[0x95] = bas, haut, a, b, cc
        c.lib.m_gx_feed(cp(0x50, bas) + cp(0x60, haut) + cp(0x75, a) + cp(0x85, b) + cp(0x95, cc), 30)
        c.egal((taille_sommet(cpr, 5), c.lib.m_vertex_bytes(5)), (main, main), "forme %d : %d octets" % (k, main))

    c.titre("GX : un flux complet par le tuyau d'écriture")
    c.machine()
    prepare(c, tableaux)
    depart = etat(c)
    morceaux = flux_essai(rng, tableaux)
    flux = assemble(morceaux, list(depart[1]))
    flux += b"\x00" * (-len(flux) % 32)
    modele = Modele(memoire, depart)
    modele.flux(flux)
    c.w(PI + 0x0C, 0x00700000)                          # une FIFO de 4 Kio comme le SDK la décrit :
    c.w(PI + 0x10, 0x00700000 + 0x1000 - 4)             # fin = base + taille - 4
    c.w(PI + 0x14, 0x00700000)
    c.w(CP + 0x02, 0x0011, 2)
    for k in range(0, len(flux), 4):
        c.w(WGP, int.from_bytes(flux[k:k + 4], "big"), 4)
    c.egal((c.compte(C_BURSTS), c.compte(C_GX_BYTES)), (len(flux) // 32, len(flux)), "%d octets, %d paquets de 32" % (len(flux), len(flux) // 32))
    c.egal(comptes(c), modele.n, "chaque compte égal au modèle (%d commandes, %d dessins, %d sommets)" % (
        modele.n["commands"], modele.n["draws"], modele.n["vertices"]))
    obtenu = etat(c)
    for nom, k in (("BP", 0), ("CP", 1), ("de la mémoire XF", 2), ("XF", 3)):
        attendu = [modele.bp, modele.cpr, modele.xf, modele.xfr][k]
        fautes = [i for i in range(len(attendu)) if obtenu[k][i] != attendu[i]]
        c.verifie(not fautes, "registres %s rangés comme le modèle" % nom,
                  "%d différents, le premier %s" % (len(fautes), hex(fautes[0]) if fautes else ""))
    c.egal(c.compte(C_TOKEN), modele.jeton, "le dernier jeton")
    anneau = bytearray(0x1000)
    for k in range(0, len(flux), 32):
        anneau[k % 0x1000:k % 0x1000 + 32] = flux[k:k + 32]
    c.egal(c.lit(0x00700000, 0x1000), bytes(anneau), "la FIFO en mémoire : les derniers paquets à leur place")
    c.egal(c.compte(C_FIFO_WP), 0x00700000 + len(flux) % 0x1000 | (0x04000000 if len(flux) >= 0x1000 else 0),
           "pointeur d'écriture du PI et son drapeau de tour")
    c.egal(c.r(PI + 0x14), c.compte(C_FIFO_WP), "PI 0x14 le montre")
    verifie_remplissage(c, modele)

    c.titre("GX : le même flux coupé partout (m_gx_feed)")
    c.lib.m_reset()
    c.lib.m_gx_feed(flux, len(flux))
    c.egal(comptes(c), modele.n, "en un seul morceau : comptes égaux")
    fautes = []
    for coupe in range(1, len(flux)):
        c.lib.m_reset()
        c.lib.m_gx_feed(flux[:coupe], coupe)
        c.lib.m_gx_feed(flux[coupe:], len(flux) - coupe)
        if comptes(c) != modele.n:
            fautes.append(coupe)
    c.verifie(not fautes, "coupé à chacune des %d places : comptes égaux" % (len(flux) - 1), "fausses : %s" % fautes[:5])
    obtenu = etat(c)
    c.verifie(obtenu[0] == modele.bp and obtenu[1] == modele.cpr and obtenu[3] == modele.xfr,
              "après la dernière coupe : BP, CP, registres XF égaux au modèle")
    c.lib.m_reset()
    k, taille = 0, 1
    while k < len(flux):
        morceau = flux[k:k + taille]
        c.lib.m_gx_feed(morceau, len(morceau))
        k += taille
        taille = taille % 7 + 1
    c.egal(comptes(c), modele.n, "en morceaux de 1 à 7 octets : comptes égaux")

    essai_pe(c)
    essai_cp(c, flux)
    essai_fifo(c)


def verifie_remplissage(c, modele):
    largeur_moins_1, destination, pas, ar, gb = modele.remplis[-1]
    largeur = ((largeur_moins_1 & 0x3FF) + 2) & ~1
    lignes = ((largeur_moins_1 >> 10) & 0x3FF) + 1
    r, g, b = ar & 0xFF, gb >> 8 & 0xFF, gb & 0xFF
    y = ((66 * r + 129 * g + 25 * b + 128) >> 8) + 16
    u = (112 * b - 38 * r - 74 * g + 128 + 32768) >> 8
    v = (112 * r - 94 * g - 18 * b + 128 + 32768) >> 8
    adresse, pas = (destination & 0xFFFFFF) << 5, (pas & 0x3FF) << 5
    motif = bytes([y, u, y, v]) * (largeur // 2)
    lu = [c.lit(adresse + l * pas, len(motif)) for l in range(lignes + 1)]
    c.egal(lu[:lignes], [motif] * lignes, "copie vers le XFB : %d lignes de %d points (Y %d U %d V %d)" % (lignes, largeur, y, u, v))
    c.egal(lu[lignes], bytes(len(motif)), "rien après la dernière ligne")


def essai_pe(c):
    c.titre("GX : jetons, fin de dessin, copie vers le XFB (PE)")
    c.machine()
    c.w(PE + 0x0A, 0x0003, 2)
    c.w(PI + 0x04, INT_PE_TOKEN | INT_PE_FINISH)
    c.lib.m_gx_feed(bp(0x48, 0xBEEF), 5)
    c.egal((c.r(PE + 0x0E, 2), c.r(PE + 0x0A, 2) & 0xC, c.compte(C_CAUSE), c.compte(C_IRQ)),
           (0xBEEF, 4, INT_PE_TOKEN, 1), "BP 0x48 : jeton 0xBEEF, son interruption")
    c.w(PE + 0x0A, 0x0007, 2)
    c.egal((c.r(PE + 0x0A, 2), c.compte(C_CAUSE), c.compte(C_IRQ)), (3, 0, 0), "1 écrit : effacée, les permissions gardées")
    c.lib.m_gx_feed(bp(0x45, 0), 5)
    c.egal((c.r(PE + 0x0A, 2) & 0xC, c.compte(C_CAUSE), c.compte(C_FINISHES)), (8, INT_PE_FINISH, 1), "BP 0x45 : fin de dessin")
    c.w(PE + 0x0A, 0x000B, 2)
    c.egal(c.compte(C_CAUSE), 0, "fin de dessin effacée")
    c.lib.m_gx_feed(bp(0x47, 0x1234), 5)
    c.egal((c.r(PE + 0x0E, 2), c.r(PE + 0x0A, 2) & 0xC, c.compte(C_CAUSE)), (0x1234, 0, 0), "BP 0x47 : un jeton sans interruption")
    c.w(PE + 0x0A, 0x0000, 2)
    c.lib.m_gx_feed(bp(0x48, 1), 5)
    c.egal((c.r(PE + 0x0A, 2) & 0xC, c.compte(C_CAUSE)), (4, 0), "permission retirée : le bit, pas la cause")
    fin = MEM1 - 5 * 1280 - 640
    c.lib.m_gx_feed(bp(0x4A, 639 | (7 << 10)) + bp(0x4B, fin >> 5) + bp(0x4D, 40) + bp(0x4F, 0x10) + bp(0x50, 0xEB80)
                    + bp(0x52, 0x4000), 30)
    y = ((66 * 0x10 + 129 * 0xEB + 25 * 0x80 + 128) >> 8) + 16
    u = (112 * 0x80 - 38 * 0x10 - 74 * 0xEB + 128 + 32768) >> 8
    v = (112 * 0x10 - 94 * 0xEB - 18 * 0x80 + 128 + 32768) >> 8
    motif = bytes([y, u, y, v]) * 320
    c.egal([c.lit(fin + l * 1280, 1280) for l in range(5)], [motif] * 5, "copie au bord de MEM1 : les 5 lignes entières écrites")
    c.egal(c.lit(MEM1 - 640, 640), bytes(640), "la ligne qui sortirait de MEM1 n'est pas écrite")
    c.lib.m_gx_feed(bp(0x52, 0x0001), 5)
    c.egal((c.compte(C_COPIES), c.compte(C_XFB_COPIES)), (1, 1), "copie vers une texture : comptée seulement")


def essai_cp(c, flux):
    c.titre("GX : registres du CP, FIFO non reliée")
    c.machine()
    c.w(CP + 0x20, 0x1234, 2)
    c.w(CP + 0x22, 0x0070, 2)
    c.egal((c.r(CP + 0x20, 2), c.r(CP + 0x22, 2)), (0x1234, 0x0070), "CP 0x20/0x22 gardés (moitié basse d'abord)")
    c.w(CP + 0x34, 0x5555, 2)
    c.w(PI + 0x14, 0x00700140)
    c.egal(c.r(CP + 0x34, 2), 0x5555, "non reliée : le pointeur d'écriture du CP tel qu'écrit")
    c.w(CP + 0x02, 0x0011, 2)
    c.egal((c.r(CP + 0x34, 2), c.r(CP + 0x36, 2), c.r(CP + 0x38, 2), c.r(CP + 0x3A, 2), c.r(CP + 0x30, 2)),
           (0x0140, 0x0070, 0x0140, 0x0070, 0), "reliée : pointeurs = celui du PI, distance 0")
    c.w(CP + 0x00, 0xFFFF, 2)
    c.w(CP + 0x04, 0xFFFF, 2)
    c.egal((c.r(CP + 0x00, 2), c.r(CP + 0x02, 2)), (0x000C, 0x0011), "état et effacement : rien ne change")
    c.w(CP + 0x02, 0x0001, 2)
    c.w(PI + 0x0C, 0x00700000)
    c.w(PI + 0x10, 0x00710000)
    c.w(PI + 0x14, 0x00700000)
    for k in range(0, len(flux), 4):
        c.w(WGP, int.from_bytes(flux[k:k + 4], "big"), 4)
    c.egal((c.compte(C_COMMANDS), c.compte(C_GX_BYTES)), (0, len(flux)), "lien coupé : rien n'est lu, les octets comptés")
    c.egal(c.lit(0x00700000, len(flux)), flux, "lien coupé : le flux rangé en mémoire (une liste qu'on construit)")
    c.w(WGP, 0x61000000, 4)
    c.egal(c.lib.m_count(7), len(flux) // 32, "4 octets de plus : pas encore de paquet")


def cp32(c, offset, valeur):
    """Un registre double du CP : la moitié basse à `offset`, la haute après (comme le SDK les écrit)."""
    c.w(CP + offset, valeur & 0xFFFF, 2)
    c.w(CP + offset + 2, valeur >> 16, 2)


def lit_cp32(c, offset):
    return (c.r(CP + offset + 2, 2) << 16) | c.r(CP + offset, 2)


def paquet(commandes):
    """Des commandes complétées de NOP jusqu'à un paquet de 32 octets."""
    return commandes + b"\x00" * (-len(commandes) % 32)


def ecrit_tuyau(c, octets):
    for k in range(0, len(octets), 4):
        c.w(WGP, int.from_bytes(octets[k:k + 4], "big"), 4)


def essai_fifo(c):
    c.titre("GX : la FIFO du PI fait le tour après le paquet de sa fin (fin = base + taille - 4, comme le SDK)")
    c.machine()
    base, taille = 0x00700000, 0x1000
    c.w(PI + 0x0C, base)
    c.w(PI + 0x10, base + taille - 4)
    c.w(PI + 0x14, base)
    paquets = [bytes([k]) * 32 for k in range(taille // 32)]
    ecrit_tuyau(c, b"".join(paquets[:-1]))
    c.egal(c.compte(C_FIFO_WP), base + taille - 32, "127 paquets : le pointeur sur le dernier, pas de tour")
    ecrit_tuyau(c, paquets[-1])
    c.egal(c.compte(C_FIFO_WP), base | 0x04000000, "le 128e écrit à la fin, puis le tour et son drapeau")
    c.egal(c.lit(base, taille), b"".join(paquets), "les 128 paquets à leur place : un anneau de toute sa taille")
    ecrit_tuyau(c, b"\xAB" * 32)
    c.egal((c.compte(C_FIFO_WP), c.lit(base, 32)), ((base + 32) | 0x04000000, b"\xAB" * 32),
           "le suivant au début, le drapeau gardé")

    c.titre("GX : le GP lit sa propre FIFO quand elle n'est pas reliée (deux FIFO)")
    c.machine()
    c.w(PE + 0x0A, 0x0003, 2)
    c.w(PI + 0x04, INT_PE_TOKEN | INT_PE_FINISH)
    a, b = 0x00720000, 0x00730000                       # A : la FIFO du GP (8 paquets) ; B : celle du processeur
    c.charge(a, paquet(bp(0x48, 0x1234)) + paquet(bp(0x45, 0)))
    c.w(PI + 0x0C, b)
    c.w(PI + 0x10, b + 0x1000 - 4)
    c.w(PI + 0x14, b)
    c.w(CP + 0x02, 0x0000, 2)                           # comme GXSetGPFifo : la lecture coupée, les pointeurs,
    cp32(c, 0x20, a)                                    # puis la lecture permise, sans lien
    cp32(c, 0x24, a + 0x100 - 4)
    cp32(c, 0x30, 64)
    cp32(c, 0x34, a + 64)
    cp32(c, 0x38, a)
    c.egal(c.compte(C_COMMANDS), 0, "lecture coupée : rien n'est lu")
    c.w(CP + 0x02, 0x0001, 2)
    c.egal((c.compte(C_TOKEN), c.compte(C_TOKENS), c.compte(C_FINISHES)), (0x1234, 1, 1),
           "lecture permise : le jeton et la fin de dessin de A sont lus")
    c.egal(c.compte(C_CAUSE) & (INT_PE_TOKEN | INT_PE_FINISH), INT_PE_TOKEN | INT_PE_FINISH, "avec leurs interruptions")
    c.egal((lit_cp32(c, 0x38), lit_cp32(c, 0x34), lit_cp32(c, 0x30)), (a + 64, a + 64, 0),
           "pointeur de lecture = celui d'écriture, distance 0 (GXWaitDrawDone et l'attente de la FIFO finissent)")
    ecrit_tuyau(c, paquet(bp(0x47, 0x5555)) * 2)
    c.egal((c.compte(C_TOKENS), c.compte(C_FIFO_WP)), (1, b + 64), "ce que le processeur écrit dans B n'est pas lu")
    c.w(CP + 0x02, 0x0003, 2)
    c.egal(c.compte(C_TOKENS), 1, "le registre réécrit, la lecture déjà permise : rien de plus")

    c.titre("GX : la FIFO du GP fait le tour après le paquet de sa fin")
    c.w(CP + 0x02, 0x0000, 2)
    for k, jeton in ((6, 0x61), (7, 0x62), (0, 0x63), (1, 0x64), (2, 0x99)):
        c.charge(a + 32 * k, paquet(bp(0x47, jeton)))
    cp32(c, 0x38, a + 6 * 32)
    cp32(c, 0x34, a + 2 * 32)
    avant = c.compte(C_TOKENS)
    c.w(CP + 0x02, 0x0001, 2)
    c.egal((c.compte(C_TOKENS) - avant, c.compte(C_TOKEN)), (4, 0x64), "les paquets 6, 7 (la fin), puis 0, 1 ; pas le 2")
    cp32(c, 0x20, a + 0x100)                            # une fin sous la base : rien n'est lu
    cp32(c, 0x38, a)
    c.w(CP + 0x02, 0x0000, 2)
    c.w(CP + 0x02, 0x0001, 2)
    c.egal((c.compte(C_TOKENS) - avant, lit_cp32(c, 0x38)), (4, a + 2 * 32), "fin sous la base : rien lu, plus rien à lire")

    c.titre("GX : relier, délier (la FIFO du processeur et celle du GP la même)")
    c.machine()
    c.w(PI + 0x0C, a)
    c.w(PI + 0x10, a + 0x100 - 4)
    c.w(PI + 0x14, a + 64)
    c.charge(a, paquet(bp(0x47, 0x0101)) + paquet(bp(0x47, 0x0202)))
    cp32(c, 0x20, a)
    cp32(c, 0x24, a + 0x100 - 4)
    cp32(c, 0x34, a + 64)
    cp32(c, 0x38, a)
    c.w(CP + 0x02, 0x0010, 2)
    c.egal(c.compte(C_TOKENS), 0, "relié, lecture coupée : rien")
    c.w(CP + 0x02, 0x0011, 2)
    c.egal((c.compte(C_TOKENS), c.compte(C_TOKEN)), (2, 0x0202), "lecture permise : les deux paquets en attente lus")
    ecrit_tuyau(c, paquet(bp(0x47, 0x0303)))
    c.egal((c.compte(C_TOKENS), c.compte(C_TOKEN), c.compte(C_FIFO_WP)), (3, 0x0303, a + 96),
           "relié : le paquet du processeur lu aussitôt")
    c.w(CP + 0x02, 0x0001, 2)
    c.egal((lit_cp32(c, 0x34), lit_cp32(c, 0x38), lit_cp32(c, 0x30), c.compte(C_TOKENS)), (a + 96, a + 96, 0, 3),
           "délié : les deux pointeurs du GP = celui du PI, rien relu")
    ecrit_tuyau(c, paquet(bp(0x47, 0x0404)))
    c.egal(c.compte(C_TOKENS), 3, "délié : une liste qu'on construit n'est pas lue")
    c.w(CP + 0x02, 0x0011, 2)
    c.egal(c.compte(C_TOKENS), 3, "relié de nouveau : rien d'ancien relu")
