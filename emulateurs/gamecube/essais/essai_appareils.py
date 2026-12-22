"""GC.XOA : essai de la mémoire et des appareils (src/mem.c, src/hw.c, src/hw_*.c, src/vi.c).

Le bus et ses largeurs, le PI et ses masques, la VI (interruptions à la bonne demi-ligne, image YUV vers couleurs
au point près), le DSP (poignée de main de la ROM, démarrage d'une tâche, ARAM aller et retour), le son (AI DMA,
compteur de l'AI), le DI (lectures, erreurs), le SI (manette, identité), l'EXI (SRAM et ses sommes, horloge,
UART), GX (comptes exacts par sorte de commande, sommets d'après VCD/VAT, listes, jetons, fin de dessin, copie
vers le XFB), puis le coût des appareils par demi-image. Les valeurs attendues sont calculées ici en Python.

    python essai_appareils.py [--banc | --prive] [section ...]
--banc : le banc complet (essais/banc.py, tout src/ avec le vrai processeur), par défaut quand il se construit ;
--prive : mes fichiers seuls avec un processeur au repos (essais/appareils/bouche_trou.c).
Sections : bus vi dsp io gx irq cout (toutes par défaut ; irq demande le vrai processeur)."""
import sys
import time
from pathlib import Path

ICI = Path(__file__).resolve().parent
sys.path.insert(0, str(ICI))
sys.path.insert(0, str(ICI / "appareils"))

import banc                             # noqa: E402
import outils                           # noqa: E402

SECTIONS = ["bus", "vi", "dsp", "io", "gx", "irq", "cout"]


def ouvre(mode):
    if mode != "prive":
        try:
            return banc.core(name="banc_appareils"), "banc complet (vrai processeur)"
        except SystemExit as erreur:
            if mode == "banc":
                raise
            print("le banc complet ne se construit pas, banc privé à la place :", str(erreur).splitlines()[0])
    import banc_prive
    return banc_prive.core(), "banc privé (processeur au repos)"


def main(arguments):
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    mode = "banc" if "--banc" in arguments else "prive" if "--prive" in arguments else "auto"
    voulues = [a for a in arguments if not a.startswith("--")] or SECTIONS
    lib, nom = ouvre(mode)
    print("GC.XOA, mémoire et appareils :", nom)
    c = outils.Contexte(lib, banc, nom)
    debut = time.perf_counter()
    for section in voulues:
        module = __import__("sec_" + section)
        module.essai(c)
    print("\n%d bons, %d faux (%s, %.1f s)" % (c.bons, c.faux, nom, time.perf_counter() - debut))
    for texte in c.mesures:
        print("mesure : " + texte)
    if c.faux:
        print("ÉCHEC : %d vérification(s) fausse(s) : %s" % (c.faux, " ; ".join(c.fautes)))
        return 1
    print("RÉUSSI")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
