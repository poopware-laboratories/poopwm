#include "poopwm/core/proc_stat.h"

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// "42 (name) S 17 ...". The name can hold anything, also brackets, but what
// comes after it can't.
bool poop_proc_stat_parse(const char *text, struct poop_proc_stat *stat) {
	const char *begin = strchr(text, '(');
	const char *end = strrchr(text, ')');
	if (begin == NULL || end == NULL || end < begin)
		return false;
	size_t length = (size_t)(end - begin) - 1;
	if (length >= sizeof(stat->program) || strlen(end) < sizeof(") S 1") - 1 ||
		end[1] != ' ' || end[3] != ' ')
		return false;
	const char *digits = end + 4;
	char *rest = NULL;
	errno = 0;
	long parent = strtol(digits, &rest, 10);
	if (errno != 0 || rest == digits || *rest != ' ' || parent < 0)
		return false;
	memcpy(stat->program, begin + 1, length);
	stat->program[length] = '\0';
	stat->parent = parent;
	return true;
}
