#ifndef XENONOS_WEATHER_H
#define XENONOS_WEATHER_H
#include "xenonos.h"

/* V1.78.0 (the user's "la météo (avec une option de localisation dans Réglages)"): the weather at a place the user
 * names in Réglages › Langue et région, shown in the top bar. Asked of Open-Meteo (open-meteo.com: no account, no
 * key, plain HTTP; its data under CC BY 4.0, said on the settings' page) only once a place is set and the Internet
 * is open: the place's name once, to find where it is, then its latitude and longitude, to four decimals, about
 * twice an hour. Nothing else of the user is ever in a request: no name, no address, no identifier.
 *
 * This file is the words only (kernel/weather.c): the two requests and what is read of the two answers. Pure:
 * no network, no clock. kernel/main.c sends and receives through the programs' connections. */
#define XO_WEATHER_HOST "api.open-meteo.com"
#define XO_WEATHER_PLACES_HOST "geocoding-api.open-meteo.com"
#define XO_WEATHER_PLACE_BYTES 32u
#define XO_WEATHER_TYPED_MOST 40u           /* The letters of a place typed, at most. */

/* What the sky is like, from the service's code (WMO's) and whether it is day there. */
enum { XO_SKY_CLEAR, XO_SKY_NIGHT, XO_SKY_PARTLY, XO_SKY_CLOUDS, XO_SKY_FOG, XO_SKY_RAIN, XO_SKY_SNOW, XO_SKY_STORM, XO_SKIES };

struct xo_weather {
    int tenths;                             /* Tenths of a degree Celsius. */
    u32 code, day;
};
struct xo_weather_place {
    char name[XO_WEATHER_PLACE_BYTES];      /* Latin-1; a sign it has not is '?'. */
    int latitude, longitude;                /* Ten-thousandths of a degree. */
};

/* The request for the weather there: its length, 0 when it does not fit or the place is nowhere on Earth. */
u32 xo_weather_request(u8 *out, u32 room, int latitude, int longitude);
/* The request for where `typed` (Latin-1) is: its length, 0 when it does not fit, is empty or too long. */
u32 xo_weather_place_request(u8 *out, u32 room, const char *typed);
/* What the answers say: 1 when read. An answer that is not "200", has no such thing, or is cut short: 0. */
u32 xo_weather_read(const u8 *answer, u32 bytes, struct xo_weather *out);
u32 xo_weather_place_read(const u8 *answer, u32 bytes, struct xo_weather_place *out);
u32 xo_weather_sky(u32 code, u32 day);
int xo_weather_fahrenheit(int tenths);      /* Tenths of a degree Fahrenheit. */

#endif
