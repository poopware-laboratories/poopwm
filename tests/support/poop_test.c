#include "poop_test.h"

#include <stdio.h>
#include <stdlib.h>

enum { CASES_MAX = 128 };

int poop_run(const struct CMUnitTest *cases, size_t count) {
	unsigned long first = 0;
	unsigned long step = 1;
	const char *part = getenv("POOP_PART");
	if (part != NULL) {
		char *rest = NULL;
		first = strtoul(part, &rest, 10);
		step = *rest == '/' ? strtoul(rest + 1, NULL, 10) : 0;
	}
	// A part without a case would be a mistake that nobody notices.
	if (first >= step || first >= count || count > CASES_MAX) {
		(void)fprintf(stderr, "cannot run part %s of %zu tests\n",
			part != NULL ? part : "0/1", count);
		return EXIT_FAILURE;
	}
	struct CMUnitTest picked[CASES_MAX];
	size_t picked_count = 0;
	for (size_t i = 0; i < count; i++)
		if (i % step == first)
			picked[picked_count++] = cases[i];
	cmocka_set_message_output(CM_OUTPUT_TAP);
	return _cmocka_run_group_tests("cases", picked, picked_count, NULL, NULL);
}
