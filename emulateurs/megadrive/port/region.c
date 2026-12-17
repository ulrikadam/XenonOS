#include <stdint.h>
#include "port.h"
typedef uint32_t u32;

/* MD.XOA (as SMS.XOA, from XNES 1.3, the same rules): whether a game's file name says it is European. Its
 * cartridge's header says which consoles it runs on; when it allows a European one (or says nothing), a European
 * name runs it as there, at 50 pictures a second (system.cpp, XenonOS:). Only the groups in parentheses made of
 * region words count: "(E)", "(Europe)", "(F)", "(Germany)", "(PAL)"; "(Rev A)" or "(En,Fr,De)" (languages) do
 * not. A name that also says USA, Japan or the world stays at 60. */
static char upper(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }

static u32 same(const char *word, u32 length, const char *name) {
    u32 k = 0;
    for (; k < length && name[k]; ++k)
        if (upper(word[k]) != name[k]) return 0;
    return k == length && !name[k];
}

/* 1: European, 2: USA, Japan, the world, 0: not a region's word. */
static u32 kind(const char *word, u32 length) {
    static const char *const pal[] = {"EUROPE", "FRANCE", "GERMANY", "SPAIN", "ITALY", "SWEDEN", "NETHERLANDS",
                                      "AUSTRALIA", "UK", "SCANDINAVIA", "PAL", "SW", 0};
    static const char *const ntsc[] = {"USA", "JAPAN", "WORLD", "NTSC", "KOREA", "BRAZIL", "CANADA", "ASIA", 0};
    for (u32 i = 0; pal[i]; ++i)
        if (same(word, length, pal[i])) return 1;
    for (u32 i = 0; ntsc[i]; ++i)
        if (same(word, length, ntsc[i])) return 2;
    if (!length || length > 4) return 0;
    /* GoodNES's letters: E, F, G, S, I, A European; U, J, K, B not ("(UE)": USA and Europe). */
    u32 seen = 0;
    for (u32 k = 0; k < length; ++k) {
        char c = upper(word[k]);
        if (c == 'E' || c == 'F' || c == 'G' || c == 'S' || c == 'I' || c == 'A') seen |= 1;
        else if (c == 'U' || c == 'J' || c == 'K' || c == 'B') seen |= 2;
        else return 0;
    }
    return seen & 2 ? 2 : seen;
}

uint32_t md_european(const char *name) {
    u32 pal = 0, ntsc = 0;
    for (u32 at = 0; name && name[at]; ++at) {
        if (name[at] != '(') continue;
        u32 end = at + 1, group_pal = 0, group_ntsc = 0, good = 1;
        while (name[end] && name[end] != ')') ++end;
        if (!name[end]) break;
        for (u32 k = at + 1; k < end && good;) {           /* Its words, apart by commas and spaces. */
            while (k < end && (name[k] == ',' || name[k] == ' ')) ++k;
            u32 from = k;
            while (k < end && name[k] != ',' && name[k] != ' ') ++k;
            if (k == from) continue;
            u32 what = kind(name + from, k - from);
            if (!what) good = 0;
            else if (what == 1) group_pal = 1;
            else group_ntsc = 1;
        }
        if (good) {
            pal |= group_pal;
            ntsc |= group_ntsc;
        }
        at = end;
    }
    return pal && !ntsc;
}
