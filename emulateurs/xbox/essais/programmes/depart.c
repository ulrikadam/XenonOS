/* XBOX.XOA (GPL-2.0): the trial programs' start: main() run, "XBOX FIN n" said, then back to the dashboard.
 *
 * Every trial program built by essais/xbe.py (program()) is linked with this file and thunks.c: the XBE's entry is
 * _start (no argument), which calls the program's int main(void), says by DbgPrint what it returned ("XBOX FIN n"
 * and a new line), then calls HalReturnToFirmware(2) (XBOX_HAL_QUICK_REBOOT: back to the dashboard), which ends the
 * machine. Also the four functions the compiler may call by itself (a structure copied, a large array emptied). */
#include "xboxkrnl.h"

int main(void);

__attribute__((section(".text.start"))) void _start(void) {
    int result = main();
    DbgPrint("XBOX FIN %d\n", result);
    HalReturnToFirmware(XBOX_HAL_QUICK_REBOOT);
    for (;;) {}
}

void *memcpy(void *to, const void *from, __SIZE_TYPE__ bytes) {
    volatile u8 *t = to;
    const u8 *f = from;
    while (bytes--) *t++ = *f++;
    return to;
}

void *memset(void *to, int value, __SIZE_TYPE__ bytes) {
    volatile u8 *t = to;
    while (bytes--) *t++ = (u8)value;
    return to;
}

void *memmove(void *to, const void *from, __SIZE_TYPE__ bytes) {
    volatile u8 *t = to;
    const u8 *f = from;
    if (t < f) {
        while (bytes--) *t++ = *f++;
    } else {
        t += bytes;
        f += bytes;
        while (bytes--) *--t = *--f;
    }
    return to;
}

int memcmp(const void *a, const void *b, __SIZE_TYPE__ bytes) {
    const u8 *x = a, *y = b;
    for (; bytes; --bytes, ++x, ++y)
        if (*x != *y) return *x < *y ? -1 : 1;
    return 0;
}
