#ifndef POOPWM_CORE_UNIT_NAME_H
#define POOPWM_CORE_UNIT_NAME_H

enum { POOP_UNIT_NAME_SIZE = 256 }; // systemd allows no more

// Names the systemd unit of an app after its program:
// "app-poopwm-foot@4711x3.service". Portals read the name of the app from it.
// session and number keep it unique, and only letters and digits may do that.
void poop_unit_name(const char *program, long session, unsigned number,
	char out[static POOP_UNIT_NAME_SIZE]);

// Names the slice that holds all of them: "app-poopwm-4711.slice".
void poop_unit_slice_name(long session, char out[static POOP_UNIT_NAME_SIZE]);

#endif
