/* LECTEUR.XOA's own small C library: see stdint.h. Computed in libc.c, to
 * the precision of a double: the decoders use them while they read a file's
 * description (stb_vorbis's and faad2's tables); faad2's stereo of HE-AAC
 * version 2 also calls sqrt and atan2 for each band. */
#ifndef LECTEUR_MATH_H
#define LECTEUR_MATH_H
#define M_PI 3.14159265358979323846
#define M_PI_2 1.57079632679489661923
double sin(double x);
double cos(double x);
double exp(double x);
double log(double x);
double pow(double x, double y);
double floor(double x);
double ldexp(double x, int exponent);
double sqrt(double x);
double atan(double x);
double atan2(double y, double x);
double ceil(double x);
double fabs(double x);
#endif
