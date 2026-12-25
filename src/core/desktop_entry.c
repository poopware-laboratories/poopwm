#include "poopwm/core/desktop_entry.h"

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_LENGTH = 64 * 1024 };

struct slice {
	const char *start;
	size_t length;
};

enum group { GROUP_NONE, GROUP_OURS, GROUP_OTHER };

static bool is_blank(char character) {
	return character == ' ' || character == '\t' || character == '\r';
}

static struct slice trim(struct slice text) {
	while (text.length > 0 && is_blank(text.start[text.length - 1]))
		text.length--;
	while (text.length > 0 && is_blank(text.start[0])) {
		text.start++;
		text.length--;
	}
	return text;
}

static bool equals(struct slice text, const char *other) {
	return text.length == strlen(other) &&
		memcmp(text.start, other, text.length) == 0;
}

static struct slice take_line(struct slice *rest) {
	const char *end = memchr(rest->start, '\n', rest->length);
	struct slice line = *rest;
	if (end != NULL)
		line.length = (size_t)(end - rest->start);
	size_t taken = line.length + (end != NULL ? 1 : 0);
	rest->start += taken;
	rest->length -= taken;
	return trim(line);
}

// Returns 0 if a backslash before this character has no meaning here.
static char resolve(char character) {
	switch (character) {
	case 's':
		return ' ';
	case 'n':
		return '\n';
	case 't':
		return '\t';
	case 'r':
		return '\r';
	case '\\':
		return '\\';
	default:
		return '\0';
	}
}

static char *copy_value(struct slice value) {
	char *copy = malloc(value.length + 1);
	if (copy == NULL)
		return NULL;
	size_t length = 0;
	for (size_t i = 0; i < value.length; i++) {
		char resolved = '\0';
		if (value.start[i] == '\\' && i + 1 < value.length)
			resolved = resolve(value.start[i + 1]);
		if (resolved != '\0')
			i++;
		copy[length++] = resolved != '\0' ? resolved : value.start[i];
	}
	copy[length] = '\0';
	return copy;
}

static enum poop_error set_string(
	struct poop_desktop_entry *entry, struct slice key, struct slice value) {
	const struct {
		const char *key;
		char **target;
	} strings[] = {
		{"Name", &entry->name},
		{"Icon", &entry->icon},
		{"Exec", &entry->exec},
		{"TryExec", &entry->try_exec},
		{"Path", &entry->path},
		{"OnlyShowIn", &entry->only_show_in},
		{"NotShowIn", &entry->not_show_in},
	};
	for (size_t i = 0; i < sizeof(strings) / sizeof(strings[0]); i++) {
		if (!equals(key, strings[i].key))
			continue;
		char *copy = copy_value(value);
		if (copy == NULL)
			return POOP_ERR_MEMORY;
		free(*strings[i].target);
		*strings[i].target = copy;
	}
	return POOP_OK;
}

static enum poop_error read_key(
	struct poop_desktop_entry *entry, struct slice line) {
	const char *sign = memchr(line.start, '=', line.length);
	if (sign == NULL)
		return POOP_ERR_DESKTOP_ENTRY;
	size_t before = (size_t)(sign - line.start);
	struct slice key = trim((struct slice){line.start, before});
	struct slice value =
		trim((struct slice){sign + 1, line.length - before - 1});
	if (key.length == 0)
		return POOP_ERR_DESKTOP_ENTRY;
	if (equals(key, "Type")) {
		entry->has_type = true;
		entry->is_application = equals(value, "Application");
	} else if (equals(key, "Hidden"))
		entry->hidden = equals(value, "true");
	else if (equals(key, "Terminal"))
		entry->terminal = equals(value, "true");
	return set_string(entry, key, value);
}

static enum poop_error read_lines(
	struct poop_desktop_entry *entry, struct slice rest) {
	enum group group = GROUP_NONE;
	bool found = false;
	while (rest.length > 0) {
		struct slice line = take_line(&rest);
		if (line.length == 0 || line.start[0] == '#')
			continue;
		if (line.start[0] == '[') {
			if (line.start[line.length - 1] != ']')
				return POOP_ERR_DESKTOP_ENTRY;
			bool is_ours = equals(line, "[Desktop Entry]");
			group = is_ours ? GROUP_OURS : GROUP_OTHER;
			found = found || is_ours;
			continue;
		}
		if (group == GROUP_NONE)
			return POOP_ERR_DESKTOP_ENTRY;
		enum poop_error error =
			group == GROUP_OURS ? read_key(entry, line) : POOP_OK;
		if (error != POOP_OK)
			return error;
	}
	return found ? POOP_OK : POOP_ERR_DESKTOP_ENTRY;
}

enum poop_error poop_desktop_entry_parse(
	const char *text, size_t length, struct poop_desktop_entry **out) {
	*out = NULL;
	if (length > MAX_LENGTH || memchr(text, '\0', length) != NULL)
		return POOP_ERR_DESKTOP_ENTRY;
	struct poop_desktop_entry *entry = calloc(1, sizeof(*entry));
	if (entry == NULL)
		return POOP_ERR_MEMORY;
	enum poop_error error = read_lines(entry, (struct slice){text, length});
	if (error != POOP_OK) {
		poop_desktop_entry_destroy(entry);
		return error;
	}
	*out = entry;
	return POOP_OK;
}

void poop_desktop_entry_destroy(struct poop_desktop_entry *entry) {
	if (entry == NULL)
		return;
	free(entry->name);
	free(entry->icon);
	free(entry->exec);
	free(entry->try_exec);
	free(entry->path);
	free(entry->only_show_in);
	free(entry->not_show_in);
	free(entry);
}
