#include "poopwm/platform/x11_socket.h"

#include "client.h"
#include "poop_test.h"

#include "poopwm/core/error.h"

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

enum { PATH_SIZE = 256, DISPLAYS = 33 };

static char base[PATH_SIZE]; // stands for /tmp
static char folder[PATH_SIZE]; // and this one for /tmp/.X11-unix

static void join(char out[static PATH_SIZE], const char *path,
	const char *before, int display, const char *after) {
	int length =
		snprintf(out, PATH_SIZE, "%s/%s%d%s", path, before, display, after);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
}

static void set_up(void) {
	const char *parent = getenv("XDG_RUNTIME_DIR");
	if (parent == NULL)
		fail_msg("run the tests with tools/dev test");
	(void)snprintf(base, sizeof(base), "%s/x11-XXXXXX", parent);
	assert_non_null(mkdtemp(base));
	int length = snprintf(folder, sizeof(folder), "%s/.X11-unix", base);
	assert_int_in_range(length, 1, sizeof(folder) - 1);
}

// Fails if anything is left there.
static void tear_down(void) {
	if (rmdir(folder) != 0)
		assert_int_equal(errno, ENOENT);
	assert_int_equal(rmdir(base), 0);
}

static void open_first(struct poop_x11_socket *listener, const char *name) {
	assert_int_equal(poop_x11_socket_open(folder, listener), POOP_OK);
	assert_string_equal(listener->name, name);
}

static bool answers(int display) {
	char path[PATH_SIZE];
	join(path, folder, "X", display, "");
	int client = poop_client_connect(path);
	if (client >= 0)
		close(client);
	return client >= 0;
}

static void write_lock(int display, const char *text) {
	char path[PATH_SIZE];
	join(path, base, ".X", display, "-lock");
	FILE *lock = fopen(path, "w");
	assert_non_null(lock);
	assert_true(fputs(text, lock) >= 0);
	assert_int_equal(fclose(lock), 0);
}

static void remove_lock(int display) {
	char path[PATH_SIZE];
	join(path, base, ".X", display, "-lock");
	assert_int_equal(unlink(path), 0);
}

static void expect_lock(int display, const char *expected) {
	char path[PATH_SIZE];
	join(path, base, ".X", display, "-lock");
	FILE *lock = fopen(path, "r");
	assert_non_null(lock);
	char text[32] = "";
	(void)!fread(text, 1, sizeof(text) - 1, lock);
	(void)fclose(lock);
	assert_string_equal(text, expected);
}

static void expect_own_lock(int display) {
	char text[32];
	(void)snprintf(text, sizeof(text), "%10ld\n", (long)getpid());
	expect_lock(display, text);
}

POOP_TEST(x11_socket, normal, takes_the_first_display) {
	set_up();
	struct poop_x11_socket listener;
	open_first(&listener, ":0");
	assert_int_equal(fcntl(listener.fd, F_GETFD), FD_CLOEXEC);
	expect_own_lock(0);
	assert_true(answers(0));
	poop_x11_socket_close(&listener);
	assert_false(answers(0));
	tear_down();
}

POOP_TEST(x11_socket, normal, leaves_a_display_to_its_owner) {
	set_up();
	struct poop_x11_socket first;
	struct poop_x11_socket second;
	open_first(&first, ":0");
	open_first(&second, ":1");
	expect_own_lock(0);
	assert_true(answers(0));
	assert_true(answers(1));
	poop_x11_socket_close(&first);
	assert_true(answers(1));
	expect_own_lock(1);
	poop_x11_socket_close(&second);
	tear_down();
}

// Other users have theirs in the same folder.
POOP_TEST(x11_socket, normal, only_we_can_use_it) {
	set_up();
	struct poop_x11_socket listener;
	open_first(&listener, ":0");
	struct stat status;
	assert_int_equal(stat(listener.address.sun_path, &status), 0);
	assert_int_equal(status.st_mode & 0777U, 0700);
	assert_int_equal(stat(folder, &status), 0);
	assert_int_equal(status.st_mode & 07777U, 01777);
	poop_x11_socket_close(&listener);
	tear_down();
}

static pid_t find_dead_process(void) {
	pid_t child = fork();
	if (child == 0)
		_exit(0);
	assert_true(child > 0);
	assert_int_equal(waitpid(child, NULL, 0), child);
	return child;
}

POOP_TEST(x11_socket, edge, takes_over_after_a_crash) {
	set_up();
	struct poop_x11_socket crashed;
	open_first(&crashed, ":0");
	close(crashed.fd);
	if (crashed.reserved_fd >= 0)
		close(crashed.reserved_fd);
	remove_lock(0);
	char text[32];
	(void)snprintf(text, sizeof(text), "%10ld\n", (long)find_dead_process());
	write_lock(0, text);
	struct poop_x11_socket listener;
	open_first(&listener, ":0");
	expect_own_lock(0);
	assert_true(answers(0));
	poop_x11_socket_close(&listener);
	tear_down();
}

// Some are started with -nolock.
POOP_TEST(x11_socket, edge, notices_a_server_without_a_lock) {
	set_up();
	struct poop_x11_socket server;
	struct poop_x11_socket listener;
	open_first(&server, ":0");
	remove_lock(0);
	if (server.reserved_fd >= 0)
		close(server.reserved_fd);
	server.reserved_fd = -1;
	open_first(&listener, ":1");
	assert_true(answers(0));
	poop_x11_socket_close(&listener);
	write_lock(0, "");
	poop_x11_socket_close(&server);
	tear_down();
}

#ifdef __linux__
// The same name, but no file has it.
struct hidden {
	struct sockaddr_un address;
	socklen_t size;
};

static struct hidden hide(const char *path) {
	struct hidden hidden = {.address = {.sun_family = AF_UNIX}};
	size_t length = strlen(path);
	memcpy(hidden.address.sun_path + 1, path, length);
	hidden.size =
		(socklen_t)(offsetof(struct sockaddr_un, sun_path) + 1 + length);
	return hidden;
}

static int open_any(void) {
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		fail_msg("could not create a socket");
	return fd;
}

// Apps in a sandbox could reach that one, and other users could take it.
POOP_TEST(x11_socket, edge, the_name_without_a_file_refuses) {
	set_up();
	struct poop_x11_socket listener;
	open_first(&listener, ":0");
	const struct hidden hidden = hide(listener.address.sun_path);
	const struct sockaddr *name = (const struct sockaddr *)&hidden.address;
	int app = open_any();
	assert_int_not_equal(connect(app, name, hidden.size), 0);
	assert_int_equal(errno, ECONNREFUSED);
	close(app);
	int thief = open_any();
	assert_int_not_equal(bind(thief, name, hidden.size), 0);
	assert_int_equal(errno, EADDRINUSE);
	poop_x11_socket_close(&listener);
	// Whoever has that name could wait for our apps there.
	assert_int_equal(bind(thief, name, hidden.size), 0);
	open_first(&listener, ":1");
	poop_x11_socket_close(&listener);
	close(thief);
	tear_down();
}
#endif

POOP_TEST(x11_socket, failure, a_lock_that_makes_no_sense_stays) {
	static const char *const locks[] = {"", "x\n", "         x\n",
		"         0\n", "        -1\n", "12345678901"};
	set_up();
	int count = (int)(sizeof(locks) / sizeof(locks[0]));
	for (int i = 0; i < count; i++)
		write_lock(i, locks[i]);
	struct poop_x11_socket listener;
	open_first(&listener, ":6");
	poop_x11_socket_close(&listener);
	for (int i = 0; i < count; i++) {
		expect_lock(i, locks[i]);
		remove_lock(i);
	}
	tear_down();
}

POOP_TEST(x11_socket, failure, without_a_free_display_there_is_none) {
	set_up();
	for (int i = 0; i < DISPLAYS; i++)
		write_lock(i, "");
	struct poop_x11_socket listener;
	assert_int_equal(poop_x11_socket_open(folder, &listener), POOP_ERR_SOCKET);
	assert_int_equal(listener.fd, -1);
	poop_x11_socket_close(&listener); // does nothing
	remove_lock(32);
	open_first(&listener, ":32");
	poop_x11_socket_close(&listener);
	for (int i = 0; i < DISPLAYS - 1; i++)
		remove_lock(i);
	tear_down();
}

// Others could replace our socket by theirs.
POOP_TEST(x11_socket, failure, needs_a_safe_folder) {
	set_up();
	struct poop_x11_socket listener;
	assert_int_equal(mkdir(folder, 0700), 0);
	assert_int_equal(chmod(folder, 0777), 0);
	assert_int_equal(poop_x11_socket_open(folder, &listener), POOP_ERR_SOCKET);
	assert_int_equal(chmod(folder, 0755), 0);
	open_first(&listener, ":0");
	poop_x11_socket_close(&listener);
	assert_int_equal(rmdir(folder), 0);
	assert_int_equal(symlink(base, folder), 0);
	assert_int_equal(poop_x11_socket_open(folder, &listener), POOP_ERR_SOCKET);
	assert_int_equal(unlink(folder), 0);
	assert_int_equal(
		poop_x11_socket_open("/nonexistent/x11", &listener), POOP_ERR_SOCKET);
	tear_down();
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_socket, normal, takes_the_first_display),
		POOP_CASE(x11_socket, normal, leaves_a_display_to_its_owner),
		POOP_CASE(x11_socket, normal, only_we_can_use_it),
		POOP_CASE(x11_socket, edge, takes_over_after_a_crash),
		POOP_CASE(x11_socket, edge, notices_a_server_without_a_lock),
#ifdef __linux__
		POOP_CASE(x11_socket, edge, the_name_without_a_file_refuses),
#endif
		POOP_CASE(x11_socket, failure, a_lock_that_makes_no_sense_stays),
		POOP_CASE(x11_socket, failure, without_a_free_display_there_is_none),
		POOP_CASE(x11_socket, failure, needs_a_safe_folder),
	};
	return POOP_RUN(cases);
}
