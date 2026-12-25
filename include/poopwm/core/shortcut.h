#ifndef POOPWM_CORE_SHORTCUT_H
#define POOPWM_CORE_SHORTCUT_H

#include <stdint.h>

// The modifiers of a shortcut. They can be combined.
#define POOP_MODIFIER_SHIFT 0x1U
#define POOP_MODIFIER_CTRL 0x2U
#define POOP_MODIFIER_ALT 0x4U
#define POOP_MODIFIER_LOGO 0x8U // Super, the Windows key

// All of them have to work on a keyboard of 60 %, without arrows and F keys.
enum poop_shortcut {
	POOP_SHORTCUT_NONE,
	POOP_SHORTCUT_TERMINAL, // Super+Return
	POOP_SHORTCUT_CLOSE, // Super+Q, the focused window
	POOP_SHORTCUT_QUIT, // Super+Shift+Q, logs out. Keep this one last
};

// Finds what a key does while these modifiers are held. They must match
// exactly, so that apps can use the other combinations.
//
// symbol is the X11 keysym that the key has without any modifiers. Those of
// ASCII characters are the characters themselves.
enum poop_shortcut poop_shortcut_find(uint32_t symbol, unsigned modifiers);

#endif
