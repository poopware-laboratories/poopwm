#include "poopwm/core/session_env.h"

#include "poop_test.h"

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

// Checks that the plan sets each variable to a value, or leaves it if NULL.
static void expect_plan(const struct poop_session_env *env,
	const char *current_desktop, const char *session_desktop,
	const char *session_type) {
	const struct poop_assignment expected[] = {
		{"XDG_CURRENT_DESKTOP", current_desktop},
		{"XDG_SESSION_DESKTOP", session_desktop},
		{"XDG_SESSION_TYPE", session_type},
	};
	struct poop_assignment plan[POOP_SESSION_ENV_MAX];
	size_t count = poop_session_env_plan(env, plan);
	size_t wanted = 0;
	for (size_t i = 0; i < POOP_SESSION_ENV_MAX; i++) {
		if (expected[i].value == NULL)
			continue;
		assert_true(wanted < count);
		assert_string_equal(plan[wanted].name, expected[i].name);
		assert_string_equal(plan[wanted].value, expected[i].value);
		wanted++;
	}
	assert_int_equal(count, wanted);
}

POOP_TEST(session_env, normal, fills_in_what_is_missing) {
	expect_plan(
		&(struct poop_session_env){0}, "poopwm:wlroots", "poopwm", "wayland");
	expect_plan(&(struct poop_session_env){.current_desktop = "mine",
					.session_type = "wayland"},
		NULL, "poopwm", NULL);
}

POOP_TEST(session_env, edge, values_of_a_parent_session_do_not_leak) {
	struct poop_session_env env = {
		.current_desktop = "sway:wlroots",
		.session_desktop = "sway",
		.session_type = "x11",
	};
	expect_plan(&env, NULL, NULL, "wayland");
	env.wayland_display = "wayland-1";
	expect_plan(&env, "poopwm:wlroots", "poopwm", "wayland");
	env.wayland_display = NULL;
	env.x11_display = ":0";
	expect_plan(&env, "poopwm:wlroots", "poopwm", "wayland");
}

// A login on a TTY sets the type to "tty". Apps would then try X11.
POOP_TEST(session_env, edge, session_type_is_always_wayland) {
	expect_plan(&(struct poop_session_env){.current_desktop = "mine",
					.session_desktop = "mine",
					.session_type = "tty"},
		NULL, NULL, "wayland");
}

POOP_TEST(session_env, failure, empty_values_count_as_missing) {
	const struct poop_session_env env = {
		.wayland_display = "",
		.x11_display = "",
		.current_desktop = "",
		.session_desktop = "mine",
		.session_type = "",
	};
	expect_plan(&env, "poopwm:wlroots", NULL, "wayland");
}

static const struct poop_dir_info good = {
	.is_directory = true, .is_ours = true, .mode = 0700};

POOP_TEST(runtime_dir, normal, accepts_a_private_directory) {
	assert_int_equal(poop_runtime_dir_check("/run/user/1000", &good), POOP_OK);
}

POOP_TEST(runtime_dir, edge, path_must_be_absolute) {
	assert_int_equal(poop_runtime_dir_check("/", &good), POOP_OK);
	assert_int_equal(poop_runtime_dir_check("run/user/1000", &good),
		POOP_ERR_RUNTIME_DIR_UNSET);
}

POOP_TEST(runtime_dir, failure, each_problem_has_its_own_error) {
	assert_int_equal(
		poop_runtime_dir_check(NULL, &good), POOP_ERR_RUNTIME_DIR_UNSET);
	assert_int_equal(
		poop_runtime_dir_check("", &good), POOP_ERR_RUNTIME_DIR_UNSET);
	struct poop_dir_info info = good;
	info.mode = 0755;
	assert_int_equal(
		poop_runtime_dir_check("/run", &info), POOP_ERR_RUNTIME_DIR_MODE);
	info.mode = 0600;
	assert_int_equal(
		poop_runtime_dir_check("/run", &info), POOP_ERR_RUNTIME_DIR_MODE);
	info.is_ours = false;
	assert_int_equal(
		poop_runtime_dir_check("/run", &info), POOP_ERR_RUNTIME_DIR_OWNER);
	info.is_directory = false;
	assert_int_equal(
		poop_runtime_dir_check("/run", &info), POOP_ERR_RUNTIME_DIR_MISSING);
}

// Whoever reads the message has to know what to repair, and where.
POOP_TEST(runtime_dir, failure, messages_name_the_variable) {
	static const enum poop_error errors[] = {
		POOP_ERR_RUNTIME_DIR_UNSET,
		POOP_ERR_RUNTIME_DIR_MISSING,
		POOP_ERR_RUNTIME_DIR_OWNER,
		POOP_ERR_RUNTIME_DIR_MODE,
	};
	for (size_t i = 0; i < sizeof(errors) / sizeof(errors[0]); i++) {
		const char *text = poop_error_string(errors[i]);
		assert_non_null(strstr(text, "XDG_RUNTIME_DIR"));
		assert_non_null(strstr(text, "login manager"));
		for (size_t j = 0; j < i; j++)
			assert_string_not_equal(text, poop_error_string(errors[j]));
	}
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(session_env, normal, fills_in_what_is_missing),
		POOP_CASE(session_env, edge, values_of_a_parent_session_do_not_leak),
		POOP_CASE(session_env, edge, session_type_is_always_wayland),
		POOP_CASE(session_env, failure, empty_values_count_as_missing),
		POOP_CASE(runtime_dir, normal, accepts_a_private_directory),
		POOP_CASE(runtime_dir, edge, path_must_be_absolute),
		POOP_CASE(runtime_dir, failure, each_problem_has_its_own_error),
		POOP_CASE(runtime_dir, failure, messages_name_the_variable),
	};
	return POOP_RUN(cases);
}
