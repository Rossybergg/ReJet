/* Readings of the display's refresh rate (see pacekit.h). */
#include <math.h>

#include "pacekit.h"

#define STEADY 4 /* readings that must agree, half a second apart */

int pace_reading(PaceReadings *p, double hz, double mode_hz)
{
    if (!(hz > 0))
        return 0;
    p->same = p->last > 0 && fabs(hz / p->last - 1) < 0.001 ? p->same + (p->same < STEADY) : 0;
    p->last = hz;
    if (mode_hz > 1 && fabs(hz - mode_hz) < 1) /* modes are whole numbers: 59 or 60 for 59.94 */
        return 1;
    return p->same >= STEADY;
}

int pace_doubles(double hz)
{
    return hz >= 118.5;
}

int pace_refreshes(double hz)
{
    const int k = (int)floor(hz / 60.0 + 0.5);
    return k >= 1 && k <= 8 && fabs(hz / k - 60.0) < 0.3 ? k : 0;
}
