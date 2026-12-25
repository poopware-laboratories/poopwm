#include "poopwm/core/environment.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

static bool has_name(const char *assignment, const char *name) {
	size_t length = strlen(name);
	return strncmp(assignment, name, length) == 0 && assignment[length] == '=';
}

static bool is_replaced(
	const char *assignment, const struct poop_announcement *changes) {
	for (size_t i = 0; i < changes->set_count; i++)
		if (has_name(assignment, changes->set[i].name))
			return true;
	for (size_t i = 0; i < changes->unset_count; i++)
		if (has_name(assignment, changes->unset[i]))
			return true;
	return false;
}

enum poop_error poop_environment_create(char *const *base,
	const struct poop_announcement *changes, char ***environment) {
	*environment = NULL;
	size_t slots = changes->set_count + 1;
	for (size_t i = 0; base[i] != NULL; i++)
		slots++;
	size_t text_size = 0;
	for (size_t i = 0; i < changes->set_count; i++)
		text_size += strlen(changes->set[i].name) + 1 +
			strlen(changes->set[i].value) + 1;
	// One block: first the pointers, then the new strings.
	char **block = (char **)malloc(slots * sizeof(*block) + text_size);
	if (block == NULL)
		return POOP_ERR_MEMORY;
	size_t count = 0;
	for (size_t i = 0; base[i] != NULL; i++)
		if (!is_replaced(base[i], changes))
			block[count++] = base[i];
	char *text = (char *)(block + slots);
	for (size_t i = 0; i < changes->set_count; i++) {
		size_t name = strlen(changes->set[i].name);
		size_t value = strlen(changes->set[i].value);
		block[count++] = text;
		memcpy(text, changes->set[i].name, name);
		text[name] = '=';
		memcpy(text + name + 1, changes->set[i].value, value + 1);
		text += name + 1 + value + 1;
	}
	block[count] = NULL;
	*environment = block;
	return POOP_OK;
}

void poop_environment_reduce_for_unit(char **environment) { (void)environment; }
