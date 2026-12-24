#include "poopwm/core/error.h"

static const char no_host[] =
	"refusing to start on a bare TTY: input is not supported yet; "
	"run inside a Wayland or X11 session, or set WLR_BACKENDS";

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
	case POOP_ERR_SOCKET:
		return "could not open a Wayland socket; is XDG_RUNTIME_DIR set?";
	case POOP_ERR_SOCKET_FD:
		return "the socket from --socket-fd is not usable";
	case POOP_ERR_START:
		return "could not start the backend";
	case POOP_ERR_BACKEND_LOST:
		return "the backend went away; did the parent session end?";
	case POOP_ERR_RUNTIME_DIR_UNSET:
	case POOP_ERR_RUNTIME_DIR_MISSING:
	case POOP_ERR_RUNTIME_DIR_OWNER:
	case POOP_ERR_RUNTIME_DIR_MODE:
		return "";
	}
	return "unknown error";
}
