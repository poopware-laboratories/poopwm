#include "poopwm/core/x11_formats.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>

static const char utf8_name[] = "UTF8_STRING";
static const char utf8_type[] = "text/plain;charset=utf-8";
static const char plain_type[] = "text/plain";

static bool find(
	const char *wanted, const char *const *all, size_t count, size_t *pick) {
	for (size_t i = 0; i < count; i++) {
		if (strcasecmp(all[i], wanted) != 0)
			continue;
		*pick = i;
		return true;
	}
	return false;
}

static bool find_utf8(const char *const *all, size_t count, size_t *pick) {
	return find(utf8_type, all, count, pick) ||
		find(utf8_name, all, count, pick);
}

// Some Wayland apps don't say that their text is UTF-8. It nearly always is.
static bool find_text(const char *const *types, size_t count, size_t *pick) {
	return find_utf8(types, count, pick) ||
		find(plain_type, types, count, pick);
}

size_t poop_x11_format_names(
	const char *const *types, size_t count, const char **names, size_t size) {
	size_t used = 0;
	size_t pick = 0;
	if (size > 0 && find_text(types, count, &pick))
		names[used++] = utf8_name;
	for (size_t i = 0; i < count && used < size; i++)
		if (!find(types[i], names, used, &pick))
			names[used++] = types[i];
	return used;
}

bool poop_x11_format_pick(
	const char *name, const char *const *types, size_t count, size_t *pick) {
	if (find(name, types, count, pick))
		return true;
	bool is_text =
		strcmp(name, utf8_name) == 0 || strcasecmp(name, utf8_type) == 0;
	return is_text && find_text(types, count, pick);
}

static bool is_plain(const char *type) {
	return strcasecmp(type, utf8_type) == 0 ||
		strcasecmp(type, plain_type) == 0;
}

struct list {
	struct poop_x11_format *formats;
	size_t used;
	size_t size;
};

static void add(struct list *list, const char *type, size_t name) {
	for (size_t i = 0; i < list->used; i++)
		if (strcasecmp(list->formats[i].type, type) == 0)
			return;
	if (list->used < list->size)
		list->formats[list->used++] =
			(struct poop_x11_format){.type = type, .name = name};
}

size_t poop_x11_format_types(const char *const *names, size_t count,
	struct poop_x11_format *formats, size_t size) {
	struct list list = {.formats = formats, .size = size};
	size_t text = 0;
	bool is_utf8 = find(utf8_name, names, count, &text) ||
		find(utf8_type, names, count, &text);
	for (size_t i = 0; i < count; i++)
		if (strchr(names[i], '/') != NULL && !(is_utf8 && is_plain(names[i])))
			add(&list, names[i], i);
	if (is_utf8) {
		add(&list, utf8_type, text);
		add(&list, plain_type, text); // some apps know only this one
	}
	return list.used;
}
