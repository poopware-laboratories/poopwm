#ifndef POOPWM_CORE_EXIT_STATUS_H
#define POOPWM_CORE_EXIT_STATUS_H

// How poopwm ends, besides EXIT_SUCCESS after a logout and EXIT_FAILURE after
// an error. Starting it again cannot help in these cases.
enum poop_exit_status {
	POOP_EXIT_BAD_ARGUMENTS = 2,
	POOP_EXIT_NO_HOST = 3, // nowhere to run
};

#endif
