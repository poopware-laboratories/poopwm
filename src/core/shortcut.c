#include "poopwm/core/shortcut.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Keysyms of keys that are not a character. They never change.
enum {
	RETURN = 0xff0d,
	ARROW_LEFT = 0xff51,
	ARROW_UP = 0xff52,
	ARROW_RIGHT = 0xff53,
	ARROW_DOWN = 0xff54,
	F1 = 0xffbe, // the others follow
};

// How long a shortcut that takes two presses waits for the second one.
enum { PATIENCE_MS = 2000 };

// As in linux/input-event-codes.h, which other systems lack.
enum {
	BUTTON_LEFT = 0x110,
	BUTTON_RIGHT = 0x111,
};

// What a key does with Super alone, with Shift as well, or with Ctrl as well.
#define POOP_DIRECTION_KEY(symbol, side) \
	{symbol, POOP_MODIFIER_LOGO, POOP_SHORTCUT_FOCUS_##side}, \
		{symbol, POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, \
			POOP_SHORTCUT_MOVE_##side}, \
	{ \
		symbol, POOP_MODIFIER_LOGO | POOP_MODIFIER_CTRL, \
			POOP_SHORTCUT_PUSH_##side \
	}

// Super shows a workspace, and with Shift, the window goes there.
#define POOP_WORKSPACE_KEY(number) \
	{'0' + (number), POOP_MODIFIER_LOGO, POOP_SHORTCUT_WORKSPACE_##number}, { \
		'0' + (number), POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, \
			POOP_SHORTCUT_SEND_##number \
	}

#define POOP_TTY_KEY(number) \
	{F1 + (number) - 1, POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT, \
		POOP_SHORTCUT_TTY_##number}

// The same for keyboards without F keys.
#define POOP_TTY_DIGIT(number) \
	{'0' + (number), \
		POOP_MODIFIER_LOGO | POOP_MODIFIER_CTRL | POOP_MODIFIER_ALT, \
		POOP_SHORTCUT_TTY_##number}

static const struct {
	uint32_t symbol;
	unsigned modifiers;
	enum poop_shortcut shortcut;
} defaults[] = {
	{RETURN, POOP_MODIFIER_LOGO, POOP_SHORTCUT_TERMINAL},
	{'q', POOP_MODIFIER_LOGO, POOP_SHORTCUT_CLOSE},
	{'q', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, POOP_SHORTCUT_CLOSE},
	{'e', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, POOP_SHORTCUT_QUIT},
	POOP_DIRECTION_KEY('h', LEFT),
	POOP_DIRECTION_KEY('j', DOWN),
	POOP_DIRECTION_KEY('k', UP),
	POOP_DIRECTION_KEY('l', RIGHT),
	POOP_DIRECTION_KEY(ARROW_LEFT, LEFT),
	POOP_DIRECTION_KEY(ARROW_DOWN, DOWN),
	POOP_DIRECTION_KEY(ARROW_UP, UP),
	POOP_DIRECTION_KEY(ARROW_RIGHT, RIGHT),
	{'b', POOP_MODIFIER_LOGO, POOP_SHORTCUT_SPLIT_BESIDE},
	{'v', POOP_MODIFIER_LOGO, POOP_SHORTCUT_SPLIT_BELOW},
	{' ', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT,
		POOP_SHORTCUT_TOGGLE_FLOATING},
	{' ', POOP_MODIFIER_LOGO, POOP_SHORTCUT_SWITCH_FOCUS},
	{'f', POOP_MODIFIER_LOGO, POOP_SHORTCUT_TOGGLE_FULLSCREEN},
	POOP_WORKSPACE_KEY(1),
	POOP_WORKSPACE_KEY(2),
	POOP_WORKSPACE_KEY(3),
	POOP_WORKSPACE_KEY(4),
	POOP_WORKSPACE_KEY(5),
	POOP_WORKSPACE_KEY(6),
	POOP_WORKSPACE_KEY(7),
	POOP_WORKSPACE_KEY(8),
	POOP_WORKSPACE_KEY(9),
	POOP_TTY_KEY(1),
	POOP_TTY_KEY(2),
	POOP_TTY_KEY(3),
	POOP_TTY_KEY(4),
	POOP_TTY_KEY(5),
	POOP_TTY_KEY(6),
	POOP_TTY_KEY(7),
	POOP_TTY_KEY(8),
	POOP_TTY_KEY(9),
	POOP_TTY_KEY(10),
	POOP_TTY_KEY(11),
	POOP_TTY_KEY(12),
	POOP_TTY_DIGIT(1),
	POOP_TTY_DIGIT(2),
	POOP_TTY_DIGIT(3),
	POOP_TTY_DIGIT(4),
	POOP_TTY_DIGIT(5),
	POOP_TTY_DIGIT(6),
	POOP_TTY_DIGIT(7),
	POOP_TTY_DIGIT(8),
	POOP_TTY_DIGIT(9),
};

enum poop_shortcut poop_shortcut_find(uint32_t symbol, unsigned modifiers) {
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++)
		if (defaults[i].symbol == symbol && defaults[i].modifiers == modifiers)
			return defaults[i].shortcut;
	return POOP_SHORTCUT_NONE;
}

bool poop_shortcut_is_meant(struct poop_shortcut_guard *guard,
	enum poop_shortcut shortcut, int64_t now_ms) {
	bool is_second =
		guard->is_waiting && now_ms - guard->since_ms <= PATIENCE_MS;
	bool is_meant = shortcut != POOP_SHORTCUT_QUIT || is_second;
	guard->is_waiting = !is_meant;
	guard->since_ms = now_ms;
	return is_meant;
}

enum poop_grip poop_shortcut_find_grip(uint32_t button, unsigned modifiers) {
	if (modifiers != POOP_MODIFIER_LOGO)
		return POOP_GRIP_NONE;
	if (button == BUTTON_LEFT)
		return POOP_GRIP_MOVE;
	return button == BUTTON_RIGHT ? POOP_GRIP_RESIZE : POOP_GRIP_NONE;
}
