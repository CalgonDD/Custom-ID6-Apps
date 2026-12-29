/* The car's own engine oil temperature, from iDrive's car data "engine.temperature" (issue 68): the value the car
 * hands to its displays, so the gauges agree with the instrument cluster whatever the engine computer's own sensor
 * values say (a B47 125d: cluster 100, sensor 87). The text's shape is not confirmed on a car, so only an "oil"
 * number in a believable range is taken, and only when it is near the engine computer's reading. */
#ifndef CDS_OIL_H
#define CDS_OIL_H
#include <stdlib.h>
#include <string.h>

/* 1 and *celsius when text has "oil": <number> between -40 and 200. */
static inline int cds_oil_celsius(const char *text, double *celsius)
{
    const char *p = text ? strstr(text, "\"oil\"") : 0;
    char *end;
    double v;
    if (!p) return 0;
    p += 5;
    while (*p == ' ' || *p == ':') ++p;
    v = strtod(p, &end);
    if (end == p || v < -40 || v > 200) return 0;
    *celsius = v;
    return 1;
}

/* The car's value replaces the engine computer's when that gave nothing, or when the two are within 40 degrees. */
static inline int cds_oil_use(double car, int have_ecu, double ecu)
{
    return !have_ecu || (car - ecu <= 40 && ecu - car <= 40);
}
#endif
