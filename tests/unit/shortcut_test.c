#include "poopwm/core/shortcut.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
	BACKSPACE = 0xff08,
	TAB = 0xff09,
	RETURN = 0xff0d,
	ESCAPE = 0xff1b,
	LEFT = 0xff51,
	UP = 0xff52,
	RIGHT = 0xff53,
	DOWN = 0xff54,
	F1 = 0xffbe, // the others follow
	BUTTON_LEFT = 0x110,
	BUTTON_RIGHT = 0x111,
	BUTTON_MIDDLE = 0x112,
};

POOP_TEST(shortcut_find, normal, knows_the_default_ones) {
	assert_int_equal(
		poop_shortcut_find(RETURN, POOP_MODIFIER_LOGO), POOP_SHORTCUT_TERMINAL);
	assert_int_equal(
		poop_shortcut_find('q', POOP_MODIFIER_LOGO), POOP_SHORTCUT_CLOSE);
}

// As in Sway. Whoever is used to that must not lose every app with the keys
// that close a window there.
POOP_TEST(shortcut_find, normal, logging_out_is_far_from_closing) {
	const unsigned both = POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT;
	assert_int_equal(poop_shortcut_find('e', both), POOP_SHORTCUT_QUIT);
	assert_int_equal(poop_shortcut_find('q', both), POOP_SHORTCUT_CLOSE);
	assert_int_equal(
		poop_shortcut_find('e', POOP_MODIFIER_LOGO), POOP_SHORTCUT_NONE);
}

// What these keys do together with Super and more: left, down, up, right.
static void expect_directions(
	const uint32_t keys[4], unsigned more, enum poop_shortcut first) {
	for (int i = 0; i < 4; i++)
		assert_int_equal(poop_shortcut_find(keys[i], POOP_MODIFIER_LOGO | more),
			(int)first + i);
}

static const uint32_t letters[4] = {'h', 'j', 'k', 'l'};
static const uint32_t arrows[4] = {LEFT, DOWN, UP, RIGHT};

POOP_TEST(shortcut_find, normal, letters_are_directions) {
	expect_directions(letters, 0, POOP_SHORTCUT_FOCUS_LEFT);
	expect_directions(letters, POOP_MODIFIER_SHIFT, POOP_SHORTCUT_MOVE_LEFT);
	expect_directions(letters, POOP_MODIFIER_CTRL, POOP_SHORTCUT_PUSH_LEFT);
}

POOP_TEST(shortcut_find, normal, chooses_where_the_next_window_goes) {
	assert_int_equal(poop_shortcut_find('b', POOP_MODIFIER_LOGO),
		POOP_SHORTCUT_SPLIT_BESIDE);
	assert_int_equal(
		poop_shortcut_find('v', POOP_MODIFIER_LOGO), POOP_SHORTCUT_SPLIT_BELOW);
}

// Those of i3 and Sway.
POOP_TEST(shortcut_find, normal, space_is_about_floating_windows) {
	assert_int_equal(poop_shortcut_find(' ', POOP_MODIFIER_LOGO),
		POOP_SHORTCUT_SWITCH_FOCUS);
	assert_int_equal(
		poop_shortcut_find(' ', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT),
		POOP_SHORTCUT_TOGGLE_FLOATING);
	assert_int_equal(poop_shortcut_find(' ', 0), POOP_SHORTCUT_NONE);
}

// For those who have them.
POOP_TEST(shortcut_find, normal, f_is_for_fullscreen) {
	assert_int_equal(poop_shortcut_find('f', POOP_MODIFIER_LOGO),
		POOP_SHORTCUT_TOGGLE_FULLSCREEN);
	assert_int_equal(poop_shortcut_find('f', 0), POOP_SHORTCUT_NONE);
}

POOP_TEST(shortcut_find, edge, arrows_do_the_same) {
	expect_directions(arrows, 0, POOP_SHORTCUT_FOCUS_LEFT);
	expect_directions(arrows, POOP_MODIFIER_SHIFT, POOP_SHORTCUT_MOVE_LEFT);
	expect_directions(arrows, POOP_MODIFIER_CTRL, POOP_SHORTCUT_PUSH_LEFT);
}

// Apps have shortcuts, too. And nobody should log out by accident.
POOP_TEST(shortcut_find, edge, one_modifier_more_is_another_one) {
	assert_int_equal(
		poop_shortcut_find('q', POOP_MODIFIER_LOGO), POOP_SHORTCUT_CLOSE);
	static const unsigned more[] = {POOP_MODIFIER_CTRL, POOP_MODIFIER_ALT};
	for (int i = 0; i < 2; i++) {
		assert_int_equal(poop_shortcut_find('q', POOP_MODIFIER_LOGO | more[i]),
			POOP_SHORTCUT_NONE);
		assert_int_equal(
			poop_shortcut_find(
				'q', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT | more[i]),
			POOP_SHORTCUT_NONE);
		assert_int_equal(
			poop_shortcut_find(RETURN, POOP_MODIFIER_LOGO | more[i]),
			POOP_SHORTCUT_NONE);
	}
}

// Whether these modifiers and a key of a 60 % keyboard are enough. That has no
// arrows, F keys, number pad or media keys, and often no key for a backtick.
static bool is_within_reach(enum poop_shortcut shortcut) {
	static const uint32_t others[] = {RETURN, TAB, BACKSPACE, ESCAPE};
	for (unsigned modifiers = 0; modifiers < 16; modifiers++) {
		for (uint32_t key = ' '; key <= '~'; key++)
			if (key != '`' && poop_shortcut_find(key, modifiers) == shortcut)
				return true;
		for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
			if (poop_shortcut_find(others[i], modifiers) == shortcut)
				return true;
	}
	return false;
}

// Until shortcuts can be configured, nobody may need a larger one.
POOP_TEST(shortcut_find, edge, a_small_keyboard_is_enough) {
	for (int i = POOP_SHORTCUT_NONE + 1; i <= POOP_SHORTCUT_QUIT; i++)
		assert_true(is_within_reach((enum poop_shortcut)i));
}

POOP_TEST(shortcut_find, edge, a_small_keyboard_can_arrange_windows) {
	for (int i = POOP_SHORTCUT_QUIT + 1; i <= POOP_SHORTCUT_SPLIT_BELOW; i++)
		assert_true(is_within_reach((enum poop_shortcut)i));
}

POOP_TEST(shortcut_find, edge, a_small_keyboard_can_let_windows_float) {
	assert_true(is_within_reach(POOP_SHORTCUT_TOGGLE_FLOATING));
	assert_true(is_within_reach(POOP_SHORTCUT_SWITCH_FOCUS));
}

// What the digits do together with these modifiers.
static void expect_workspaces(unsigned modifiers, enum poop_shortcut first) {
	for (int i = 0; i < 9; i++) {
		uint32_t digit = (uint32_t)('1' + i);
		assert_int_equal(poop_shortcut_find(digit, modifiers), (int)first + i);
	}
}

POOP_TEST(shortcut_workspaces, normal, digits_show_them) {
	expect_workspaces(POOP_MODIFIER_LOGO, POOP_SHORTCUT_WORKSPACE_1);
}

POOP_TEST(shortcut_workspaces, normal, with_shift_the_window_goes_there) {
	expect_workspaces(
		POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, POOP_SHORTCUT_SEND_1);
}

POOP_TEST(shortcut_workspaces, edge, a_small_keyboard_is_enough) {
	for (int i = POOP_SHORTCUT_WORKSPACE_1; i <= POOP_SHORTCUT_SEND_9; i++)
		assert_true(is_within_reach((enum poop_shortcut)i));
}

// There is no workspace 0, and browsers use Alt and Ctrl for their tabs.
POOP_TEST(shortcut_workspaces, failure, leaves_the_others_to_apps) {
	assert_int_equal(
		poop_shortcut_find('1', POOP_MODIFIER_LOGO), POOP_SHORTCUT_WORKSPACE_1);
	assert_int_equal(
		poop_shortcut_find('0', POOP_MODIFIER_LOGO), POOP_SHORTCUT_NONE);
	static const unsigned others[] = {0, POOP_MODIFIER_SHIFT, POOP_MODIFIER_ALT,
		POOP_MODIFIER_CTRL, POOP_MODIFIER_LOGO | POOP_MODIFIER_ALT,
		POOP_MODIFIER_LOGO | POOP_MODIFIER_CTRL};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		assert_int_equal(
			poop_shortcut_find('1', others[i]), POOP_SHORTCUT_NONE);
}

// As on every other desktop and on the console.
POOP_TEST(shortcut_ttys, normal, f_keys_show_them) {
	const unsigned modifiers = POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT;
	for (int i = 0; i < 12; i++) {
		uint32_t key = (uint32_t)(F1 + i);
		assert_int_equal(
			poop_shortcut_find(key, modifiers), (int)POOP_SHORTCUT_TTY_1 + i);
	}
}

POOP_TEST(shortcut_ttys, edge, a_small_keyboard_reaches_nine) {
	expect_workspaces(
		POOP_MODIFIER_LOGO | POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT,
		POOP_SHORTCUT_TTY_1);
	for (int i = POOP_SHORTCUT_TTY_1; i <= POOP_SHORTCUT_TTY_9; i++)
		assert_true(is_within_reach((enum poop_shortcut)i));
}

POOP_TEST(shortcut_ttys, failure, leaves_the_others_to_apps) {
	assert_int_equal(
		poop_shortcut_find(F1, POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT),
		POOP_SHORTCUT_TTY_1);
	assert_int_equal(
		poop_shortcut_find(F1 + 12, POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT),
		POOP_SHORTCUT_NONE);
	assert_int_equal(
		poop_shortcut_find('1', POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT),
		POOP_SHORTCUT_NONE);
	static const unsigned others[] = {0, POOP_MODIFIER_CTRL, POOP_MODIFIER_ALT,
		POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT | POOP_MODIFIER_SHIFT};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		assert_int_equal(poop_shortcut_find(F1, others[i]), POOP_SHORTCUT_NONE);
}

// Without Super, they belong to Vim and the like.
POOP_TEST(shortcut_find, failure, leaves_letters_and_arrows_to_apps) {
	expect_directions(letters, 0, POOP_SHORTCUT_FOCUS_LEFT);
	static const unsigned others[] = {0, POOP_MODIFIER_SHIFT,
		POOP_MODIFIER_CTRL, POOP_MODIFIER_ALT,
		POOP_MODIFIER_LOGO | POOP_MODIFIER_ALT,
		POOP_MODIFIER_LOGO | POOP_MODIFIER_CTRL | POOP_MODIFIER_SHIFT};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		for (int key = 0; key < 4; key++) {
			assert_int_equal(poop_shortcut_find(letters[key], others[i]),
				POOP_SHORTCUT_NONE);
			assert_int_equal(
				poop_shortcut_find(arrows[key], others[i]), POOP_SHORTCUT_NONE);
		}
}

POOP_TEST(shortcut_find, failure, leaves_other_keys_to_apps) {
	assert_int_equal(
		poop_shortcut_find(RETURN, POOP_MODIFIER_LOGO), POOP_SHORTCUT_TERMINAL);
	assert_int_equal(poop_shortcut_find(RETURN, 0), POOP_SHORTCUT_NONE);
	assert_int_equal(
		poop_shortcut_find('q', POOP_MODIFIER_CTRL), POOP_SHORTCUT_NONE);
	assert_int_equal(
		poop_shortcut_find('w', POOP_MODIFIER_LOGO), POOP_SHORTCUT_NONE);
	assert_int_equal(
		poop_shortcut_find(0, POOP_MODIFIER_LOGO), POOP_SHORTCUT_NONE);
	assert_int_equal(
		poop_shortcut_find(UINT32_MAX, POOP_MODIFIER_LOGO), POOP_SHORTCUT_NONE);
}

POOP_TEST(shortcut_is_meant, normal, logging_out_takes_two_presses) {
	struct poop_shortcut_guard guard = {0};
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5000));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5300));
}

POOP_TEST(shortcut_is_meant, normal, the_others_take_one) {
	struct poop_shortcut_guard guard = {0};
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_CLOSE, 5000));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_TERMINAL, 5000));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_TTY_12, 5000));
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5000));
}

// Right after the computer has started, the clock is close to 0.
POOP_TEST(shortcut_is_meant, edge, two_seconds_are_the_limit) {
	struct poop_shortcut_guard guard = {0};
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 0));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 2000));
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 2001));
	// Too late, so this is a first press again.
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 4002));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 4003));
}

POOP_TEST(shortcut_is_meant, failure, another_one_in_between_starts_over) {
	struct poop_shortcut_guard guard = {0};
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5000));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_CLOSE, 5100));
	assert_false(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5200));
	assert_true(poop_shortcut_is_meant(&guard, POOP_SHORTCUT_QUIT, 5300));
}

POOP_TEST(grip, normal, super_and_a_button_move_or_resize) {
	assert_int_equal(poop_shortcut_find_grip(BUTTON_LEFT, POOP_MODIFIER_LOGO),
		POOP_GRIP_MOVE);
	assert_int_equal(poop_shortcut_find_grip(BUTTON_RIGHT, POOP_MODIFIER_LOGO),
		POOP_GRIP_RESIZE);
}

// So that apps can use the others.
POOP_TEST(grip, edge, only_with_super_alone) {
	static const unsigned more[] = {
		POOP_MODIFIER_SHIFT, POOP_MODIFIER_CTRL, POOP_MODIFIER_ALT};
	for (size_t i = 0; i < sizeof(more) / sizeof(more[0]); i++) {
		assert_int_equal(
			poop_shortcut_find_grip(BUTTON_LEFT, POOP_MODIFIER_LOGO | more[i]),
			POOP_GRIP_NONE);
		assert_int_equal(
			poop_shortcut_find_grip(BUTTON_LEFT, more[i]), POOP_GRIP_NONE);
	}
	assert_int_equal(poop_shortcut_find_grip(BUTTON_LEFT, POOP_MODIFIER_LOGO),
		POOP_GRIP_MOVE);
}

POOP_TEST(grip, failure, leaves_other_clicks_to_apps) {
	assert_int_equal(poop_shortcut_find_grip(BUTTON_LEFT, 0), POOP_GRIP_NONE);
	assert_int_equal(poop_shortcut_find_grip(BUTTON_RIGHT, 0), POOP_GRIP_NONE);
	assert_int_equal(poop_shortcut_find_grip(BUTTON_MIDDLE, POOP_MODIFIER_LOGO),
		POOP_GRIP_NONE);
	assert_int_equal(
		poop_shortcut_find_grip(0, POOP_MODIFIER_LOGO), POOP_GRIP_NONE);
	assert_int_equal(poop_shortcut_find_grip(BUTTON_RIGHT, POOP_MODIFIER_LOGO),
		POOP_GRIP_RESIZE);
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(shortcut_find, normal, knows_the_default_ones),
		POOP_CASE(shortcut_find, normal, logging_out_is_far_from_closing),
		POOP_CASE(shortcut_find, normal, letters_are_directions),
		POOP_CASE(shortcut_find, normal, chooses_where_the_next_window_goes),
		POOP_CASE(shortcut_find, normal, space_is_about_floating_windows),
		POOP_CASE(shortcut_find, normal, f_is_for_fullscreen),
		POOP_CASE(shortcut_find, edge, arrows_do_the_same),
		POOP_CASE(shortcut_find, edge, one_modifier_more_is_another_one),
		POOP_CASE(shortcut_find, edge, a_small_keyboard_is_enough),
		POOP_CASE(shortcut_find, edge, a_small_keyboard_can_arrange_windows),
		POOP_CASE(shortcut_find, edge, a_small_keyboard_can_let_windows_float),
		POOP_CASE(shortcut_workspaces, normal, digits_show_them),
		POOP_CASE(
			shortcut_workspaces, normal, with_shift_the_window_goes_there),
		POOP_CASE(shortcut_workspaces, edge, a_small_keyboard_is_enough),
		POOP_CASE(shortcut_workspaces, failure, leaves_the_others_to_apps),
		POOP_CASE(shortcut_ttys, normal, f_keys_show_them),
		POOP_CASE(shortcut_ttys, edge, a_small_keyboard_reaches_nine),
		POOP_CASE(shortcut_ttys, failure, leaves_the_others_to_apps),
		POOP_CASE(shortcut_find, failure, leaves_letters_and_arrows_to_apps),
		POOP_CASE(shortcut_find, failure, leaves_other_keys_to_apps),
		POOP_CASE(shortcut_is_meant, normal, logging_out_takes_two_presses),
		POOP_CASE(shortcut_is_meant, normal, the_others_take_one),
		POOP_CASE(shortcut_is_meant, edge, two_seconds_are_the_limit),
		POOP_CASE(
			shortcut_is_meant, failure, another_one_in_between_starts_over),
		POOP_CASE(grip, normal, super_and_a_button_move_or_resize),
		POOP_CASE(grip, edge, only_with_super_alone),
		POOP_CASE(grip, failure, leaves_other_clicks_to_apps),
	};
	return POOP_RUN(cases);
}
