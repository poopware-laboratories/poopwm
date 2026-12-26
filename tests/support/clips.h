// Two programs without a window that copy and paste. One speaks X11, as xclip
// does, and the other one Wayland, as wl-copy and wl-paste do.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_CLIPS_H
#define POOP_CLIPS_H

#include "app.h"
#include "x11_app.h"

#include <stdbool.h>
#include <stddef.h>
#include <time.h>
#include <xcb/xproto.h>

struct ext_data_control_device_v1;
struct ext_data_control_manager_v1;
struct ext_data_control_offer_v1;
struct ext_data_control_source_v1;
struct wl_registry;

enum poop_clip_slot {
	POOP_CLIP_COPIED,
	POOP_CLIP_SELECTED, // for the middle button
	POOP_CLIP_SLOTS,
};

// Something to copy, or what was pasted.
struct poop_clip {
	const char *format; // a MIME type, or a name of X11. NULL for nothing
	const char *data;
	size_t length;
};

struct poop_clip_x11 {
	struct poop_x11_app app;
	xcb_window_t window; // for everything
	struct {
		struct poop_clip clip;
		xcb_window_t reader; // who gets it in parts, or none
		xcb_atom_t property;
		size_t sent;
	} slots[POOP_CLIP_SLOTS];
	bool refuses; // it says that it doesn't have the data
	bool is_silent; // it doesn't answer whoever wants the data
	bool hesitates; // it keeps those who want the list of formats waiting
	xcb_selection_request_event_t waiting; // the last one of these
	int requests; // how often somebody wanted something
	bool has_answer; // to what it has asked for
	xcb_atom_t answer; // the property with it, or none
	xcb_timestamp_t time; // when somebody has last changed a property
	const xcb_atom_t *list; // of formats, instead of the usual one, or NULL
	size_t list_length;
	bool has_part; // the property has changed since
};

struct poop_clip_wayland {
	struct poop_app app;
	struct wl_registry *registry;
	struct ext_data_control_manager_v1 *manager;
	struct ext_data_control_device_v1 *device;
	int useless_formats; // so many come behind those that it copies
	int pause_ms; // for so long, it stops once when it has sent half
	struct timespec pause_start;
	struct ext_data_control_offer_v1 *newest;
	char newest_types[256];
	struct {
		struct poop_clip clip;
		struct ext_data_control_source_v1 *source; // NULL if it has nothing
		struct ext_data_control_offer_v1 *offer; // of anybody, or NULL
		char types[256]; // of the offer, such as "text/plain image/png "
		int changes; // how often the offer was replaced
		int reader; // gets data from it, or -1
		size_t sent;
	} slots[POOP_CLIP_SLOTS];
};

// Both, and everybody who has to work for them.
struct poop_clips {
	struct poop_helper *helper;
	struct poop_clip_wayland wayland;
	struct poop_clip_x11 x11;
	struct poop_x11_app observer; // to wait for the helper
	bool is_frozen; // the helper
};

// Starts the Wayland program. The other one starts the X server.
void poop_clips_start(struct poop_clips *clips, struct poop_helper *helper);
void poop_clips_start_x11(struct poop_clips *clips);

void poop_clips_stop_x11(struct poop_clips *clips);
void poop_clips_stop(struct poop_clips *clips);

// Lets everybody work for a moment.
void poop_clips_turn(struct poop_clips *clips, int turn);

#define POOP_CLIPS_UNTIL(clips, condition) \
	do \
		for (int turn_ = 0; !(condition); turn_++) \
			poop_clips_turn((clips), turn_); \
	while (false)

// Until the helper has handled everything so far.
void poop_clips_sync(struct poop_clips *clips);

// Stops the helper, or lets it go on. Meanwhile, nobody waits for it.
void poop_clips_freeze(struct poop_clips *clips, bool is_frozen);

// Copies something, and waits until both sides know. Without a format, it
// clears what is there.
void poop_clips_copy_x11(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, const char *data, size_t length);
void poop_clips_copy_wayland(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, const char *data, size_t length);

// Pastes. What was pasted before is gone then. The format is NULL if it gets
// nothing.
struct poop_clip poop_clips_paste_x11(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format);
struct poop_clip poop_clips_paste_wayland(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format);

// The two halves of these. The X11 program can paste into any window.
void poop_clips_ask_x11(struct poop_clips *clips, enum poop_clip_slot slot,
	const char *format, xcb_window_t window);
struct poop_clip poop_clips_take_x11(
	struct poop_clips *clips, xcb_window_t window);
int poop_clips_ask_wayland(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format);
struct poop_clip poop_clips_take_wayland(struct poop_clips *clips, int fd);

// Answers those that wait for the list of formats.
void poop_clips_stop_hesitating(struct poop_clips *clips);

// Whether X11 apps find this format in the list.
bool poop_clips_lists_x11(
	struct poop_clips *clips, enum poop_clip_slot slot, const char *format);

// Who has it in the X server, or none.
xcb_window_t poop_clips_owner(
	struct poop_clips *clips, enum poop_clip_slot slot);

#endif
