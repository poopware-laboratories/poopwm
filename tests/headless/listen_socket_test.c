#include "poopwm/platform/listen_socket.h"

#include "client.h"
#include "poop_test.h"

#include "poopwm/core/error.h"

#include <wayland-server-core.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MAX_DISPLAYS = 33, PATH_SIZE = 256 };

// Creates a directory of our own, and makes it the runtime directory.
static void make_dir(char *path, const char *name) {
	const char *parent = getenv("XDG_RUNTIME_DIR");
	if (parent == NULL)
		fail_msg("run the tests with tools/dev test");
	int length = snprintf(path, PATH_SIZE, "%s/%s-XXXXXX", parent, name);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
	assert_non_null(mkdtemp(path));
}

static void join(char *out, const char *directory, const char *name) {
	int length = snprintf(out, PATH_SIZE, "%s/%s", directory, name);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
}

static int count_files(const char *directory) {
	DIR *opened = opendir(directory);
	assert_non_null(opened);
	int count = 0;
	for (const struct dirent *entry = readdir(opened); entry != NULL;
		entry = readdir(opened))
		count += entry->d_name[0] != '.';
	closedir(opened);
	return count;
}

static void open_socket(
	const char *directory, struct poop_listen_socket *listener) {
	assert_int_equal(poop_listen_socket_open(directory, listener), POOP_OK);
}

POOP_TEST(listen_socket, normal, takes_the_first_name) {
	char directory[PATH_SIZE];
	make_dir(directory, "first");
	struct poop_listen_socket listener;
	open_socket(directory, &listener);
	assert_string_equal(listener.name, "wayland-0");
	assert_int_equal(fcntl(listener.fd, F_GETFD), FD_CLOEXEC);
	assert_int_equal(fcntl(listener.lock_fd, F_GETFD), FD_CLOEXEC);

	char path[PATH_SIZE];
	join(path, directory, "wayland-0");
	int client = poop_client_connect(path);
	assert_true(client >= 0);
	close(client);
	poop_listen_socket_close(&listener);
	assert_int_equal(count_files(directory), 0);
	assert_int_equal(rmdir(directory), 0);
}

// A crash or a power loss leaves both files behind.
POOP_TEST(listen_socket, edge, reuses_what_a_crash_left_behind) {
	char directory[PATH_SIZE];
	make_dir(directory, "stale");
	struct poop_listen_socket crashed;
	open_socket(directory, &crashed);
	close(crashed.fd);
	close(crashed.lock_fd);
	assert_int_equal(count_files(directory), 2);

	struct poop_listen_socket listener;
	open_socket(directory, &listener);
	assert_string_equal(listener.name, "wayland-0");
	int client = poop_client_connect(listener.address.sun_path);
	assert_true(client >= 0);
	close(client);
	poop_listen_socket_close(&listener);
	assert_int_equal(rmdir(directory), 0);
}

POOP_TEST(listen_socket, edge, shares_the_names_with_libwayland) {
	const char *inherited = getenv("XDG_RUNTIME_DIR");
	assert_non_null(inherited);
	char *runtime_dir = strdup(inherited);
	assert_non_null(runtime_dir);
	char directory[PATH_SIZE];
	make_dir(directory, "shared");
	setenv("XDG_RUNTIME_DIR", directory, 1);
	struct wl_display *display = wl_display_create();
	assert_non_null(display);
	const char *theirs = wl_display_add_socket_auto(display);
	struct poop_listen_socket listener;
	enum poop_error error = poop_listen_socket_open(directory, &listener);
	const char *next = wl_display_add_socket_auto(display);
	setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
	free(runtime_dir);

	assert_int_equal(error, POOP_OK);
	assert_string_equal(theirs, "wayland-0");
	assert_string_equal(listener.name, "wayland-1");
	assert_string_equal(next, "wayland-2");
	poop_listen_socket_close(&listener);
	wl_display_destroy(display);
	assert_int_equal(rmdir(directory), 0);
}

static void expect_no_socket(const char *directory) {
	struct poop_listen_socket listener;
	assert_int_equal(
		poop_listen_socket_open(directory, &listener), POOP_ERR_SOCKET);
}

POOP_TEST(listen_socket, failure, reports_when_every_name_is_taken) {
	char directory[PATH_SIZE];
	make_dir(directory, "full");
	int locks[MAX_DISPLAYS];
	char path[PATH_SIZE];
	char name[32];
	for (int i = 0; i < MAX_DISPLAYS; i++) {
		(void)snprintf(name, sizeof(name), "wayland-%d.lock", i);
		join(path, directory, name);
		locks[i] = open(path, O_CREAT | O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR);
		assert_true(locks[i] >= 0);
		assert_int_equal(flock(locks[i], LOCK_EX), 0);
	}
	expect_no_socket(directory);
	assert_int_equal(count_files(directory), MAX_DISPLAYS);

	for (int i = 0; i < MAX_DISPLAYS; i++) {
		(void)snprintf(name, sizeof(name), "wayland-%d.lock", i);
		join(path, directory, name);
		assert_int_equal(unlink(path), 0);
		close(locks[i]);
	}
	assert_int_equal(rmdir(directory), 0);
}

POOP_TEST(listen_socket, failure, reports_an_unusable_directory) {
	expect_no_socket("/nonexistent");

	char directory[PATH_SIZE];
	// Longer than the address of a socket can be.
	make_dir(directory,
		"long-long-long-long-long-long-long-long-long-long-long-long-long-long-"
		"long-long-long-long-long-long");
	expect_no_socket(directory);
	assert_int_equal(count_files(directory), 0);
	assert_int_equal(rmdir(directory), 0);
	assert_int_equal(access(directory, F_OK), -1);
	assert_int_equal(errno, ENOENT);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(listen_socket, normal, takes_the_first_name),
		POOP_CASE(listen_socket, edge, reuses_what_a_crash_left_behind),
		POOP_CASE(listen_socket, edge, shares_the_names_with_libwayland),
		POOP_CASE(listen_socket, failure, reports_when_every_name_is_taken),
		POOP_CASE(listen_socket, failure, reports_an_unusable_directory),
	};
	return POOP_RUN(cases);
}
