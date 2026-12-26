// Stands in for poopwm: notes how it was started in $FAKE_LOG, then does what
// $FAKE_DO says.
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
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
	(void)fprintf(log, "X11=%s ", variable("DISPLAY"));
	(void)fprintf(log, "DBUS_SESSION_BUS_ADDRESS=%s ",
		variable("DBUS_SESSION_BUS_ADDRESS"));
	(void)fprintf(
		log, "XDG_CURRENT_DESKTOP=%s\n", variable("XDG_CURRENT_DESKTOP"));
	return fclose(log) == 0;
}

// For tests that compare this with what other programs note.
static void note_ready(void) {
	const char *path = getenv("SERVICES_LOG");
	FILE *log = path != NULL ? fopen(path, "a") : NULL;
	if (log == NULL)
		return;
	(void)fprintf(log, "ready %ld\n", (long)getpid());
	(void)fclose(log);
}

static int descriptor(int argc, char *argv[], const char *option) {
	for (int i = 1; i + 1 < argc; i++)
		if (strcmp(argv[i], option) == 0)
			return (int)strtol(argv[i + 1], NULL, 10);
	return -1;
}

static bool is_safe(int argc, char *argv[]) {
	for (int i = 1; i < argc; i++)
		if (strcmp(argv[i], "--safe") == 0)
			return true;
	return false;
}

static void announce(int argc, char *argv[], bool wants_priority) {
	note_ready();
	int fd = descriptor(argc, argv, "--ready-fd");
	if (fd >= 0)
		(void)dprintf(fd, "X=1\nVERSION=1.2.3-fake\n%s\n",
			wants_priority ? "PRIORITY=normal\n" : "");
}

// Asks for the app in $FAKE_LAUNCH, with a "|" after each argument but the
// last. If $FAKE_TOKEN is "abc" or "empty", that is its token. It is for that
// app only, so another one follows without it.
static void ask_for_app(int argc, char *argv[]) {
	const char *request = getenv("FAKE_LAUNCH");
	int fd = descriptor(argc, argv, "--launch-fd");
	char data[1024];
	if (request == NULL || fd < 0 || strlen(request) >= sizeof(data))
		return;
	size_t length = strlen(request) + 1;
	memcpy(data, request, length);
	for (size_t i = 0; i < length; i++)
		if (data[i] == '|')
			data[i] = '\0';
	const char *token = getenv("FAKE_TOKEN");
	if (token != NULL) {
		// It follows an empty text.
		static const char some[] = "\0abc";
		static const char empty[] = "\0";
		if (strcmp(token, "empty") == 0)
			(void)!send(fd, empty, sizeof(empty), 0);
		else
			(void)!send(fd, some, sizeof(some), 0);
		(void)!send(fd, data, length, 0);
	}
	(void)!send(fd, data, length, 0);
}

// More than any buffer in between can hold.
static void flood(void) {
	for (int i = 0; i < 30000; i++)
		(void)fprintf(stderr, "fake: %05d is one of many lines like this\n", i);
	(void)fputs("fake: after the flood\n", stderr);
}

static void crash_on_signal(int number) {
	(void)number;
	(void)raise(SIGKILL);
}

static const char *services_log; // or NULL

static void end_on_signal(int number) {
	(void)number;
	int log =
		services_log != NULL ? open(services_log, O_WRONLY | O_APPEND) : -1;
	if (log >= 0)
		(void)!write(log, "ended\n", 6);
	_exit(EXIT_SUCCESS);
}

// Until SIGTERM comes, or the session is gone, as in poopwm.
static void stay(int argc, char *argv[]) {
	struct pollfd parent = {.fd = descriptor(argc, argv, "--parent-fd")};
	(void)poll(&parent, 1, -1);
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
	const char *message = getenv("FAKE_SAYS");
	if (message != NULL)
		(void)fprintf(stderr, "%s\n", message);
	bool is_picky = strcmp(action, "launch in safe mode") == 0;
	if (strcmp(action, "crash") == 0 || (is_picky && !is_safe(argc, argv)))
		(void)raise(SIGKILL); // unlike SIGSEGV, leaves no core dump
	if (strcmp(action, "silent") == 0)
		stay(argc, argv);
	if (strcmp(action, "slow") == 0)
		poll(NULL, 0, 300);
	// Before anybody hears from us, because the logout can follow at once.
	services_log = getenv("SERVICES_LOG");
	(void)signal(SIGTERM, end_on_signal);
	bool wants_priority = strcmp(action, "ask for priority") == 0;
	announce(argc, argv, wants_priority);
	if (strcmp(action, "launch") == 0 || is_picky)
		ask_for_app(argc, argv);
	if (strcmp(action, "late crash") == 0) {
		poll(NULL, 0, 200);
		(void)raise(SIGKILL);
	}
	if (strcmp(action, "flood") == 0) {
		flood();
		(void)raise(SIGKILL);
	}
	if (strcmp(action, "crash at logout") == 0) {
		(void)signal(SIGTERM, crash_on_signal);
		(void)fputs("fake: ready to crash\n", stderr);
		stay(argc, argv);
	}
	if (strcmp(action, "stubborn") == 0) {
		(void)signal(SIGTERM, SIG_IGN);
		stay(argc, argv);
	}
	if (strcmp(action, "leave") == 0) {
		poll(NULL, 0, 400);
		return EXIT_SUCCESS;
	}
	if (strcmp(action, "run") == 0 || strcmp(action, "slow") == 0 ||
		strcmp(action, "launch") == 0 || is_picky || wants_priority)
		stay(argc, argv);
	return EXIT_SUCCESS; // logout
}
