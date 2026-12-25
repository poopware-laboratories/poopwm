#include "poopwm/platform/autostart_files.h"

#include "poopwm/core/autostart.h"
#include "poopwm/core/desktop_entry.h"
#include "poopwm/core/error.h"
#include "poopwm/core/exec_line.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// One more than what any real entry has, see poop_desktop_entry_parse().
enum { READ_SIZE = 64 * 1024 + 1, PATH_SIZE = 4096 };

#define SUFFIX ".desktop"

// An entry that we have found, but not read yet.
struct found {
	char *path;
	const char *file; // its last part
};

struct search {
	struct found *all;
	size_t count;
	size_t room;
};

static bool has_suffix(const char *name) {
	size_t length = strlen(name);
	size_t suffix = strlen(SUFFIX);
	return length > suffix && strcmp(name + length - suffix, SUFFIX) == 0;
}

static bool is_known(const struct search *search, const char *file) {
	for (size_t i = 0; i < search->count; i++)
		if (strcmp(search->all[i].file, file) == 0)
			return true;
	return false;
}

static bool add(struct search *search, const char *folder, const char *file) {
	if (search->count == search->room) {
		size_t room = search->room == 0 ? 16 : search->room * 2;
		struct found *all = realloc(search->all, room * sizeof(*all));
		if (all == NULL)
			return false;
		search->all = all;
		search->room = room;
	}
	size_t size = strlen(folder) + 1 + strlen(file) + 1;
	char *path = malloc(size);
	if (path == NULL)
		return false;
	(void)snprintf(path, size, "%s/%s", folder, file);
	search->all[search->count++] =
		(struct found){.path = path, .file = path + strlen(folder) + 1};
	return true;
}

// base is length bytes long. Relative ones don't count, says the specification.
static bool search_in(
	struct search *search, const char *base, size_t length, const char *below) {
	char folder[PATH_SIZE];
	int written = snprintf(
		folder, sizeof(folder), "%.*s%s/autostart", (int)length, base, below);
	if (base[0] != '/' || written < 0 || (size_t)written >= sizeof(folder))
		return true;
	DIR *files = opendir(folder);
	if (files == NULL)
		return true; // most users don't have all of them
	bool has_memory = true;
	const struct dirent *entry = NULL;
	while (has_memory && (entry = readdir(files)) != NULL)
		if (has_suffix(entry->d_name) && !is_known(search, entry->d_name))
			has_memory = add(search, folder, entry->d_name);
	closedir(files);
	return has_memory;
}

static const char *variable_or(const char *name, const char *usual) {
	const char *value = getenv(name);
	return value != NULL && value[0] != '\0' ? value : usual;
}

// Where the first part of a list such as PATH ends.
static const char *end_of_part(const char *list) {
	const char *end = list;
	while (*end != '\0' && *end != ':')
		end++;
	return end;
}

static bool search_everywhere(struct search *search) {
	const char *own = variable_or("XDG_CONFIG_HOME", NULL);
	const char *home = variable_or("HOME", "");
	bool has_memory = own != NULL
		? search_in(search, own, strlen(own), "")
		: search_in(search, home, strlen(home), "/.config");
	const char *at = variable_or("XDG_CONFIG_DIRS", "/etc/xdg");
	while (has_memory && *at != '\0') {
		const char *end = end_of_part(at);
		has_memory = search_in(search, at, (size_t)(end - at), "");
		at = *end == ':' ? end + 1 : end;
	}
	return has_memory;
}

static int compare(const void *left, const void *right) {
	const struct found *a = left;
	const struct found *b = right;
	return strcmp(a->file, b->file);
}

static bool is_program(const char *path) {
	struct stat status;
	return stat(path, &status) == 0 && S_ISREG(status.st_mode) &&
		access(path, X_OK) == 0;
}

static bool program_exists(const char *name) {
	if (strchr(name, '/') != NULL)
		return is_program(name);
	const char *at = variable_or("PATH", "/usr/local/bin:/usr/bin:/bin");
	while (*at != '\0') {
		const char *end = end_of_part(at);
		char path[PATH_SIZE];
		int written =
			snprintf(path, sizeof(path), "%.*s/%s", (int)(end - at), at, name);
		if (end != at && written > 0 && (size_t)written < sizeof(path) &&
			is_program(path))
			return true;
		at = *end == ':' ? end + 1 : end;
	}
	return false;
}

static void complain(const char *file, const char *problem) {
	(void)fprintf(stderr, "poopwm-session: %s: %s\n", file, problem);
}

// Returns the length, or -1 after a complaint, or if there is nothing to read.
static ssize_t read_file(const struct found *found, char *text) {
	int fd = open(found->path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
	if (fd < 0) {
		complain(found->file, strerror(errno));
		return -1;
	}
	struct stat status;
	ssize_t length = -1;
	// A link to /dev/null is a usual way to switch off an entry of the system.
	if (fstat(fd, &status) == 0 && S_ISREG(status.st_mode)) {
		ssize_t part = 0;
		length = 0;
		while (length < READ_SIZE &&
			(part = read(fd, text + length, READ_SIZE - (size_t)length)) > 0)
			length += part;
		if (part < 0) {
			complain(found->file, strerror(errno));
			length = -1;
		}
	}
	close(fd);
	return length;
}

static void clear(struct poop_autostart_app *app) {
	free(app->file);
	free((void *)app->argv);
	free(app->directory);
}

static enum poop_error use_entry(const struct poop_desktop_entry *entry,
	const struct found *found, struct poop_autostart_app *app) {
	enum poop_error error =
		poop_exec_line_split(entry, found->path, &app->argv);
	if (error != POOP_OK)
		return error;
	app->file = strdup(found->file);
	if (entry->path != NULL && entry->path[0] != '\0')
		app->directory = strdup(entry->path);
	bool has_all = app->file != NULL &&
		(app->directory != NULL || entry->path == NULL ||
			entry->path[0] == '\0');
	return has_all ? POOP_OK : POOP_ERR_MEMORY;
}

static const char *explain(enum poop_autostart decision) {
	if (decision == POOP_AUTOSTART_LACKS_TYPE)
		return "it has no Type";
	if (decision == POOP_AUTOSTART_LACKS_EXEC)
		return "it has no Exec, which says what to start";
	return "it needs a terminal, which we can't start";
}

// Leaves app empty if the entry isn't for us or can't be used. The second is
// worth a line, but no reason to go without the others.
static enum poop_error read_app(
	const struct found *found, char *text, struct poop_autostart_app *app) {
	ssize_t length = read_file(found, text);
	if (length < 0)
		return POOP_OK;
	struct poop_desktop_entry *entry = NULL;
	enum poop_error error =
		poop_desktop_entry_parse(text, (size_t)length, &entry);
	if (error == POOP_OK) {
		bool has_program =
			entry->try_exec == NULL || program_exists(entry->try_exec);
		enum poop_autostart decision = poop_autostart_decide(
			entry, getenv("XDG_CURRENT_DESKTOP"), has_program);
		if (decision == POOP_AUTOSTART_RUN)
			error = use_entry(entry, found, app);
		else if (decision != POOP_AUTOSTART_SKIP)
			complain(found->file, explain(decision));
		poop_desktop_entry_destroy(entry);
	}
	if (error == POOP_ERR_DESKTOP_ENTRY) {
		complain(found->file, poop_error_string(error));
		error = POOP_OK;
	}
	return error;
}

static enum poop_error read_all(const struct search *search,
	struct poop_autostart_app **apps, size_t *count) {
	char *text = malloc(READ_SIZE);
	*apps = calloc(search->count, sizeof(**apps));
	enum poop_error error =
		text != NULL && *apps != NULL ? POOP_OK : POOP_ERR_MEMORY;
	for (size_t i = 0; i < search->count && error == POOP_OK; i++) {
		struct poop_autostart_app app = {.file = NULL};
		error = read_app(&search->all[i], text, &app);
		if (error == POOP_OK && app.file != NULL)
			(*apps)[(*count)++] = app;
		else
			clear(&app);
	}
	free(text);
	return error;
}

enum poop_error poop_autostart_files_read(
	struct poop_autostart_app **apps, size_t *count) {
	*apps = NULL;
	*count = 0;
	struct search search = {.all = NULL};
	enum poop_error error =
		search_everywhere(&search) ? POOP_OK : POOP_ERR_MEMORY;
	if (error == POOP_OK && search.count > 0) {
		qsort(search.all, search.count, sizeof(*search.all), compare);
		error = read_all(&search, apps, count);
	}
	for (size_t i = 0; i < search.count; i++)
		free(search.all[i].path);
	free(search.all);
	if (error != POOP_OK) {
		poop_autostart_files_destroy(*apps, *count);
		*apps = NULL;
		*count = 0;
	}
	return error;
}

void poop_autostart_files_destroy(
	struct poop_autostart_app *apps, size_t count) {
	for (size_t i = 0; i < count; i++)
		clear(&apps[i]);
	free(apps);
}
