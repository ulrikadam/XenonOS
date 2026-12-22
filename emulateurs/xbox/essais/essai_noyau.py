"""XBOX.XOA (GPL-2.0): the trials of the rewritten kernel (noyau-hle): its threads, waits, files, memory, time and
other exports, on the whole machine (banc.core).

Each trial program essais/programmes/noyau_*.c is built (xbe.program), put as default.xbe in an XISO image
(xiso.make, with noyau_fichiers' data files) and started as a game: it must say "XBOX FIN 0", no line "FAUX", and
the machine must end by HalReturnToFirmware(2). Then calls through m_call on stacks made here (no processor):
RtlCompareMemory, fastcall calls, DbgPrint with many arguments, 64-bit results, bad pointers, the calendar against
Python's, SHA-1 and HMAC against hashlib, more Rtl functions, the machine's ends (an unknown function, an unreadable
stack); the boot's failures; XeUnloadSection and XeLoadSection reading a section again from the disc; and a measure
of what a kernel call costs on this PC (noyau_vitesse).

Output in French: what is tried, the exports the programs called and those missing, then TOUT EST BON or DES ESSAIS
SONT FAUX (exit code 0 or 1). Usage, from emulateurs/xbox: python essais/essai_noyau.py
"""
import ctypes
import datetime
import hashlib
import hmac
import random
import struct
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import banc  # noqa: E402
import xbe  # noqa: E402
import xiso  # noqa: E402

OUT = banc.OUT / "noyau"
PROGRAMMES = ["noyau_fils", "noyau_fils_tls", "noyau_attentes", "noyau_fichiers", "noyau_memoire", "noyau_temps",
              "noyau_divers", "noyau_revue"]
NOMS = {ordinal: nom for nom, (ordinal, _sorte, _mots) in xbe.EXPORTS.items()}
EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI, EIP = 0, 1, 2, 3, 4, 5, 6, 7, 8
TRAP_BASE = 0x80010000

# What noyau_divers must write by DbgPrint, to the byte.
FORMATS_ATTENDUS = [
    "FORMAT1 [-42] [42] [3000000000] [beef] [BEEF] [10] [Z] [chaine] [%]",
    "FORMAT2 [   42] [42   ] [-0042] [+42] [ 42] [0xff] [010] [007] [     abc] [ab      ]",
    "FORMAT3 [    12] [12    ] [xy] [00001234] [0XAB]",
    "FORMAT4 [9029] [255] [-5] [-1234567890123] [123456789abcdef] [18446744073709551615] [4000000000]",
    "FORMAT5 [large] [aussi?] [compte] [(null)] [unicode]",
    "FORMAT6 [abc] [    q] [r  |] [] [0]",
    "FORMAT7 [(?)] [     ]",
]
ASSERT_ATTENDU = "ASSERT: x == 1 divers.c:77 un message"
DEUX_TXT = b"Deux fichiers, deux lignes.\r\nSeconde ligne.\r\n"


class Bilan:
    def __init__(self):
        self.faux = 0
        self.bons = 0

    def voir(self, bon, quoi, detail=""):
        if bon:
            self.bons += 1
        else:
            self.faux += 1
            print("  FAUX %s %s" % (quoi, detail))
        return bon


# ---------------------------------------------------------------- the programs

def donnees():
    """The data files of noyau_fichiers' image."""
    un = bytes((i * 7) & 255 for i in range(1 << 20))
    trois = bytes((i * 3 + 1) & 255 for i in range(3000))
    return {"data/un.bin": un, "data/Deux.TXT": DEUX_TXT, "data/sous/trois.bin": trois, "vide.bin": b""}


def xbe_avec_tls():
    """noyau_fils built with NOYAU_TLS, then made again with a TLS directory: the template tls_modele (16 bytes),
    32 bytes of zeros, the index tls_index."""
    xbe.program("noyau_fils_tls", ["noyau_fils.c"], defines=("NOYAU_TLS",))
    elf = (xbe.OUT / "noyau_fils_tls.elf").read_bytes()
    trouvees, symboles = xbe._elf(elf)
    sections = []
    for nom, (sorte, drapeaux, adresse, debut, taille) in trouvees.items():
        if not drapeaux & 2 or not taille:
            continue
        donnees_section = b"" if sorte == 8 else elf[debut:debut + taille]
        flags = xbe.PRELOAD | (xbe.WRITABLE if drapeaux & 1 else 0) | (xbe.EXECUTABLE if drapeaux & 4 else 0)
        sections.append({"name": nom, "va": adresse, "data": donnees_section, "vsize": taille, "flags": flags})
    sections.sort(key=lambda s: s["va"])
    modele = symboles["tls_modele"]
    tls = {"start": modele, "end": modele + 16, "index": symboles["tls_index"], "callbacks": 0, "zero": 32}
    return xbe.make(sections, symboles["_start"], thunk=symboles["xbox_kernel"], tls=tls, debug_name="noyau_fils_tls")


def image(nom):
    """The XISO image of the program `nom` (build/noyau/<nom>.iso)."""
    if nom == "noyau_fils_tls":
        programme = xbe_avec_tls()
    else:
        programme = xbe.program(nom, [nom + ".c"])
    fichiers = {"default.xbe": programme}
    if nom == "noyau_fichiers":
        fichiers.update(donnees())
    return xiso.make(fichiers, OUT / (nom + ".iso"))


def texte_nouveau(lib, vu):
    """The DbgPrint text written since byte `vu` (and what was lost: more than 4 KiB between two reads)."""
    total = lib.m_debug_total()
    neuf = total - vu
    if neuf <= 0:
        return "", total, 0
    garde = min(neuf, banc.XBOX_DEBUG_BYTES)
    tampon = ctypes.create_string_buffer(garde + 1)
    n = lib.m_debug(tampon, garde)
    return tampon.raw[:n].decode("latin-1"), total, neuf - garde


def lancer(lib, chemin, images_max=1200):
    """The image started as a game, picture after picture until its end (or a stuck machine): what happened."""
    lib.m_start()
    if not lib.m_disc(str(chemin).encode()):
        raise FileNotFoundError(chemin)
    demarrage = lib.m_boot()
    debut = time.perf_counter()
    texte, vu, perdu = [], 0, 0
    etat, images = lib.m_info(0), 0
    while etat == banc.XBOX_RUNNING and images < images_max:
        etat = lib.m_frame()
        images += 1
        morceau, vu, rate = texte_nouveau(lib, vu)
        texte.append(morceau)
        perdu += rate
    secondes = time.perf_counter() - debut
    appels = {o: lib.m_calls(o) for o in range(1, 379) if lib.m_calls(o)}
    instructions = lib.m_info(9) | (lib.m_info(10) << 32)
    return {"boot": demarrage, "etat": etat, "raison": lib.m_info(1), "code": lib.m_info(2), "eip": lib.m_info(3),
            "adresse": lib.m_info(4), "texte": "".join(texte), "perdu": perdu, "images": lib.m_info(6),
            "appels": appels, "manquantes": [lib.m_missing(i) for i in range(min(lib.m_info(14), 16))],
            "appels_total": lib.m_info(8), "cycles": lib.m_info(11) | (lib.m_info(12) << 32),
            "instructions": instructions, "secondes": secondes}


def essayer_programme(lib, nom, bilan, tous_appels, toutes_manquantes):
    chemin = image(nom)
    r = lancer(lib, chemin)
    lignes = r["texte"].splitlines()
    bons = sum(1 for ligne in lignes if ligne.startswith("OK "))
    faux = [ligne for ligne in lignes if ligne.startswith("FAUX ")]
    fin_ok = r["etat"] == banc.XBOX_ENDED and r["raison"] == banc.XBOX_END_RETURN and r["code"] == 2
    raison = banc.END_NAMES[r["raison"]] if r["raison"] < len(banc.END_NAMES) else "?"
    print("PROGRAMME %s : %d OK, %d FAUX ; fin %s (code %d) ; %d images (%.1f ms de la machine) ; %d instructions ;"
          " %d appels au noyau ; %.2f s sur le PC" % (nom, bons, len(faux), raison, r["code"], r["images"],
                                                       r["cycles"] / 733333.333, r["instructions"], r["appels_total"],
                                                       r["secondes"]))
    for ligne in faux:
        print("  " + ligne)
    for ligne in lignes:
        if ligne.startswith(("MINUTERIE", "ANNEE")):
            print("  le programme dit : " + ligne)
    bilan.voir(r["boot"] == 0, nom + " : demarrage", banc.BOOT_NAMES[r["boot"]] if r["boot"] < 6 else r["boot"])
    bilan.voir("XBOX FIN 0" in r["texte"], nom + " : XBOX FIN 0", repr(r["texte"][-300:]))
    bilan.voir(not faux, nom + " : aucune ligne FAUX", "%d" % len(faux))
    bilan.voir(bons > 0, nom + " : des lignes OK", "")
    bilan.voir(fin_ok, nom + " : fin par HalReturnToFirmware(2)",
               "etat %d raison %s code 0x%X eip 0x%08X adresse 0x%08X" % (r["etat"], raison, r["code"], r["eip"],
                                                                         r["adresse"]))
    bilan.voir(r["perdu"] == 0, nom + " : texte des DbgPrint complet", "%d octets perdus" % r["perdu"])
    for o, n in r["appels"].items():
        tous_appels[o] = tous_appels.get(o, 0) + n
    for o in r["manquantes"]:
        toutes_manquantes.add(o)
    if nom == "noyau_divers":
        formats = [ligne for ligne in lignes if ligne.startswith("FORMAT")]
        for attendu in FORMATS_ATTENDUS:
            cle = attendu.split(" ")[0]
            trouve = [ligne for ligne in formats if ligne.split(" ")[0] == cle]
            bilan.voir(trouve == [attendu], "DbgPrint " + cle, "%r au lieu de %r" % (trouve, attendu))
        bilan.voir(ASSERT_ATTENDU in lignes, "RtlAssert", "")
        ecran = banc.display(lib)
        phys = [int(ligne.split()[1], 16) for ligne in lignes if ligne.startswith("IMAGE ")]
        bilan.voir(bool(phys) and ecran == (phys[0], 640, 480, 2560, banc.FMT_X8R8G8B8, 4),
                   "AvSetDisplayMode vu par m_display", "%r" % (ecran,))
        bilan.voir(35 in r["manquantes"], "FscGetCacheSize note comme manquante", "%r" % r["manquantes"])
    if nom == "noyau_divers":
        essai_section(lib, bilan)
    if nom == "noyau_revue":
        bilan.voir(lib.m_info(15) == 2 and lib.m_info(16) == 0,
                   "minuteries refusees comptees pour le journal (2 : KeSetTimer, NtSetTimerEx), aucun DPC refuse",
                   "%d %d" % (lib.m_info(15), lib.m_info(16)))
    if nom == "noyau_temps":
        annee = [int(ligne.split()[1]) for ligne in lignes if ligne.startswith("ANNEE ")]
        bilan.voir(annee == [datetime.datetime.now(datetime.timezone.utc).year], "l'annee est celle du PC",
                   "%r" % annee)


def essai_section(lib, bilan):
    """After noyau_divers (the machine ended, its memory and its disc still there): the section .data spoiled, given
    back (XeUnloadSection, count 1 -> 0), taken again (XeLoadSection, count 0 -> 1): read again from the disc, the XBE's
    bytes."""
    a = Appels(lib, neuve=False)
    o = {nom: ordinal for nom, (ordinal, _s, _m) in xbe.EXPORTS.items()}
    nombre, entetes = struct.unpack("<II", a.lire(0x1011C, 8))
    for i in range(nombre):
        en_tete = entetes + 0x38 * i
        drapeaux, va, vtaille, brut, taille_brute, nom_va, compte = struct.unpack("<7I", a.lire(en_tete, 28))
        if a.lire(nom_va, 6) != b".data\0":
            continue
        n = min(taille_brute, 64)
        origine = (xbe.OUT / "noyau_divers.xbe").read_bytes()[brut:brut + n]
        lib.m_put(va, b"\xEE" * n, n)
        _arret, s1, _e, _p, _i = a.appel(o["XeUnloadSection"], [en_tete])
        apres_rendue = a.mot(en_tete + 0x18)
        _arret, s2, _e, _p, _i = a.appel(o["XeLoadSection"], [en_tete])
        bilan.voir(compte == 1 and s1 == 0 and apres_rendue == 0 and s2 == 0 and a.mot(en_tete + 0x18) == 1 and
                   a.lire(va, n) == origine and n > 0,
                   "XeUnloadSection puis XeLoadSection : .data relue du disque",
                   "%d %X %d %X %r" % (compte, s1, apres_rendue, s2, a.mot(en_tete + 0x18)))
        return
    bilan.voir(False, "XeLoadSection : la section .data est introuvable", "")


def essai_fin_des_fils(lib, bilan):
    """noyau_fin: the main thread ends itself, the other thread ends 10 ms later: XBOX_END_THREADS, its code 0x55."""
    chemin = xiso.make({"default.xbe": xbe.program("noyau_fin", ["noyau_fin.c"])}, OUT / "noyau_fin.iso")
    r = lancer(lib, chemin)
    lignes = r["texte"].splitlines()
    raison = banc.END_NAMES[r["raison"]] if r["raison"] < len(banc.END_NAMES) else "?"
    print("PROGRAMME noyau_fin : fin %s (code 0x%X) ; %.1f ms de la machine" % (raison, r["code"],
                                                                                r["cycles"] / 733333.333))
    bilan.voir(r["etat"] == banc.XBOX_ENDED and r["raison"] == banc.XBOX_END_THREADS and r["code"] == 0x55 and
               lignes == ["FIN DU FIL PRINCIPAL", "FIN DU DERNIER FIL"] and r["cycles"] >= 7333333,
               "le dernier fil fini : fin XBOX_END_THREADS (code 0x55)",
               "etat %d raison %d code 0x%X texte %r" % (r["etat"], r["raison"], r["code"], r["texte"]))


def essais_demarrage(lib, bilan):
    """The boot's failures: no disc, no volume, no default.xbe, an XBE refused."""
    print("ESSAIS DU DEMARRAGE")
    lib.m_start()
    code = lib.m_boot()
    bilan.voir(code == 1 and lib.m_info(0) == banc.XBOX_ENDED and lib.m_info(1) == banc.XBOX_END_BOOT and
               lib.m_info(2) == 1, "demarrage sans disque : PAS DE DISQUE", "%d" % code)
    pas_iso = OUT / "pas_une_image.bin"
    pas_iso.write_bytes(bytes(256 * 1024))
    sans_xbe = xiso.make({"autre.xbe": b"rien"}, OUT / "sans_xbe.iso")
    mauvais = xiso.make({"default.xbe": b"XBEH" + bytes(4092)}, OUT / "mauvais_xbe.iso")
    for chemin, attendu, quoi in ((pas_iso, 2, "PAS DE VOLUME"), (sans_xbe, 3, "PAS DE DEFAULT.XBE"),
                                  (mauvais, 4, "XBE REFUSE")):
        lib.m_start()
        lib.m_disc(str(chemin).encode())
        code = lib.m_boot()
        bilan.voir(code == attendu and lib.m_info(1) == banc.XBOX_END_BOOT and lib.m_info(2) == attendu,
                   "demarrage : " + quoi, "%d" % code)


def mesures(lib):
    """What a kernel call costs on this PC (noyau_vitesse, phases 0 to 3): a measure, not a check."""
    print("MESURES (noyau_vitesse, sur ce PC)")
    temps = []
    for phase in range(4):
        nom = "noyau_vitesse_%d" % phase
        programme = xbe.program(nom, ["noyau_vitesse.c"], defines=("NOYAU_PHASE=%d" % phase,))
        r = lancer(lib, xiso.make({"default.xbe": programme}, OUT / (nom + ".iso")))
        temps.append(min(r["secondes"], lancer(lib, OUT / (nom + ".iso"))["secondes"]))
        if not ("XBOX FIN 0" in r["texte"] and r["raison"] == banc.XBOX_END_RETURN):
            print("  phase %d : fin inattendue (%s)" % (phase, r["texte"][-80:]))
    base = temps[0]
    print("  la boucle seule (400 000 tours, un appel local) : %.1f ms" % (base * 1000))
    print("  RtlEnterCriticalSection + RtlLeaveCriticalSection : %.0f ns l'appel (400 000 appels, %.1f ms)"
          % (max(temps[1] - base / 2, 0) / 400000 * 1e9, temps[1] * 1000))
    print("  KeGetCurrentIrql : %.0f ns l'appel (400 000 appels, %.1f ms)"
          % (max(temps[2] - base, 0) / 400000 * 1e9, temps[2] * 1000))
    print("  deux fils a tour de role : %.0f ns le changement de fil (40 000 changements, 80 000 appels, %.1f ms)"
          % (temps[3] / 40000 * 1e9, temps[3] * 1000))
    return temps


# ---------------------------------------------------------------- the calls through m_call

class Appels:
    """Kernel calls without the processor: a stack made here, kernel_call, the registers read back."""

    def __init__(self, lib, neuve=True):
        self.lib = lib
        if neuve:
            lib.m_start()
        self.pile = lib.m_alloc(65536) + 65536 - 256
        self.donnees = lib.m_alloc(1 << 20)
        self.libre = self.donnees

    def mettre(self, octets, alignement=16):
        """Bytes put in the kernel's memory: their address."""
        at = (self.libre + alignement - 1) // alignement * alignement
        self.lib.m_put(at, bytes(octets), len(octets))
        self.libre = at + len(octets) + 16
        return at

    def lire(self, va, n):
        tampon = ctypes.create_string_buffer(n)
        if not self.lib.m_get(va, tampon, n):
            return None
        return tampon.raw[:n]

    def mot(self, va):
        b = self.lire(va, 4)
        return struct.unpack("<I", b)[0] if b else None

    def appel(self, numero, mots, ecx=0, edx=0, retour=0x00012345):
        """kernel_call(numero) with ESP on [return, words...]: (stop, EAX, EDX, how far ESP moved, EIP)."""
        esp = self.pile - 4 * (len(mots) + 1)
        self.lib.m_put(esp, struct.pack("<%dI" % (len(mots) + 1), retour, *mots), 4 * (len(mots) + 1))
        self.lib.m_set_reg(ESP, esp)
        self.lib.m_set_reg(ECX, ecx)
        self.lib.m_set_reg(EDX, edx)
        self.lib.m_set_reg(EAX, 0xDEADBEEF)
        arret = self.lib.m_call(numero)
        return arret, self.lib.m_reg(EAX), self.lib.m_reg(EDX), self.lib.m_reg(ESP) - esp, self.lib.m_reg(EIP)


def date_vers_temps(annee, mois, jour, h, m, s, ms):
    jours = (datetime.date(annee, mois, jour) - datetime.date(1601, 1, 1)).days
    return (((jours * 86400 + h * 3600 + m * 60 + s) * 1000) + ms) * 10000


def essais_unitaires(lib, bilan):
    a = Appels(lib)
    o = {nom: ordinal for nom, (ordinal, _s, _m) in xbe.EXPORTS.items()}
    print("ESSAIS PAR m_call (sans le processeur)")

    # RtlCompareMemory (stdcall, 3 words).
    p = a.mettre(b"abcdefgh")
    q = a.mettre(b"abcdXfgh")
    arret, eax, _edx, pop, eip = a.appel(o["RtlCompareMemory"], [p, q, 8])
    bilan.voir(arret == 0 and eax == 4 and pop == 16 and eip == 0x12345, "RtlCompareMemory par m_call",
               "%d %d %d" % (eax, pop, eip))
    # InterlockedIncrement (fastcall: ECX).
    v = a.mettre(struct.pack("<I", 41))
    arret, eax, _edx, pop, _eip = a.appel(o["InterlockedIncrement"], [], ecx=v)
    bilan.voir(eax == 42 and a.mot(v) == 42 and pop == 4, "InterlockedIncrement (fastcall) par m_call",
               "%d %d" % (eax, pop))
    # InterlockedCompareExchange (fastcall: ECX, EDX, then a word on the stack).
    arret, eax, _edx, pop, _eip = a.appel(o["InterlockedCompareExchange"], [42], ecx=v, edx=7)
    bilan.voir(eax == 42 and a.mot(v) == 7 and pop == 8, "InterlockedCompareExchange (fastcall, 3 mots)",
               "%d %d" % (eax, pop))
    # DbgPrint (cdecl) with eleven arguments.
    fmt = a.mettre(b"PLUSIEURS %d %d %d %d %d %d %d %d %d %d %s|\n\0")
    fin = a.mettre(b"fin\0")
    avant = lib.m_debug_total()
    arret, eax, _edx, pop, _eip = a.appel(o["DbgPrint"], [fmt, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, fin])
    texte = banc.debug_text(lib)
    bilan.voir(eax == 0 and pop == 4 and texte.endswith("PLUSIEURS 1 2 3 4 5 6 7 8 9 10 fin|\n"),
               "DbgPrint avec onze arguments (cdecl : seul le retour est depile)", repr(texte[-60:]))
    # DbgPrint: 512 characters at most a call.
    fmt = a.mettre(b"%600d|\n\0")
    avant = lib.m_debug_total()
    a.appel(o["DbgPrint"], [fmt, 7])
    bilan.voir(lib.m_debug_total() - avant == 512, "DbgPrint coupe a 512 signes", "%d" % (lib.m_debug_total() - avant))
    # A 64-bit result (EDX:EAX).
    arret, eax, edx, pop, _eip = a.appel(o["KeQueryPerformanceFrequency"], [])
    bilan.voir(eax == 733333333 and edx == 0 and pop == 4, "KeQueryPerformanceFrequency (EDX:EAX)",
               "%d %d %d" % (eax, edx, pop))
    destination = a.mettre(struct.pack("<Q", 0x1122334455667788))
    echange = a.mettre(struct.pack("<Q", 5))
    comparand = a.mettre(struct.pack("<Q", 0x1122334455667788))
    arret, eax, edx, pop, _eip = a.appel(o["ExInterlockedCompareExchange64"], [comparand], ecx=destination,
                                          edx=echange)
    bilan.voir(eax == 0x55667788 and edx == 0x11223344 and a.lire(destination, 8) == struct.pack("<Q", 5) and pop == 8,
               "ExInterlockedCompareExchange64 (fastcall, 64 bits)", "%08X %08X %d" % (edx, eax, pop))
    # Bad pointers.
    taille = a.mettre(struct.pack("<I", 4096))
    arret, eax, _edx, pop, _eip = a.appel(o["NtAllocateVirtualMemory"], [0x10, 0, taille, 0x1000, 4])
    bilan.voir(eax == 0xC0000005 and pop == 24, "mauvais pointeur : ACCESS_VIOLATION", "%08X" % eax)
    arret, eax, _edx, pop, _eip = a.appel(o["NtCreateFile"], [0x10, 0x80000000, 0x20, 0x30, 0, 0, 0, 1, 0])
    bilan.voir(eax == 0xC0000005, "NtCreateFile sur des pointeurs illisibles : ACCESS_VIOLATION", "%08X" % eax)
    arret, eax, _edx, pop, _eip = a.appel(o["KeQuerySystemTime"], [0x10])
    bilan.voir(arret == 0 and pop == 8 and lib.m_info(0) == banc.XBOX_OFF, "KeQuerySystemTime(0x10) : rien de casse",
               "%d" % arret)
    arret, eax, _edx, pop, _eip = a.appel(o["RtlInitAnsiString"], [0x10, 0x20])
    bilan.voir(arret == 0 and lib.m_info(0) == banc.XBOX_OFF, "RtlInitAnsiString(0x10, 0x20) : rien de casse", "")
    arret, eax, _edx, pop, _eip = a.appel(o["NtClose"], [12345])
    bilan.voir(eax == 0xC0000008, "NtClose d'une poignee inconnue : INVALID_HANDLE", "%08X" % eax)
    arret, eax, _edx, pop, _eip = a.appel(o["RtlNtStatusToDosError"], [0xC000003A])
    bilan.voir(eax == 3, "RtlNtStatusToDosError(OBJECT_PATH_NOT_FOUND) = 3", "%d" % eax)
    # The calendar against Python's.
    hasard = random.Random(20261219)
    faux_dates = 0
    champs = a.mettre(bytes(16))
    temps = a.mettre(bytes(8))
    for _ in range(300):
        annee = hasard.randint(1601, 9999)
        mois = hasard.randint(1, 12)
        jour = hasard.randint(1, 28 if mois == 2 else 30)
        h, m, s, ms = hasard.randint(0, 23), hasard.randint(0, 59), hasard.randint(0, 59), hasard.randint(0, 999)
        jour_semaine = (datetime.date(annee, mois, jour).weekday() + 1) % 7
        lib.m_put(champs, struct.pack("<8H", annee, mois, jour, h, m, s, ms, 0), 16)
        _arret, eax, _e, _p, _i = a.appel(o["RtlTimeFieldsToTime"], [champs, temps])
        attendu = date_vers_temps(annee, mois, jour, h, m, s, ms)
        if eax != 1 or a.lire(temps, 8) != struct.pack("<Q", attendu):
            faux_dates += 1
            continue
        lib.m_put(temps, struct.pack("<Q", attendu + hasard.randint(0, 9999)), 8)
        a.appel(o["RtlTimeToTimeFields"], [temps, champs])
        if a.lire(champs, 16) != struct.pack("<8H", annee, mois, jour, h, m, s, ms, jour_semaine):
            faux_dates += 1
    bilan.voir(faux_dates == 0, "calendrier : 300 dates de 1601 a 9999 comme Python", "%d fausses" % faux_dates)
    # SHA-1 of a long message in several pieces, HMAC with a key longer than a block.
    message = bytes(hasard.randrange(256) for _ in range(5000))
    contexte = a.mettre(bytes(128))
    texte_va = a.mettre(message)
    resume = a.mettre(bytes(20))
    a.appel(o["XcSHAInit"], [contexte])
    for debut, fin_morceau in ((0, 1), (1, 64), (64, 1000), (1000, 5000)):
        a.appel(o["XcSHAUpdate"], [contexte, texte_va + debut, fin_morceau - debut])
    a.appel(o["XcSHAFinal"], [contexte, resume])
    bilan.voir(a.lire(resume, 20) == hashlib.sha1(message).digest(), "SHA-1 de 5000 octets en quatre morceaux", "")
    cle = bytes([0xAA]) * 80
    donnees_hmac = b"Test Using Larger Than Block-Size Key - Hash Key First"
    cle_va = a.mettre(cle)
    d1 = a.mettre(donnees_hmac[:10])
    d2 = a.mettre(donnees_hmac[10:])
    a.appel(o["XcHMAC"], [cle_va, 80, d1, 10, d2, len(donnees_hmac) - 10, resume])
    bilan.voir(a.lire(resume, 20) == hmac.new(cle, donnees_hmac, hashlib.sha1).digest(),
               "HMAC-SHA1 avec une cle de 80 octets (RFC 2202, cas 6)", "")
    # More Rtl functions.
    def compte(texte, place, large=False):
        octets = texte.encode("utf-16-le") if large else texte.encode("latin-1")
        tampon = a.mettre(octets + bytes(place - len(octets)))
        return a.mettre(struct.pack("<HHI", len(octets), place, tampon)), tampon

    s1, _b1 = compte("Bonjour", 16)
    s2, b2 = compte("XYZ", 16)
    a.appel(o["RtlUpperString"], [s2, s1])
    longueur, = struct.unpack("<H", a.lire(s2, 2))
    bilan.voir(a.lire(b2, 7) == b"BONJOUR" and longueur == 7, "RtlUpperString", repr(a.lire(b2, 7)))
    s3, b3 = compte("abc", 8)
    _arret, eax, _e, _p, _i = a.appel(o["RtlAppendStringToString"], [s3, s1])
    bilan.voir(eax == 0xC0000023, "RtlAppendStringToString trop long : BUFFER_TOO_SMALL", "%08X" % eax)
    s4, _b4 = compte("de", 8)
    _arret, eax, _e, _p, _i = a.appel(o["RtlAppendStringToString"], [s3, s4])
    bilan.voir(eax == 0 and a.lire(b3, 5) == b"abcde", "RtlAppendStringToString", repr(a.lire(b3, 5)))
    _arret, eax, _e, _p, _i = a.appel(o["RtlCompareString"], [s1, s2, 1])
    _arret, eax2, _e, _p, _i = a.appel(o["RtlCompareString"], [s1, s2, 0])
    bilan.voir(eax == 0 and eax2 == 32, "RtlCompareString (Bonjour, BONJOUR : 0 sans casse, +32 avec)",
               "%X %X" % (eax, eax2))
    u1, _ub = compte("-1234", 16, large=True)
    valeur = a.mettre(bytes(4))
    _arret, eax, _e, _p, _i = a.appel(o["RtlUnicodeStringToInteger"], [u1, 10, valeur])
    bilan.voir(eax == 0 and a.mot(valeur) == (-1234) & 0xFFFFFFFF, "RtlUnicodeStringToInteger", "%r" % a.mot(valeur))
    u2, ub2 = compte("", 32, large=True)
    _arret, eax, _e, _p, _i = a.appel(o["RtlIntegerToUnicodeString"], [0xBEEF, 16, u2])
    bilan.voir(eax == 0 and a.lire(ub2, 10) == "BEEF".encode("utf-16-le") + b"\0\0", "RtlIntegerToUnicodeString",
               repr(a.lire(ub2, 10)))
    sortie = a.mettre(bytes(32))
    combien = a.mettre(bytes(4))
    texte_mb = a.mettre(b"Caf\xe9")
    _arret, eax, _e, _p, _i = a.appel(o["RtlMultiByteToUnicodeN"], [sortie, 32, combien, texte_mb, 4])
    bilan.voir(eax == 0 and a.mot(combien) == 8 and a.lire(sortie, 8) == "Caf\u00e9".encode("utf-16-le"),
               "RtlMultiByteToUnicodeN", repr(a.lire(sortie, 8)))
    _arret, eax, _e, _p, _i = a.appel(o["RtlUpcaseUnicodeToMultiByteN"], [sortie, 32, combien, sortie, 8])
    bilan.voir(eax == 0 and a.mot(combien) == 4 and a.lire(sortie, 4) == b"CAF\xc9", "RtlUpcaseUnicodeToMultiByteN",
               repr(a.lire(sortie, 4)))
    _arret, eax, _e, pop, _i = a.appel(o["RtlUlongByteSwap"], [], ecx=0x11223344)
    _arret, eax2, _e, pop2, _i = a.appel(o["RtlUshortByteSwap"], [], ecx=0xAABB)
    bilan.voir(eax == 0x44332211 and eax2 == 0xBBAA and pop == 4 and pop2 == 4, "RtlUlongByteSwap, RtlUshortByteSwap",
               "%X %X" % (eax, eax2))
    _arret, eax, edx, pop, _i = a.appel(o["RtlExtendedIntegerMultiply"], [0x12345678, 0x9, 0xFFFFFFFD])
    produit = ((0x9 << 32 | 0x12345678) * -3) & 0xFFFFFFFFFFFFFFFF
    bilan.voir((edx << 32 | eax) == produit and pop == 16, "RtlExtendedIntegerMultiply (par -3)",
               "%08X%08X" % (edx, eax))
    reste = a.mettre(bytes(4))
    _arret, eax, edx, pop, _i = a.appel(o["RtlExtendedLargeIntegerDivide"], [0x89ABCDEF, 0x01234567, 1000, reste])
    dividende = 0x0123456789ABCDEF
    bilan.voir((edx << 32 | eax) == dividende // 1000 and a.mot(reste) == dividende % 1000 and pop == 20,
               "RtlExtendedLargeIntegerDivide", "%d" % (edx << 32 | eax))
    magique, decalage = 0x8312A2B5F7B2C2F9, 9          # any: the result against Python's
    for dividende in (123456789012345, -987654321098765):
        _arret, eax, edx, _p, _i = a.appel(o["RtlExtendedMagicDivide"],
                                           [dividende & 0xFFFFFFFF, (dividende >> 32) & 0xFFFFFFFF,
                                            magique & 0xFFFFFFFF, magique >> 32, decalage])
        q = ((abs(dividende) * magique) >> 64) >> decalage
        q = -q if dividende < 0 else q
        bilan.voir((edx << 32 | eax) == q & 0xFFFFFFFFFFFFFFFF, "RtlExtendedMagicDivide (%d)" % dividende,
                   "%X" % (edx << 32 | eax))
    tampon = a.mettre(bytes(64))
    fmt = a.mettre(b"%s=%d;%c\0")
    mot = a.mettre(b"cle\0")
    _arret, eax, _e, pop, _i = a.appel(o["RtlSprintf"], [tampon, fmt, mot, (-7) & 0xFFFFFFFF, ord("!")])
    bilan.voir(eax == 8 and a.lire(tampon, 9) == b"cle=-7;!\0" and pop == 4, "RtlSprintf (cdecl, 8 signes et un 0)",
               repr(a.lire(tampon, 10)))
    _arret, eax, _e, _p, _i = a.appel(o["RtlSnprintf"], [tampon, 4, fmt, mot, 123456, ord("x")])
    bilan.voir(eax == 0xFFFFFFFF and a.lire(tampon, 4) == b"cle=", "RtlSnprintf coupe : -1", "%X" % eax)
    motif = a.mettre(struct.pack("<4I", 7, 7, 7, 8))
    _arret, eax, _e, _p, _i = a.appel(o["RtlCompareMemoryUlong"], [motif, 16, 7])
    bilan.voir(eax == 12, "RtlCompareMemoryUlong", "%d" % eax)
    a.appel(o["RtlFillMemoryUlong"], [motif, 16, 0xCAFEBABE])
    bilan.voir(a.lire(motif, 16) == struct.pack("<I", 0xCAFEBABE) * 4, "RtlFillMemoryUlong", "")
    masque = a.mettre(struct.pack("<I", 0x80000001))
    correspondance = a.mettre(struct.pack("<4I", 0x10, 0x20, 0x40, 0x80))
    a.appel(o["RtlMapGenericMask"], [masque, correspondance])
    bilan.voir(a.mot(masque) == 0x11, "RtlMapGenericMask", "%X" % a.mot(masque))
    stats = a.mettre(struct.pack("<3I", 12, 0, 0))
    _arret, eax, _e, _p, _i = a.appel(o["PsQueryStatistics"], [stats])
    bilan.voir(eax == 0, "PsQueryStatistics", "%X" % eax)
    pci = a.mettre(bytes(8))
    a.appel(o["HalReadWritePCISpace"], [0, 1, 0, pci, 8, 0])
    bilan.voir(a.lire(pci, 8) == b"\xFF" * 8, "HalReadWritePCISpace : 0xFF lus", "")
    grand = a.mettre(struct.pack("<Q", 0xFFFFFFFF))
    _arret, eax, edx, pop, _i = a.appel(o["ExInterlockedAddLargeInteger"], [grand, 2, 1])
    bilan.voir(eax == 0xFFFFFFFF and edx == 0 and a.lire(grand, 8) == struct.pack("<Q", 0x200000001) and pop == 16,
               "ExInterlockedAddLargeInteger", "%08X%08X" % (edx, eax))

    contexte = a.mettre(bytes(0x238))
    _arret, eax, _e, pop, _i = a.appel(o["RtlCaptureContext"], [contexte], ecx=0x1111, edx=0x2222)
    lu = a.lire(contexte, 0x238)
    drapeaux, = struct.unpack_from("<I", lu, 0)
    fcw, = struct.unpack_from("<H", lu, 4)
    edx_lu, ecx_lu, eax_lu = struct.unpack_from("<3I", lu, 0x214)
    eip_lu, = struct.unpack_from("<I", lu, 0x224)
    esp_lu, = struct.unpack_from("<I", lu, 0x230)
    bilan.voir(drapeaux == 0x10003 and fcw == 0x027F and (edx_lu, ecx_lu, eax_lu) == (0x2222, 0x1111, 0xDEADBEEF) and
               eip_lu == 0x12345 and esp_lu == lib.m_reg(ESP) and pop == 8 and eax == 0xDEADBEEF,
               "RtlCaptureContext (CONTEXT de 0x238 octets)",
               "%X %X %X %X %X" % (drapeaux, fcw, eax_lu, eip_lu, esp_lu))

    # Handles: an event made, duplicated, closed twice.
    poignee = a.mettre(bytes(4))
    a.appel(o["NtCreateEvent"], [poignee, 0, 1, 1])
    h = a.mot(poignee)
    copie = a.mettre(bytes(4))
    _arret, eax, _e, _p, _i = a.appel(o["NtDuplicateObject"], [h, copie, 0])
    h2 = a.mot(copie)
    zero = a.mettre(bytes(8))
    _arret, w1, _e, _p, _i = a.appel(o["NtWaitForSingleObject"], [h2, 0, zero])
    _arret, w2, _e, _p, _i = a.appel(o["NtWaitForSingleObject"], [h, 0, zero])
    _arret, c1, _e, _p, _i = a.appel(o["NtClose"], [h])
    _arret, w3, _e, _p, _i = a.appel(o["NtWaitForSingleObject"], [h2, 0, zero])
    _arret, c2, _e, _p, _i = a.appel(o["NtClose"], [h2])
    bilan.voir(eax == 0 and h2 != h and w1 == 0 and w2 == 0x102 and c1 == 0 and w3 == 0x102 and c2 == 0,
               "NtDuplicateObject : le meme evenement, deux poignees", "%X %X %X %X %X %X" % (eax, w1, w2, c1, w3, c2))
    # A function not written yet: popped, noted, the machine goes on; STATUS_NOT_IMPLEMENTED when it returns an
    # NTSTATUS (nothing written), 0 otherwise.
    _arret, eax, _e, pop, _i = a.appel(o["FscSetCacheSize"], [5])
    bilan.voir(eax == 0xC0000002 and pop == 8 and 37 in [lib.m_missing(i) for i in range(lib.m_info(14))] and
               lib.m_info(0) == banc.XBOX_OFF, "fonction non ecrite (NTSTATUS) : NOT_IMPLEMENTED, notee, la machine"
               " continue", "%X %d" % (eax, pop))
    _arret, eax, _e, pop, _i = a.appel(o["FscGetCacheSize"], [])
    bilan.voir(eax == 0 and pop == 4, "fonction non ecrite (un nombre) : 0", "%X %d" % (eax, pop))
    poignee = a.mettre(struct.pack("<I", 0x13371337))
    _arret, eax, _e, pop, _i = a.appel(o["NtCreateIoCompletion"], [poignee, 0, 0, 0])
    bilan.voir(eax == 0xC0000002 and a.mot(poignee) == 0x13371337 and pop == 20,
               "NtCreateIoCompletion : NOT_IMPLEMENTED, la poignee pas ecrite", "%X %X" % (eax, a.mot(poignee)))
    etat_es = a.mettre(struct.pack("<II", 0x55555555, 0x66666666))
    tampon_es = a.mettre(b"\x77" * 64)
    _arret, eax, _e, pop, _i = a.appel(o["NtReadFileScatter"], [4, 0, 0, 0, etat_es, tampon_es, 64, 0])
    bilan.voir(eax == 0xC0000002 and a.lire(etat_es, 8) == struct.pack("<II", 0x55555555, 0x66666666) and
               a.lire(tampon_es, 64) == b"\x77" * 64, "NtReadFileScatter : NOT_IMPLEMENTED, rien d'ecrit",
               "%X" % eax)
    _arret, eax, _e, pop, _i = a.appel(o["NtDeviceIoControlFile"], [4, 0, 0, 0, etat_es, 0x70000, 0, 0,
                                                                      tampon_es, 64])
    bilan.voir(eax == 0xC0000002 and a.lire(tampon_es, 64) == b"\x77" * 64 and pop == 44,
               "NtDeviceIoControlFile : NOT_IMPLEMENTED, sa sortie pas ecrite", "%X" % eax)
    _arret, eax, _e, pop, _i = a.appel(o["IoAllocateIrp"], [1])
    bilan.voir(eax == 0, "IoAllocateIrp (non ecrite, un pointeur) : 0", "%X" % eax)
    # RtlSnprintf and RtlSprintf: long texts whole, -1 when cut, no 0 then.
    longue = bytes(ord("A") + i % 26 for i in range(2000))
    texte_va = a.mettre(longue + b"\0")
    fmt_s = a.mettre(b"%s\0")
    fmt_3 = a.mettre(b"%s%s%s\0")
    fmt_l = a.mettre(b"[%-2100s]\0")
    sortie_va = a.mettre(b"#" * 4400)
    _arret, eax, _e, _p, _i = a.appel(o["RtlSnprintf"], [sortie_va, 4096, fmt_s, texte_va])
    bilan.voir(eax == 2000 and a.lire(sortie_va, 2002) == longue + b"\0#", "RtlSnprintf de 2000 signes : entier",
               "%d" % eax)
    lib.m_put(sortie_va, b"#" * 4400, 4400)
    _arret, eax, _e, _p, _i = a.appel(o["RtlSnprintf"], [sortie_va, 1500, fmt_3, texte_va, texte_va, texte_va])
    bilan.voir(eax == 0xFFFFFFFF and a.lire(sortie_va, 1501) == longue[:1500] + b"#",
               "RtlSnprintf coupe : -1, 1500 signes, pas de 0", "%X" % eax)
    lib.m_put(sortie_va, b"#" * 4400, 4400)
    _arret, eax, _e, _p, _i = a.appel(o["RtlSnprintf"], [sortie_va, 2000, fmt_s, texte_va])
    bilan.voir(eax == 2000 and a.lire(sortie_va, 2001) == longue + b"#", "RtlSnprintf juste a la place : 2000, sans 0",
               "%X" % eax)
    lib.m_put(sortie_va, b"#" * 4400, 4400)
    _arret, eax, _e, _p, _i = a.appel(o["RtlSprintf"], [sortie_va, fmt_l, texte_va])
    attendu = b"[" + longue + b" " * 100 + b"]\0"
    bilan.voir(eax == 2102 and a.lire(sortie_va, len(attendu) + 1) == attendu + b"#",
               "RtlSprintf de 2102 signes (%-2100s)", "%d" % eax)
    lib.m_put(sortie_va, b"#" * 4400, 4400)
    _arret, eax, _e, _p, _i = a.appel(o["RtlVsnprintf"], [sortie_va, 3000, fmt_s, a.mettre(struct.pack("<I", texte_va))])
    bilan.voir(eax == 2000 and a.lire(sortie_va, 2001) == longue + b"\0", "RtlVsnprintf de 2000 signes", "%d" % eax)
    # The machine's ends.
    for nom_essai, numero, raison, code in (("fonction de sorte U", o["Unknown367"], banc.XBOX_END_MISSING, 367),
                                            ("piege d'une variable", o["KeTickCount"], banc.XBOX_END_MISSING, 156),
                                            ("numero 0x1FF", 0x1FF, banc.XBOX_END_MISSING, 0x1FF),
                                            ("XBOX_TRAP_APC_DONE", 0x202, banc.XBOX_END_MISSING, 0x202)):
        a = Appels(lib)
        arret, _eax, _e, _p, _i = a.appel(numero, [])
        bilan.voir(arret == 1 and lib.m_info(0) == banc.XBOX_ENDED and lib.m_info(1) == raison and
                   lib.m_info(2) == code,
                   "fin de la machine : " + nom_essai, "%d %d %d" % (lib.m_info(0), lib.m_info(1), lib.m_info(2)))
    a = Appels(lib)
    lib.m_set_reg(ESP, 0x10)
    arret = lib.m_call(o["RtlZeroMemory"])
    bilan.voir(arret == 1 and lib.m_info(1) == banc.XBOX_END_FAULT and lib.m_info(2) == 14 and lib.m_info(4) == 0x10,
               "pile illisible : fin par faute (code 14)", "%d %d" % (lib.m_info(1), lib.m_info(2)))
    a = Appels(lib)
    arret, _eax, _e, _p, _i = a.appel(o["HalReturnToFirmware"], [2])
    bilan.voir(arret == 1 and lib.m_info(1) == banc.XBOX_END_RETURN and lib.m_info(2) == 2,
               "HalReturnToFirmware(2) finit la machine", "")
    a = Appels(lib)
    arret, _eax, _e, _p, _i = a.appel(o["KeBugCheckEx"], [0xDEAD, 1, 2, 3, 4])
    donnees_arret = a.lire(0x80011040, 20)
    bilan.voir(arret == 1 and lib.m_info(1) == banc.XBOX_END_BUGCHECK and lib.m_info(2) == 0xDEAD and
               lib.m_info(4) == 1 and donnees_arret == struct.pack("<5I", 0xDEAD, 1, 2, 3, 4),
               "KeBugCheckEx : fin, KiBugCheckData rempli", "")
    a = Appels(lib)
    adresse_piege = a.mot(0)  # (nothing: page 0 does not exist)
    bilan.voir(adresse_piege is None, "l'adresse 0 n'existe pas", "")
    pieges = a.lire(TRAP_BASE, 16)
    bilan.voir(pieges == bytes([0xFE, 0x38, 0, 0, 0xFE, 0x38, 1, 0, 0xFE, 0x38, 2, 0, 0xFE, 0x38, 3, 0]),
               "les pieges du noyau (FE 38 lo hi)", pieges.hex() if pieges else "illisibles")


# ---------------------------------------------------------------- everything

def main(lib=None):
    OUT.mkdir(parents=True, exist_ok=True)
    debut = time.perf_counter()
    if lib is None:
        lib = banc.core(name="noyau")
    bilan = Bilan()
    tous_appels, toutes_manquantes = {}, set()
    print("ESSAI DU NOYAU REECRIT (noyau-hle) : %d programmes, puis des appels directs" % len(PROGRAMMES))
    for nom in PROGRAMMES:
        essayer_programme(lib, nom, bilan, tous_appels, toutes_manquantes)
    essai_fin_des_fils(lib, bilan)
    essais_unitaires(lib, bilan)
    essais_demarrage(lib, bilan)
    mesures(lib)
    noms = sorted(tous_appels, key=lambda o: o)
    print("FONCTIONS DU NOYAU APPELEES PAR LES PROGRAMMES : %d" % len(noms))
    ligne = "  "
    for ordinal in noms:
        mot = "%s(%d)" % (NOMS.get(ordinal, "?"), tous_appels[ordinal])
        if len(ligne) + len(mot) + 1 > 118:
            print(ligne.rstrip())
            ligne = "  "
        ligne += mot + " "
    if ligne.strip():
        print(ligne.rstrip())
    print("FONCTIONS MANQUANTES APPELEES : " +
          (", ".join("%s (%d)" % (NOMS.get(o, "?"), o) for o in sorted(toutes_manquantes)) or "aucune"))
    print("%d verifications justes, %d fausses, en %.1f s" % (bilan.bons, bilan.faux, time.perf_counter() - debut))
    print("TOUT EST BON" if bilan.faux == 0 else "DES ESSAIS SONT FAUX")
    return 0 if bilan.faux == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
