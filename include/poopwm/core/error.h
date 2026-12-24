#ifndef POOPWM_CORE_ERROR_H
#define POOPWM_CORE_ERROR_H

enum poop_error {
	POOP_OK = 0,
	POOP_ERR_NO_HOST,
	POOP_ERR_MEMORY,
	POOP_ERR_DISPLAY,
	POOP_ERR_SIGNAL,
	POOP_ERR_BACKEND,
	POOP_ERR_RENDERER,
	POOP_ERR_ALLOCATOR,
	POOP_ERR_SCENE,
	POOP_ERR_SOCKET,
	POOP_ERR_SOCKET_FD,
	POOP_ERR_START,
	POOP_ERR_BACKEND_LOST,
};

// Describes an error for the user. Never returns NULL.
const char *poop_error_string(enum poop_error error);

#endif
