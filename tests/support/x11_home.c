#include "x11_home.h"

#include "client.h"
#include "poop_test.h"
#include "process.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_SIZE = 128 };

// It also ends with the session, in case that a test fails.
static const char helper[] =
	"#!/bin/sh\n"
	"PATH=/bin:/usr/bin\n"
	"say() { echo \"$*\" >> \"$SERVICES_LOG\"; }\n"
	"trap 'say helper end; exit 0' TERM\n"
	"say \"helper start $$ $* for=$WAYLAND_DISPLAY x11=$DISPLAY\"\n"
	"[ \"$FAKE_HELPER\" != crash ] || kill -9 $$\n"
	"while kill -0 $PPID; do\n"
	"	sleep 0.05\n"
	"	[ \"$FAKE_HELPER\" != stubborn ] || continue\n"
	"	grep -q ^ended \"$SERVICES_LOG\" || continue\n"
	"	sleep 0.2; say helper end; exit 0\n"
	"done\n";

static char real_path[4096];
static char real_sockets[256];

static void join(
	char path[static PATH_SIZE], const char *folder, const char *name) {
	int length = snprintf(path, PATH_SIZE, "%s/%s", folder, name);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
}

static void write_program(
	const struct poop_x11_home *home, const char *name, const char *text) {
	char path[PATH_SIZE];
	join(path, home->folder, name);
	FILE *file = fopen(path, "w");
	assert_non_null(file);
	assert_true(fputs(text, file) >= 0);
	assert_int_equal(fclose(file), 0);
	assert_int_equal(chmod(path, S_IRWXU), 0);
}

static void keep(char *copy, size_t size, const char *variable) {
	int length = snprintf(copy, size, "%s", poop_require_env(variable));
	assert_int_in_range(length, 1, size - 1);
}

void poop_x11_home_create(struct poop_x11_home *home, const char *compositor) {
	int length = snprintf(home->folder, sizeof(home->folder), "%s/home-XXXXXX",
		poop_require_env("XDG_RUNTIME_DIR"));
	assert_int_in_range(length, 1, sizeof(home->folder) - 1);
	assert_non_null(mkdtemp(home->folder));
	length = snprintf(
		home->compositor, sizeof(home->compositor), "%s/poopwm", home->folder);
	assert_int_in_range(length, 1, sizeof(home->compositor) - 1);
	assert_int_equal(symlink(compositor, home->compositor), 0);
	write_program(home, "poopwm-x11", helper);
	write_program(home, "Xwayland", "#!/bin/sh\n");
	keep(real_path, sizeof(real_path), "PATH");
	keep(real_sockets, sizeof(real_sockets), "POOPWM_X11_SOCKETS");
	char sockets[PATH_SIZE];
	join(sockets, home->folder, ".X11-unix");
	assert_int_equal(setenv("POOPWM_X11_SOCKETS", sockets, 1), 0);
	assert_int_equal(setenv("PATH", home->folder, 1), 0);
}

void poop_x11_home_forget(const struct poop_x11_home *home, const char *name) {
	char path[PATH_SIZE];
	join(path, home->folder, name);
	assert_int_equal(unlink(path), 0);
}

bool poop_x11_home_answers(const struct poop_x11_home *home, const char *name) {
	char path[PATH_SIZE];
	join(path, home->folder, ".X11-unix/");
	size_t length = strlen(path);
	(void)snprintf(path + length, sizeof(path) - length, "%s", name);
	int fd = poop_client_connect(path);
	if (fd < 0)
		return false;
	close(fd);
	return true;
}

void poop_x11_home_destroy(const struct poop_x11_home *home) {
	assert_int_equal(setenv("PATH", real_path, 1), 0);
	assert_int_equal(setenv("POOPWM_X11_SOCKETS", real_sockets, 1), 0);
	static const char *const names[] = {"poopwm", "poopwm-x11", "Xwayland"};
	char path[PATH_SIZE];
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
		join(path, home->folder, names[i]);
		(void)unlink(path);
	}
	// Both only work if the session has removed its own files.
	join(path, home->folder, ".X11-unix");
	(void)rmdir(path);
	assert_int_equal(rmdir(home->folder), 0);
}
