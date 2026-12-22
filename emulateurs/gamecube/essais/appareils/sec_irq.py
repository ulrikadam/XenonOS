"""GC.XOA : de bout en bout avec le vrai processeur : l'interruption de la VI prise au vecteur 0x500.

Le programme règle INTMR et DI0 (ligne 1), permet les interruptions (MSR[EE]) et tourne sur place. Son
gestionnaire (en mode réel, à 0x500) lit INTSR, acquitte DI0 (INT écrit à 0), compte en 0x3200 et revient
(rfi). Chaque trame doit donner une interruption, ni plus ni moins. Le décompteur, chargé loin, a son propre
gestionnaire à 0x900 (il peut être déjà passé sous zéro au départ : compté en 0x3204). Sauté sur le banc privé (pas de processeur)."""
from outils import C_FIELDS, C_IRQ

GESTIONNAIRE = """
    mtspr 272, r3
    mtspr 273, r4
    mfcr r3
    mtspr 274, r3
    lis r3, 0x0C00
    lwz r4, 0x3000(r3)
    andi. r4, r4, 0x100
    beq fin
    li r4, 0x1001
    sth r4, 0x2030(r3)
    lwz r4, 0x3200(0)
    addi r4, r4, 1
    stw r4, 0x3200(0)
fin:
    mfspr r3, 274
    mtcrf 0xFF, r3
    mfspr r4, 273
    mfspr r3, 272
    rfi
"""

DECOMPTEUR = """
    mtspr 272, r3
    lis r3, 0x7FFF
    mtspr 22, r3
    lwz r3, 0x3204(0)
    addi r3, r3, 1
    stw r3, 0x3204(0)
    mfspr r3, 272
    rfi
"""

PROGRAMME = """
    lis r6, 0x7FFF
    mtspr 22, r6
    lis r3, 0xCC00
    li r4, 0x100
    stw r4, 0x3004(r3)
    lis r4, 0x1001
    ori r4, r4, 0x01AE
    stw r4, 0x2030(r3)
    mfmsr r5
    ori r5, r5, 0x8000
    mtmsr r5
boucle:
    b boucle
"""


def essai(c):
    c.titre("De bout en bout : l'interruption de la VI prise par le processeur")
    if "privé" in c.nom:
        print("sauté : le banc privé n'a pas de processeur")
        return
    import ppc
    c.machine()
    gestionnaire = ppc.assemble(GESTIONNAIRE, origin=0x80000500)
    programme = ppc.assemble(PROGRAMME, origin=0x80003100)
    c.banc.load_program(c.lib, ppc.assemble(DECOMPTEUR, origin=0x80000900))
    c.banc.load_program(c.lib, gestionnaire)
    c.banc.load_program(c.lib, programme)
    c.charge(0x3200, bytes(8))
    c.lib.m_go(0x80003100, 0x2032)
    exceptions = c.lib.m_cpu(14)
    for _ in range(20):
        if not c.lib.m_frame():
            break
    trames = c.compte(C_FIELDS) // 2
    compte, decompteur = int.from_bytes(c.lit(0x3200, 4), "big"), int.from_bytes(c.lit(0x3204, 4), "big")
    c.egal((compte, c.lib.m_cpu(14) - exceptions - decompteur), (trames, trames),
           "%d trames : autant d'interruptions de la VI prises et comptées (décompteur : %d)" % (trames, decompteur))
    c.egal((c.lib.m_cpu(15) & 0xFFFF, c.compte(C_IRQ), c.r(0x0C002030) >> 31), (0x500, 0, 0),
           "dernière exception 0x500, DI0 acquittée, ligne basse")
    c.egal(c.lib.m_cpu(0), programme.origin + len(programme.code) - 4, "le processeur est revenu sur sa boucle")
