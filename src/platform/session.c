#include "poopwm/platform/session.h"

#include "poopwm/core/announce.h"
#include "poopwm/core/crash_record.h"
#include "poopwm/core/error.h"
#include "poopwm/core/exit_status.h"
#include "poopwm/core/ready_message.h"
#include "poopwm/core/restart.h"
#include "poopwm/core/session_env.h"
#include "poopwm/core/shared.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/compositor_log.h"
#include "poopwm/platform/crash_report.h"
#include "poopwm/platform/launcher.h"
#include "poopwm/platform/listen_socket.h"
#include "poopwm/platform/priority.h"
#include "poopwm/platform/probe.h"
#include "poopwm/platform/reaper.h"
#include "poopwm/platform/services.h"
#include "poopwm/platform/session_bus.h"
#include "poopwm/platform/spawn.h"
#include "poopwm/platform/x11_search.h"
#include "poopwm/platform/x11_service.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

enum {
	STOP_TIMEOUT_MS = 5000,
	KILL_TIMEOUT_MS = 1000, // for what can't even be killed
	// systemd ignores a start of apps that have not noticed the crash yet.
	SETTLE_AFTER_CRASH_MS = 2000,
	// How shells report a program that they could not run.
	EXIT_NOT_EXECUTABLE = 126,
	EXIT_NOT_FOUND = 127,
};

enum phase {
	PHASE_BUS, // until programs may use it
	PHASE_WAITING, // until the deadline, to start the compositor
	PHASE_STARTING, // the compositor has not announced itself yet
	PHASE_RUNNING,
	PHASE_LOOKING, // the session ends; for others that need what we stop
	PHASE_STOPPING_SERVICES,
	PHASE_STOPPING, // the compositor
	PHASE_TAKING_BACK, // what we told others about the session
	PHASE_STOPPING_BUS, // our own one
	PHASE_CLEANING_UP, // what the bus or a killed program left
	PHASE_ENDED,
};

struct session {
	const struct poop_session_config *config;
	const struct poop_listen_socket *listener;
	bool inside_another; // session
	int wake_fd; // readable after a signal
	int parent_fd; // for the compositor to notice that we are gone
	int launch_ends[2]; // for it to ask for apps, see launcher.h
	struct poop_launcher_request request; // the last one
	struct poop_session_bus bus;
	struct poop_priority priority; // of the compositor
	struct poop_x11_search x11_search;
	bool has_to_announce; // once that is over
	struct poop_x11_service *x11;
	struct poop_services services;
	int64_t services_due; // when to start them, or POOP_NEVER
	bool uses_force; // to clean up
	bool was_ready; // the compositor, at least once
	enum phase phase;
	int64_t started; // when the compositor was
	int64_t starting_ms; // until it announced itself or failed
	int64_t deadline; // when the phase takes too long, or POOP_NEVER
	struct poop_restart failures;
	bool safe;
	pid_t compositor; // 0 if there is none
	int ready_fd; // or -1
	struct poop_ready_message message; // from ready_fd
	struct poop_compositor_log log;
	const char *hang; // why we had to kill it, or NULL
	enum poop_error result;
};

// The handler only notes and wakes. Everything else happens in the loop.
static volatile sig_atomic_t logout_requested;
static int wake_ends[2];

// Nothing is ever written here. Only we have the write end, so the compositor
// sees the other one end when we do, no matter how.
static int life_ends[2];

static void handle_signal(int number) {
	int interrupted = errno;
	if (number != SIGCHLD)
		logout_requested = 1;
	(void)!write(wake_ends[1], "", 1); // if it is full, we wake up anyway
	errno = interrupted;
}

static bool open_pipe(int ends[2]) {
	if (pipe(ends) != 0)
		return false;
	for (int i = 0; i < 2; i++)
		if (fcntl(ends[i], F_SETFD, FD_CLOEXEC) != 0 ||
			fcntl(ends[i], F_SETFL, O_NONBLOCK) != 0)
			return false;
	return true;
}

static bool catch_signals(void) {
	static const int numbers[] = {SIGCHLD, SIGHUP, SIGINT, SIGTERM};
	struct sigaction action = {.sa_handler = handle_signal};
	action.sa_flags = SA_RESTART;
	for (size_t i = 0; i < sizeof(numbers) / sizeof(numbers[0]); i++)
		if (sigaction(numbers[i], &action, NULL) != 0)
			return false;
	// Losing whoever reads our messages must not end the session.
	action.sa_handler = SIG_IGN;
	if (sigaction(SIGPIPE, &action, NULL) != 0)
		return false;
	// Whoever started us may have blocked them.
	sigset_t none;
	sigemptyset(&none);
	return sigprocmask(SIG_SETMASK, &none, NULL) == 0;
}

static void enter(struct session *session, enum phase phase, int timeout_ms) {
	session->phase = phase;
	session->deadline =
		timeout_ms < 0 ? POOP_NEVER : poop_now_ms() + timeout_ms;
}

static bool has_neighbor(const struct session *session) {
	return session->x11_search.has_found_one ||
		poop_neighbor_answers(
			session->listener->name, poop_x11_service_display(session->x11));
}

// While the compositor still runs, if it does.
static void stop_services(struct session *session) {
	poop_services_stop(&session->services,
		poop_session_bus_systemd(&session->bus), has_neighbor(session));
	enter(session, PHASE_STOPPING_SERVICES, STOP_TIMEOUT_MS);
}

static void end(struct session *session, enum poop_error result) {
	session->result = result;
	poop_services_pause(&session->services);
	poop_x11_service_pause(session->x11);
	// Only systemd has something that we could take from others.
	if (poop_session_bus_systemd(&session->bus) != NULL) {
		poop_x11_search_begin(&session->x11_search);
		enter(session, PHASE_LOOKING, -1); // it has a limit of its own
		if (!session->x11_search.is_over)
			return;
	}
	stop_services(session);
}

static void take_back(struct session *session) {
	poop_priority_end(&session->priority);
	poop_session_bus_take_back(&session->bus, has_neighbor(session));
	enter(session, PHASE_TAKING_BACK, STOP_TIMEOUT_MS);
}

static void handle_failure(struct session *session, const char *what) {
	poop_services_pause(&session->services);
	poop_x11_service_pause(session->x11);
	int64_t now = poop_now_ms();
	if (session->phase == PHASE_STARTING)
		session->starting_ms = now - session->started;
	struct poop_restart_decision next =
		poop_restart_next(&session->failures, now, session->starting_ms);
	const char *plan = "starting it again";
	if (next.action == POOP_RESTART_SAFE)
		plan = "starting it again in safe mode";
	else if (next.action == POOP_RESTART_GIVE_UP)
		plan = "giving up, because safe mode fails too";
	(void)fprintf(stderr, "poopwm-session: poopwm %s; %s\n", what, plan);
	if (next.action == POOP_RESTART_GIVE_UP) {
		end(session, POOP_ERR_SESSION);
		return;
	}
	session->safe = next.action == POOP_RESTART_SAFE;
	enter(session, PHASE_WAITING, next.delay_ms);
}

static void start_compositor(struct session *session) {
	const char *path = session->config->compositor;
	const struct poop_spawn spawn = {
		.path = path,
		.socket_fd = session->listener->fd,
		.parent_fd = session->parent_fd,
		.launch_fd = session->launch_ends[1],
		.safe = session->safe,
	};
	struct poop_spawned spawned;
	session->started = poop_now_ms();
	session->starting_ms = 0;
	int error = poop_spawn_compositor(&spawn, &spawned);
	if (error == 0) {
		session->compositor = spawned.pid;
		session->ready_fd = spawned.ready_fd;
		session->message = (struct poop_ready_message){.complete = false};
		poop_compositor_log_begin(&session->log, spawned.log_fd);
		session->hang = NULL;
		enter(session, PHASE_STARTING, session->config->ready_timeout_ms);
		return;
	}
	if (poop_spawn_may_work_later(error)) {
		char what[128];
		(void)snprintf(
			what, sizeof(what), "could not be started (%s)", strerror(error));
		handle_failure(session, what);
		return;
	}
	(void)fprintf(stderr, "poopwm-session: %s: %s\n", path, strerror(error));
	end(session, POOP_ERR_SESSION);
}

static void close_ready_fd(struct session *session) {
	if (session->ready_fd >= 0)
		close(session->ready_fd);
	session->ready_fd = -1;
}

static struct poop_session_env read_environment(void) {
	return (struct poop_session_env){
		.wayland_display = getenv("WAYLAND_DISPLAY"),
		.x11_display = getenv("DISPLAY"),
		.current_desktop = getenv("XDG_CURRENT_DESKTOP"),
		.session_desktop = getenv("XDG_SESSION_DESKTOP"),
		.session_type = getenv("XDG_SESSION_TYPE"),
	};
}

// What apps get that we don't have ourselves.
static struct poop_announcement describe_changes(
	const struct session *session) {
	struct poop_session_env env = read_environment();
	env.x11_display = poop_x11_service_display(session->x11);
	return poop_announce_plan(&env, session->listener->name);
}

static void announce(struct session *session) {
	if (!session->has_to_announce || !session->x11_search.is_over ||
		session->phase != PHASE_RUNNING)
		return;
	session->has_to_announce = false;
	const struct poop_shared_facts facts = {
		.inside_another = session->inside_another,
		.display_answers = has_neighbor(session),
	};
	const struct poop_announcement what = describe_changes(session);
	poop_session_bus_announce(&session->bus, &facts, &what);
}

static void handle_ready(struct session *session) {
	if (session->phase != PHASE_STARTING)
		return;
	session->starting_ms = poop_now_ms() - session->started;
	enter(session, PHASE_RUNNING, -1);
	int64_t wait_ms = session->was_ready ? SETTLE_AFTER_CRASH_MS : 0;
	// One of them may be the reason for safe mode.
	session->services_due =
		session->safe ? POOP_NEVER : poop_now_ms() + wait_ms;
	session->was_ready = true;
	session->has_to_announce = true;
	poop_x11_search_begin(&session->x11_search);
	const struct poop_announcement changes = describe_changes(session);
	poop_x11_service_start(session->x11, &changes);
	if (session->message.wants_priority)
		poop_priority_ask(&session->priority, session->compositor);
}

static bool has_announced(const struct session *session) {
	return !session->has_to_announce &&
		poop_session_bus_has_announced(&session->bus);
}

// Only when they can find the display.
static int64_t services_deadline(const struct session *session) {
	bool have_display =
		session->phase == PHASE_RUNNING && has_announced(session);
	return have_display ? session->services_due : POOP_NEVER;
}

static struct poop_services_host describe_host(
	const struct session *session, const struct poop_announcement *changes) {
	return (struct poop_services_host){
		.systemd = poop_session_bus_systemd(&session->bus),
		.others_have_them = session->inside_another || session->bus.is_shared,
		.changes = changes,
	};
}

static void start_services(struct session *session) {
	if (poop_now_ms() < services_deadline(session))
		return;
	session->services_due = POOP_NEVER;
	const struct poop_announcement changes = describe_changes(session);
	struct poop_services_host host = describe_host(session, &changes);
	host.others_by_now = has_neighbor(session);
	poop_services_start(&session->services, &host);
}

// Before that, a request waits until we know whether systemd can do it.
static bool takes_requests(const struct session *session) {
	return session->was_ready && session->phase < PHASE_LOOKING &&
		has_announced(session);
}

static void take_request(struct session *session) {
	static const char token_variable[] = "XDG_ACTIVATION_TOKEN";
	if (!takes_requests(session))
		return;
	struct poop_launcher_request *request = &session->request;
	enum poop_launcher_answer answer =
		poop_launcher_receive(session->launch_ends[0], request);
	if (answer == POOP_LAUNCHER_NONSENSE)
		(void)fputs(
			"poopwm-session: poopwm sent a request that makes no "
			"sense\n",
			stderr);
	if (answer != POOP_LAUNCHER_REQUEST)
		return;
	struct poop_announcement changes = describe_changes(session);
	// We can have an old one ourselves, from a terminal around us.
	if (request->token[0] != '\0')
		changes.set[changes.set_count++] =
			(struct poop_assignment){token_variable, request->token};
	else
		changes.unset[changes.unset_count++] = token_variable;
	const struct poop_services_host host = describe_host(session, &changes);
	poop_services_launch(&session->services, &host, request->argv);
}

// Those that systemd doesn't run. The compositor and the bus end later, and so
// does the helper for X11 apps, or they could not save anything.
static bool end_children(struct session *session, bool by_force) {
	const pid_t keep[] = {session->compositor, session->bus.daemon,
		session->compositor != 0 ? session->x11->pid : 0};
	return poop_services_end_children(
		&session->services, keep, sizeof(keep) / sizeof(keep[0]), by_force);
}

// The message ends with an empty line. The end of the file without one means
// nothing: either the compositor ends too, or it runs into the timeout.
static void read_ready_message(struct session *session) {
	char text[128];
	ssize_t length = 0;
	while (session->ready_fd >= 0 &&
		(length = read(session->ready_fd, text, sizeof(text))) > 0) {
		poop_ready_message_feed(&session->message, text, (size_t)length);
		if (session->message.complete) {
			close_ready_fd(session);
			handle_ready(session);
			return;
		}
	}
	if (length == 0)
		close_ready_fd(session);
}

static void stop_compositor(struct session *session) {
	if (session->compositor == 0) {
		take_back(session);
		return;
	}
	(void)kill(session->compositor, SIGTERM);
	enter(session, PHASE_STOPPING, STOP_TIMEOUT_MS);
}

static bool is_final(int exit_status) {
	return exit_status == POOP_EXIT_BAD_ARGUMENTS ||
		exit_status == POOP_EXIT_NO_HOST ||
		exit_status == EXIT_NOT_EXECUTABLE || exit_status == EXIT_NOT_FOUND;
}

// During a logout, when the compositor would have been asked to end anyway.
static void handle_late_end(
	struct session *session, struct poop_crash *crash, int status) {
	if (!poop_spawn_is_clean_end(status)) {
		(void)fprintf(stderr, "poopwm-session: poopwm %s during the logout\n",
			crash->reason);
		poop_crash_report(crash, &session->log.tail);
	}
	if (session->phase == PHASE_STOPPING)
		take_back(session);
}

static void handle_compositor_end(struct session *session, int status) {
	char what[64];
	poop_spawn_describe_end(status, what, sizeof(what));
	struct poop_crash crash = {
		.reason = session->hang != NULL ? session->hang : what,
		.version = session->message.version,
		.session_version = session->config->version,
		.ran_ms = poop_now_ms() - session->started,
		.pid = (long)session->compositor,
		.safe = session->safe,
		.has_dumped = poop_spawn_has_dumped(status),
	};
	session->compositor = 0;
	close_ready_fd(session);
	poop_compositor_log_end(&session->log);

	if (session->phase >= PHASE_LOOKING) {
		handle_late_end(session, &crash, status);
	} else if (WIFEXITED(status) && WEXITSTATUS(status) == EXIT_SUCCESS) {
		end(session, POOP_OK);
	} else if (WIFEXITED(status) && is_final(WEXITSTATUS(status))) {
		(void)fprintf(stderr,
			"poopwm-session: poopwm cannot run here (exit status %d)\n",
			WEXITSTATUS(status));
		end(session, POOP_ERR_SESSION);
	} else {
		handle_failure(session, what);
		poop_crash_report(&crash, &session->log.tail);
	}
}

// Orphans of any program in the session become our children, so there can be
// some that we have not started.
static void reap(struct session *session) {
	int status = 0;
	// The compositor first, because its end explains those of others.
	if (session->compositor != 0 &&
		waitpid(session->compositor, &status, WNOHANG) == session->compositor)
		handle_compositor_end(session, status);
	pid_t child = 0;
	while ((child = waitpid(-1, &status, WNOHANG)) > 0) {
		if (child == session->compositor)
			handle_compositor_end(session, status);
		poop_session_bus_note_end(&session->bus, child);
		poop_services_note_end(&session->services, child, status);
		poop_x11_service_note_end(session->x11, child, status);
	}
}

static void stop_bus(struct session *session) {
	poop_session_bus_end(&session->bus);
	enter(session, PHASE_STOPPING_BUS, STOP_TIMEOUT_MS);
}

// Whether anything is left to wait for. The helper for X11 apps ends without
// the compositor, and systemd never runs it.
static bool clean_up(struct session *session) {
	bool has_children = end_children(session, session->uses_force);
	if (session->x11->pid == 0)
		return has_children;
	if (session->uses_force)
		(void)kill(session->x11->pid, SIGKILL);
	return true;
}

static void handle_deadline(struct session *session) {
	if (session->phase == PHASE_WAITING) {
		start_compositor(session);
		return;
	}
	if (session->phase == PHASE_STOPPING_SERVICES) {
		(void)fputs(
			"poopwm-session: the services did not stop in time\n", stderr);
		(void)end_children(session, true);
		stop_compositor(session);
		return;
	}
	if (session->phase == PHASE_TAKING_BACK) {
		stop_bus(session);
		return;
	}
	if (session->phase == PHASE_STOPPING_BUS) {
		poop_session_bus_kill(&session->bus);
		session->deadline = POOP_NEVER;
		return;
	}
	if (session->phase == PHASE_CLEANING_UP) {
		if (session->uses_force) {
			enter(session, PHASE_ENDED, -1);
			return;
		}
		session->uses_force = true;
		enter(session, PHASE_CLEANING_UP, KILL_TIMEOUT_MS);
		(void)clean_up(session); // each end wakes us for the next
		return;
	}
	session->hang = "did not answer in time";
	if (session->phase == PHASE_STOPPING)
		session->hang = "did not stop in time";
	(void)fprintf(stderr, "poopwm-session: poopwm %s\n", session->hang);
	(void)kill(session->compositor, SIGKILL);
	session->deadline = POOP_NEVER; // the end of the process comes next
}

static void wait_for_event(const struct session *session) {
	int64_t deadline = session->deadline;
	const int64_t others[] = {
		services_deadline(session),
		poop_services_deadline_ms(&session->services),
		poop_x11_service_deadline_ms(session->x11),
		poop_session_bus_deadline_ms(&session->bus),
		poop_bus_deadline_ms(session->priority.system),
		poop_bus_deadline_ms(session->x11_search.system),
	};
	for (size_t i = 0; i < sizeof(others) / sizeof(others[0]); i++)
		if (others[i] < deadline)
			deadline = others[i];
	struct pollfd sources[] = {
		{.fd = session->wake_fd, .events = POLLIN},
		{.fd = session->ready_fd, .events = POLLIN}, // -1 is skipped
		{.fd = session->log.fd, .events = POLLIN},
		{.fd = takes_requests(session) ? session->launch_ends[0] : -1,
			.events = POLLIN},
		{.fd = poop_session_bus_fd(&session->bus),
			.events = poop_session_bus_events(&session->bus)},
		{.fd = poop_bus_fd(session->priority.system),
			.events = poop_bus_events(session->priority.system)},
		{.fd = poop_bus_fd(session->x11_search.system),
			.events = poop_bus_events(session->x11_search.system)},
	};
	(void)poll(
		sources, sizeof(sources) / sizeof(sources[0]), poop_ms_until(deadline));
	char ignored[64];
	while (read(session->wake_fd, ignored, sizeof(ignored)) > 0)
		continue;
}

static enum poop_error run(const struct poop_session_config *config,
	const struct poop_listen_socket *listener, struct poop_x11_service *x11,
	bool inside_another) {
	struct session session = {
		.config = config,
		.listener = listener,
		.x11 = x11,
		.inside_another = inside_another,
		.wake_fd = wake_ends[0],
		.parent_fd = life_ends[0],
		.ready_fd = -1,
		.log = {.fd = -1},
		.services_due = POOP_NEVER,
	};
	if (!poop_launcher_open(session.launch_ends))
		return POOP_ERR_SIGNAL;
	(void)poop_reaper_enter(); // without it, detached programs can stay
	poop_spawn_hide_inherited();
	poop_session_bus_begin(&session.bus);
	enter(&session, PHASE_BUS, -1);
	while (session.phase != PHASE_ENDED) {
		if (session.phase == PHASE_BUS &&
			poop_session_bus_is_settled(&session.bus))
			enter(&session, PHASE_WAITING, 0);
		wait_for_event(&session);
		poop_compositor_log_read(&session.log);
		poop_session_bus_process(&session.bus);
		poop_priority_process(&session.priority);
		poop_x11_search_process(&session.x11_search);
		read_ready_message(&session);
		announce(&session);
		start_services(&session);
		take_request(&session);
		poop_services_process(&session.services);
		poop_x11_service_process(session.x11);
		if (logout_requested != 0 && session.phase < PHASE_LOOKING)
			end(&session, POOP_OK);
		reap(&session);
		if (session.phase == PHASE_LOOKING && session.x11_search.is_over)
			stop_services(&session);
		if (session.phase == PHASE_STOPPING_SERVICES &&
			!end_children(&session, false) &&
			!poop_services_are_stopping(&session.services))
			stop_compositor(&session);
		if (session.phase == PHASE_TAKING_BACK &&
			!poop_session_bus_is_taking_back(&session.bus))
			stop_bus(&session);
		if (session.phase == PHASE_STOPPING_BUS && session.bus.daemon == 0)
			enter(&session, PHASE_CLEANING_UP, STOP_TIMEOUT_MS);
		if (session.phase == PHASE_CLEANING_UP && !clean_up(&session))
			enter(&session, PHASE_ENDED, -1);
		if (poop_now_ms() >= session.deadline)
			handle_deadline(&session);
	}
	poop_services_destroy(&session.services);
	poop_x11_search_end(&session.x11_search);
	return session.result;
}

// WAYLAND_DISPLAY and DISPLAY stay as they are: if we run inside another
// session, poopwm needs them to open its window there. own_display is ours for
// X11, or NULL.
static bool describe_session(const struct poop_listen_socket *listener,
	const char *own_display, bool *inside_another) {
	// Unless one names our own socket. Then that session is long gone.
	const char *display = getenv("WAYLAND_DISPLAY");
	if (display != NULL &&
		(strcmp(display, listener->name) == 0 ||
			strcmp(display, listener->address.sun_path) == 0) &&
		unsetenv("WAYLAND_DISPLAY") != 0)
		return false;
	const char *x11_display = getenv("DISPLAY");
	if (x11_display != NULL && own_display != NULL &&
		strcmp(x11_display, own_display) == 0 && unsetenv("DISPLAY") != 0)
		return false;
	const struct poop_session_env inherited = read_environment();
	*inside_another = poop_session_env_is_nested(&inherited);
	struct poop_assignment plan[POOP_SESSION_ENV_MAX];
	size_t count = poop_session_env_plan(&inherited, plan);
	for (size_t i = 0; i < count; i++)
		if (setenv(plan[i].name, plan[i].value, 1) != 0)
			return false;
	return true;
}

enum poop_error poop_session_run(const struct poop_session_config *config) {
	enum poop_error error = poop_runtime_dir_probe();
	if (error != POOP_OK)
		return error;
	if (!open_pipe(wake_ends) || !open_pipe(life_ends) || !catch_signals())
		return POOP_ERR_SIGNAL;
	struct poop_listen_socket listener;
	error = poop_listen_socket_open(getenv("XDG_RUNTIME_DIR"), &listener);
	if (error != POOP_OK)
		return error;
	struct poop_x11_service x11;
	poop_x11_service_open(&x11, config->compositor);
	bool inside_another = false;
	if (describe_session(
			&listener, poop_x11_service_display(&x11), &inside_another))
		error = run(config, &listener, &x11, inside_another);
	else
		error = POOP_ERR_MEMORY;
	poop_x11_service_close(&x11);
	poop_listen_socket_close(&listener);
	return error;
}
