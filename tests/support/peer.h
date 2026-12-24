// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_PEER_H
#define POOP_PEER_H

#include <sys/types.h>

// The process that clients see as the owner of the socket at path, or -1. Tools
// such as fastfetch find the compositor this way.
pid_t poop_peer_pid(const char *path);

#endif
