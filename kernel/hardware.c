#include "hardware.h"
#include "smc.h"
#include "usb.h"

/* See include/hardware.h. The places and the meaning of the numbers come
 * from libxenon (drivers/xb360/xb360.c, drivers/xenon_smc/xenon_smc.h,
 * drivers/diskio/ata.c, drivers/usb/usbmain.c); see THIRD_PARTY.md.
 *
 * Each device has a block of description registers ("PCI configuration").
 * Only the blocks that libxenon itself touches are read here (bridge,
 * graphics chip, the two SATA ports, the four USB functions): the network,
 * sound, flash and controller devices have blocks too, but their places
 * are not in the reference code and are not guessed. Only the first three
 * words are read; nothing is written.
 */
static const struct { u32 place; const char *name; } known[] = {
    {0xd0000000u, "PONT PCI"}, {0xd0010000u, "PUCE GRAPHIQUE"},
    {0xd0108000u, "LECTEUR DE DISQUE (SATA)"}, {0xd0110000u, "DISQUE DUR (SATA)"},
    {0xd0120000u, "USB 0, VITESSE NORMALE"}, {0xd0121000u, "USB 0, HAUTE VITESSE"},
    {0xd0128000u, "USB 1, VITESSE NORMALE"}, {0xd0129000u, "USB 1, HAUTE VITESSE"}
};
_Static_assert(sizeof(known) / sizeof(known[0]) <= XO_HARDWARE_PCI, "the report holds every known device");

void xo_hardware_read(struct xo_hardware *h, u32 pvr) {
    if (!h) return;
    h->pvr = pvr;
    h->count = 0;
    for (u32 i = 0; i < sizeof(known) / sizeof(known[0]); ++i) {
        u32 id = xo_mmio_read32le(known[i].place);
        if (id == 0xffffffffu || !id) continue;             /* Nothing answers there. */
        h->pci[h->count].place = known[i].place;
        h->pci[h->count].id = id;
        h->pci[h->count].kind = xo_mmio_read32le(known[i].place + 8u);
        h->count++;
    }
    h->bridge = xo_mmio_read32le(0xd0000008u) & 0xffu;
    h->gpu = (xo_mmio_read32le(0xd0010000u) >> 16) & 0xffffu;
    h->cable_read = !xo_smc_cable(&h->cable);
}

const char *xo_hardware_device(u32 place) {
    for (u32 i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
        if (known[i].place == place) return known[i].name;
    return "APPAREIL INCONNU";
}

/* The version number tells the generation of the processor. */
const char *xo_hardware_cpu(u32 pvr) {
    if ((pvr >> 16) != 0x0071u) return "INCONNU";
    if (pvr <= 0x00710300u) return "XENON (90 NM)";
    if (pvr <= 0x00710500u) return "LOKI (65 NM)";
    if (pvr <= 0x00710800u) return "VEJLE (45 NM, AVEC LA PUCE GRAPHIQUE)";
    if (pvr <= 0x00710a00u) return "OBAN (32 NM)";
    return "INCONNU";
}

/* The motherboard, as far as the two numbers tell: the last step (which
 * video encoder is fitted) needs a question the kernel does not ask. */
const char *xo_hardware_board(u32 pvr, u32 bridge) {
    if ((pvr >> 16) != 0x0071u) return "INCONNUE";
    if (pvr <= 0x00710300u) return "XENON OU ZEPHYR";
    if (pvr <= 0x00710500u) return bridge >= 0x60u ? "JASPER" : "FALCON";
    if (pvr <= 0x00710800u) return "TRINITY OU CORONA (SLIM)";
    if (pvr <= 0x00710a00u) return "WINCHESTER (MODELE E)";
    return "INCONNUE";
}

const char *xo_hardware_cable(u32 cable) {
    static const char *const names[8] = {
        "COMPOSANTES (TV)", "PERITEL RVB", "S-VIDEO", "COMPOSANTES (HD)", "AUDIO SEUL", "COMPOSITE", "VGA",
        "AUCUN CABLE ANALOGIQUE"
    };
    return names[(cable >> 2) & 7u];
}

u32 xo_hardware_hdmi(u32 cable) { return !((cable >> 6) & 1u); }

static u32 pattern(u32 index) { return index * 0x9e3779b1u + 0x5a5a5a5au; }

u32 xo_ramtest(volatile u32 *memory, u32 words, u32 *first) {
    u32 bad = 0;
    if (!memory) return 0;
    for (u32 turned = 0; turned < 2u; ++turned) {
        u32 flip = turned ? 0xffffffffu : 0u;
        for (u32 i = 0; i < words; ++i) memory[i] = pattern(i) ^ flip;
        for (u32 i = 0; i < words; ++i) {
            if (memory[i] == (pattern(i) ^ flip)) continue;
            if (!bad && first) *first = i;
            bad++;
        }
    }
    return bad;
}
