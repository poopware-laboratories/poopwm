// Starts the programs under test and talks to them.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_PROCESS_H
#define POOP_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>
#include <sys/un.h>

enum { POOP_TIMEOUT_MS = 10000 };

struct poop_process {
	pid_t pid;
	int out; // read end of its stdout
	int err; // read end of its stderr
};

// Like getenv, but a missing variable fails the test.
const char *poop_require_env(const char *name);

// Starts the program whose path is in the variable binary, with arguments, and
// our environment minus the variables in without. Both lists end with NULL.
struct poop_process poop_process_start(const char *binary,
	const char *const *arguments, const char *const *without);

// Waits for the process to end and returns its exit status, or -1 if killed.
int poop_process_finish(const struct poop_process *process);

// Kills whatever failed tests left running, because a failed assertion skips
// the rest of its test.
void poop_process_stop_all(void);

// Reads until end of file, or up to a newline if line is set.
void poop_read_text(int fd, char *text, size_t size, bool line);

// Runs the program that the variable binary names, and expects its version to
// follow SemVer 2.0.
void poop_expect_semantic_version(const char *binary);

// Waits until poopwm is ready and returns the name of its socket in name.
void poop_wait_until_ready(
	const struct poop_process *process, char *name, size_t size);

// Where the socket called name is.
struct sockaddr_un poop_socket_address(const char *name);

// Other tests run at the same time and could take a socket name we just freed,
// so use a runtime directory of our own. Returns whether that worked.
bool poop_enter_own_runtime_dir(char *path, size_t size);

#endif
