#include "poopwm/core/error.h"

#include "poop_test.h"

#include <stddef.h>

POOP_TEST(error_string, normal, describes_every_error) {
	static const struct {
		enum poop_error error;
		const char *text;
	} expected[] = {
		{POOP_ERR_MEMORY, "out of memory"},
		{POOP_ERR_DISPLAY, "could not create the Wayland display"},
		{POOP_ERR_SIGNAL, "could not install signal handlers"},
		{POOP_ERR_BACKEND, "could not create a wlroots backend"},
		{POOP_ERR_RENDERER, "could not create a renderer"},
		{POOP_ERR_ALLOCATOR, "could not create a buffer allocator"},
		{POOP_ERR_SCENE, "could not create the scene graph"},
		{POOP_ERR_SOCKET,
			"could not open a Wayland socket; is XDG_RUNTIME_DIR set?"},
		{POOP_ERR_START, "could not start the backend"},
	};
	for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); i++) {
		assert_string_equal(
			poop_error_string(expected[i].error), expected[i].text);
	}
}

POOP_TEST(error_string, normal, describes_a_missing_screen) {
	assert_string_equal(poop_error_string(POOP_ERR_NO_HOST),
		"this login has no screen, for example because it came over SSH; "
		"log in on a TTY of the computer, or set WLR_BACKENDS");
}

POOP_TEST(error_string, normal, describes_a_lost_backend) {
	assert_string_equal(poop_error_string(POOP_ERR_BACKEND_LOST),
		"the backend went away; did the parent session end?");
}

POOP_TEST(error_string, normal, describes_an_unusable_socket) {
	assert_string_equal(poop_error_string(POOP_ERR_SOCKET_FD),
		"the socket from --socket-fd is not usable");
}

POOP_TEST(error_string, normal, describes_a_missing_keyboard_layout) {
	assert_string_equal(poop_error_string(POOP_ERR_KEYMAP),
		"could not load a keyboard layout; is xkeyboard-config installed?");
}

POOP_TEST(error_string, normal, describes_a_missing_bus) {
	assert_string_equal(
		poop_error_string(POOP_ERR_BUS), "the message bus does not answer");
}

POOP_TEST(error_string, normal, describes_a_build_without_dbus) {
	assert_string_equal(
		poop_error_string(POOP_ERR_NO_DBUS), "this build has no D-Bus support");
}

POOP_TEST(error_string, normal, describes_a_broken_desktop_entry) {
	assert_string_equal(poop_error_string(POOP_ERR_DESKTOP_ENTRY),
		"this is not a valid desktop entry");
}

POOP_TEST(error_string, normal, describes_a_helper_without_work) {
	assert_string_equal(poop_error_string(POOP_ERR_NO_POOPWM),
		"there is no poopwm of the same version to work for");
	assert_string_equal(poop_error_string(POOP_ERR_XWAYLAND),
		"Xwayland could not be kept running");
}

POOP_TEST(error_string, edge, success_is_no_error) {
	assert_string_equal(poop_error_string(POOP_OK), "no error");
}

POOP_TEST(error_string, failure, unknown_value) {
	// The point of this test is a value outside the enum.
	// NOLINTNEXTLINE(clang-analyzer-optin.core.EnumCastOutOfRange): see above
	enum poop_error out_of_range = (enum poop_error)999;
	assert_string_equal(poop_error_string(out_of_range), "unknown error");
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(error_string, normal, describes_every_error),
		POOP_CASE(error_string, normal, describes_a_missing_screen),
		POOP_CASE(error_string, normal, describes_a_lost_backend),
		POOP_CASE(error_string, normal, describes_an_unusable_socket),
		POOP_CASE(error_string, normal, describes_a_missing_keyboard_layout),
		POOP_CASE(error_string, normal, describes_a_missing_bus),
		POOP_CASE(error_string, normal, describes_a_build_without_dbus),
		POOP_CASE(error_string, normal, describes_a_broken_desktop_entry),
		POOP_CASE(error_string, normal, describes_a_helper_without_work),
		POOP_CASE(error_string, edge, success_is_no_error),
		POOP_CASE(error_string, failure, unknown_value),
	};
	return POOP_RUN(cases);
}
