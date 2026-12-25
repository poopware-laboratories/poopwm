#ifndef POOPWM_PLATFORM_CRASH_REPORT_H
#define POOPWM_PLATFORM_CRASH_REPORT_H

struct poop_crash;
struct poop_log_tail;

// Keeps a record of a crash that has just happened, with these messages, and
// says on stderr where it is, or why there is none. Fills in the rest of crash.
void poop_crash_report(
	struct poop_crash *crash, const struct poop_log_tail *messages);

#endif
