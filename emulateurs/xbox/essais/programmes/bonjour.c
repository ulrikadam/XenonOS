/* XBOX.XOA (GPL-2.0): bonjour, the first trial program: a picture of eight colour bars in a white frame, for 2 s.
 *
 * It says "BONJOUR DE LA XBOX" by DbgPrint, takes 640 x 480 points of contiguous memory (32 bits a point, the
 * format XBOX_FMT_LIN_X8R8G8B8), gives it to the screen (AvSetDisplayMode), draws eight vertical bars (white,
 * yellow, cyan, green, magenta, red, blue, black, 80 points each) and a white frame 8 points thick, waits 2 s
 * (KeDelayExecutionThread), then returns 0 (depart.c says "XBOX FIN 0" and goes back to the dashboard).
 * essais/essai_programme.py checks the text, the end, the screen's mode and the bars' colours. */
#include "xboxkrnl.h"

#define WIDE 640u
#define HIGH 480u
#define FRAME 8u

static const u32 bars[8] = {0x00FFFFFFu, 0x00FFFF00u, 0x0000FFFFu, 0x0000FF00u,
                            0x00FF00FFu, 0x00FF0000u, 0x000000FFu, 0x00000000u};

int main(void) {
    u32 picture;
    volatile u32 *point;
    s64 interval = -20000000LL;         /* 2 s, relative (negative), in 100 ns */
    DbgPrint("BONJOUR DE LA XBOX\n");
    picture = MmAllocateContiguousMemoryEx(WIDE * HIGH * 4u, 0, 0x03FFAFFFu, 0, XBOX_PAGE_READWRITE | XBOX_PAGE_WRITECOMBINE);
    if (!picture) {
        DbgPrint("BONJOUR : PAS DE MEMOIRE POUR L'IMAGE\n");
        return 1;
    }
    AvSetDisplayMode(XBOX_NV2A, 0, 0, XBOX_FMT_LIN_X8R8G8B8, WIDE * 4u, MmGetPhysicalAddress(picture));
    point = (volatile u32 *)picture;
    for (u32 y = 0; y < HIGH; ++y)
        for (u32 x = 0; x < WIDE; ++x) {
            u32 edge = x < FRAME || x >= WIDE - FRAME || y < FRAME || y >= HIGH - FRAME;
            point[y * WIDE + x] = edge ? 0x00FFFFFFu : bars[x / (WIDE / 8u)];
        }
    KeDelayExecutionThread(0, 0, &interval);
    return 0;
}
