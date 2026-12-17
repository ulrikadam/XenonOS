/* XNES 1.3: which names say a European game (50 pictures a second). Made-up names, never a user's games. */
#include <assert.h>
#include <stdio.h>
#include "region.h"

int main(void) {
    static const char *const european[] = {"Jeu (E) [!].zip", "Jeu (Europe).nes", "Jeu (F).nes", "Jeu (G) [b1].nes",
                                           "Jeu (Germany) (Rev A).zip", "Jeu (S).nes", "Jeu (I).nes", "Jeu (A).nes",
                                           "Jeu (Sw).nes", "Jeu (PAL).nes", "Jeu (Europe) (En,Fr,De).zip",
                                           "Jeu (France, Spain).nes", "jeu (e).nes", 0};
    static const char *const not_european[] = {"Jeu (U) [!].zip", "Jeu (USA).nes", "Jeu (J).nes", "Jeu (UE).nes",
                                               "Jeu (USA, Europe).zip", "Jeu (JUE).nes", "Jeu (World).nes", "Jeu.nes",
                                               "Jeu (Rev A).nes", "Jeu (Beta).nes", "Jeu (Hack).nes", "Jeu (Unl).nes",
                                               "Jeu (1990).nes", "Jeu (E", "Jeu (Europe) (USA).nes", "", "(", "()",
                                               "Jeu (Fr).nes", "Jeu [E].nes", 0};
    for (int i = 0; european[i]; ++i) {
        if (!xnes_european(european[i])) printf("pas vu europeen : %s\n", european[i]);
        assert(xnes_european(european[i]));
    }
    for (int i = 0; not_european[i]; ++i) {
        if (xnes_european(not_european[i])) printf("vu europeen a tort : %s\n", not_european[i]);
        assert(!xnes_european(not_european[i]));
    }
    assert(!xnes_european(0));
    printf("region : %d noms europeens, %d autres, justes\n", 13, 20);
    return 0;
}
