// Which X servers count as a session of ours.
#include "poopwm/platform/probe.h"

#include "poop_test.h"

#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

static char folder[96];

static struct sockaddr_un address_of(const char *name) {
	struct sockaddr_un address = {.sun_family = AF_UNIX};
	int length = snprintf(
		address.sun_path, sizeof(address.sun_path), "%s/%s", folder, name);
	assert_int_in_range(length, 1, sizeof(address.sun_path) - 1);
	return address;
}

static void make_folder(void) {
	const char *parent = getenv("XDG_RUNTIME_DIR");
	if (parent == NULL)
		fail_msg("run the tests with tools/dev test");
	int length = snprintf(folder, sizeof(folder), "%s/x11-XXXXXX", parent);
	assert_int_in_range(length, 1, sizeof(folder) - 1);
	assert_non_null(mkdtemp(folder));
}

// Close the result to stop the server. Its file stays behind.
static int serve(const char *name) {
	struct sockaddr_un address = address_of(name);
	int listener = socket(AF_UNIX, SOCK_STREAM, 0);
	if (listener < 0)
		fail_msg("no socket");
	assert_int_equal(
		bind(listener, (const struct sockaddr *)&address, sizeof(address)), 0);
	assert_int_equal(listen(listener, 1), 0);
	return listener;
}

static void remove_file(const char *name) {
	assert_int_equal(remove(address_of(name).sun_path), 0);
}

POOP_TEST(x11_server, normal, ours_answers) {
	make_folder();
	bool before = poop_x11_server_answers(folder, getuid(), NULL);
	int listener = serve("X0");
	bool during = poop_x11_server_answers(folder, getuid(), NULL);
	close(listener);
	bool after = poop_x11_server_answers(folder, getuid(), NULL);
	remove_file("X0");
	assert_int_equal(rmdir(folder), 0);
	assert_false(before);
	assert_true(during);
	assert_false(after);
}

// Such as leftovers of a crash, or what other programs put there.
POOP_TEST(x11_server, edge, finds_it_among_other_files) {
	make_folder();
	close(serve("X0"));
	int others[] = {serve("X"), serve("X1a"), serve("x2"), serve("Y3")};
	bool without = poop_x11_server_answers(folder, getuid(), NULL);
	int listener = serve("X1024");
	bool with = poop_x11_server_answers(folder, getuid(), NULL);
	close(listener);
	for (int i = 0; i < 4; i++)
		close(others[i]);
	static const char *const names[] = {"X0", "X", "X1a", "x2", "Y3", "X1024"};
	for (int i = 0; i < 6; i++)
		remove_file(names[i]);
	assert_int_equal(rmdir(folder), 0);
	assert_false(without);
	assert_true(with);
}

// Several people can be logged in to a computer.
POOP_TEST(x11_server, failure, that_of_somebody_else_does_not_count) {
	make_folder();
	int listener = serve("X0");
	bool ours = poop_x11_server_answers(folder, getuid(), NULL);
	bool theirs = poop_x11_server_answers(folder, getuid() + 1, NULL);
	close(listener);
	remove_file("X0");
	assert_int_equal(rmdir(folder), 0);
	bool nowhere = poop_x11_server_answers(folder, getuid(), NULL);
	assert_true(ours);
	assert_false(theirs);
	assert_false(nowhere);
}

// Otherwise, we would take ourselves for another session.
POOP_TEST(x11_server, edge, our_own_does_not_count) {
	make_folder();
	int own = serve("X1");
	assert_true(poop_x11_server_answers(folder, getuid(), NULL));
	assert_false(poop_x11_server_answers(folder, getuid(), ":1"));
	int other = serve("X11");
	assert_true(poop_x11_server_answers(folder, getuid(), ":1"));
	close(own);
	close(other);
	remove_file("X1");
	remove_file("X11");
	assert_int_equal(rmdir(folder), 0);
}

static bool is_asked(int listener) {
	struct pollfd source = {.fd = listener, .events = POLLIN};
	return poll(&source, 1, 0) == 1;
}

// The question would start Xwayland in another session of poopwm.
POOP_TEST(x11_server, edge, is_only_asked_if_wayland_says_nothing) {
	char runtime_dir[128];
	char sockets[128];
	(void)snprintf(
		runtime_dir, sizeof(runtime_dir), "%s", getenv("XDG_RUNTIME_DIR"));
	(void)snprintf(
		sockets, sizeof(sockets), "%s", getenv("POOPWM_X11_SOCKETS"));
	make_folder();
	setenv("XDG_RUNTIME_DIR", folder, 1);
	setenv("POOPWM_X11_SOCKETS", folder, 1);
	int x11 = serve("X0");
	int wayland = serve("wayland-0");
	bool with_both = poop_neighbor_answers(NULL, NULL);
	bool is_asked_first = is_asked(x11);
	close(wayland);
	bool with_x11 = poop_neighbor_answers(NULL, NULL);
	bool is_asked_then = is_asked(x11);
	bool with_our_own = poop_neighbor_answers(NULL, ":0");
	close(x11);
	setenv("XDG_RUNTIME_DIR", runtime_dir, 1);
	setenv("POOPWM_X11_SOCKETS", sockets, 1);
	remove_file("X0");
	remove_file("wayland-0");
	assert_int_equal(rmdir(folder), 0);
	assert_true(with_both);
	assert_false(is_asked_first);
	assert_true(with_x11);
	assert_true(is_asked_then);
	assert_false(with_our_own);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_server, normal, ours_answers),
		POOP_CASE(x11_server, edge, finds_it_among_other_files),
		POOP_CASE(x11_server, edge, our_own_does_not_count),
		POOP_CASE(x11_server, edge, is_only_asked_if_wayland_says_nothing),
		POOP_CASE(x11_server, failure, that_of_somebody_else_does_not_count),
	};
	return POOP_RUN(cases);
}
