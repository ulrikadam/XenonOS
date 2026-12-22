/* XBOX.XOA (GPL-2.0): trial program noyau_fin: the machine ends with the last of the game's threads.
 *
 * The main thread starts a thread that waits 10 ms then returns 0x55, says "FIN DU FIL PRINCIPAL" and ends itself
 * (PsTerminateSystemThread(0x77)): it never comes back to depart.c, so no "XBOX FIN". When the other thread ends,
 * none is left: essai_noyau.py checks that the machine ended with XBOX_END_THREADS and the code 0x55. */
#include "xboxkrnl.h"

static u32 XBOX_STDCALL last(u32 unused) {
    s64 ten_ms = -100000;
    (void)unused;
    KeDelayExecutionThread(0, 0, (u32)&ten_ms);
    DbgPrint("FIN DU DERNIER FIL\n");
    return 0x55u;
}

int main(void) {
    u32 h;
    PsCreateSystemThreadEx((u32)&h, 0, 0, 0, 0, (u32)last, 0, 0, 0, 0);
    NtClose(h);
    DbgPrint("FIN DU FIL PRINCIPAL\n");
    PsTerminateSystemThread(0x77u);
    DbgPrint("FAUX le fil principal continue\n");
    return 1;
}
