#ifndef D3_PLATFORM_H
#define D3_PLATFORM_H

#include "m_fixed.h"

// Fraction of the current 35 Hz tic that has elapsed, 0..FRACUNIT-1. Lets the renderer
// interpolate between tics (task 03.4).
fixed_t I_GetTimeFrac(void);

#endif
