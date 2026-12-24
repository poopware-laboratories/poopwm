// The sd-bus API, from whichever library the build found.
#ifndef POOPWM_PLATFORM_SD_BUS_H
#define POOPWM_PLATFORM_SD_BUS_H

// IWYU pragma: begin_exports
#if defined(POOP_SD_BUS_BUNDLED)
#include <sd-bus.h>
#elif defined(POOP_SD_BUS_FROM_BASU)
#include <basu/sd-bus.h>
#elif defined(POOP_SD_BUS_FROM_LIBELOGIND)
#include <elogind/sd-bus.h>
#else
#include <systemd/sd-bus.h>
#endif
// IWYU pragma: end_exports

#endif
