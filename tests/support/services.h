// Stand-ins for services on a message bus, see fake_services.c.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_SERVICES_H
#define POOP_SERVICES_H

#include "process.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define POOP_SYSTEMD "org.freedesktop.systemd1"
#define POOP_RTKIT "org.freedesktop.RealtimeKit1"
#define POOP_LOGIND "org.freedesktop.login1"

// Starts one that takes this name on the session bus, and forgets the calls
// that earlier ones noted.
struct poop_process poop_services_start(const char *name);
void poop_services_stop(const struct poop_process *services);

// The log alone, for tests without such a service. Fake services note there,
// too.
void poop_services_prepare_log(void);
void poop_services_forget_log(void);

// How many of the noted lines start with this.
int poop_services_count(const char *start);

// Copies the first noted line that starts with this. Fails if there is none.
void poop_services_read(const char *start, char *line, size_t size);

// The same with the last one.
void poop_services_read_last(const char *start, char *line, size_t size);

// The process that noted the last one, if its number comes next in the line.
pid_t poop_services_read_pid(const char *start);

// The number of the first noted line that starts with this, or 0.
int poop_services_line(const char *start);

// Whether that many come within a few seconds.
bool poop_services_wait_for(const char *start, int count);

#endif
