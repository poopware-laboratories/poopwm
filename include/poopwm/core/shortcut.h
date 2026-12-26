#ifndef POOPWM_CORE_SHORTCUT_H
#define POOPWM_CORE_SHORTCUT_H

#include <stdbool.h>
#include <stdint.h>

// The modifiers of a shortcut. They can be combined.
#define POOP_MODIFIER_SHIFT 0x1U
#define POOP_MODIFIER_CTRL 0x2U
#define POOP_MODIFIER_ALT 0x4U
#define POOP_MODIFIER_LOGO 0x8U // Super, the Windows key

// All of them have to work on a keyboard of 60 %, without arrows and F keys.
// The only exceptions are the last three TTYs, which hardly anybody uses.
enum poop_shortcut {
	POOP_SHORTCUT_NONE,
	POOP_SHORTCUT_TERMINAL, // Super+Return
	POOP_SHORTCUT_CLOSE, // Super+Q, also with Shift, the focused window
	POOP_SHORTCUT_QUIT, // Super+Shift+E, twice, logs out
	// Super and H, J, K or L, as in Vim, or an arrow: where the focus goes
	POOP_SHORTCUT_FOCUS_LEFT,
	POOP_SHORTCUT_FOCUS_DOWN,
	POOP_SHORTCUT_FOCUS_UP,
	POOP_SHORTCUT_FOCUS_RIGHT,
	// The same with Shift: where the window goes
	POOP_SHORTCUT_MOVE_LEFT,
	POOP_SHORTCUT_MOVE_DOWN,
	POOP_SHORTCUT_MOVE_UP,
	POOP_SHORTCUT_MOVE_RIGHT,
	// The same with Ctrl: where a border of the window goes
	POOP_SHORTCUT_PUSH_LEFT,
	POOP_SHORTCUT_PUSH_DOWN,
	POOP_SHORTCUT_PUSH_UP,
	POOP_SHORTCUT_PUSH_RIGHT,
	POOP_SHORTCUT_SPLIT_BESIDE, // Super+B, for the next window
	POOP_SHORTCUT_SPLIT_BELOW, // Super+V
	POOP_SHORTCUT_TOGGLE_FLOATING, // Super+Shift+Space, the focused window
	POOP_SHORTCUT_SWITCH_FOCUS, // Super+Space, to the floating ones and back
	POOP_SHORTCUT_TOGGLE_FULLSCREEN, // Super+F, the focused window
	// Super and a digit: which workspace the monitor shows
	POOP_SHORTCUT_WORKSPACE_1,
	POOP_SHORTCUT_WORKSPACE_2,
	POOP_SHORTCUT_WORKSPACE_3,
	POOP_SHORTCUT_WORKSPACE_4,
	POOP_SHORTCUT_WORKSPACE_5,
	POOP_SHORTCUT_WORKSPACE_6,
	POOP_SHORTCUT_WORKSPACE_7,
	POOP_SHORTCUT_WORKSPACE_8,
	POOP_SHORTCUT_WORKSPACE_9,
	// The same with Shift: where the focused window goes
	POOP_SHORTCUT_SEND_1,
	POOP_SHORTCUT_SEND_2,
	POOP_SHORTCUT_SEND_3,
	POOP_SHORTCUT_SEND_4,
	POOP_SHORTCUT_SEND_5,
	POOP_SHORTCUT_SEND_6,
	POOP_SHORTCUT_SEND_7,
	POOP_SHORTCUT_SEND_8,
	POOP_SHORTCUT_SEND_9,
	// Ctrl, Alt and an F key: which TTY the computer shows. Up to 9, a digit
	// does the same together with Super.
	POOP_SHORTCUT_TTY_1,
	POOP_SHORTCUT_TTY_2,
	POOP_SHORTCUT_TTY_3,
	POOP_SHORTCUT_TTY_4,
	POOP_SHORTCUT_TTY_5,
	POOP_SHORTCUT_TTY_6,
	POOP_SHORTCUT_TTY_7,
	POOP_SHORTCUT_TTY_8,
	POOP_SHORTCUT_TTY_9,
	POOP_SHORTCUT_TTY_10,
	POOP_SHORTCUT_TTY_11,
	POOP_SHORTCUT_TTY_12,
};

// Finds what a key does while these modifiers are held. They must match
// exactly, so that apps can use the other combinations.
//
// symbol is the X11 keysym that the key has without any modifiers. Those of
// ASCII characters are the characters themselves.
enum poop_shortcut poop_shortcut_find(uint32_t symbol, unsigned modifiers);

// Remembers the first press of a shortcut that takes two. Starts out empty.
struct poop_shortcut_guard {
	bool is_waiting; // for the second press
	int64_t since_ms;
};

// Whether to do what this shortcut stands for. Logging out ends every app, so
// it takes a second press within two seconds, with no other shortcut in
// between. All others are meant at once.
//
// Call it for every shortcut. now_ms is the time of any clock that never goes
// back.
bool poop_shortcut_is_meant(struct poop_shortcut_guard *guard,
	enum poop_shortcut shortcut, int64_t now_ms);

// What the mouse does with the window below it while a button is held.
enum poop_grip {
	POOP_GRIP_NONE,
	POOP_GRIP_MOVE, // Super and the left button
	POOP_GRIP_RESIZE, // Super and the right button
};

// Finds what a mouse button does while these modifiers are held. They must
// match exactly, too. The numbers of buttons are those of Linux.
enum poop_grip poop_shortcut_find_grip(uint32_t button, unsigned modifiers);

#endif
