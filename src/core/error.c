#include "poopwm/core/error.h"

static const char no_host[] =
	"this login has no screen, for example because it came over SSH; "
	"log in on a TTY of the computer, or set WLR_BACKENDS";
static const char runtime_dir_unset[] =
	"XDG_RUNTIME_DIR is not set to an absolute path; "
	"the login manager should set it up";
static const char runtime_dir_missing[] =
	"XDG_RUNTIME_DIR is not an existing directory; "
	"the login manager should create it";
static const char runtime_dir_owner[] =
	"XDG_RUNTIME_DIR belongs to another user; "
	"the login manager should set up your own";
static const char runtime_dir_mode[] =
	"XDG_RUNTIME_DIR is not private, its mode must be 0700; "
	"the login manager should set that";
static const char no_keymap[] =
	"could not load a keyboard layout; is xkeyboard-config installed?";

const char *poop_error_string(enum poop_error error) {
	// No default: adding an error without describing it must not compile.
	switch (error) {
	case POOP_OK:
		return "no error";
	case POOP_ERR_NO_HOST:
		return no_host;
	case POOP_ERR_MEMORY:
		return "out of memory";
	case POOP_ERR_DISPLAY:
		return "could not create the Wayland display";
	case POOP_ERR_SIGNAL:
		return "could not install signal handlers";
	case POOP_ERR_BACKEND:
		return "could not create a wlroots backend";
	case POOP_ERR_RENDERER:
		return "could not create a renderer";
	case POOP_ERR_ALLOCATOR:
		return "could not create a buffer allocator";
	case POOP_ERR_SCENE:
		return "could not create the scene graph";
	case POOP_ERR_KEYMAP:
		return no_keymap;
	case POOP_ERR_SOCKET:
		return "could not open a Wayland socket; is XDG_RUNTIME_DIR set?";
	case POOP_ERR_SOCKET_FD:
		return "the socket from --socket-fd is not usable";
	case POOP_ERR_PARENT_FD:
		return "the pipe from --parent-fd is not usable";
	case POOP_ERR_START:
		return "could not start the backend";
	case POOP_ERR_BACKEND_LOST:
		return "the backend went away; did the parent session end?";
	case POOP_ERR_RUNTIME_DIR_UNSET:
		return runtime_dir_unset;
	case POOP_ERR_RUNTIME_DIR_MISSING:
		return runtime_dir_missing;
	case POOP_ERR_RUNTIME_DIR_OWNER:
		return runtime_dir_owner;
	case POOP_ERR_RUNTIME_DIR_MODE:
		return runtime_dir_mode;
	case POOP_ERR_SESSION:
		return "the compositor could not be kept running";
	case POOP_ERR_NO_DBUS:
		return "this build has no D-Bus support";
	case POOP_ERR_BUS:
		return "the message bus does not answer";
	case POOP_ERR_DESKTOP_ENTRY:
		return "this is not a valid desktop entry";
	case POOP_ERR_NO_POOPWM:
		return "there is no poopwm of the same version to work for";
	case POOP_ERR_XWAYLAND:
		return "Xwayland could not be kept running";
	}
	return "unknown error";
}
