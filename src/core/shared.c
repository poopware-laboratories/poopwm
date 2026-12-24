#include "poopwm/core/shared.h"

#include <stdbool.h>

bool poop_shared_is_ours(const struct poop_shared_facts *facts) {
	return !facts->inside_another && !facts->display_answers &&
		!facts->graphical_session_active;
}
