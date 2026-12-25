#include "poopwm/core/exec_line.h"

#include "poopwm/core/desktop_entry.h"
#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

// Linux passes no more than this to a program with the usual stack.
enum { MAX_TEXT = 2 * 1024 * 1024 };

static const char icon_option[] = "--icon";

struct line {
	const struct poop_desktop_entry *entry;
	const char *file;
	char **argv; // one block, which has the text after the pointers
	size_t count;
	char *end; // of the text so far
};

static bool is_blank(char character) {
	return character == ' ' || character == '\t' || character == '\n';
}

static void append(struct line *line, const char *text) {
	size_t length = strlen(text);
	memcpy(line->end, text, length);
	line->end += length;
}

static void finish_word(struct line *line, char *word) {
	*line->end++ = '\0';
	line->argv[line->count++] = word;
}

static void add_word(struct line *line, const char *text) {
	char *word = line->end;
	append(line, text);
	finish_word(line, word);
}

// Returns whether there is such a code. We never open files, so the codes for
// them, and those that are not used any more, stand for nothing.
static bool fill_in(struct line *line, char code, bool *exists) {
	const char *text = NULL;
	if (code == '%')
		text = "%";
	else if (code == 'c')
		text = line->entry->name;
	else if (code == 'k')
		text = line->file;
	else if (code == '\0' || strchr("fFuUdDnNvm", code) == NULL)
		return false;
	if (text != NULL) {
		append(line, text);
		*exists = true;
	}
	return true;
}

// Whether a backslash before this character only protects it.
static bool is_protected(char character, char quote) {
	if (quote == '\0')
		return true;
	return quote == '"' && strchr("\"`$\\", character) != NULL;
}

static enum poop_error read_word(struct line *line, const char **rest) {
	const char *at = *rest;
	char *word = line->end;
	bool exists = false; // "" does, %f doesn't
	char quote = '\0';
	for (; *at != '\0' && (quote != '\0' || !is_blank(*at)); at++) {
		if (*at == '%') {
			at++;
			if (!fill_in(line, *at, &exists))
				return POOP_ERR_DESKTOP_ENTRY;
			continue;
		}
		exists = true;
		if (quote == '\0' && (*at == '"' || *at == '\'')) {
			quote = *at;
			continue;
		}
		if (*at == quote) {
			quote = '\0';
			continue;
		}
		if (*at == '\\' && is_protected(at[1], quote))
			at++;
		if (*at == '\0')
			return POOP_ERR_DESKTOP_ENTRY;
		*line->end++ = *at;
	}
	if (quote != '\0')
		return POOP_ERR_DESKTOP_ENTRY;
	if (exists)
		finish_word(line, word);
	*rest = at;
	return POOP_OK;
}

// The only code that stands for two arguments, so it has to be alone.
static bool is_icon(const char *word) {
	return word[0] == '%' && word[1] == 'i' &&
		(word[2] == '\0' || is_blank(word[2]));
}

static enum poop_error read_words(struct line *line) {
	const char *rest = line->entry->exec;
	for (;;) {
		while (is_blank(*rest))
			rest++;
		if (*rest == '\0')
			break;
		if (is_icon(rest)) {
			rest += 2;
			if (line->entry->icon != NULL && line->entry->icon[0] != '\0') {
				add_word(line, icon_option);
				add_word(line, line->entry->icon);
			}
			continue;
		}
		enum poop_error error = read_word(line, &rest);
		if (error != POOP_OK)
			return error;
	}
	line->argv[line->count] = NULL;
	bool has_program = line->count > 0 && line->argv[0][0] != '\0';
	return has_program ? POOP_OK : POOP_ERR_DESKTOP_ENTRY;
}

static size_t length_or_zero(const char *text) {
	return text != NULL ? strlen(text) : 0;
}

// How much text there can be, with the zeros at the end of each argument.
static size_t measure(
	const struct poop_desktop_entry *entry, const char *file) {
	size_t longest = length_or_zero(entry->name);
	size_t others[] = {
		strlen(file), sizeof(icon_option) + length_or_zero(entry->icon) + 1};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		if (others[i] > longest)
			longest = others[i];
	size_t size = strlen(entry->exec) + 1;
	for (const char *at = entry->exec; *at != '\0' && size <= MAX_TEXT; at++)
		if (*at == '%')
			size += longest;
	return size;
}

enum poop_error poop_exec_line_split(
	const struct poop_desktop_entry *entry, const char *file, char ***argv) {
	*argv = NULL;
	if (entry->exec == NULL)
		return POOP_ERR_DESKTOP_ENTRY;
	size_t size = measure(entry, file);
	if (size > MAX_TEXT)
		return POOP_ERR_DESKTOP_ENTRY;
	// Even %i takes one character for each of its arguments. Then comes NULL.
	size_t slots = strlen(entry->exec) + 1;
	char **block = (char **)malloc(slots * sizeof(*block) + size);
	if (block == NULL)
		return POOP_ERR_MEMORY;
	struct line line = {
		.entry = entry,
		.file = file,
		.argv = block,
		.end = (char *)(block + slots),
	};
	enum poop_error error = read_words(&line);
	if (error != POOP_OK) {
		free((void *)block);
		return error;
	}
	*argv = block;
	return POOP_OK;
}
