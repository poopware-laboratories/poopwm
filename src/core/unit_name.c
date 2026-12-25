#include "poopwm/core/unit_name.h"

void poop_unit_name(const char *program, long session, unsigned number,
	char out[static POOP_UNIT_NAME_SIZE]) {
	(void)program;
	(void)session;
	(void)number;
	out[0] = '\0';
}
