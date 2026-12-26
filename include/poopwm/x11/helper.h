#ifndef POOPWM_X11_HELPER_H
#define POOPWM_X11_HELPER_H

#include "poopwm/core/error.h"

// Works for poopwm until that ends, which is no error. Whenever an X11 app
// connects to listen_fd, it starts Xwayland, unless that runs already. The name
// is that of the display, such as ":0".
enum poop_error poop_helper_run(int listen_fd, const char *display_name);

#endif
