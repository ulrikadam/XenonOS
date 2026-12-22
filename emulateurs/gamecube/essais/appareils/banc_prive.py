"""GC.XOA : la partie mémoire et appareils seule, pour l'essayer avant que les autres parties soient finies.

Construit les portes du banc (essais/banc.py, lues sans y toucher) avec mes fichiers (src/mem.c, src/hw*.c,
src/vi.c) et un bouche-trou (bouche_trou.c : un processeur qui laisse seulement passer le temps, un démarrage
vide), dans essais/appareils/construit/appareils.dll. Rend la bibliothèque typée comme banc.core()."""
import ctypes
import subprocess
import sys
from pathlib import Path

ICI = Path(__file__).resolve().parent
ESSAIS = ICI.parent
RACINE = ESSAIS.parent
SORTIE = ICI / "construit"
SORTIE.mkdir(exist_ok=True)
if str(ESSAIS) not in sys.path:
    sys.path.insert(0, str(ESSAIS))
import banc                             # noqa: E402  (les portes et leurs types, jamais modifiés ici)

MES_FICHIERS = ["mem.c", "hw.c", "vi.c"]


def mes_sources():
    sources = [RACINE / "src" / nom for nom in MES_FICHIERS]
    sources += sorted(p for p in (RACINE / "src").glob("hw_*.c"))
    return sources


def core(optimise="-O2", nom="appareils"):
    portes = SORTIE / (nom + ".c")
    portes.write_text(banc.DOORS, encoding="utf-8")
    commande = [banc.ZIG, "cc", "-shared", optimise, "-std=c11", "-Wall", "-Wextra", "-Wshadow", "-Werror",
                "-I", str(RACINE / "src"), str(portes), str(ICI / "bouche_trou.c"),
                *[str(s) for s in mes_sources()], "-o", str(SORTIE / (nom + ".dll"))]
    r = subprocess.run(commande, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError("construction du banc privé : " + r.stdout + r.stderr)
    return banc._typed(ctypes.CDLL(str(SORTIE / (nom + ".dll"))))
