#include "poopwm/platform/system_check.h"

#include "poopwm/core/bus_choice.h"
#include "poopwm/core/check.h"
#include "poopwm/core/error.h"
#include "poopwm/core/host.h"
#include "poopwm/core/session_env.h"
#include "poopwm/platform/bus.h"
#include "poopwm/platform/clock.h"
#include "poopwm/platform/probe.h"
#include "poopwm/platform/program_path.h"
#include "poopwm/platform/realtime.h"
#include "poopwm/platform/session_bus.h"
#include "poopwm/platform/x11_search.h"
#include "poopwm/platform/x11_service.h"

#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

enum { PATH_SIZE = 4096 };

// The answer to one question on a bus.
struct answer {
	bool is_over;
	bool is_yes;
	bool is_shared; // systemd, with another graphical session
};

static void note_answer(void *data, bool present) {
	struct answer *answer = data;
	answer->is_over = true;
	answer->is_yes = present;
}

static void note_systemd(void *data, bool present, bool is_shared) {
	note_answer(data, present);
	struct answer *answer = data;
	answer->is_shared = is_shared;
}

static void wait_for_bus(const struct poop_bus *bus) {
	struct pollfd source = {
		.fd = poop_bus_fd(bus), .events = poop_bus_events(bus)};
	(void)poll(&source, 1, poop_ms_until(poop_bus_deadline_ms(bus)));
}

// Every question gets an answer, because the bus gives up after a while.
static void wait_for_answer(struct poop_bus *bus, const struct answer *answer) {
	while (!answer->is_over) {
		wait_for_bus(bus);
		(void)poop_bus_process(bus);
	}
}

static bool has_program(const char *name) {
	char path[PATH_SIZE];
	return poop_program_find(name, path, sizeof(path));
}

static bool has_x11_session(void) {
	struct poop_x11_search search = {.system = NULL};
	poop_x11_search_begin(&search);
	while (!search.is_over) {
		wait_for_bus(search.system);
		poop_x11_search_process(&search);
	}
	bool has_found_one = search.has_found_one;
	poop_x11_search_end(&search);
	return has_found_one;
}

static void look_for_systemd(
	struct poop_check_facts *facts, struct poop_bus *bus) {
	struct answer systemd = {.is_over = false};
	poop_bus_find_systemd(bus, note_systemd, &systemd);
	wait_for_answer(bus, &systemd);
	facts->has_neighbor = facts->has_neighbor || systemd.is_shared;
	if (!poop_bus_has_systemd(bus))
		return;
	facts->systemd = POOP_CHECK_SILENT_SYSTEMD;
	if (!systemd.is_yes)
		return;
	struct answer unit = {.is_over = false};
	poop_bus_find_unit(bus, "poopwm-session.target", note_answer, &unit);
	wait_for_answer(bus, &unit);
	facts->systemd = unit.is_yes ? POOP_CHECK_HAS_UNITS : POOP_CHECK_NO_UNITS;
}

static void look_for_bus(struct poop_check_facts *facts) {
	char address[512];
	enum poop_bus_choice choice =
		poop_session_bus_choose(address, sizeof(address));
	if (choice == POOP_BUS_START_OWN) {
		if (poop_session_bus_can_start())
			facts->bus = POOP_CHECK_CAN_START_BUS;
		return;
	}
	facts->bus = POOP_CHECK_DEAD_BUS;
	if (choice == POOP_BUS_USE_SOCKET &&
		setenv("DBUS_SESSION_BUS_ADDRESS", address, 1) != 0)
		return;
	struct poop_bus *bus = NULL;
	if (poop_bus_connect(POOP_BUS_SESSION, &bus) != POOP_OK)
		return;
	look_for_systemd(facts, bus);
	if (poop_bus_is_ready(bus))
		facts->bus = POOP_CHECK_HAS_BUS;
	poop_bus_destroy(bus);
}

static bool has_rtkit(void) {
	struct poop_bus *bus = NULL;
	if (poop_bus_connect(POOP_BUS_SYSTEM, &bus) != POOP_OK)
		return false;
	struct answer rtkit = {.is_over = false};
	poop_bus_find_service(
		bus, "org.freedesktop.RealtimeKit1", note_answer, &rtkit);
	wait_for_answer(bus, &rtkit);
	poop_bus_destroy(bus);
	return rtkit.is_yes;
}

bool poop_system_check(const char *compositor) {
	const struct poop_host_env host = {
		.wayland_display = getenv("WAYLAND_DISPLAY"),
		.wayland_socket = getenv("WAYLAND_SOCKET"),
		.x11_display = getenv("DISPLAY"),
		.wlr_backends = getenv("WLR_BACKENDS"),
		.session_id = getenv("XDG_SESSION_ID"),
		.seat = getenv("XDG_SEAT"),
	};
	const struct poop_session_env env = {
		.wayland_display = host.wayland_display,
		.x11_display = host.x11_display,
	};
	struct poop_check_facts facts = {
		.runtime_dir = poop_runtime_dir_probe(),
		.has_compositor = has_program(compositor),
		.has_screen = poop_host_allows_start(&host),
		.inside_another = poop_session_env_is_nested(&env),
		.has_neighbor = poop_neighbor_answers(NULL, NULL) || has_x11_session(),
		.bus = POOP_CHECK_NO_BUS,
		.systemd = POOP_CHECK_NO_SYSTEMD,
		.priority = POOP_CHECK_NO_PRIORITY,
		.has_terminal = has_program("poopterm"),
		.x11 = POOP_CHECK_NO_X11_HELPER,
	};
	char helper[POOP_X11_HELPER_SIZE];
	if (poop_x11_helper_find(compositor, helper, sizeof(helper)))
		facts.x11 = has_program("Xwayland") ? POOP_CHECK_HAS_X11
											: POOP_CHECK_NO_XWAYLAND;
	look_for_bus(&facts);
	// As poopwm does. It only counts for this process, which is about to end.
	if (poop_realtime_enter())
		facts.priority = POOP_CHECK_OWN_LIMIT;
	else if (has_rtkit())
		facts.priority = POOP_CHECK_RTKIT;

	struct poop_check_line lines[POOP_CHECK_LINES];
	bool can_start = poop_check_describe(&facts, lines);
	for (size_t i = 0; i < POOP_CHECK_LINES; i++)
		printf("%-5s  %-17s  %s\n", poop_check_level_name(lines[i].level),
			lines[i].subject, lines[i].text);
	printf("\n%s\n",
		can_start ? "A session can start here." : "No session can start here.");
	return can_start;
}
