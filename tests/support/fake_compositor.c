// Stands in for poopwm: notes how it was started in $FAKE_LOG, then does what
// $FAKE_DO says.
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { EXIT_NO_HOST = 3 };

static const char *variable(const char *name) {
	const char *value = getenv(name);
	return value != NULL ? value : "(unset)";
}

static bool note(int argc, char *argv[]) {
	const char *path = getenv("FAKE_LOG");
	FILE *log = path != NULL ? fopen(path, "a") : NULL;
	if (log == NULL)
		return false;
	for (int i = 0; i < argc; i++)
		(void)fprintf(log, "%s ", argv[i]);
	(void)fprintf(log, "WAYLAND_DISPLAY=%s ", variable("WAYLAND_DISPLAY"));
	(void)fprintf(log, "DBUS_SESSION_BUS_ADDRESS=%s ",
		variable("DBUS_SESSION_BUS_ADDRESS"));
	(void)fprintf(
		log, "XDG_CURRENT_DESKTOP=%s\n", variable("XDG_CURRENT_DESKTOP"));
	return fclose(log) == 0;
}

static void announce(int argc, char *argv[]) {
	for (int i = 1; i + 1 < argc; i++)
		if (strcmp(argv[i], "--ready-fd") == 0)
			(void)dprintf((int)strtol(argv[i + 1], NULL, 10), "X=1\n\n");
}

// Whether we got what every program expects: the standard streams, and no
// signal ignored or blocked.
static bool environment_is_normal(void) {
	for (int fd = 0; fd <= STDERR_FILENO; fd++)
		if (fcntl(fd, F_GETFD) < 0)
			return false;
	struct sigaction action;
	sigset_t blocked;
	return sigaction(SIGPIPE, NULL, &action) == 0 &&
		action.sa_handler == SIG_DFL &&
		sigprocmask(SIG_BLOCK, NULL, &blocked) == 0 &&
		sigismember(&blocked, SIGTERM) == 0 &&
		sigismember(&blocked, SIGCHLD) == 0;
}

int main(int argc, char *argv[]) {
	const char *action = getenv("FAKE_DO");
	if (action == NULL || !note(argc, argv))
		return EXIT_FAILURE;
	if (strcmp(action, "refuse") == 0 || !environment_is_normal())
		return EXIT_NO_HOST;
	if (strcmp(action, "crash") == 0)
		(void)raise(SIGKILL); // unlike SIGSEGV, leaves no core dump
	if (strcmp(action, "silent") == 0)
		pause();
	announce(argc, argv);
	if (strcmp(action, "stubborn") == 0) {
		(void)signal(SIGTERM, SIG_IGN);
		for (;;)
			pause();
	}
	if (strcmp(action, "run") == 0)
		pause();
	return EXIT_SUCCESS; // logout
}
