/* RADIO.XOA (V1.88.0): a second connection, BOUSSOLE.XOA's flux.c compiled again under other names, unchanged:
 * the station's sound comes through flux_*, the directory of stations through flux2_*, both at once. Each reads
 * its own authorities from CACERT.PEM. */
#define flux_ouvre flux2_ouvre
#define flux_avance flux2_avance
#define flux_ecrit flux2_ecrit
#define flux_lit flux2_lit
#define flux_ferme flux2_ferme
#define flux_erreur flux2_erreur
#define flux_certificats flux2_certificats
#include "../navigue/flux.c"
