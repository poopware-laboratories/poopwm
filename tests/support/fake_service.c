// Stands in for a program that a session starts. The first argument is its
// name, the second what it does. Everything it notes goes to $SERVICES_LOG.
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *log_path;
static char farewell[64];

// In one go, because several of them write at once.
static void note(const char *line) {
	int log = open(log_path, O_WRONLY | O_APPEND | O_CREAT, 0600);
	if (log < 0 || write(log, line, strlen(line)) < 0)
		_exit(EXIT_FAILURE);
	close(log);
}

static const char *variable(const char *name) {
	const char *value = getenv(name);
	return value != NULL ? value : "(unset)";
}

static int count_files(void) {
	int count = 0;
	for (int fd = 0; fd < 256; fd++)
		count += fcntl(fd, F_GETFD) >= 0;
	return count;
}

static bool signals_are_normal(void) {
	static const int numbers[] = {SIGCHLD, SIGHUP, SIGINT, SIGPIPE, SIGTERM};
	sigset_t blocked;
	bool normal = sigprocmask(SIG_BLOCK, NULL, &blocked) == 0;
	for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++) {
		struct sigaction action;
		normal = normal && sigaction(numbers[i], NULL, &action) == 0 &&
			action.sa_handler == SIG_DFL &&
			sigismember(&blocked, numbers[i]) == 0;
	}
	return normal;
}

static bool input_is_empty(void) {
	struct stat input;
	struct stat null;
	return fstat(STDIN_FILENO, &input) == 0 && stat("/dev/null", &null) == 0 &&
		input.st_rdev == null.st_rdev;
}

static int count_starts(const char *name) {
	char start[64];
	(void)snprintf(start, sizeof(start), "%s start ", name);
	FILE *log = fopen(log_path, "r");
	if (log == NULL)
		return 0;
	char line[512];
	int count = 0;
	while (fgets(line, sizeof(line), log) != NULL)
		count += strncmp(line, start, strlen(start)) == 0;
	(void)fclose(log);
	return count;
}

static void end_on_signal(int number) {
	(void)number;
	note(farewell);
	_exit(EXIT_SUCCESS);
}

static _Noreturn void stay(void) {
	for (;;)
		pause();
}

// Has a child of its own, which gets a new parent once we are killed.
static void start_helper(const char *name) {
	if (fork() != 0)
		return;
	(void)alarm(30);
	char line[64];
	(void)snprintf(line, sizeof(line), "%s helper %ld\n", name, (long)getpid());
	note(line);
	stay();
}

// Three generations of which nobody listens. Each one becomes a child of the
// session only when the one before it is gone.
static void start_family(const char *name) {
	static const char *const members[] = {"child", "grandchild"};
	(void)signal(SIGTERM, SIG_IGN);
	for (size_t i = 0; i < sizeof(members) / sizeof(members[0]); i++) {
		if (fork() != 0)
			return;
		(void)alarm(30);
		char line[64];
		(void)snprintf(line, sizeof(line), "%s %s %ld\n", name, members[i],
			(long)getpid());
		note(line);
	}
}

// Leaves a process behind that has nothing to do with us any more.
static void detach(const char *name) {
	pid_t child = fork();
	if (child != 0)
		return;
	(void)setsid();
	if (fork() != 0)
		_exit(EXIT_SUCCESS);
	(void)alarm(30);
	char line[64];
	(void)snprintf(
		line, sizeof(line), "%s detached %ld\n", name, (long)getpid());
	note(line);
	stay();
}

int main(int argc, char *argv[]) {
	int files = count_files();
	log_path = getenv("SERVICES_LOG");
	if (argc != 3 || log_path == NULL)
		return EXIT_FAILURE;
	(void)alarm(30); // even if nobody else ends us
	const char *name = argv[1];
	const char *action = argv[2];
	char folder[256] = "";
	(void)!getcwd(folder, sizeof(folder));
	char line[512];
	(void)snprintf(line, sizeof(line),
		"%s start %ld display=%s x11=%s files=%d signals=%s input=%s in=%s "
		"parent=%ld\n",
		name, (long)getpid(), variable("WAYLAND_DISPLAY"), variable("DISPLAY"),
		files, signals_are_normal() ? "normal" : "changed",
		input_is_empty() ? "empty" : "open", folder, (long)getppid());
	note(line);
	if (strcmp(action, "leave") == 0)
		return EXIT_SUCCESS;
	if (strcmp(action, "crash") == 0 ||
		(strcmp(action, "crash-once") == 0 && count_starts(name) == 1))
		return EXIT_FAILURE;
	if (strcmp(action, "detach") == 0) {
		detach(name);
		return EXIT_SUCCESS;
	}
	(void)snprintf(farewell, sizeof(farewell), "%s end\n", name);
	if (strcmp(action, "family") == 0) {
		start_family(name);
		stay();
	}
	bool is_stubborn = strcmp(action, "stubborn") == 0;
	if (is_stubborn)
		start_helper(name);
	(void)signal(SIGTERM, is_stubborn ? SIG_IGN : end_on_signal);
	stay();
}
