#include "poopwm/core/check.h"

#include <stdbool.h>

bool poop_check_describe(const struct poop_check_facts *facts,
	struct poop_check_line lines[POOP_CHECK_LINES]) {
	(void)facts;
	for (int i = 0; i < POOP_CHECK_LINES; i++)
		lines[i] = (struct poop_check_line){
			.level = POOP_CHECK_GOOD, .subject = "", .text = ""};
	return false;
}

const char *poop_check_level_name(enum poop_check_level level) {
	(void)level;
	return "";
}
