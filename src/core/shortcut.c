#include "poopwm/core/shortcut.h"

#include <stddef.h>
#include <stdint.h>

// Keysyms of keys that are not a character. They never change.
enum { RETURN = 0xff0d };

static const struct {
	uint32_t symbol;
	unsigned modifiers;
	enum poop_shortcut shortcut;
} defaults[] = {
	{RETURN, POOP_MODIFIER_LOGO, POOP_SHORTCUT_TERMINAL},
	{'q', POOP_MODIFIER_LOGO, POOP_SHORTCUT_CLOSE},
	{'q', POOP_MODIFIER_LOGO | POOP_MODIFIER_SHIFT, POOP_SHORTCUT_QUIT},
};

enum poop_shortcut poop_shortcut_find(uint32_t symbol, unsigned modifiers) {
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++)
		if (defaults[i].symbol == symbol && defaults[i].modifiers == modifiers)
			return defaults[i].shortcut;
	return POOP_SHORTCUT_NONE;
}
