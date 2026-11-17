#ifndef PLATFORM_CLOCK_H
#define PLATFORM_CLOCK_H

// Seconds from an unspecified monotonic origin: only differences between two
// readings are meaningful, and they never jump when the wall clock changes.
double Clock_Seconds(void);

#endif
