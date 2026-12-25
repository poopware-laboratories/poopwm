#include "autostart.h"

#include "poop_test.h"
#include "process.h"
#include "services.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PATH_SIZE = 256, MAX_FILES = 8 };

static char files[MAX_FILES][PATH_SIZE];
static size_t file_count;

static const char *const bases[] = {
	[POOP_OF_THE_USER] = "user-config",
	[POOP_OF_THE_SYSTEM] = "system-config",
};
static const char *const variables[] = {
	[POOP_OF_THE_USER] = "XDG_CONFIG_HOME",
	[POOP_OF_THE_SYSTEM] = "XDG_CONFIG_DIRS",
};

static void name_folder(char *path, size_t owner, const char *below) {
	int length = snprintf(path, PATH_SIZE, "%s/%s%s",
		poop_require_env("XDG_RUNTIME_DIR"), bases[owner], below);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
}

void poop_autostart_end(void) {
	while (file_count > 0)
		(void)unlink(files[--file_count]);
	for (size_t owner = 0; owner < 2; owner++) {
		char path[PATH_SIZE];
		name_folder(path, owner, "/autostart");
		(void)rmdir(path);
		name_folder(path, owner, "");
		(void)rmdir(path);
	}
	poop_services_forget_log();
}

void poop_autostart_begin(void) {
	poop_process_stop_all();
	poop_autostart_end(); // what a failed test left
	poop_services_prepare_log();
	for (size_t owner = 0; owner < 2; owner++) {
		char path[PATH_SIZE];
		name_folder(path, owner, "");
		assert_int_equal(mkdir(path, 0700), 0);
		assert_int_equal(setenv(variables[owner], path, 1), 0);
		name_folder(path, owner, "/autostart");
		assert_int_equal(mkdir(path, 0700), 0);
	}
}

void poop_autostart_add(
	enum poop_owner owner, const char *file, const char *text) {
	if (file_count >= MAX_FILES) {
		fail_msg("too many entries");
		return;
	}
	char *path = files[file_count++];
	int length = snprintf(path, PATH_SIZE, "%s/%s/autostart/%s",
		poop_require_env("XDG_RUNTIME_DIR"), bases[owner], file);
	assert_int_in_range(length, 1, PATH_SIZE - 1);
	FILE *entry = fopen(path, "w");
	assert_non_null(entry);
	assert_true(fputs(text, entry) >= 0);
	assert_int_equal(fclose(entry), 0);
}

void poop_autostart_add_service(
	const char *name, const char *action, const char *keys) {
	char file[64];
	char text[1024];
	(void)snprintf(file, sizeof(file), "%s.desktop", name);
	int length = snprintf(text, sizeof(text),
		"[Desktop Entry]\nType=Application\nName=%s\n"
		"Exec=\"%s\" %s %s\n%s\n",
		name, poop_require_env("FAKE_SERVICE"), name, action, keys);
	assert_int_in_range(length, 1, sizeof(text) - 1);
	poop_autostart_add(POOP_OF_THE_SYSTEM, file, text);
}
