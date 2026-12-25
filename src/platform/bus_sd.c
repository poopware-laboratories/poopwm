#include "poopwm/core/announce.h"
#include "poopwm/core/error.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/sd_bus.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

enum {
	ANSWER_TIMEOUT_MS = 2000,
	// How much to do in one go, so that a busy bus can't keep us from the rest.
	STEPS_AT_ONCE = 64,
};

struct poop_bus {
	sd_bus *connection; // NULL once it is lost
	struct request *requests; // those without an answer
	bool has_systemd;
	int64_t login_deadline_ms; // sd-bus itself would wait for much longer
};

// The limit of a logout, too.
#define APP_STOP_TIMEOUT_US UINT64_C(5000000)

static const char gone[] = "the message bus is gone";

struct call {
	struct call *next;
	sd_bus_slot *slot; // without it, an answer can't come back to us
};

// What one of our callers asked for. It takes one call or more.
struct request {
	struct request *next;
	struct poop_bus *bus;
	struct call *calls; // also those with an answer
	int open; // calls that wait for an answer
	bool waits_for_job; // after the last answer, too
	char job[64]; // the path of that, or empty until systemd has answered
	char problem[128]; // the first one, or empty
	void (*read)(struct request *request, sd_bus_message *answer); // or NULL
	void (*finish)(const struct request *request);
	poop_bus_done done;
	poop_bus_found_systemd found;
	poop_bus_found found_it;
	poop_bus_unit_answered answered;
	poop_bus_app_refused refused;
	void *data;
	char *program; // a copy, for refused
	const struct poop_bus_app *app; // only while sending
	const struct poop_announcement *what; // only while sending
	pid_t pid;
	const char *unit; // or a service
	const char *mode; // of its job
	enum poop_unit_answer answer;
	bool is_absent; // nobody has the name that we called
	bool graphical_session_active;
	uid_t user;
	const char *own_id; // of our session, or NULL
	bool has_found_it; // what we were asked to look for
};

enum poop_error poop_bus_connect(
	enum poop_bus_kind kind, struct poop_bus **out) {
	*out = NULL;
	struct poop_bus *bus = calloc(1, sizeof(*bus));
	if (bus == NULL)
		return POOP_ERR_MEMORY;
	int result = 0;
	if (kind == POOP_BUS_SYSTEM)
		result = sd_bus_open_system(&bus->connection);
	else
		result = sd_bus_open_user(&bus->connection);
	if (result < 0) {
		free(bus);
		return POOP_ERR_BUS;
	}
	bus->login_deadline_ms = poop_now_ms() + ANSWER_TIMEOUT_MS;
	*out = bus;
	return POOP_OK;
}

static struct request *take_first_request(struct poop_bus *bus) {
	struct request *request = bus->requests;
	if (request != NULL)
		bus->requests = request->next;
	return request;
}

static void take_out(struct request *request) {
	struct request **link = &request->bus->requests;
	while (*link != NULL && *link != request)
		link = &(*link)->next;
	if (*link != NULL)
		*link = request->next;
}

static void release(struct request *request) {
	while (request->calls != NULL) {
		struct call *call = request->calls;
		request->calls = call->next;
		sd_bus_slot_unref(call->slot);
		free(call);
	}
	free(request->program);
	free(request);
}

// For a request that is not in the list any more.
static void answer_caller(struct request *request) {
	request->finish(request);
	release(request);
}

static void finish(struct request *request) {
	take_out(request);
	answer_caller(request);
}

static void note_problem(struct request *request, const char *problem) {
	if (request->problem[0] == '\0')
		(void)snprintf(
			request->problem, sizeof(request->problem), "%s", problem);
}

static void disconnect(struct poop_bus *bus) {
	sd_bus_close(bus->connection);
	bus->connection = sd_bus_unref(bus->connection);
}

static void lose(struct poop_bus *bus) {
	disconnect(bus);
	struct request *request = NULL;
	while ((request = take_first_request(bus)) != NULL) {
		note_problem(request, gone);
		answer_caller(request);
	}
}

void poop_bus_destroy(struct poop_bus *bus) {
	if (bus == NULL)
		return;
	struct request *request = NULL;
	while ((request = take_first_request(bus)) != NULL)
		release(request);
	disconnect(bus);
	free(bus);
}

int poop_bus_fd(const struct poop_bus *bus) {
	if (bus == NULL || bus->connection == NULL)
		return -1;
	int fd = sd_bus_get_fd(bus->connection);
	return fd < 0 ? -1 : fd;
}

short poop_bus_events(const struct poop_bus *bus) {
	if (bus == NULL || bus->connection == NULL)
		return 0;
	int events = sd_bus_get_events(bus->connection);
	return events < 0 ? 0 : (short)events;
}

bool poop_bus_is_ready(const struct poop_bus *bus) {
	return bus->connection != NULL && sd_bus_is_ready(bus->connection) > 0;
}

int64_t poop_bus_deadline_ms(const struct poop_bus *bus) {
	if (bus == NULL || bus->connection == NULL)
		return POOP_NEVER;
	uint64_t deadline_us = UINT64_MAX;
	(void)sd_bus_get_timeout(bus->connection, &deadline_us);
	// Rounded up, or the loop would spin until the last millisecond is over.
	int64_t deadline = deadline_us >= INT64_MAX - 999
		? POOP_NEVER
		: (int64_t)((deadline_us + 999) / 1000);
	if (!poop_bus_is_ready(bus) && bus->login_deadline_ms < deadline)
		return bus->login_deadline_ms;
	return deadline;
}

bool poop_bus_process(struct poop_bus *bus) {
	if (bus->connection == NULL)
		return false;
	int result = 1;
	for (int i = 0; i < STEPS_AT_ONCE && result > 0; i++)
		result = sd_bus_process(bus->connection, NULL);
	bool is_late =
		!poop_bus_is_ready(bus) && poop_now_ms() >= bus->login_deadline_ms;
	if (result >= 0 && sd_bus_is_open(bus->connection) > 0 && !is_late)
		return true;
	lose(bus);
	return false;
}

static void close_call(struct request *request) {
	request->open--;
	bool has_job = request->waits_for_job && request->problem[0] == '\0';
	if (request->open == 0 && !has_job)
		finish(request);
}

static enum poop_unit_answer read_unit_problem(const sd_bus_error *error) {
	if (sd_bus_error_has_name(error, "org.freedesktop.systemd1.NoSuchUnit") > 0)
		return POOP_UNIT_MISSING;
	// These come from sd-bus or the bus, not from systemd.
	if (sd_bus_error_has_name(error, SD_BUS_ERROR_NO_REPLY) > 0 ||
		sd_bus_error_has_name(error, SD_BUS_ERROR_TIMEOUT) > 0)
		return POOP_UNIT_NO_ANSWER;
	return POOP_UNIT_REFUSED;
}

static int on_answer(
	sd_bus_message *answer, void *data, sd_bus_error *returned_error) {
	(void)returned_error;
	struct request *request = data;
	const sd_bus_error *error = sd_bus_message_get_error(answer);
	if (error != NULL) {
		request->is_absent =
			sd_bus_error_has_name(error, SD_BUS_ERROR_SERVICE_UNKNOWN) > 0 ||
			sd_bus_error_has_name(error, SD_BUS_ERROR_NAME_HAS_NO_OWNER) > 0;
		note_problem(
			request, error->message != NULL ? error->message : error->name);
		request->answer = read_unit_problem(error);
	} else if (request->read != NULL) {
		request->read(request, answer);
	}
	close_call(request);
	return 0;
}

static struct request *add_request(struct poop_bus *bus) {
	struct request *request = calloc(1, sizeof(*request));
	if (request == NULL)
		return NULL;
	request->bus = bus;
	request->next = bus->requests;
	bus->requests = request;
	return request;
}

struct service {
	const char *name;
	const char *path;
	const char *interface;
	bool may_be_started;
};

static const struct service bus_itself = {
	"org.freedesktop.DBus",
	"/org/freedesktop/DBus",
	"org.freedesktop.DBus",
	.may_be_started = false,
};

static const struct service systemd = {
	"org.freedesktop.systemd1",
	"/org/freedesktop/systemd1",
	"org.freedesktop.systemd1.Manager",
	.may_be_started = false,
};

// Unlike systemd, it only runs when somebody needs it.
static const struct service rtkit = {
	"org.freedesktop.RealtimeKit1",
	"/org/freedesktop/RealtimeKit1",
	"org.freedesktop.RealtimeKit1",
	.may_be_started = true,
};

static struct call *add_call(struct request *request) {
	struct call *call = calloc(1, sizeof(*call));
	if (call == NULL) {
		note_problem(request, poop_error_string(POOP_ERR_MEMORY));
		return NULL;
	}
	call->next = request->calls;
	request->calls = call;
	return call;
}

// Sends a call. fill adds what goes into it.
static void send_call(struct request *request, const struct service *service,
	const char *method,
	int (*fill)(sd_bus_message *call, const struct request *request)) {
	sd_bus *connection = request->bus->connection;
	if (connection == NULL) {
		note_problem(request, gone);
		return;
	}
	struct call *sent = add_call(request);
	if (sent == NULL)
		return;
	sd_bus_message *call = NULL;
	int result = sd_bus_message_new_method_call(connection, &call,
		service->name, service->path, service->interface, method);
	if (result >= 0)
		result = sd_bus_message_set_auto_start(call, service->may_be_started);
	if (result >= 0)
		result = fill(call, request);
	if (result >= 0)
		result = sd_bus_call_async(connection, &sent->slot, call, on_answer,
			request, ANSWER_TIMEOUT_MS * UINT64_C(1000));
	sd_bus_message_unref(call);
	if (result < 0) {
		note_problem(request, strerror(-result));
		return;
	}
	request->open++;
}

static int fill_unit_names(
	sd_bus_message *call, const struct request *request) {
	(void)request;
	return sd_bus_message_append(
		call, "as", 2, "graphical-session.target", "poopwm-session.target");
}

static bool is_active(const char *state) {
	return strcmp(state, "active") == 0 || strcmp(state, "activating") == 0 ||
		strcmp(state, "reloading") == 0;
}

static bool read_unit(
	sd_bus_message *list, const char **unit, const char **state) {
	return sd_bus_message_enter_container(list, 'r', "ssssssouso") > 0 &&
		sd_bus_message_read(list, "ssss", unit, NULL, NULL, state) > 0 &&
		sd_bus_message_skip(list, "ssouso") >= 0 &&
		sd_bus_message_exit_container(list) >= 0;
}

static void read_unit_states(struct request *request, sd_bus_message *answer) {
	bool graphical = false;
	bool ours = false;
	const char *unit = NULL;
	const char *state = NULL;
	if (sd_bus_message_enter_container(answer, 'a', "(ssssssouso)") <= 0)
		return;
	while (read_unit(answer, &unit, &state))
		if (strcmp(unit, "poopwm-session.target") == 0)
			ours = is_active(state);
		else
			graphical = is_active(state);
	request->graphical_session_active = graphical && !ours;
}

static void finish_search(const struct request *request) {
	bool present = request->problem[0] == '\0';
	// One that is only slow gets the later calls all the same.
	request->bus->has_systemd = !request->is_absent;
	request->found(
		request->data, present, present && request->graphical_session_active);
}

void poop_bus_find_systemd(
	struct poop_bus *bus, poop_bus_found_systemd found, void *data) {
	struct request *request = add_request(bus);
	if (request == NULL) {
		found(data, false, false);
		return;
	}
	request->read = read_unit_states;
	request->finish = finish_search;
	request->found = found;
	request->data = data;
	send_call(request, &systemd, "ListUnitsByNames", fill_unit_names);
	if (request->open == 0)
		finish(request);
}

static int fill_dictionary(
	sd_bus_message *call, const struct request *request) {
	const struct poop_announcement *what = request->what;
	int result = sd_bus_message_open_container(call, 'a', "{ss}");
	for (size_t i = 0; i < what->set_count && result >= 0; i++)
		result = sd_bus_message_append(
			call, "{ss}", what->set[i].name, what->set[i].value);
	return result < 0 ? result : sd_bus_message_close_container(call);
}

static int append_assignment(
	sd_bus_message *call, const struct poop_assignment *assignment) {
	size_t name = strlen(assignment->name);
	size_t value = strlen(assignment->value);
	char *text = NULL;
	int result =
		sd_bus_message_append_string_space(call, name + 1 + value, &text);
	if (result < 0)
		return result;
	memcpy(text, assignment->name, name);
	text[name] = '=';
	memcpy(text + name + 1, assignment->value, value);
	return 0;
}

static int append_assignments(
	sd_bus_message *call, const struct poop_announcement *what) {
	int result = sd_bus_message_open_container(call, 'a', "s");
	for (size_t i = 0; i < what->set_count && result >= 0; i++)
		result = append_assignment(call, &what->set[i]);
	return result < 0 ? result : sd_bus_message_close_container(call);
}

static int append_names(
	sd_bus_message *call, const char *const *names, size_t count) {
	int result = sd_bus_message_open_container(call, 'a', "s");
	for (size_t i = 0; i < count && result >= 0; i++)
		result = sd_bus_message_append(call, "s", names[i]);
	return result < 0 ? result : sd_bus_message_close_container(call);
}

static int fill_unset_and_set(
	sd_bus_message *call, const struct request *request) {
	const struct poop_announcement *what = request->what;
	int result = append_names(call, what->unset, what->unset_count);
	return result < 0 ? result : append_assignments(call, what);
}

static int fill_unset(sd_bus_message *call, const struct request *request) {
	return append_assignments(call, request->what);
}

static void finish_change(const struct request *request) {
	request->done(
		request->data, request->problem[0] != '\0' ? request->problem : NULL);
}

static struct request *add_change(
	struct poop_bus *bus, poop_bus_done done, void *data) {
	struct request *request = add_request(bus);
	if (request == NULL) {
		done(data, poop_error_string(POOP_ERR_MEMORY));
		return NULL;
	}
	request->finish = finish_change;
	request->done = done;
	request->data = data;
	return request;
}

void poop_bus_announce(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	struct request *request = add_change(bus, done, data);
	if (request == NULL)
		return;
	request->what = what;
	send_call(
		request, &bus_itself, "UpdateActivationEnvironment", fill_dictionary);
	if (bus->has_systemd)
		send_call(
			request, &systemd, "UnsetAndSetEnvironment", fill_unset_and_set);
	if (request->open == 0)
		finish(request);
}

void poop_bus_withdraw(struct poop_bus *bus,
	const struct poop_announcement *what, poop_bus_done done, void *data) {
	struct request *request = add_change(bus, done, data);
	if (request == NULL)
		return;
	request->what = what;
	if (bus->has_systemd)
		send_call(request, &systemd, "UnsetEnvironment", fill_unset);
	if (request->open == 0)
		finish(request);
}

bool poop_bus_has_systemd(const struct poop_bus *bus) {
	return bus->has_systemd;
}

static int fill_unit(sd_bus_message *call, const struct request *request) {
	return sd_bus_message_append(call, "ss", request->unit, request->mode);
}

static void finish_start(const struct request *request) {
	bool failed = request->problem[0] != '\0';
	enum poop_unit_answer answer = request->answer;
	if (failed && answer == POOP_UNIT_STARTS)
		answer = POOP_UNIT_NO_ANSWER; // the bus is gone, for example
	request->answered(request->data, answer, failed ? request->problem : NULL);
}

void poop_bus_start_unit(struct poop_bus *bus, const char *unit,
	poop_bus_unit_answered answered, void *data) {
	struct request *request = add_request(bus);
	if (request == NULL) {
		answered(data, POOP_UNIT_REFUSED, poop_error_string(POOP_ERR_MEMORY));
		return;
	}
	request->finish = finish_start;
	request->answered = answered;
	request->data = data;
	request->unit = unit;
	request->mode = "replace";
	send_call(request, &systemd, "StartUnit", fill_unit);
	if (request->open == 0)
		finish(request);
}

static int append_strings(sd_bus_message *call, char *const *strings) {
	int result = sd_bus_message_open_container(call, 'a', "s");
	for (size_t i = 0; strings[i] != NULL && result >= 0; i++)
		result = sd_bus_message_append(call, "s", strings[i]);
	return result < 0 ? result : sd_bus_message_close_container(call);
}

// Opens a property whose value has this type. close_property ends it.
static int open_property(
	sd_bus_message *call, const char *name, const char *type) {
	int result = sd_bus_message_open_container(call, 'r', "sv");
	if (result >= 0)
		result = sd_bus_message_append(call, "s", name);
	return result < 0 ? result : sd_bus_message_open_container(call, 'v', type);
}

static int close_property(sd_bus_message *call) {
	int result = sd_bus_message_close_container(call);
	return result < 0 ? result : sd_bus_message_close_container(call);
}

// systemd would replace each "$NAME" in the arguments, without that flag.
static int append_command(
	sd_bus_message *call, const struct poop_bus_app *app) {
	int result = open_property(call, "ExecStartEx", "a(sasas)");
	if (result >= 0)
		result = sd_bus_message_open_container(call, 'a', "(sasas)");
	if (result >= 0)
		result = sd_bus_message_open_container(call, 'r', "sasas");
	if (result >= 0)
		result = sd_bus_message_append(call, "s", app->path);
	if (result >= 0)
		result = append_strings(call, app->argv);
	if (result >= 0)
		result = sd_bus_message_append(call, "as", 1, "no-env-expand");
	for (int i = 0; i < 2 && result >= 0; i++)
		result = sd_bus_message_close_container(call);
	return result < 0 ? result : close_property(call);
}

static int append_environment(
	sd_bus_message *call, const struct poop_bus_app *app) {
	int result = open_property(call, "UnsetEnvironment", "as");
	if (result >= 0)
		result = append_names(call, app->unset, app->unset_count);
	if (result >= 0)
		result = close_property(call);
	if (result >= 0)
		result = open_property(call, "Environment", "as");
	if (result >= 0)
		result = append_strings(call, app->environment);
	return result < 0 ? result : close_property(call);
}

// Mostly as for the units that systemd makes from autostart entries: the first
// process may leave while others go on. The last two are what an app gets
// without systemd: one process that runs out of memory doesn't end the others,
// and SIGPIPE works.
static int fill_app(sd_bus_message *call, const struct request *request) {
	const struct poop_bus_app *app = request->app;
	int result = sd_bus_message_append(call, "ss", app->unit, "fail");
	if (result >= 0)
		result = sd_bus_message_open_container(call, 'a', "(sv)");
	if (result >= 0)
		result = sd_bus_message_append(call, "(sv)(sv)(sv)(sv)(sv)(sv)",
			"Description", "s", app->argv[0], "Slice", "s", app->slice,
			"PartOf", "as", 1, "graphical-session.target", "After", "as", 1,
			"graphical-session.target", "CollectMode", "s",
			"inactive-or-failed", "TimeoutStopUSec", "t", APP_STOP_TIMEOUT_US);
	if (result >= 0)
		result = sd_bus_message_append(call, "(sv)(sv)(sv)(sv)", "Type", "s",
			"exec", "ExitType", "s", "cgroup", "OOMPolicy", "s", "continue",
			"IgnoreSIGPIPE", "b", 0);
	if (result >= 0)
		result = append_command(call, app);
	if (result >= 0)
		result = append_environment(call, app);
	if (result >= 0)
		result = sd_bus_message_close_container(call);
	return result < 0 ? result : sd_bus_message_append(call, "a(sa(sv))", 0);
}

static void finish_app(const struct request *request) {
	if (request->problem[0] == '\0')
		return;
	request->refused(request->program,
		request->answer == POOP_UNIT_NO_ANSWER
			? "systemd did not answer, so it may still start"
			: request->problem);
}

void poop_bus_start_app(struct poop_bus *bus, const struct poop_bus_app *app,
	poop_bus_app_refused refused) {
	char *program = strdup(app->argv[0]);
	struct request *request = program != NULL ? add_request(bus) : NULL;
	if (request == NULL) {
		free(program);
		refused(app->argv[0], poop_error_string(POOP_ERR_MEMORY));
		return;
	}
	request->finish = finish_app;
	request->refused = refused;
	request->program = program;
	request->app = app;
	send_call(request, &systemd, "StartTransientUnit", fill_app);
	if (request->open == 0)
		finish(request);
}

static int on_job_removed(
	sd_bus_message *signal, void *data, sd_bus_error *returned_error) {
	(void)returned_error;
	struct request *request = data;
	const char *job = NULL;
	if (sd_bus_message_read(signal, "uo", NULL, &job) > 0 &&
		strcmp(job, request->job) == 0)
		finish(request);
	return 0;
}

// Only the answer to the start or stop has one. The unit is not enough to know
// our job: one that it replaces ends as well.
static void read_job(struct request *request, sd_bus_message *answer) {
	const char *job = NULL;
	if (sd_bus_message_read(answer, "o", &job) > 0)
		(void)snprintf(request->job, sizeof(request->job), "%s", job);
}

static int fill_nothing(sd_bus_message *call, const struct request *request) {
	(void)call;
	(void)request;
	return 0;
}

// Asks the bus and systemd for a signal when a job ends.
static void watch_jobs(struct request *request) {
	sd_bus *connection = request->bus->connection;
	if (connection == NULL)
		return; // send_call notes that
	struct call *match = add_call(request);
	if (match == NULL)
		return;
	int result = sd_bus_match_signal_async(connection, &match->slot,
		systemd.name, systemd.path, systemd.interface, "JobRemoved",
		on_job_removed, NULL, request);
	if (result < 0) {
		note_problem(request, strerror(-result));
		return;
	}
	send_call(request, &systemd, "Subscribe", fill_nothing);
}

static void run_job(struct request *request, const char *method,
	const char *unit, const char *mode) {
	request->unit = unit;
	request->mode = mode;
	request->waits_for_job = true;
	request->read = read_job;
	watch_jobs(request);
	send_call(request, &systemd, method, fill_unit);
	if (request->open == 0)
		finish(request);
}

void poop_bus_run_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data) {
	struct request *request = add_change(bus, done, data);
	// No app may cancel the logout.
	if (request != NULL)
		run_job(request, "StartUnit", unit, "replace-irreversibly");
}

static void finish_stop(const struct request *request) {
	bool failed =
		request->problem[0] != '\0' && request->answer != POOP_UNIT_MISSING;
	request->done(request->data, failed ? request->problem : NULL);
}

void poop_bus_stop_unit(
	struct poop_bus *bus, const char *unit, poop_bus_done done, void *data) {
	struct request *request = add_change(bus, done, data);
	if (request == NULL)
		return;
	request->finish = finish_stop;
	run_job(request, "StopUnit", unit, "replace");
}

static int fill_priority(sd_bus_message *call, const struct request *request) {
	enum { NICE_LEVEL = -10 }; // rtkit allows down to -15
	uint64_t process = (uint64_t)request->pid;
	return sd_bus_message_append(call, "tti", process, process, NICE_LEVEL);
}

void poop_bus_request_priority(
	struct poop_bus *system, pid_t pid, poop_bus_done done, void *data) {
	struct request *request = add_change(system, done, data);
	if (request == NULL)
		return;
	request->pid = pid;
	send_call(request, &rtkit, "MakeThreadHighPriorityWithPID", fill_priority);
	if (request->open == 0)
		finish(request);
}

#define LOGIND "org.freedesktop.login1"

static const struct service logind = {
	LOGIND,
	"/org/freedesktop/login1",
	LOGIND ".Manager",
	.may_be_started = false, // without it, there are no sessions to find
};

static int fill_session(sd_bus_message *call, const struct request *request) {
	(void)request;
	return sd_bus_message_append(call, "s", LOGIND ".Session");
}

// Moves on to the next property. Its value stays empty if we don't need it.
static bool read_property(
	sd_bus_message *all, const char **name, const char **value) {
	*value = "";
	if (sd_bus_message_enter_container(all, 'e', "sv") <= 0 ||
		sd_bus_message_read(all, "s", name) <= 0)
		return false;
	int result = 0;
	if (strcmp(*name, "Type") == 0 || strcmp(*name, "State") == 0)
		result = sd_bus_message_read(all, "v", "s", value);
	else
		result = sd_bus_message_skip(all, "v");
	return result >= 0 && sd_bus_message_exit_container(all) >= 0;
}

static void read_session(struct request *request, sd_bus_message *answer) {
	bool is_x11 = false;
	bool is_ending = false;
	const char *name = NULL;
	const char *value = NULL;
	if (sd_bus_message_enter_container(answer, 'a', "{sv}") <= 0)
		return;
	while (read_property(answer, &name, &value))
		if (strcmp(name, "Type") == 0)
			is_x11 = strcmp(value, "x11") == 0;
		else if (strcmp(name, "State") == 0)
			is_ending = strcmp(value, "closing") == 0;
	if (is_x11 && !is_ending)
		request->has_found_it = true;
}

static bool next_session(
	sd_bus_message *list, const char **id, uint32_t *user, const char **path) {
	return sd_bus_message_read(list, "(susso)", id, user, NULL, NULL, path) > 0;
}

// The list doesn't tell of which kind they are, so this asks for each of ours.
static void read_sessions(struct request *request, sd_bus_message *answer) {
	request->read = read_session;
	const char *id = NULL;
	const char *path = NULL;
	uint32_t user = 0;
	if (sd_bus_message_enter_container(answer, 'a', "(susso)") <= 0)
		return;
	while (next_session(answer, &id, &user, &path)) {
		bool is_own =
			request->own_id != NULL && strcmp(id, request->own_id) == 0;
		if (user != request->user || is_own)
			continue;
		const struct service session = {
			.name = LOGIND,
			.path = path,
			.interface = "org.freedesktop.DBus.Properties",
		};
		send_call(request, &session, "GetAll", fill_session);
	}
}

static void finish_look(const struct request *request) {
	request->found_it(request->data, request->has_found_it);
}

// Returns NULL if there is no memory, after telling the caller.
static struct request *add_look(
	struct poop_bus *bus, poop_bus_found found, void *data) {
	struct request *request = add_request(bus);
	if (request == NULL) {
		found(data, false);
		return NULL;
	}
	request->finish = finish_look;
	request->found_it = found;
	request->data = data;
	return request;
}

void poop_bus_find_x11_session(struct poop_bus *system, uid_t user,
	const char *own_id, poop_bus_found found, void *data) {
	struct request *request = add_look(system, found, data);
	if (request == NULL)
		return;
	request->read = read_sessions;
	request->user = user;
	request->own_id = own_id;
	send_call(request, &logind, "ListSessions", fill_nothing);
	if (request->open == 0)
		finish(request);
}

static int fill_name(sd_bus_message *call, const struct request *request) {
	return sd_bus_message_append(call, "s", request->unit);
}

// It fails for a unit without a file.
static void read_unit_file(struct request *request, sd_bus_message *answer) {
	(void)answer;
	request->has_found_it = true;
}

void poop_bus_find_unit(
	struct poop_bus *bus, const char *unit, poop_bus_found found, void *data) {
	struct request *request = add_look(bus, found, data);
	if (request == NULL)
		return;
	request->read = read_unit_file;
	request->unit = unit;
	send_call(request, &systemd, "GetUnitFileState", fill_name);
	if (request->open == 0)
		finish(request);
}

static void read_names(struct request *request, sd_bus_message *answer) {
	const char *name = NULL;
	if (sd_bus_message_enter_container(answer, 'a', "s") <= 0)
		return;
	while (sd_bus_message_read(answer, "s", &name) > 0)
		if (strcmp(name, request->unit) == 0)
			request->has_found_it = true;
}

void poop_bus_find_service(
	struct poop_bus *bus, const char *name, poop_bus_found found, void *data) {
	struct request *request = add_look(bus, found, data);
	if (request == NULL)
		return;
	request->read = read_names;
	request->unit = name;
	send_call(request, &bus_itself, "ListNames", fill_nothing);
	send_call(request, &bus_itself, "ListActivatableNames", fill_nothing);
	if (request->open == 0)
		finish(request);
}
