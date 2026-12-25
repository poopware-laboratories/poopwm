#ifndef POOPWM_PLATFORM_PROGRAM_PATH_H
#define POOPWM_PLATFORM_PROGRAM_PATH_H

#include <stdbool.h>
#include <stddef.h>

// Finds a program as a shell would: name is a path if it has a slash, and else
// searched in PATH. path then starts at the root, even if name or PATH doesn't.
// Returns false if there is none that we may run.
bool poop_program_find(const char *name, char *path, size_t size);

// Where the first part of a list such as PATH ends.
const char *poop_path_list_end(const char *list);

#endif
