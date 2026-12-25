#ifndef POOPWM_CORE_PROTOCOL_H
#define POOPWM_CORE_PROTOCOL_H

#include <stdbool.h>

// Whether even an app in a sandbox may use this part of Wayland, such as
// "wl_seat". False for all that let it watch or control other apps, and for
// those that nobody has judged yet.
bool poop_protocol_is_harmless(const char *interface);

#endif
