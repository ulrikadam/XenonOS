"""GC.XOA : outils communs des essais de la mémoire et des appareils (essai_appareils.py)."""
import ctypes
import struct
from pathlib import Path

ICI = Path(__file__).resolve().parent
SORTIE = ICI / "sortie"
SORTIE.mkdir(exist_ok=True)

# Les adresses physiques des registres (gc.h).
CP, PE, VI, PI, MI, DSP = 0x0C000000, 0x0C001000, 0x0C002000, 0x0C003000, 0x0C004000, 0x0C005000
DI, SI, EXI, AI, WGP = 0x0C006000, 0x0C006400, 0x0C006800, 0x0C006C00, 0x0C008000
MEM1 = 0x01800000

# Les causes du PI (gc.h).
INT_ERROR, INT_RSW, INT_DI, INT_SI, INT_EXI, INT_AI, INT_DSP, INT_MI, INT_VI = 1, 2, 4, 8, 16, 32, 64, 128, 256
INT_PE_TOKEN, INT_PE_FINISH, INT_CP, INT_DEBUG, INT_HSP, INT_RESET_UP = 1 << 9, 1 << 10, 1 << 11, 1 << 12, 1 << 13, 1 << 16

# Les comptes de m_count (banc.py).
(C_FIELDS, C_HALF_LINE, C_FIELD, C_IRQ, C_CAUSE, C_MASK, C_FIFO_WP, C_BURSTS, C_GX_BYTES, C_COMMANDS, C_DRAWS,
 C_VERTICES, C_CP_LOADS, C_XF_LOADS, C_INDEX_LOADS, C_BP_LOADS, C_LISTS, C_NOPS, C_UNKNOWN, C_TOKENS, C_FINISHES,
 C_COPIES, C_XFB_COPIES, C_TOKEN, C_DI_COMMANDS, C_DI_READS, C_DI_BYTES, C_DI_ERRORS, C_SI_POLLS, C_SI_TRANSFERS,
 C_EXI_TRANSFERS, C_RTC, C_DSP_STATE, C_DSP_CSR, C_FROM_DSP, C_TO_DSP, C_MAILS_IN, C_MAILS_OUT, C_UCODES,
 C_UCODE_CRC, C_AR_DMAS, C_AR_BYTES, C_AI_BLOCKS, C_AI_MADE, C_AI_SAMPLES, C_UNKNOWN_READS, C_UNKNOWN_WRITES,
 C_UNKNOWN_LAST, C_EFB, C_TTY) = range(50)

REPOS = b"\x48\x00\x00\x00"             # b . : le processeur tourne sur place (le temps passe sans rien coûter)


def be16(v):
    return struct.pack(">H", v & 0xFFFF)


def be32(v):
    return struct.pack(">I", v & 0xFFFFFFFF)


class Contexte:
    """La bibliothèque, le banc (banc.py pour ses aides), les résultats."""

    def __init__(self, lib, banc, nom):
        self.lib, self.banc, self.nom = lib, banc, nom
        self.bons = self.faux = 0
        self.mesures = []
        self.fautes = []                    # les vérifications fausses, pour le dernier mot

    # ---- les résultats
    def titre(self, texte):
        print("\n== " + texte)

    def verifie(self, ok, quoi, detail=""):
        if ok:
            self.bons += 1
            print("bon : " + quoi)
        else:
            self.faux += 1
            self.fautes.append(quoi)
            print("FAUX : " + quoi + (" : " + detail if detail else ""))
        return ok

    def egal(self, obtenu, attendu, quoi):
        def texte(v):
            return hex(v) if isinstance(v, int) else repr(v)
        return self.verifie(obtenu == attendu, quoi, texte(obtenu) + " au lieu de " + texte(attendu))

    def mesure(self, texte):
        self.mesures.append(texte)
        print("mesure : " + texte)

    # ---- la machine
    def machine(self, tv=0, langue=0, temps=0):
        """Une machine neuve, le processeur sur « b . » (au repos), aucune interruption prise (MSR[EE] = 0)."""
        lib = self.lib
        lib.m_start()
        lib.m_config(tv, 0, langue, temps)
        lib.m_ipl()
        lib.m_load(0x3100, REPOS, 4)
        lib.m_go(0x80003100, 0x2032)

    def r(self, adresse, taille=4):
        return self.lib.m_read(adresse & 0xFFFFFFFF, taille)

    def w(self, adresse, valeur, taille=4):
        self.lib.m_write(adresse & 0xFFFFFFFF, valeur & ((1 << (8 * taille)) - 1), taille)

    def avance(self, cycles):
        """`cycles` de la machine, appareils compris (par tranches de moins de 2^31)."""
        while cycles > 0:
            n = min(cycles, 0x40000000)
            self.lib.m_run_all(n)
            cycles -= n

    def horloge(self):
        return self.lib.m_cpu(10)

    def compte(self, quoi):
        return self.lib.m_count(quoi)

    def charge(self, adresse, octets):
        octets = bytes(octets)
        self.lib.m_load(adresse, octets, len(octets))

    def lit(self, adresse, n):
        """n octets de MEM1, tels quels."""
        tampon = ctypes.create_string_buffer(n)
        self.lib.m_save(adresse, tampon, n)
        return tampon.raw

    def aram(self, adresse, n):
        return ctypes.string_at(ctypes.addressof(self.lib.m_aram().contents) + adresse, n)

    def lc(self, adresse, n):
        return ctypes.string_at(ctypes.addressof(self.lib.m_lc().contents) + adresse, n)
