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
};

POOP_TEST(shortcut_find, normal, knows_the_default_ones) {
	assert_int_equal(
		poop_shortcut_find(RETURN, POOP_MODIFIER_LOGO), POOP_SHORTCUT_TERMINAL);
	assert_int_equal(
		poop_shortcut_find('q', POOP_MODIFIER_LOGO), POOP_SHORTCUT_CLOSE);
	assert_int_equal(
		poop_shortcut_find('q', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT),
		POOP_SHORTCUT_QUIT);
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

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(shortcut_find, normal, knows_the_default_ones),
		POOP_CASE(shortcut_find, edge, one_modifier_more_is_another_one),
		POOP_CASE(shortcut_find, edge, a_small_keyboard_is_enough),
		POOP_CASE(shortcut_find, failure, leaves_other_keys_to_apps),
	};
	return POOP_RUN(cases);
}
