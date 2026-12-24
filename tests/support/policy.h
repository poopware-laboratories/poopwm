// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_POLICY_H
#define POOP_POLICY_H

#include <stdbool.h>
#include <sys/types.h>

// The scheduling policy that the kernel uses for a process, or -1. After a
// fork, glibc's pthread_getschedparam returns what the parent had instead.
int poop_kernel_policy(pid_t pid);

// Whether this user may use realtime scheduling at all.
bool poop_realtime_allowed(void);

// Takes the right to realtime scheduling from the programs that we start, or
// gives it back. It has no effect on root and others with CAP_SYS_NICE.
void poop_realtime_forbid(bool forbid);

#endif
