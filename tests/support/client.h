// A minimal Wayland client, for tests that need to know whether anyone answers.
// The kernel accepts connections to a listening socket even if nobody does.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_CLIENT_H
#define POOP_CLIENT_H

#include <stdbool.h>

// Connects to the socket at path. Returns -1 on failure.
int poop_client_connect(const char *path);

// Asks the compositor for a sign of life.
bool poop_client_ask(int client);

// Whether the compositor answers within timeout_ms.
bool poop_client_is_answered(int client, int timeout_ms);

#endif
