#include "poopwm/core/shortcut.h"

#include <stdint.h>

enum poop_shortcut poop_shortcut_find(uint32_t symbol, unsigned modifiers) {
	(void)symbol;
	(void)modifiers;
	return POOP_SHORTCUT_NONE;
}
