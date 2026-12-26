#include "poopwm/core/check.h"

#include "poopwm/core/error.h"

#include <stdbool.h>
#include <stddef.h>

typedef struct poop_check_line line;

static const char no_compositor[] =
	"poopwm is missing or can't be run; 'make install' adds it";
static const char neighbor[] =
	"you have another one, so programs that D-Bus or systemd start will open "
	"there";
static const char no_bus[] =
	"D-Bus is not running and dbus-daemon is not installed, so there are no "
	"notifications, portals or screen sharing";
static const char dead_bus[] =
	"DBUS_SESSION_BUS_ADDRESS names one that does not answer, so there are no "
	"notifications, portals or screen sharing";
static const char no_units[] =
	"your apps don't start, because systemd doesn't know "
	"poopwm-session.target; 'make install' adds it";
static const char no_priority[] =
	"neither your limits nor rtkit allow a higher one, so a busy system can "
	"delay what you see";
static const char no_x11_helper[] =
	"they don't start, because poopwm-x11 is missing; 'make install' adds it";

static line describe_runtime_dir(const struct poop_check_facts *facts) {
	line folder = {POOP_CHECK_GOOD, "Runtime directory",
		"XDG_RUNTIME_DIR is private and yours"};
	if (facts->runtime_dir != POOP_OK) {
		folder.level = POOP_CHECK_FATAL;
		folder.text = poop_error_string(facts->runtime_dir);
	}
	return folder;
}

static line describe_compositor(const struct poop_check_facts *facts) {
	line compositor = {POOP_CHECK_GOOD, "Compositor", "poopwm is installed"};
	if (!facts->has_compositor) {
		compositor.level = POOP_CHECK_FATAL;
		compositor.text = no_compositor;
	}
	return compositor;
}

static line describe_screen(const struct poop_check_facts *facts) {
	line screen = {POOP_CHECK_GOOD, "Screen", "poopwm can start here"};
	if (!facts->has_screen) {
		screen.level = POOP_CHECK_FATAL;
		screen.text = poop_error_string(POOP_ERR_NO_HOST);
	} else if (facts->inside_another) {
		screen.text = "poopwm opens in a window of the session you are in";
	}
	return screen;
}

static line describe_neighbor(const struct poop_check_facts *facts) {
	line others = {POOP_CHECK_GOOD, "Other sessions",
		"none that shares D-Bus or systemd with this one"};
	if (facts->has_neighbor) {
		others.level = POOP_CHECK_GAP;
		others.text = neighbor;
	}
	return others;
}

static line describe_bus(const struct poop_check_facts *facts) {
	line bus = {POOP_CHECK_GOOD, "Message bus", "D-Bus is running"};
	if (facts->bus == POOP_CHECK_CAN_START_BUS) {
		bus.text = "D-Bus is not running, so the session starts one";
	} else if (facts->bus == POOP_CHECK_NO_BUS) {
		bus.level = POOP_CHECK_GAP;
		bus.text = no_bus;
	} else if (facts->bus == POOP_CHECK_DEAD_BUS) {
		bus.level = POOP_CHECK_GAP;
		bus.text = dead_bus;
	}
	return bus;
}

static line describe_autostart(const struct poop_check_facts *facts) {
	line apps = {POOP_CHECK_GOOD, "Autostart", "systemd starts your apps"};
	if (facts->inside_another || facts->has_neighbor) {
		apps.level = POOP_CHECK_GAP;
		apps.text = "your apps don't start, because the other session has them";
	} else if (facts->systemd == POOP_CHECK_NO_SYSTEMD) {
		apps.text = "the session starts your apps itself, without systemd";
	} else if (facts->systemd == POOP_CHECK_NO_UNITS) {
		apps.level = POOP_CHECK_GAP;
		apps.text = no_units;
	} else if (facts->systemd == POOP_CHECK_SILENT_SYSTEMD) {
		apps.level = POOP_CHECK_GAP;
		apps.text = "your apps may not start, because systemd does not answer";
	}
	return apps;
}

static line describe_priority(const struct poop_check_facts *facts) {
	line priority = {
		POOP_CHECK_GOOD, "Priority", "poopwm may use realtime priority"};
	if (facts->priority == POOP_CHECK_RTKIT) {
		priority.text = "rtkit gives poopwm a higher one";
	} else if (facts->priority == POOP_CHECK_NO_PRIORITY) {
		priority.level = POOP_CHECK_GAP;
		priority.text = no_priority;
	}
	return priority;
}

static line describe_terminal(const struct poop_check_facts *facts) {
	line terminal = {
		POOP_CHECK_GOOD, "Terminal", "Super+Return opens poopterm"};
	if (!facts->has_terminal) {
		terminal.level = POOP_CHECK_GAP;
		terminal.text =
			"poopterm is not installed, so Super+Return does nothing";
	}
	return terminal;
}

static line describe_x11(const struct poop_check_facts *facts) {
	line x11 = {
		POOP_CHECK_GOOD, "X11 apps", "Xwayland starts when one needs it"};
	if (facts->x11 == POOP_CHECK_NO_XWAYLAND) {
		x11.level = POOP_CHECK_GAP;
		x11.text = "they don't start, because Xwayland is not installed";
	} else if (facts->x11 == POOP_CHECK_NO_X11_HELPER) {
		x11.level = POOP_CHECK_GAP;
		x11.text = no_x11_helper;
	}
	return x11;
}

bool poop_check_describe(const struct poop_check_facts *facts,
	struct poop_check_line lines[POOP_CHECK_LINES]) {
	// What prevents a session comes first.
	static line (*const describe[POOP_CHECK_LINES])(
		const struct poop_check_facts *facts) = {
		describe_runtime_dir,
		describe_compositor,
		describe_screen,
		describe_neighbor,
		describe_bus,
		describe_autostart,
		describe_priority,
		describe_terminal,
		describe_x11,
	};
	bool can_start = true;
	for (size_t i = 0; i < POOP_CHECK_LINES; i++) {
		lines[i] = describe[i](facts);
		can_start = can_start && lines[i].level != POOP_CHECK_FATAL;
	}
	return can_start;
}

const char *poop_check_level_name(enum poop_check_level level) {
	// No default: a new level without a word must not compile.
	switch (level) {
	case POOP_CHECK_GOOD:
		return "ok";
	case POOP_CHECK_GAP:
		return "note";
	case POOP_CHECK_FATAL:
		return "error";
	}
	return "unknown";
}
