// The display for X11 apps, and how our helper is kept running behind it.
#include "poopwm/platform/x11_service.h"

#include "poop_test.h"
#include "process.h"
#include "services.h"
#include "x11_home.h"

#include "poopwm/core/announce.h"
#include "poopwm/platform/clock.h"

#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

static struct poop_x11_home home;
static struct poop_x11_service service;
static int64_t passed_ms; // more than on the real clock

// NOLINTBEGIN(bugprone-reserved-identifier): ld --wrap dictates these names
int64_t __real_poop_now_ms(void);
int64_t __wrap_poop_now_ms(void);
int64_t __wrap_poop_now_ms(void) { return __real_poop_now_ms() + passed_ms; }
// NOLINTEND(bugprone-reserved-identifier): end of the exception

static const struct poop_announcement changes = {
	.set = {{"WAYLAND_DISPLAY", "wayland-5"}, {"DISPLAY", ":0"}},
	.set_count = 2,
};

static void begin(void) {
	passed_ms = 0;
	poop_services_prepare_log();
	poop_x11_home_create(&home, "/bin/sh");
}

static void finish(void) {
	poop_x11_service_close(&service);
	poop_x11_home_destroy(&home);
	poop_services_forget_log();
}

static void start(int count) {
	poop_x11_service_start(&service, &changes);
	assert_true(poop_services_wait_for("helper start ", count));
}

// Waits for the helper to end, and tells the service.
static void note_end(void) {
	int status = 0;
	pid_t helper = service.pid;
	assert_true(helper > 0);
	assert_int_equal(waitpid(helper, &status, 0), helper);
	poop_x11_service_note_end(&service, helper, status);
}

static void end_helper(int number) {
	assert_int_equal(kill(service.pid, number), 0);
	note_end();
}

POOP_TEST(x11_display, normal, is_there_before_the_helper) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	assert_non_null(poop_x11_service_display(&service));
	assert_string_equal(poop_x11_service_display(&service), ":0");
	assert_true(poop_x11_home_answers(&home, "X0"));
	assert_int_equal(service.pid, 0);
	poop_x11_service_close(&service);
	assert_null(poop_x11_service_display(&service));
	assert_false(poop_x11_home_answers(&home, "X0"));
	finish();
}

POOP_TEST(x11_display, edge, finds_the_helper_like_the_compositor) {
	begin();
	char path[POOP_X11_HELPER_SIZE];
	assert_true(poop_x11_helper_find("poopwm", path, sizeof(path)));
	assert_int_equal(strncmp(path, home.folder, strlen(home.folder)), 0);
	assert_string_equal(path + strlen(home.folder), "/poopwm-x11");
	assert_false(poop_x11_helper_find("missing", path, sizeof(path)));
	poop_x11_service_open(&service, "poopwm");
	assert_non_null(poop_x11_service_display(&service));
	finish();
}

// An app that finds a display would wait there for an answer.
POOP_TEST(x11_display, failure, needs_both_programs) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	assert_non_null(poop_x11_service_display(&service));
	poop_x11_service_close(&service);
	poop_x11_home_forget(&home, "Xwayland");
	poop_x11_service_open(&service, home.compositor);
	assert_null(poop_x11_service_display(&service));
	poop_x11_service_start(&service, &changes);
	assert_int_equal(service.pid, 0);
	poop_x11_home_forget(&home, "poopwm-x11");
	poop_x11_service_open(&service, home.compositor);
	assert_null(poop_x11_service_display(&service));
	assert_false(poop_x11_home_answers(&home, "X0"));
	finish();
}

POOP_TEST(x11_service, normal, gives_the_display_to_the_helper) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	start(1);
	char expected[128];
	(void)snprintf(expected, sizeof(expected),
		"helper start %ld --display :0 --listen-fd %d for=wayland-5 x11=:0\n",
		(long)service.pid, service.socket.fd);
	assert_int_equal(poop_services_count(expected), 1);
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	poop_x11_service_pause(&service);
	end_helper(SIGTERM);
	assert_int_equal(poop_services_count("helper end\n"), 1);
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	finish();
}

// The old one notices the end of poopwm by itself, but that can take a moment.
POOP_TEST(x11_service, edge, a_new_poopwm_gets_a_new_helper) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	start(1);
	pid_t first = service.pid;
	poop_x11_service_pause(&service);
	poop_x11_service_start(&service, &changes);
	assert_int_equal(service.pid, first);
	end_helper(SIGTERM);
	assert_true(service.pid > 0);
	assert_true(poop_services_wait_for("helper start ", 2));
	// This time, it is fast.
	poop_x11_service_pause(&service);
	end_helper(SIGTERM);
	assert_int_equal(service.pid, 0);
	start(3);
	// And now it crashes, which has nothing to do with poopwm.
	end_helper(SIGKILL);
	assert_int_equal(service.pid, 0);
	assert_true(poop_x11_service_deadline_ms(&service) != POOP_NEVER);
	finish();
}

// Even without a failure, X11 apps need it as long as poopwm runs.
POOP_TEST(x11_service, edge, it_may_not_just_leave) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	start(1);
	end_helper(SIGTERM);
	assert_int_equal(service.pid, 0);
	assert_true(poop_x11_service_deadline_ms(&service) != POOP_NEVER);
	poop_x11_service_pause(&service);
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	poop_x11_service_note_end(&service, 0, 0);
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	finish();
}

POOP_TEST(x11_service, failure, starts_a_crashed_helper_again) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	start(1);
	int64_t before = poop_now_ms();
	end_helper(SIGKILL);
	int64_t due = poop_x11_service_deadline_ms(&service);
	assert_true(due >= before + 1000 && due <= poop_now_ms() + 1000);
	assert_string_equal(poop_x11_service_display(&service), ":0");
	poop_x11_service_process(&service);
	assert_int_equal(service.pid, 0);
	passed_ms += 1000;
	poop_x11_service_process(&service);
	assert_true(service.pid > 0);
	assert_true(poop_services_wait_for("helper start ", 2));
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	poop_x11_service_pause(&service);
	end_helper(SIGTERM);
	finish();
}

// The next poopwm may do better, so the waiting starts from the beginning.
POOP_TEST(x11_service, edge, a_new_poopwm_forgives) {
	begin();
	poop_x11_service_open(&service, home.compositor);
	start(1);
	end_helper(SIGKILL);
	passed_ms += 1000;
	poop_x11_service_process(&service);
	end_helper(SIGKILL);
	assert_true(poop_x11_service_deadline_ms(&service) > poop_now_ms() + 1000);
	poop_x11_service_pause(&service);
	poop_x11_service_start(&service, &changes);
	end_helper(SIGKILL);
	assert_true(poop_x11_service_deadline_ms(&service) <= poop_now_ms() + 1000);
	finish();
}

// Then apps have to fail at once, instead of waiting for nobody.
POOP_TEST(x11_service, failure, gives_up_in_the_end) {
	begin();
	assert_int_equal(setenv("FAKE_HELPER", "crash", 1), 0);
	poop_x11_service_open(&service, home.compositor);
	poop_x11_service_start(&service, &changes);
	for (int i = 1; i < 5; i++) {
		note_end();
		assert_true(poop_x11_home_answers(&home, "X0"));
		passed_ms += 8000;
		poop_x11_service_process(&service);
	}
	note_end();
	assert_int_equal(unsetenv("FAKE_HELPER"), 0);
	assert_null(poop_x11_service_display(&service));
	assert_false(poop_x11_home_answers(&home, "X0"));
	assert_true(poop_x11_service_deadline_ms(&service) == POOP_NEVER);
	poop_x11_service_start(&service, &changes);
	assert_int_equal(service.pid, 0);
	assert_int_equal(poop_services_count("helper start "), 5);
	finish();
}

int main(void) {
	char runtime_dir[128];
	if (!poop_enter_own_runtime_dir(runtime_dir, sizeof(runtime_dir)))
		return EXIT_FAILURE;
	const struct CMUnitTest cases[] = {
		POOP_CASE(x11_display, normal, is_there_before_the_helper),
		POOP_CASE(x11_display, edge, finds_the_helper_like_the_compositor),
		POOP_CASE(x11_display, failure, needs_both_programs),
		POOP_CASE(x11_service, normal, gives_the_display_to_the_helper),
		POOP_CASE(x11_service, edge, a_new_poopwm_gets_a_new_helper),
		POOP_CASE(x11_service, edge, it_may_not_just_leave),
		POOP_CASE(x11_service, edge, a_new_poopwm_forgives),
		POOP_CASE(x11_service, failure, starts_a_crashed_helper_again),
		POOP_CASE(x11_service, failure, gives_up_in_the_end),
	};
	int failed = POOP_RUN(cases);
	(void)rmdir(runtime_dir);
	return failed;
}
