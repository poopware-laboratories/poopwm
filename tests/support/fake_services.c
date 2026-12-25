// Stands in for systemd, rtkit or logind: takes the name in the first argument
// on the message bus and answers every call. It notes each one in
// $SERVICES_LOG, as a line with the method and everything passed to it. A line
// break in that becomes a space.
//   $SERVICES_SILENT   a method that gets no answer, or "all"
//   $SERVICES_REFUSE   a method that fails
//   $SERVICES_TARGET   the state of graphical-session.target, or inactive
//   $SERVICES_LEFT     set if poopwm-session.target is active
//   $SERVICES_NO_UNIT  set if it knows no unit
//   $SERVICES_OLD_JOB  set if a stop cancels an earlier job of the same unit
//   $SERVICES_LOGINS   the sessions that logind knows. Each is a number for its
//                      name, "ours" or "theirs", its type and its state, as in
//                      "1 ours x11 active,2 theirs tty online"
// The job of a unit is over a moment after its start or stop. It notes that,
// too, unless "JobRemoved" is silent, and tells those who have subscribed. With
// --activate as the first argument, it asks the bus to start the service in the
// second one instead, and ends when that has ended.
#include "poopwm/platform/sd_bus.h"

#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool has_subscriber;

static bool is_named(const char *variable, const char *method) {
	const char *value = getenv(variable);
	return value != NULL &&
		(strcmp(value, "all") == 0 || strcmp(value, method) == 0);
}

static bool note_text(FILE *log, const char *text) {
	if (fputc(' ', log) == EOF)
		return false;
	for (; *text != '\0'; text++)
		if (fputc(*text == '\n' ? ' ' : *text, log) == EOF)
			return false;
	return true;
}

static bool note_value(FILE *log, sd_bus_message *message, char type) {
	const char *text = "";
	uint64_t large = 0;
	int32_t small = 0;
	switch (type) {
	case SD_BUS_TYPE_STRING:
	case SD_BUS_TYPE_OBJECT_PATH:
		return sd_bus_message_read_basic(message, type, (void *)&text) > 0 &&
			note_text(log, text);
	case SD_BUS_TYPE_BOOLEAN:
		return sd_bus_message_read_basic(message, type, &small) > 0 &&
			fputs(small != 0 ? " yes" : " no", log) != EOF;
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

#define OUR_JOB "/org/freedesktop/systemd1/job/1"
#define OTHER_JOB "/org/freedesktop/systemd1/job/2"

static int send_job_removed(
	sd_bus *bus, const char *job, const char *unit, const char *result) {
	return sd_bus_emit_signal(bus, "/org/freedesktop/systemd1",
		"org.freedesktop.systemd1.Manager", "JobRemoved", "uoss",
		(uint32_t)(job[strlen(job) - 1] - '0'), job, unit, result);
}

static int run_job(sd_bus_message *message) {
	const char *unit = NULL;
	if (sd_bus_message_rewind(message, 1) < 0 ||
		sd_bus_message_read(message, "s", &unit) <= 0)
		return -1;
	if (getenv("SERVICES_NO_UNIT") != NULL)
		return sd_bus_reply_method_errorf(message,
			"org.freedesktop.systemd1.NoSuchUnit", "Unit %s not found.", unit);
	sd_bus *bus = sd_bus_message_get_bus(message);
	// Like systemd, before the answer.
	if (has_subscriber && getenv("SERVICES_OLD_JOB") != NULL)
		(void)send_job_removed(bus, OTHER_JOB, unit, "canceled");
	int result = sd_bus_reply_method_return(message, "o", OUR_JOB);
	if (result < 0 || is_named("SERVICES_SILENT", "JobRemoved"))
		return result;
	if (has_subscriber)
		(void)send_job_removed(bus, OTHER_JOB, "other.service", "done");
	(void)sd_bus_flush(bus);
	poll(NULL, 0, 150);
	const char *path = getenv("SERVICES_LOG");
	FILE *log = path != NULL ? fopen(path, "a") : NULL;
	if (log == NULL)
		return -1;
	(void)fprintf(log, "JobRemoved %s\n", unit);
	(void)fclose(log);
	return has_subscriber ? send_job_removed(bus, OUR_JOB, unit, "done") : 1;
}

static const char *unit_state(const char *unit) {
	const char *state = NULL;
	if (strcmp(unit, "graphical-session.target") == 0)
		state = getenv("SERVICES_TARGET");
	else if (strcmp(unit, "poopwm-session.target") == 0)
		state = getenv("SERVICES_LEFT") != NULL ? "active" : NULL;
	return state != NULL ? state : "inactive";
}

static int list_units(sd_bus_message *message) {
	sd_bus_message *list = NULL;
	int result = sd_bus_message_rewind(message, 1);
	if (result >= 0)
		result = sd_bus_message_enter_container(message, 'a', "s");
	if (result >= 0)
		result = sd_bus_message_new_method_return(message, &list);
	if (result >= 0)
		result = sd_bus_message_open_container(list, 'a', "(ssssssouso)");
	const char *unit = NULL;
	while (result >= 0 && sd_bus_message_read(message, "s", &unit) > 0)
		result = sd_bus_message_append(list, "(ssssssouso)", unit, "", "loaded",
			unit_state(unit), "", "", "/", (uint32_t)0, "", "/");
	if (result >= 0)
		result = sd_bus_message_close_container(list);
	if (result >= 0)
		result = sd_bus_send(NULL, list, NULL);
	sd_bus_message_unref(list);
	return result;
}

static int describe_unit_file(sd_bus_message *message) {
	if (getenv("SERVICES_NO_UNIT") != NULL)
		return sd_bus_reply_method_errorf(
			message, "org.freedesktop.DBus.Error.FileNotFound", "no such file");
	return sd_bus_reply_method_return(message, "s", "static");
}

struct login {
	char id[8];
	char owner[8];
	char type[16];
	char state[16];
};

// Reads the session at the start of *list, and moves on to the next one.
static bool next_login(const char **list, struct login *login) {
	if (*list == NULL)
		return false;
	int count = sscanf(*list, "%7s %7s %15[a-z0-9] %15[a-z]", login->id,
		login->owner, login->type, login->state);
	*list = strchr(*list, ',');
	if (*list != NULL)
		(*list)++;
	return count == 4;
}

#define LOGIN_PATH "/org/freedesktop/login1/session/_3"

static int list_logins(sd_bus_message *message) {
	sd_bus_message *list = NULL;
	int result = sd_bus_message_new_method_return(message, &list);
	if (result >= 0)
		result = sd_bus_message_open_container(list, 'a', "(susso)");
	const char *rest = getenv("SERVICES_LOGINS");
	struct login login;
	while (result >= 0 && next_login(&rest, &login)) {
		char path[64];
		(void)snprintf(path, sizeof(path), LOGIN_PATH "%s", login.id);
		bool is_ours = strcmp(login.owner, "ours") == 0;
		result = sd_bus_message_append(list, "(susso)", login.id,
			(uint32_t)getuid() + (is_ours ? 0 : 1), "somebody", "seat0", path);
	}
	if (result >= 0)
		result = sd_bus_message_close_container(list);
	if (result >= 0)
		result = sd_bus_send(NULL, list, NULL);
	sd_bus_message_unref(list);
	return result;
}

static int describe_login(sd_bus_message *message) {
	const char *path = sd_bus_message_get_path(message);
	const char *rest = getenv("SERVICES_LOGINS");
	struct login login;
	while (next_login(&rest, &login))
		if (strcmp(path + strlen(LOGIN_PATH), login.id) == 0)
			return sd_bus_reply_method_return(message, "a{sv}", 4, "Id", "s",
				login.id, "Active", "b", 1, "Type", "s", login.type, "State",
				"s", login.state);
	return sd_bus_reply_method_errorf(
		message, "org.freedesktop.login1.NoSuchSession", "No session %s", path);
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
	if (strcmp(method, "Subscribe") == 0)
		has_subscriber = true;
	if (strcmp(method, "StartUnit") == 0 || strcmp(method, "StopUnit") == 0)
		return run_job(message);
	if (strcmp(method, "GetUnitFileState") == 0)
		return describe_unit_file(message);
	if (strcmp(method, "ListSessions") == 0)
		return list_logins(message);
	if (strcmp(method, "GetAll") == 0)
		return describe_login(message);
	if (strcmp(method, "ListUnitsByNames") != 0)
		return sd_bus_reply_method_return(message, NULL);
	return list_units(message);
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
