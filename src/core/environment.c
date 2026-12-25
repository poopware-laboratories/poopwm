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

// systemd sets most of these for us. The folder is that of our own process.
static bool is_about_us(const char *assignment) {
	static const char *const names[] = {"CREDENTIALS_DIRECTORY",
		"INVOCATION_ID", "JOURNAL_STREAM", "LISTEN_FDNAMES", "LISTEN_FDS",
		"LISTEN_PID", "LISTEN_PIDFDID", "MAINPID", "MAINPIDFDID", "MANAGERPID",
		"MANAGERPIDFDID", "MEMORY_PRESSURE_WATCH", "MEMORY_PRESSURE_WRITE",
		"NOTIFY_SOCKET", "OLDPWD", "PWD", "SYSTEMD_EXEC_PID", "WATCHDOG_PID",
		"WATCHDOG_USEC", "_"};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if (has_name(assignment, names[i]))
			return true;
	return false;
}

static bool is_letter(char character) {
	return (character >= 'a' && character <= 'z') ||
		(character >= 'A' && character <= 'Z') || character == '_';
}

// Returns the value, or NULL if a shell could not have such a variable.
static const char *find_value(const char *assignment) {
	const char *at = assignment;
	while (is_letter(*at) || (at != assignment && *at >= '0' && *at <= '9'))
		at++;
	return at != assignment && *at == '=' ? at + 1 : NULL;
}

// The length of the character at the start of text, or 0 if it is none.
static size_t character_length(const unsigned char *text) {
	if (text[0] < 0x80)
		return 1;
	// By length: the first byte without its data, and the smallest character.
	static const struct {
		unsigned mask;
		unsigned start;
		unsigned smallest;
	} kinds[] = {
		{0xe0, 0xc0, 0x80}, {0xf0, 0xe0, 0x800}, {0xf8, 0xf0, 0x10000}};
	for (size_t i = 0; i < sizeof(kinds) / sizeof(kinds[0]); i++) {
		if ((text[0] & kinds[i].mask) != kinds[i].start)
			continue;
		size_t length = i + 2;
		unsigned character = text[0] & ~kinds[i].mask;
		for (size_t j = 1; j < length; j++) {
			if ((text[j] & 0xc0U) != 0x80)
				return 0; // the end of the text, too
			character = character * 64 + (text[j] & 0x3fU);
		}
		bool is_surrogate = character >= 0xd800 && character <= 0xdfff;
		bool is_reserved = (character >= 0xfdd0 && character <= 0xfdef) ||
			(character & 0xfffeU) == 0xfffe;
		bool fits = character >= kinds[i].smallest && character <= 0x10ffff;
		return fits && !is_surrogate && !is_reserved ? length : 0;
	}
	return 0;
}

static bool is_utf8(const char *text) {
	const unsigned char *at = (const unsigned char *)text;
	while (*at != '\0') {
		size_t length = character_length(at);
		if (length == 0)
			return false;
		at += length;
	}
	return true;
}

static bool has_same_name(
	char *const *environment, size_t count, const char *assignment) {
	size_t length = strcspn(assignment, "=") + 1;
	for (size_t i = 0; i < count; i++)
		if (strncmp(environment[i], assignment, length) == 0)
			return true;
	return false;
}

void poop_environment_reduce_for_unit(char **environment) {
	size_t count = 0;
	for (size_t i = 0; environment[i] != NULL; i++) {
		const char *value = find_value(environment[i]);
		if (value != NULL && is_utf8(value) && !is_about_us(environment[i]) &&
			!has_same_name(environment, count, environment[i]))
			environment[count++] = environment[i];
	}
	environment[count] = NULL;
}
