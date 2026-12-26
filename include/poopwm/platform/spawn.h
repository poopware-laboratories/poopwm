#ifndef POOPWM_PLATFORM_SPAWN_H
#define POOPWM_PLATFORM_SPAWN_H

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

struct poop_announcement;

// Starts a program as our child, with default signal handling. Of our files, it
// gets the standard streams and the count descriptors in keep. Its messages go
// to messages_fd, or to our stderr if that is -1. A name without a slash is
// searched in PATH. Returns 0 or an errno value.
int poop_spawn_program(const char *program, char *const argv[], const int *keep,
	size_t count, int messages_fd, pid_t *pid);

// Starts an app of the session with these changes to our environment, no input,
// and only the standard streams. If directory is NULL or can't be used, it runs
// in ours. Returns 0 or an errno value.
int poop_spawn_app(char *const argv[], const char *directory,
	const struct poop_announcement *changes, pid_t *pid);

// Starts a part of the session itself with these changes to our environment. Of
// our files, it gets the standard streams and fd. Returns 0 or an errno value.
int poop_spawn_service(const char *program, char *const argv[],
	const struct poop_announcement *changes, int fd, pid_t *pid);

// Whether an errno value means a shortage. Others will not pass.
bool poop_spawn_may_work_later(int error);

// Whether a status from waitpid() means that all is well: the program has
// succeeded, or was asked to end by a signal. systemd sees it the same way.
bool poop_spawn_is_clean_end(int status);

// Whether the system says that it has written a core dump.
bool poop_spawn_has_dumped(int status);

// Describes any other status, such as "failed with status 1".
void poop_spawn_describe_end(int status, char *text, size_t size);

// Keeps descriptors that we have inherited out of all programs we start.
void poop_spawn_hide_inherited(void);

struct poop_spawn {
	const char *path; // to the compositor
	int socket_fd;
	int parent_fd; // read end of a pipe that ends with us
	int launch_fd; // where it asks us for apps
	bool safe;
};

struct poop_spawned {
	pid_t pid;
	int ready_fd; // non-blocking, gets the message from --ready-fd
	int log_fd; // non-blocking, gets what it writes to stderr
};

// Starts the compositor as a direct child, with these descriptors and default
// signal handling. Returns 0 or an errno value.
int poop_spawn_compositor(
	const struct poop_spawn *spawn, struct poop_spawned *out);

#endif
