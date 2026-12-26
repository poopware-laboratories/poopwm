#ifndef POOPWM_CORE_LAUNCH_H
#define POOPWM_CORE_LAUNCH_H

#include <stdbool.h>
#include <stddef.h>

// How poopwm asks the session to start an app: one message with the program and
// its arguments, each followed by a NUL byte.
enum {
	POOP_LAUNCH_SIZE = 65536,
	POOP_LAUNCH_ARGUMENTS = 256, // with the program
	POOP_LAUNCH_TOKEN_SIZE = 128, // with the NUL byte
};

// Writes the message to out and returns its length. Returns 0 if it doesn't
// fit, or if argv names no program. argv ends with NULL.
size_t poop_launch_encode(const char *const argv[], char *out, size_t size);

// Points argv at the strings in data and ends it with NULL. Returns false if
// data is no such message.
bool poop_launch_decode(
	char *data, size_t length, char *argv[static POOP_LAUNCH_ARGUMENTS + 1]);

// The token for the next app is a message of its own. It begins with a NUL
// byte, so that a session from before an update refuses it, but still starts
// the app. Writes it to out and returns its length, or 0 if it doesn't fit or
// is empty.
size_t poop_launch_encode_token(const char *token, char *out, size_t size);

// NULL if data is no such message. Otherwise a part of it.
const char *poop_launch_decode_token(const char *data, size_t length);

#endif
