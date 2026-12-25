#ifndef POOPWM_PLATFORM_X11_SEARCH_H
#define POOPWM_PLATFORM_X11_SEARCH_H

#include <stdbool.h>

struct poop_bus;

// Asks logind for an X11 session of ours besides this one. That also finds
// those whose X server runs as root. Start with an empty struct.
struct poop_x11_search {
	struct poop_bus *system; // to wait for, or NULL if nothing is going on
	bool is_over;
	bool has_found_one; // by the last search
};

// Forgets an earlier answer. Without logind, the search is over at once.
void poop_x11_search_begin(struct poop_x11_search *search);
void poop_x11_search_process(struct poop_x11_search *search);
void poop_x11_search_end(struct poop_x11_search *search);

#endif
