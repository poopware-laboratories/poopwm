// A pretended monitor that has modes, as real ones do. Those of the headless
// backend have none.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_SCREEN_H
#define POOP_SCREEN_H

#include <wlr/types/wlr_output.h>

#include <stdbool.h>

struct wl_event_loop;
struct wlr_backend;

struct poop_screen {
	struct wlr_output output;
	struct wlr_output_mode modes[8];
	int mode_count;
	int limit; // in mHz: the cable is too poor for anything faster
	const struct wlr_output_mode *refused; // the last one because of that
	int refusals; // how many there were
	bool refuses_to_vary; // its refresh rate, whatever it says
	bool refuses_ten_bits; // for each color
	bool was_asked_for_ten_bits;
	bool refuses_to_tear;
	bool was_asked_to_tear;
	int pictures; // how many it got
	int torn; // how many of them may have torn
};

// It works with every mode at first. The caller destroys its output.
void poop_screen_init(struct poop_screen *screen, struct wlr_backend *backend,
	struct wl_event_loop *loop);

struct wlr_output_mode *poop_screen_add_mode(
	struct poop_screen *screen, int width, int height, int refresh);

#endif
