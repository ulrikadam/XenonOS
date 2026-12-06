#include "french.h"

/* M125 (V1.0.0, "oui ok pour M125"): the text screen's words as French is
 * written, for the drawing only (kernel/shell.c). The text screen keeps its
 * capitals without accents: it is what the PC reads and what the tests and
 * the remote trials look for. A word of the table takes its written form
 * (accents, an acronym kept, a name's capitals); any other is put in small
 * letters. Words with a digit, a dot, a slash or an underscore are names,
 * numbers or paths: kept as they are. Sorted for the binary search; the
 * tests check the order and that each form is its word with accents. */
struct form {
    const char *word, *shown;
};
static const struct form forms[] = {
    {"AAC", "AAC"},
    {"ABANDONNE", "abandonn\351"},
    {"ABANDONNEE", "abandonn\351e"},
    {"ABIMES", "ab\356m\351s"},
    {"ACCELERE", "acc\351l\351r\351"},
    {"ACCEPTE", "accept\351"},
    {"ACCEPTEE", "accept\351e"},
    {"ACCES", "acc\350s"},
    {"ACQUITTEE", "acquitt\351e"},
    {"ACQUITTEES", "acquitt\351es"},
    {"ACTIVEE", "activ\351e"},
    {"AFFICHE", "affich\351"},
    {"AFFICHEE", "affich\351e"},
    {"AIF", "AIF"},
    {"AIFF", "AIFF"},
    {"AILERON", "Aileron"},
    {"ALAC", "ALAC"},
    {"ALIGNEES", "align\351es"},
    {"ALLEMAGNE", "Allemagne"},
    {"ALLUME", "allum\351"},
    {"ALLUMEE", "allum\351e"},
    {"AMR", "AMR"},
    {"ANA", "ANA"},
    {"ANNULE", "annul\351"},
    {"ANNULEE", "annul\351e"},
    {"APE", "APE"},
    {"APRES", "apr\350s"},
    {"ARP", "ARP"},
    {"ARRET", "arr\352t"},
    {"ARRETE", "arr\352t\351"},
    {"ARRETEE", "arr\352t\351e"},
    {"ARRETER", "arr\352ter"},
    {"ARRETES", "arr\352t\351s"},
    {"ARRETS", "arr\352ts"},
    {"ARW", "ARW"},
    {"ASF", "ASF"},
    {"AUSSITOT", "aussit\364t"},
    {"AUTORISE", "autoris\351"},
    {"AVI", "AVI"},
    {"AVIF", "AVIF"},
    {"AZERTY", "AZERTY"},
    {"BACK", "BACK"},
    {"BELGIQUE", "Belgique"},
    {"BLOQUE", "bloqu\351"},
    {"BMP", "BMP"},
    {"BRANCHE", "branch\351"},
    {"BRANCHEE", "branch\351e"},
    {"CA", "\347a"},
    {"CACHEE", "cach\351e"},
    {"CALCULEE", "calcul\351e"},
    {"CANADA", "Canada"},
    {"CAPACITES", "capacit\351s"},
    {"CARACTERE", "caract\350re"},
    {"CARACTERES", "caract\350res"},
    {"CD", "CD"},
    {"CDDB", "CDDB"},
    {"CHANGE", "chang\351"},
    {"CHANGEES", "chang\351es"},
    {"CHANGES", "chang\351s"},
    {"CHARGEES", "charg\351es"},
    {"CLE", "cl\351"},
    {"CLES", "cl\351s"},
    {"CLOTURE", "cl\364ture"},
    {"COMETE", "Com\350te"},
    {"CONFIRME", "confirm\351"},
    {"CONFIRMEE", "confirm\351e"},
    {"CONNAIT", "conna\356t"},
    {"CONNECTE", "connect\351"},
    {"CONNECTEE", "connect\351e"},
    {"CONNECTES", "connect\351s"},
    {"CONTROLE", "contr\364le"},
    {"CONTROLEUR", "contr\364leur"},
    {"CORONA", "Corona"},
    {"COTE", "c\364t\351"},
    {"COUPE", "coup\351"},
    {"COUPEE", "coup\351e"},
    {"COUPEES", "coup\351es"},
    {"CPU", "CPU"},
    {"CREATION", "cr\351ation"},
    {"CREE", "cr\351\351"},
    {"CREEE", "cr\351\351e"},
    {"CREER", "cr\351er"},
    {"CREES", "cr\351\351s"},
    {"CSV", "CSV"},
    {"CTL", "CTL"},
    {"CTR", "CTR"},
    {"CTRL", "CTRL"},
    {"DAR", "DAR"},
    {"DBM", "dBm"},
    {"DDC", "DDC"},
    {"DEBRANCHE", "d\351branch\351"},
    {"DEBUT", "d\351but"},
    {"DECODAGE", "d\351codage"},
    {"DECODEE", "d\351cod\351e"},
    {"DECODEUR", "d\351codeur"},
    {"DECONNECTE", "d\351connect\351"},
    {"DECONNEXION", "d\351connexion"},
    {"DECREMENTEUR", "d\351cr\351menteur"},
    {"DEFAUT", "d\351faut"},
    {"DEJA", "d\351j\340"},
    {"DEMANDEE", "demand\351e"},
    {"DEMARRAGE", "d\351marrage"},
    {"DEMARRE", "d\351marr\351"},
    {"DEPART", "d\351part"},
    {"DEPLACE", "d\351plac\351"},
    {"DEPLACEMENT", "d\351placement"},
    {"DEPLACER", "d\351placer"},
    {"DERNIERE", "derni\350re"},
    {"DESACTIVE", "d\351sactiv\351"},
    {"DETAIL", "d\351tail"},
    {"DETAILS", "d\351tails"},
    {"DETECTE", "d\351tect\351"},
    {"DETECTEE", "d\351tect\351e"},
    {"DEUXIEME", "deuxi\350me"},
    {"DHCP", "DHCP"},
    {"DIFFERENTE", "diff\351rente"},
    {"DIVX", "DIVX"},
    {"DIXIEMES", "dixi\350mes"},
    {"DNG", "DNG"},
    {"DNS", "DNS"},
    {"DOC", "DOC"},
    {"DOCX", "DOCX"},
    {"DONNE", "donn\351"},
    {"DONNEE", "donn\351e"},
    {"DONNEES", "donn\351es"},
    {"DSISR", "DSISR"},
    {"DTS", "DTS"},
    {"DUREE", "dur\351e"},
    {"DVD", "DVD"},
    {"EAPOL", "EAPOL"},
    {"ECART", "\351cart"},
    {"ECHEC", "\351chec"},
    {"ECHOUE", "\351chou\351"},
    {"ECHOUEE", "\351chou\351e"},
    {"ECHOUES", "\351chou\351s"},
    {"ECOUTE", "\351coute"},
    {"ECOUTER", "\351couter"},
    {"ECRAN", "\351cran"},
    {"ECRANS", "\351crans"},
    {"ECRIRE", "\351crire"},
    {"ECRIT", "\351crit"},
    {"ECRITE", "\351crite"},
    {"ECRITS", "\351crits"},
    {"ECRITURE", "\351criture"},
    {"ECRITURES", "\351critures"},
    {"EFFACE", "effac\351"},
    {"EFFACEE", "effac\351e"},
    {"EFFACES", "effac\351s"},
    {"EHCI", "EHCI"},
    {"EJECTE", "\351ject\351"},
    {"ELEMENT", "\351l\351ment"},
    {"ELEMENTS", "\351l\351ments"},
    {"ELEVEE", "\351lev\351e"},
    {"ENREGISTRE", "enregistr\351"},
    {"ENTREE", "entr\351e"},
    {"ENTREES", "entr\351es"},
    {"ENVOYE", "envoy\351"},
    {"ENVOYEE", "envoy\351e"},
    {"ENVOYEES", "envoy\351es"},
    {"ENVOYES", "envoy\351s"},
    {"EPUB", "EPUB"},
    {"ESPAGNE", "Espagne"},
    {"ESSAYE", "essay\351"},
    {"ESSAYEE", "essay\351e"},
    {"ETAIT", "\351tait"},
    {"ETAPE", "\351tape"},
    {"ETAPES", "\351tapes"},
    {"ETAT", "\351tat"},
    {"ETATS", "\351tats"},
    {"ETE", "\351t\351"},
    {"ETEINDRE", "\351teindre"},
    {"ETEINS", "\351teins"},
    {"ETEINT", "\351teint"},
    {"ETEINTE", "\351teinte"},
    {"ETRE", "\352tre"},
    {"EVENEMENTS", "\351v\351nements"},
    {"EXECUTER", "ex\351cuter"},
    {"FACON", "fa\347on"},
    {"FALCON", "Falcon"},
    {"FAT", "FAT"},
    {"FATX", "FATX"},
    {"FENETRE", "fen\352tre"},
    {"FERMEE", "ferm\351e"},
    {"FERMEES", "ferm\351es"},
    {"FIGE", "fig\351"},
    {"FIGEES", "fig\351es"},
    {"FLAC", "FLAC"},
    {"FLV", "FLV"},
    {"FORMATEE", "format\351e"},
    {"FRANCE", "France"},
    {"FREEMYXE", "FreeMyXe"},
    {"GARDEE", "gard\351e"},
    {"GARDES", "gard\351s"},
    {"GENERAL", "g\351n\351ral"},
    {"GENERALE", "g\351n\351rale"},
    {"GERE", "g\351r\351"},
    {"GEREE", "g\351r\351e"},
    {"GHZ", "GHz"},
    {"GIF", "GIF"},
    {"GITHUB", "GitHub"},
    {"GNUDB", "gnudb"},
    {"GO", "Go"},
    {"GPL", "GPL"},
    {"GPU", "GPU"},
    {"GUIDE", "Guide"},
    {"HCCA", "HCCA"},
    {"HD", "HD"},
    {"HDMI", "HDMI"},
    {"HID", "HID"},
    {"HRMOR", "HRMOR"},
    {"HTM", "HTM"},
    {"HTML", "HTML"},
    {"HTTP", "HTTP"},
    {"HZ", "Hz"},
    {"ICO", "ICO"},
    {"IDAT", "IDAT"},
    {"IDENTIFIE", "identifi\351"},
    {"IDENTIFIES", "identifi\351s"},
    {"IDENTITE", "identit\351"},
    {"IEND", "IEND"},
    {"IGNORE", "ignor\351"},
    {"IHDR", "IHDR"},
    {"INCOHERENT", "incoh\351rent"},
    {"INCOHERENTE", "incoh\351rente"},
    {"INI", "INI"},
    {"INSERE", "ins\351r\351"},
    {"INSTALLEE", "install\351e"},
    {"INTEGRE", "int\351gr\351"},
    {"INTERNET", "Internet"},
    {"IP", "IP"},
    {"ISO", "ISO"},
    {"ITALIE", "Italie"},
    {"JASPER", "Jasper"},
    {"JFIF", "JFIF"},
    {"JPE", "JPE"},
    {"JPEG", "JPEG"},
    {"JPG", "JPG"},
    {"JSON", "JSON"},
    {"KO", "Ko"},
    {"LAISSE", "laiss\351"},
    {"LAISSEE", "laiss\351e"},
    {"LANCE", "lanc\351"},
    {"LANCEE", "lanc\351e"},
    {"LB", "LB"},
    {"LED", "LED"},
    {"LEVE", "lev\351"},
    {"LIBERE", "lib\351r\351"},
    {"LIBXENON", "libxenon"},
    {"LINUX", "Linux"},
    {"LOKI", "Loki"},
    {"LPCR", "LPCR"},
    {"LT", "LT"},
    {"LUMIERES", "lumi\350res"},
    {"MAC", "MAC"},
    {"MATERIEL", "mat\351riel"},
    {"MATERIELLE", "mat\351rielle"},
    {"MEME", "m\352me"},
    {"MEMOIRE", "m\351moire"},
    {"METHODE", "m\351thode"},
    {"MHZ", "MHz"},
    {"MICROSOFT", "Microsoft"},
    {"MIDI", "MIDI"},
    {"MILLIEMES", "milli\350mes"},
    {"MKA", "MKA"},
    {"MKV", "MKV"},
    {"MO", "Mo"},
    {"MODELE", "mod\350le"},
    {"MONTREE", "montr\351e"},
    {"MPC", "MPC"},
    {"MPEG", "MPEG"},
    {"MPG", "MPG"},
    {"MS", "ms"},
    {"MSR", "MSR"},
    {"MTS", "MTS"},
    {"MULTIMEDIA", "multim\351dia"},
    {"NAND", "NAND"},
    {"NAT", "NAT"},
    {"NECESSAIRE", "n\351cessaire"},
    {"NEF", "NEF"},
    {"NFO", "NFO"},
    {"NTSC", "NTSC"},
    {"NUMERO", "num\351ro"},
    {"OBAN", "Oban"},
    {"ODT", "ODT"},
    {"OGA", "OGA"},
    {"OGG", "OGG"},
    {"OGV", "OGV"},
    {"OHCI", "OHCI"},
    {"OK", "OK"},
    {"OPERATION", "op\351ration"},
    {"ORF", "ORF"},
    {"PAL", "PAL"},
    {"PARIS", "Paris"},
    {"PC", "PC"},
    {"PCI", "PCI"},
    {"PCM", "PCM"},
    {"PCX", "PCX"},
    {"PDF", "PDF"},
    {"PERIODE", "p\351riode"},
    {"PERIPHERIQUE", "p\351riph\351rique"},
    {"PERITEL", "p\351ritel"},
    {"PGM", "PGM"},
    {"PIR", "PIR"},
    {"PLTE", "PLTE"},
    {"PMK", "PMK"},
    {"PNG", "PNG"},
    {"PPM", "PPM"},
    {"PRECEDENT", "pr\351c\351dent"},
    {"PRECEDENTE", "pr\351c\351dente"},
    {"PREFERENCES", "pr\351f\351rences"},
    {"PREMIERE", "premi\350re"},
    {"PREPARATION", "pr\351paration"},
    {"PREPARE", "pr\351par\351"},
    {"PREPAREE", "pr\351par\351e"},
    {"PREPAREES", "pr\351par\351es"},
    {"PREPARER", "pr\351parer"},
    {"PRES", "pr\350s"},
    {"PRET", "pr\352t"},
    {"PRETE", "pr\352te"},
    {"PREVENU", "pr\351venu"},
    {"PREVU", "pr\351vu"},
    {"PREVUE", "pr\351vue"},
    {"PRIVE", "priv\351"},
    {"PROBLEME", "probl\350me"},
    {"PROBLEMES", "probl\350mes"},
    {"PROCEDURE", "proc\351dure"},
    {"PROTEGE", "prot\351g\351"},
    {"PSD", "PSD"},
    {"QUALITE", "qualit\351"},
    {"QWERTY", "QWERTY"},
    {"QWERTZ", "QWERTZ"},
    {"RAM", "RAM"},
    {"RAR", "RAR"},
    {"RAW", "RAW"},
    {"RB", "RB"},
    {"RECENT", "r\351cent"},
    {"RECEPTEUR", "r\351cepteur"},
    {"RECEPTION", "r\351ception"},
    {"RECONNECTE", "reconnect\351"},
    {"RECU", "re\347u"},
    {"RECUE", "re\347ue"},
    {"RECUES", "re\347ues"},
    {"RECUS", "re\347us"},
    {"REDEMANDE", "redemand\351"},
    {"REDEMANDEES", "redemand\351es"},
    {"REDEMARRE", "red\351marr\351"},
    {"REDEMARRER", "red\351marrer"},
    {"REEL", "r\351el"},
    {"REELLE", "r\351elle"},
    {"REENREGISTRER", "r\351enregistrer"},
    {"REESSAYER", "r\351essayer"},
    {"REFERENCE", "r\351f\351rence"},
    {"REFUSE", "refus\351"},
    {"REFUSEE", "refus\351e"},
    {"REFUSES", "refus\351s"},
    {"REGION", "r\351gion"},
    {"REGLAGE", "r\351glage"},
    {"REGLAGES", "r\351glages"},
    {"REGLER", "r\351gler"},
    {"REINITIALISATION", "r\351initialisation"},
    {"RELACHEE", "rel\342ch\351e"},
    {"RENOMME", "renomm\351"},
    {"RENOUVELEE", "renouvel\351e"},
    {"REPERTOIRE", "r\351pertoire"},
    {"REPOND", "r\351pond"},
    {"REPONDU", "r\351pondu"},
    {"REPONSE", "r\351ponse"},
    {"RESEAU", "r\351seau"},
    {"RESEAUX", "r\351seaux"},
    {"RESERVE", "r\351serve"},
    {"RESULTAT", "r\351sultat"},
    {"RESULTATS", "r\351sultats"},
    {"RETABLI", "r\351tabli"},
    {"RETIRE", "retir\351"},
    {"RETIREE", "retir\351e"},
    {"REUSSI", "r\351ussi"},
    {"REUSSIE", "r\351ussie"},
    {"REUSSIES", "r\351ussies"},
    {"REVEILS", "r\351veils"},
    {"REVISION", "r\351vision"},
    {"RIFF", "RIFF"},
    {"RMVB", "RMVB"},
    {"ROYAUME", "Royaume"},
    {"RT", "RT"},
    {"RTF", "RTF"},
    {"RVB", "RVB"},
    {"SAGANO", "Sagano"},
    {"SATA", "SATA"},
    {"SAV", "SAV"},
    {"SECURITE", "s\351curit\351"},
    {"SELECTION", "s\351lection"},
    {"SEPARE", "s\351par\351"},
    {"SEQUENCE", "s\351quence"},
    {"SERIE", "s\351rie"},
    {"SMC", "SMC"},
    {"SORA", "Sora"},
    {"SPC", "SPC"},
    {"SRR", "SRR"},
    {"SRT", "SRT"},
    {"SSA", "SSA"},
    {"SSID", "SSID"},
    {"START", "START"},
    {"SUISSE", "Suisse"},
    {"SUPPRIME", "supprim\351"},
    {"SVG", "SVG"},
    {"SYSTEME", "syst\350me"},
    {"TACHE", "t\342che"},
    {"TACHES", "t\342ches"},
    {"TCP", "TCP"},
    {"TELECHARGER", "t\351l\351charger"},
    {"TELECOMMANDE", "t\351l\351commande"},
    {"TEMPERATURE", "temp\351rature"},
    {"TEMPERATURES", "temp\351ratures"},
    {"TERMINE", "termin\351"},
    {"TERMINEE", "termin\351e"},
    {"TESTES", "test\351s"},
    {"TETE", "t\352te"},
    {"TGA", "TGA"},
    {"TIF", "TIF"},
    {"TIFF", "TIFF"},
    {"TRES", "tr\350s"},
    {"TRINITY", "Trinity"},
    {"TROUVE", "trouv\351"},
    {"TROUVEE", "trouv\351e"},
    {"TROUVEES", "trouv\351es"},
    {"TSCR", "TSCR"},
    {"TSV", "TSV"},
    {"TV", "TV"},
    {"TXT", "TXT"},
    {"UDP", "UDP"},
    {"US", "\265s"},
    {"USB", "USB"},
    {"USBC", "USBC"},
    {"VEJLE", "Vejle"},
    {"VERIFICATION", "v\351rification"},
    {"VERIFIE", "v\351rifi\351"},
    {"VERIFIER", "v\351rifier"},
    {"VGA", "VGA"},
    {"VGM", "VGM"},
    {"VIDEE", "vid\351e"},
    {"VIDEO", "vid\351o"},
    {"VIDEOS", "vid\351os"},
    {"VM", "VM"},
    {"VOB", "VOB"},
    {"VTT", "VTT"},
    {"WAV", "WAV"},
    {"WEBM", "WEBM"},
    {"WEBP", "WEBP"},
    {"WEP", "WEP"},
    {"WIFI", "Wi-Fi"},
    {"WINCHESTER", "Winchester"},
    {"WINDOWS", "Windows"},
    {"WMA", "WMA"},
    {"WMV", "WMV"},
    {"WPA", "WPA"},
    {"XBOX", "Xbox"},
    {"XCF", "XCF"},
    {"XE", "XE"},
    {"XELL", "XeLL"},
    {"XENON", "Xenon"},
    {"XENONOS", "XenonOS"},
    {"XENOS", "Xenos"},
    {"XEX", "XEX"},
    {"XLS", "XLS"},
    {"XLSX", "XLSX"},
    {"XML", "XML"},
    {"XO", "XO"},
    {"XOA", "XOA"},
    {"XOSV", "XOSV"},
    {"XOUI", "XOUI"},
    {"XOWF", "XOWF"},
    {"XTAF", "XTAF"},
    {"YAML", "YAML"},
    {"YML", "YML"},
    {"ZEPHYR", "Zephyr"},
    {"ZERO", "z\351ro"},
    {"ZIP", "ZIP"},
};
#define FORMS (sizeof(forms) / sizeof(forms[0]))

static u32 is_upper(u32 c) { return c >= 'A' && c <= 'Z'; }
static u32 is_digit(u32 c) { return c >= '0' && c <= '9'; }

/* -1, 0 or 1, as `word` (length n) sorts before, as, or after `key`. */
static int compare(const char *word, u32 n, const char *key) {
    u32 i = 0;
    for (; i < n && key[i]; ++i)
        if ((u8)word[i] != (u8)key[i]) return (u8)word[i] < (u8)key[i] ? -1 : 1;
    if (i < n) return 1;
    return key[i] ? -1 : 0;
}

static const char *written(const char *word, u32 n) {
    u32 lo = 0, hi = FORMS;
    while (lo < hi) {
        u32 mid = (lo + hi) / 2u;
        int order = compare(word, n, forms[mid].word);
        if (!order) return forms[mid].shown;
        if (order < 0) hi = mid;
        else lo = mid + 1u;
    }
    return 0;
}

static u32 same(const char *word, u32 n, const char *key) { return !compare(word, n, key); }

/* Latin-1: a small letter's capital. */
static u8 capital(u8 c) {
    if (c >= 'a' && c <= 'z') return (u8)(c - 32u);
    if (c >= 0xe0u && c <= 0xfeu && c != 0xf7u) return (u8)(c - 32u);
    return c;
}

u32 xo_french_known(void) { return FORMS; }

u32 xo_french_line(const char *in, char *out, u32 size, u32 sentence) {
    u32 n = 0, i = 0;
    const char *previous = 0;                       /* The word before, in capitals, and its length. */
    u32 previous_n = 0;
    if (!out || !size) return sentence;
    while (in && in[i] && n + 1u < size) {
        u8 c = (u8)in[i];
        if (!is_upper(c)) {
            if (c == '.' || c == '!' || c == '?') sentence = 1;
            else if (c != ' ' && c != '"' && c != '(' && c != ')' && c != '\'' && c != '-' && c != '*') sentence = 0;
            out[n++] = (char)c;
            i++;
            continue;
        }
        /* A word: letters, then what ends it. With a digit, a dot followed by
         * a letter or digit, a slash or an underscore, it is a name: kept. */
        u32 start = i, end = i;
        while (is_upper((u8)in[end])) end++;
        u32 name = 0, scan = end;
        while (in[scan] && in[scan] != ' ' && in[scan] != ',' && in[scan] != ';' && in[scan] != ':' && in[scan] != '\''
               && in[scan] != ')' && in[scan] != '(' && in[scan] != '"' && !(in[scan] == '-' && is_upper((u8)in[scan + 1u]))) {
            u8 k = (u8)in[scan];
            /* Small letters too: a name written in both cases ("SanDisk"). */
            if (is_digit(k) || k == '/' || k == '_' || k == '\\' || (k >= 'a' && k <= 'z') || k >= 0xc0u
                || ((k == '.' || k == '-') && (is_upper((u8)in[scan + 1u]) || is_digit((u8)in[scan + 1u]))))
                name = 1;
            if (k == '.' && !is_upper((u8)in[scan + 1u]) && !is_digit((u8)in[scan + 1u])) break;
            scan++;
        }
        if (start) {
            u8 before = (u8)in[start - 1u];
            if (is_digit(before) || before == '_' || before == '/' || (before >= 'a' && before <= 'z') || before >= 0xc0u) name = 1;
        }
        if (name) {
            while (i < scan && n + 1u < size) out[n++] = in[i++];
            sentence = 0;
            previous = 0;
            continue;
        }
        u32 len = end - start;
        const char *word = in + start;
        const char *shown = 0;
        char single[3] = {0, 0, 0};
        u32 apostrophe = in[end] == '\'';
        if (len == 1u && !apostrophe) {
            /* "A : OUVRIR", "MANETTE : A", "A, B": a button; "1 A 14": a word. */
            u32 after_colon = (in[end] == ' ' && in[end + 1u] == ':') || !in[end] || in[end] == ',' || in[end] == ')'
                              || in[end] == '.' || (start >= 2u && in[start - 1u] == ' ' && in[start - 2u] == ':');
            if (word[0] == 'A' && !after_colon) {
                u32 verb = previous && (same(previous, previous_n, "IL") || same(previous, previous_n, "ELLE")
                                        || same(previous, previous_n, "ON") || same(previous, previous_n, "QUI")
                                        || same(previous, previous_n, "Y") || same(previous, previous_n, "CA")
                                        || same(previous, previous_n, "CELA"));
                single[0] = verb ? 'a' : (char)0xe0;
                shown = single;
            } else if (word[0] == 'C' && start >= 2u && in[start - 1u] == ' ' && is_digit((u8)in[start - 2u])) {
                shown = "\260C";                        /* "54 C": degrees. */
            } else if (word[0] == 'Y' && previous && (same(previous, previous_n, "IL") || same(previous, previous_n, "N"))) {
                shown = "y";
            } else if (word[0] == 'A' || word[0] == 'B' || word[0] == 'X' || word[0] == 'Y') {
                single[0] = word[0];                    /* A button. */
                shown = single;
                sentence = 0;
            }
        }
        if (!shown && previous && (same(previous, previous_n, "EST") || same(previous, previous_n, "ETE")
                                   || same(previous, previous_n, "SONT") || same(previous, previous_n, "ETRE")
                                   || same(previous, previous_n, "AS"))) {
            static const struct form participles[] = {
                {"COPIE", "copi\351"}, {"DEMANDE", "demand\351"}, {"GARDE", "gard\351"}, {"PASSE", "pass\351"},
            };
            for (u32 k = 0; k < sizeof(participles) / sizeof(participles[0]) && !shown; ++k)
                if (same(word, len, participles[k].word)) shown = participles[k].shown;
        }
        if (!shown) shown = written(word, len);
        u32 first = n;
        if (shown) {
            for (u32 k = 0; shown[k] && n + 1u < size; ++k) out[n++] = shown[k];
        } else {
            for (u32 k = 0; k < len && n + 1u < size; ++k) out[n++] = (char)(word[k] + 32);
        }
        if (sentence && n > first) out[first] = (char)capital((u8)out[first]);
        sentence = 0;
        previous = word;
        previous_n = len;
        i = end;
    }
    out[n] = 0;
    return sentence;
}
