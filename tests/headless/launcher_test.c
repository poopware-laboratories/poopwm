// The line between poopwm and its session, see platform/launcher.h.
#include "poopwm/platform/launcher.h"

#include "poop_test.h"

#include "poopwm/core/launch.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

static const char *const app[] = {"foot", "-e", "a b", NULL};
static struct poop_launcher_request request;

POOP_TEST(launcher, normal, a_request_arrives) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	for (int i = 0; i < 2; i++)
		assert_int_equal(fcntl(ends[i], F_GETFD), FD_CLOEXEC);
	assert_true(poop_launcher_send(ends[1], app));
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_REQUEST);
	for (size_t i = 0; i < 3; i++)
		assert_string_equal(request.argv[i], app[i]);
	assert_null(request.argv[3]);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_NOTHING);
	close(ends[0]);
	close(ends[1]);
}

// poopwm must never wait, because then the screen would freeze.
POOP_TEST(launcher, edge, a_busy_session_blocks_nobody) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	int sent = 0;
	while (sent < 100000 && poop_launcher_send(ends[1], app))
		sent++;
	assert_int_in_range(sent, 1, 99999);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_REQUEST);
	int received = 1;
	while (poop_launcher_receive(ends[0], &request) == POOP_LAUNCHER_REQUEST)
		received++;
	assert_int_equal(received, sent);
	assert_true(poop_launcher_send(ends[1], app));
	close(ends[0]);
	close(ends[1]);
}

POOP_TEST(launcher, failure, nonsense_does_not_stop_the_next_one) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	static char long_text[POOP_LAUNCH_SIZE + 2];
	memset(long_text, 'a', sizeof(long_text) - 1);
	assert_int_equal(send(ends[1], "x", 1, 0), 1);
	assert_int_equal(send(ends[1], long_text, sizeof(long_text), 0),
		(ssize_t)sizeof(long_text));
	assert_true(poop_launcher_send(ends[1], app));
	for (int i = 0; i < 2; i++)
		assert_int_equal(
			poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_NONSENSE);
	assert_int_equal(
		poop_launcher_receive(ends[0], &request), POOP_LAUNCHER_REQUEST);
	close(ends[0]);
	close(ends[1]);
}

POOP_TEST(launcher, failure, a_session_that_is_gone_ends_nobody) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	close(ends[0]);
	assert_false(poop_launcher_send(ends[1], app)); // and no SIGPIPE
	close(ends[1]);
}

static struct poop_launcher_request with_token;

static void expect_request(int fd, const char *token) {
	assert_int_equal(
		poop_launcher_receive(fd, &with_token), POOP_LAUNCHER_REQUEST);
	assert_string_equal(with_token.argv[0], app[0]);
	assert_string_equal(with_token.token, token);
}

POOP_TEST(launcher_token, normal, belongs_to_the_next_app) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	assert_true(poop_launcher_send_token(ends[1], "abc"));
	assert_true(poop_launcher_send(ends[1], app));
	assert_true(poop_launcher_send(ends[1], app));
	expect_request(ends[0], "abc");
	expect_request(ends[0], "");
	close(ends[0]);
	close(ends[1]);
}

// The session can look in between.
POOP_TEST(launcher_token, edge, may_arrive_first) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	assert_true(poop_launcher_send_token(ends[1], "abc"));
	for (int i = 0; i < 2; i++)
		assert_int_equal(
			poop_launcher_receive(ends[0], &with_token), POOP_LAUNCHER_NOTHING);
	assert_true(poop_launcher_send(ends[1], app));
	expect_request(ends[0], "abc");
	// The app for the first one was never asked for.
	assert_true(poop_launcher_send_token(ends[1], "abc"));
	assert_true(poop_launcher_send_token(ends[1], "def"));
	assert_true(poop_launcher_send(ends[1], app));
	expect_request(ends[0], "def");
	close(ends[0]);
	close(ends[1]);
}

POOP_TEST(launcher_token, failure, nonsense_loses_only_the_token) {
	int ends[2];
	assert_true(poop_launcher_open(ends));
	assert_false(poop_launcher_send_token(ends[1], ""));
	assert_true(poop_launcher_send_token(ends[1], "abc"));
	assert_int_equal(send(ends[1], "x", 1, 0), 1);
	assert_true(poop_launcher_send(ends[1], app));
	assert_int_equal(
		poop_launcher_receive(ends[0], &with_token), POOP_LAUNCHER_NONSENSE);
	expect_request(ends[0], "");
	close(ends[0]);
	assert_false(poop_launcher_send_token(ends[1], "abc")); // and no SIGPIPE
	close(ends[1]);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(launcher, normal, a_request_arrives),
		POOP_CASE(launcher, edge, a_busy_session_blocks_nobody),
		POOP_CASE(launcher, failure, nonsense_does_not_stop_the_next_one),
		POOP_CASE(launcher, failure, a_session_that_is_gone_ends_nobody),
		POOP_CASE(launcher_token, normal, belongs_to_the_next_app),
		POOP_CASE(launcher_token, edge, may_arrive_first),
		POOP_CASE(launcher_token, failure, nonsense_loses_only_the_token),
	};
	return POOP_RUN(cases);
}
