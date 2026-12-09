/* VIDEO.XOA's screens (V1.19.0), in written French (Latin-1): a film being
 * loaded, one that cannot be read, the question to go on where it was
 * left, and over the film the bands of the interface: its title at the top;
 * at the bottom the time, a bar to see where one is, and the buttons. All
 * drawn on toile.c's image; main.c gives it to the kernel. The distances
 * are those of a 1280 x 720 screen, half as large again in 1080p. */
#include "video.h"
#include <stdio.h>
#include <string.h>

#define BLANC 0xffffffu
#define DOUX 0xd8ddeau
#define TERNE 0x98a2b8u
#define ACCENT 0x7c8cffu
#define FOND_HAUT 0x161a2eu
#define FOND_BAS 0x07080fu
#define PISTE 0xffffffu

static int px(int design) { return toile.height >= 1000u ? design * 3 / 2 : design; }
static const struct police *petit(void) { return &polices[POLICE_PETIT]; }
static const struct police *texte(void) { return &polices[POLICE_TEXTE]; }
static const struct police *titre(void) { return &polices[POLICE_TITRE]; }

void ecran_temps(char *out, size_t place, int64_t ms) {
    if (ms < 0) ms = 0;
    int64_t s = ms / 1000;
    if (s >= 3600) snprintf(out, place, "%d:%02d:%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    else snprintf(out, place, "%d:%02d", (int)(s / 60), (int)(s % 60));
}

static void fond(void) {
    for (u32 y = 0; y < toile.height; ++y) {
        u32 c = toile_melange(FOND_HAUT, FOND_BAS, y * 256u / toile.height);
        u32 *ligne = toile.points + y * toile.width;
        for (u32 x = 0; x < toile.width; ++x) ligne[x] = c;
    }
    toile_oublie_textes();
}

static int centre(const struct police *p, const char *t) { return ((int)toile.width - (int)toile_largeur(p, t)) / 2; }

/* A button and what it does: the button in a small round chip. Returns where the next goes. */
static int touche(int x, int y, const char *bouton, const char *action, u32 couleur) {
    const struct police *p = petit();
    int h = px(26), w = (int)toile_largeur(p, bouton) + px(14);
    if (w < h) w = h;
    toile_arrondi(x, y, w, h, h / 2, couleur, 230);
    toile_texte(p, x + (w - (int)toile_largeur(p, bouton)) / 2, y + (h - (int)p->height) / 2, bouton, 0x10131fu, 255);
    int tx = x + w + px(8);
    return tx + (int)toile_texte(p, tx, y + (h - (int)p->height) / 2, action, DOUX, 255) + px(28);
}

/* The cross, left and right: two arrows in the chip. */
static int touche_croix(int x, int y, const char *action) {
    const struct pictos *petits = &pictos[PICTOS_PETITS];
    int h = px(26), w = (int)petits->size * 2 + px(10), top = y + (h - (int)petits->size) / 2;
    toile_arrondi(x, y, w, h, h / 2, DOUX, 230);
    toile_picto(petits, PICTO_BACK, x + px(4), top, 0x10131fu, 255);
    toile_picto(petits, PICTO_FORWARD, x + px(6) + (int)petits->size, top, 0x10131fu, 255);
    int tx = x + w + px(8);
    return tx + (int)toile_texte(petit(), tx, y + (h - (int)petit()->height) / 2, action, DOUX, 255) + px(28);
}

static int largeur_touche(const char *bouton, const char *action) {
    const struct police *p = petit();
    int h = px(26), w = (int)toile_largeur(p, bouton) + px(14);
    if (w < h) w = h;
    return w + px(8) + (int)toile_largeur(p, action) + px(28);
}

/* A whole screen with a message: loading, or why the film cannot be read. */
void ecran_message(const char *nom, const char *ligne, const char *detail, int avec_touche) {
    fond();
    const struct pictos *grands = &pictos[PICTOS_GRANDS];
    int y = (int)toile.height / 2 - px(150);
    toile_disque((int)toile.width / 2, y + (int)grands->size / 2, (int)grands->size * 3 / 4, 0x262c4au, 255);
    toile_picto(grands, PICTO_VIDEO, ((int)toile.width - (int)grands->size) / 2, y, ACCENT, 255);
    y += (int)grands->size + px(46);
    toile_texte_coupe(titre(), centre(titre(), nom) > px(60) ? centre(titre(), nom) : px(60), y, nom,
                      toile.width - 2u * (u32)px(60), BLANC, 255);
    y += (int)titre()->height + px(22);
    if (ligne && *ligne) toile_texte(texte(), centre(texte(), ligne), y, ligne, DOUX, 255);
    y += (int)texte()->height + px(10);
    if (detail && *detail) toile_texte_coupe(petit(), centre(petit(), detail) > px(60) ? centre(petit(), detail) : px(60), y,
                                             detail, toile.width - 2u * (u32)px(60), TERNE, 255);
    if (avec_touche) {
        int w = largeur_touche("B", "Quitter");
        touche(((int)toile.width - w) / 2 + px(14), (int)toile.height - px(80), "B", "Quitter", DOUX);
    }
}

/* The question to go on: A goes on from `ms`, B starts again. */
void ecran_reprise(const char *nom, int64_t ms, int64_t duree_ms) {
    char ou[24], total[24], phrase[96];
    fond();
    int cw = px(760), ch = px(330), cx = ((int)toile.width - cw) / 2, cy = ((int)toile.height - ch) / 2;
    toile_arrondi(cx, cy, cw, ch, px(24), 0x20253cu, 255);
    toile_arrondi(cx, cy, cw, px(6), px(3), ACCENT, 255);
    int y = cy + px(46);
    const char *question = "Reprendre la lecture ?";
    toile_texte(titre(), centre(titre(), question), y, question, BLANC, 255);
    y += (int)titre()->height + px(20);
    toile_texte_coupe(texte(), centre(texte(), nom) > cx + px(40) ? centre(texte(), nom) : cx + px(40), y, nom,
                      (u32)(cw - px(80)), DOUX, 255);
    y += (int)texte()->height + px(14);
    ecran_temps(ou, sizeof(ou), ms);
    if (duree_ms > 0) {
        ecran_temps(total, sizeof(total), duree_ms);
        snprintf(phrase, sizeof(phrase), "Vous vous \xe9tiez arr\xeat\xe9 \xe0 %s sur %s.", ou, total);
    } else {
        snprintf(phrase, sizeof(phrase), "Vous vous \xe9tiez arr\xeat\xe9 \xe0 %s.", ou);
    }
    toile_texte(texte(), centre(texte(), phrase), y, phrase, TERNE, 255);
    if (duree_ms > 0) {                         /* Where that is, on a bar. */
        int bx = cx + px(80), bw = cw - px(160), by = y + (int)texte()->height + px(24);
        toile_arrondi(bx, by, bw, px(6), px(3), PISTE, 50);
        int fait = (int)((int64_t)bw * ms / duree_ms);
        toile_arrondi(bx, by, fait > px(6) ? fait : px(6), px(6), px(3), ACCENT, 255);
    }
    int total_w = largeur_touche("A", "Reprendre") + largeur_touche("B", "Depuis le d\xe9" "but") - px(28);
    int x = ((int)toile.width - total_w) / 2;
    x = touche(x, cy + ch - px(64), "A", "Reprendre", ACCENT);
    touche(x, cy + ch - px(64), "B", "Depuis le d\xe9" "but", DOUX);
}

/* The rows the interface draws on (main.c gives them to the kernel). */
int ecran_haut_bande(void) { return px(120); }
int ecran_bas_bande(void) { return px(170); }

/* The interface over the film. */
void ecran_interface(const struct etat_ecran *e) {
    char maintenant[24], total[24], ligne[160];
    int w = (int)toile.width, h = (int)toile.height, marge = px(56);
    toile_degrade(0, 0, w, ecran_haut_bande(), 0x000000u, 200, 0);
    toile_degrade(0, h - ecran_bas_bande(), w, ecran_bas_bande(), 0x000000u, 0, 225);
    /* The top: the title, and what the film is. */
    const struct pictos *petits = &pictos[PICTOS_PETITS];
    toile_picto(petits, PICTO_VIDEO, marge, px(36), ACCENT, 255);
    int infos_w = (int)toile_largeur(petit(), e->format);
    toile_texte_coupe(texte(), marge + (int)petits->size + px(14), px(32), e->titre,
                      (u32)(w - 2 * marge - (int)petits->size - px(14) - infos_w - px(30)), BLANC, 255);
    toile_texte(petit(), w - marge - infos_w, px(38), e->format, TERNE, 255);
    /* The bar: where one is, and, while going elsewhere, where one goes. */
    int64_t ici = e->cible_ms >= 0 ? e->cible_ms : e->position_ms;
    int bx = marge, bw = w - 2 * marge, by = h - px(104), bh = px(6);
    toile_arrondi(bx, by, bw, bh, bh / 2, PISTE, 60);
    if (e->duree_ms > 0) {
        int64_t borne = ici < 0 ? 0 : ici > e->duree_ms ? e->duree_ms : ici;
        int fait = (int)((int64_t)bw * borne / e->duree_ms);
        toile_arrondi(bx, by, fait > bh ? fait : bh, bh, bh / 2, ACCENT, 255);
        toile_disque(bx + fait, by + bh / 2, px(e->cible_ms >= 0 ? 11 : 8), BLANC, 255);
    }
    ecran_temps(maintenant, sizeof(maintenant), ici);
    toile_texte(petit(), bx, by + px(18), maintenant, e->cible_ms >= 0 ? ACCENT : DOUX, 255);
    if (e->duree_ms > 0) {
        ecran_temps(total, sizeof(total), e->duree_ms);
        toile_texte(petit(), bx + bw - (int)toile_largeur(petit(), total), by + px(18), total, TERNE, 255);
    }
    /* The state, then the buttons. */
    int ty = h - px(58);
    toile_picto(petits, e->pause ? PICTO_PLAY : PICTO_PAUSE, marge, ty + px(1), BLANC, 255);
    int x = marge + (int)petits->size + px(20);
    if (e->fin) {
        x = touche(x, ty, "A", "Revoir", ACCENT);
        touche(x, ty, "B", "Quitter", DOUX);
    } else {
        x = touche(x, ty, "A", e->pause ? "Lecture" : "Pause", ACCENT);
        x = touche_croix(x, ty, "10 s");
        x = touche(x, ty, "LB RB", "1 min", DOUX);
        x = touche(x, ty, "Y", "Infos", DOUX);
        touche(x, ty, "B", "Quitter", DOUX);
        /* V1.23.0: the volume, on the right: ten notches, those set lit. */
        char vol[24];
        snprintf(vol, sizeof(vol), "Volume %d", e->volume);
        int cw = px(10), gap = px(4), dw = SON_CRANS * (cw + gap), vx = w - marge - dw;
        toile_texte(petit(), vx - (int)toile_largeur(petit(), vol) - px(14), ty, vol, DOUX, 255);
        for (int i = 0; i < SON_CRANS; ++i) {
            int hh = px(6) + i * px(2);
            toile_arrondi(vx + i * (cw + gap), ty + px(24) - hh, cw, hh, px(2), i < e->volume ? ACCENT : PISTE,
                          i < e->volume ? 255 : 90);
        }
    }
    if (e->pause && !e->fin) {                  /* In the middle: paused. */
        const struct pictos *grands = &pictos[PICTOS_GRANDS];
        int r = (int)grands->size * 3 / 4;
        toile_disque(w / 2, h / 2, r, 0x000000u, 150);
        toile_picto(grands, PICTO_PAUSE, (w - (int)grands->size) / 2, (h - (int)grands->size) / 2, BLANC, 235);
    }
    if (e->fin) {
        const char *fini = "Lecture termin\xe9" "e";
        toile_arrondi(centre(texte(), fini) - px(24), h / 2 - px(30), (int)toile_largeur(texte(), fini) + px(48), px(60),
                      px(30), 0x000000u, 170);
        toile_texte(texte(), centre(texte(), fini), h / 2 - (int)texte()->height / 2, fini, BLANC, 255);
    }
    if (e->infos) {                             /* Y: what the player knows of the film. */
        int cw = px(430), lh = (int)petit()->height + px(8), cx = w - marge - cw, cy = ecran_haut_bande();
        toile_arrondi(cx, cy, cw, lh * 7 + px(28), px(16), 0x10131fu, 215);
        int y = cy + px(14);
        for (int i = 0; i < 7; ++i, y += lh) {
            switch (i) {
            case 0: snprintf(ligne, sizeof(ligne), "Image : %s, %d x %d", e->image, e->largeur, e->hauteur); break;
            case 1: snprintf(ligne, sizeof(ligne), "Images par seconde : %d,%02d", e->ips_x100 / 100, e->ips_x100 % 100); break;
            case 2: snprintf(ligne, sizeof(ligne), "Son : %s", e->son[0] ? e->son : "aucun"); break;
            case 3: snprintf(ligne, sizeof(ligne), "Fichier : %s", e->conteneur); break;
            case 4: snprintf(ligne, sizeof(ligne), "Images montr\xe9" "es : %u, laiss\xe9" "es : %u", e->montrees, e->sautees); break;
            case 5: snprintf(ligne, sizeof(ligne), "M\xe9moire : %u Mo sur %u", e->memoire_mo, e->memoire_total_mo); break;
            default:                            /* V1.20.0: X switches it. */
                snprintf(ligne, sizeof(ligne), "Calcul vectoriel : %s",
                         e->vectoriel == 1 ? "AltiVec (X : couper)" : e->vectoriel == 2 ? "absent ici (X : couper)"
                                           : "coup\xe9 (X : remettre)");
                break;
            }
            toile_texte_coupe(petit(), cx + px(18), y, ligne, (u32)(cw - px(36)), i == 4 && e->sautees ? 0xffc46bu : DOUX, 255);
        }
    }
}
