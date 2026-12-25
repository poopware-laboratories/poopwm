// Runs poopwm-session under test, with a stand-in for the compositor that notes
// how it was started.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_SESSION_H
#define POOP_SESSION_H

#include "process.h"

#include <stdbool.h>
#include <stdint.h>

// Gives the tests a runtime directory of their own, and cleans up after them.
// Prints the reason if it returns false.
bool poop_session_tests_begin(void);
void poop_session_tests_end(void);

// Starts a session with this compositor, and our environment minus the
// variables in without, which ends with NULL.
struct poop_process poop_start_session(
	const char *compositor, const char *const *without);

// Starts one whose compositor does as told, see fake_compositor.c.
struct poop_process poop_start_with_fake(const char *action);

// The same, but it doesn't run inside another session, like after a login. The
// second one doesn't tell it about a message bus either.
struct poop_process poop_start_alone(const char *action);
struct poop_process poop_start_without_bus(const char *action);

// Forgets earlier starts, and tells the next fake compositor what to do.
void poop_prepare_fake(const char *action);

struct poop_starts {
	int all;
	int safe;
	bool safe_is_last; // no normal start after a safe one
	bool named_poopwm; // argv[0], which tools show as the window manager
};

// What the fake compositor has noted.
struct poop_starts poop_read_starts(void);
void poop_expect_logged(const char *text);

// Fails if the session ends before the compositor was started count times.
void poop_wait_for_starts(const struct poop_process *session, int count);

// Waits for the session to end with status. Its output has to mention text.
void poop_expect_end(
	const struct poop_process *session, int status, const char *text);

// Asks the session to end, and expects that it does so without a failure.
void poop_log_out(const struct poop_process *session, const char *text);

// Whether the session prints this within a few seconds.
bool poop_says(const struct poop_process *session, const char *expected);

// Waits until the session has printed this.
void poop_expect_message(
	const struct poop_process *session, const char *expected);

int64_t poop_test_now_ms(void);

#endif
