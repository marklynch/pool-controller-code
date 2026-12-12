#ifndef SYSTEM_CLOCK_H
#define SYSTEM_CLOCK_H

#include <stdbool.h>
#include <time.h>

// Any clock reading before this (2001-09-09) is the unset clock counting up
// from 1970 since boot, not a time NTP has set.
#define CLOCK_SET_MIN_EPOCH  1000000000

// Whether `now` (from time()) is a real wall-clock time, i.e. NTP has set
// the clock since boot.
static inline bool clock_is_set(time_t now)
{
    return now >= CLOCK_SET_MIN_EPOCH;
}

#endif // SYSTEM_CLOCK_H
