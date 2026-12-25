// Stands in for systemd or rtkit: takes the name in the first argument on the
// message bus and answers every call. It notes each one in $SERVICES_LOG, as a
// line with the method and everything passed to it.
//   $SERVICES_SILENT   a method that gets no answer, or "all"
//   $SERVICES_REFUSE   a method that fails
//   $SERVICES_TARGET   the state of every unit, or inactive
// With --activate as the first argument, it asks the bus to start the service
// in the second one instead, and ends when that has ended.
#include "poopwm/platform/sd_bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_named(const char *variable, const char *method) {
	const char *value = getenv(variable);
	return value != NULL &&
		(strcmp(value, "all") == 0 || strcmp(value, method) == 0);
}

static bool note_value(FILE *log, sd_bus_message *message, char type) {
	const char *text = "";
	uint64_t large = 0;
	int32_t small = 0;
	switch (type) {
	case SD_BUS_TYPE_STRING:
	case SD_BUS_TYPE_OBJECT_PATH:
		return sd_bus_message_read_basic(message, type, (void *)&text) > 0 &&
			fprintf(log, " %s", text) > 0;
	case SD_BUS_TYPE_UINT64:
		return sd_bus_message_read_basic(message, type, &large) > 0 &&
			fprintf(log, " %llu", (unsigned long long)large) > 0;
	case SD_BUS_TYPE_INT32:
		return sd_bus_message_read_basic(message, type, &small) > 0 &&
			fprintf(log, " %d", (int)small) > 0;
	default:
		return sd_bus_message_skip(message, NULL) > 0;
	}
}

static bool note_values(FILE *log, sd_bus_message *message) {
	int depth = 0;
	for (;;) {
		char type = 0;
		const char *contents = NULL;
		int result = sd_bus_message_peek_type(message, &type, &contents);
		if (result < 0)
			return false;
		if (result == 0) {
			if (depth-- == 0)
				return true;
			if (sd_bus_message_exit_container(message) < 0)
				return false;
		} else if (contents != NULL) {
			depth++;
			if (sd_bus_message_enter_container(message, type, contents) < 0)
				return false;
		} else if (!note_value(log, message, type)) {
			return false;
		}
	}
}

static bool note(sd_bus_message *message, const char *method) {
	const char *path = getenv("SERVICES_LOG");
	FILE *log = path != NULL ? fopen(path, "a") : NULL;
	if (log == NULL)
		return false;
	bool noted = fprintf(log, "%s", method) > 0 && note_values(log, message) &&
		fputc('\n', log) != EOF;
	return fclose(log) == 0 && noted;
}

static int answer(
	sd_bus_message *message, void *data, sd_bus_error *returned_error) {
	(void)data;
	(void)returned_error;
	const char *method = sd_bus_message_get_member(message);
	if (sd_bus_message_is_method_call(message, NULL, NULL) <= 0 ||
		method == NULL)
		return 0;
	if (!note(message, method))
		exit(EXIT_FAILURE);
	if (is_named("SERVICES_SILENT", method))
		return 1;
	if (is_named("SERVICES_REFUSE", method))
		return sd_bus_reply_method_errorf(message,
			"org.freedesktop.DBus.Error.AccessDenied", "refused by the test");
	if (strcmp(method, "ListUnitsByNames") != 0)
		return sd_bus_reply_method_return(message, NULL);
	const char *state = getenv("SERVICES_TARGET");
	return sd_bus_reply_method_return(message, "a(ssssssouso)", 1,
		"graphical-session.target", "", "loaded",
		state != NULL ? state : "inactive", "", "", "/", (uint32_t)0, "", "/");
}

int main(int argc, char *argv[]) {
	sd_bus *bus = NULL;
	if (argc < 2 || sd_bus_open_user(&bus) < 0)
		return EXIT_FAILURE;
	if (argc == 3 && strcmp(argv[1], "--activate") == 0) {
		(void)sd_bus_call_method(bus, "org.freedesktop.DBus",
			"/org/freedesktop/DBus", "org.freedesktop.DBus",
			"StartServiceByName", NULL, NULL, "su", argv[2], (uint32_t)0);
		sd_bus_flush_close_unref(bus);
		return EXIT_SUCCESS;
	}
	if (sd_bus_add_filter(bus, NULL, answer, NULL) < 0 ||
		sd_bus_request_name(bus, argv[1], 0) < 0 || puts("ready") == EOF ||
		fflush(stdout) != 0)
		return EXIT_FAILURE;
	for (;;) {
		int result = sd_bus_process(bus, NULL);
		if (result == 0)
			result = sd_bus_wait(bus, UINT64_MAX);
		if (result < 0)
			return EXIT_FAILURE;
	}
}
