#ifndef POOPWM_PLATFORM_LAUNCHER_H
#define POOPWM_PLATFORM_LAUNCHER_H

#include "poopwm/core/launch.h"

#include <stdbool.h>

// A private line on which poopwm asks the session to start apps. ends[0] is for
// the session and ends[1] for poopwm. No other program gets one of them.
bool poop_launcher_open(int ends[2]);

// Asks for an app. Never waits. Returns false if the request can't be sent, or
// if too many are waiting. argv ends with NULL.
bool poop_launcher_send(int fd, const char *const argv[]);

// Gives a token to the app that is asked for next, see activation.h. False for
// the same reasons, and then it gets none.
bool poop_launcher_send_token(int fd, const char *token);

// Begins with all zeros. Use the same one each time, because the token can
// arrive before the rest.
struct poop_launcher_request {
	char data[POOP_LAUNCH_SIZE + 1]; // one more, to notice what is too long
	char *argv[POOP_LAUNCH_ARGUMENTS + 1]; // points to data
	char token[POOP_LAUNCH_TOKEN_SIZE]; // empty if it has none
	bool is_over; // so the token is for no other
};

enum poop_launcher_answer {
	POOP_LAUNCHER_NOTHING, // is waiting
	POOP_LAUNCHER_REQUEST,
	POOP_LAUNCHER_NONSENSE,
};

// Takes the next request, if there is one.
enum poop_launcher_answer poop_launcher_receive(
	int fd, struct poop_launcher_request *request);

#endif
