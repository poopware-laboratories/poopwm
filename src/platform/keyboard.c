#include "poopwm/platform/keyboard.h"

#include "poopwm/core/error.h"
#include "poopwm/core/shortcut.h"
#include "poopwm/platform/input.h"
#include "poopwm/platform/press.h"
#include "poopwm/platform/seat.h"

#include <wayland-server-core.h>
#include <wayland-server-protocol.h>
#include <wayland-util.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/util/log.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

enum {
	REPEAT_RATE = 25, // per second
	REPEAT_DELAY_MS = 600,
	XKB_OFFSET = 8, // from the numbers of Linux to those of X11
	ASCII_END = 0x80,
};

struct poop_keyboards {
	struct wlr_seat *seat;
	struct poop_press *press;
	struct poop_input_handler handler;
	struct xkb_keymap *keymap;
	struct wlr_keyboard_group *group; // what the seat takes for the keyboard
	struct wl_listener key;
	struct wl_listener modifiers;
	struct wl_list members; // member.link
	// The keys of shortcuts that are still held. No app knows about them.
	uint32_t hidden[WLR_KEYBOARD_KEYS_CAP];
	size_t hidden_count;
};

// One keyboard that is plugged in.
struct member {
	struct wl_list link;
	struct poop_keyboards *keyboards;
	struct wlr_keyboard *keyboard;
	struct wl_listener destroy;
};

static bool hide(struct poop_keyboards *keyboards, uint32_t key) {
	if (keyboards->hidden_count == WLR_KEYBOARD_KEYS_CAP)
		return false;
	keyboards->hidden[keyboards->hidden_count++] = key;
	return true;
}

static bool is_hidden(const struct poop_keyboards *keyboards, uint32_t key) {
	for (size_t i = 0; i < keyboards->hidden_count; i++)
		if (keyboards->hidden[i] == key)
			return true;
	return false;
}

// Whether the key was hidden. It is not any more.
static bool unhide(struct poop_keyboards *keyboards, uint32_t key) {
	for (size_t i = 0; i < keyboards->hidden_count; i++)
		if (keyboards->hidden[i] == key) {
			keyboards->hidden[i] = keyboards->hidden[--keyboards->hidden_count];
			return true;
		}
	return false;
}

// What the key means without modifiers. Shortcuts are Latin letters, so if the
// layout is for another script, the next one that has such a letter decides.
static xkb_keysym_t plain_symbol(
	const struct wlr_keyboard *keyboard, uint32_t key) {
	xkb_keycode_t code = key + XKB_OFFSET;
	xkb_layout_index_t count =
		xkb_keymap_num_layouts_for_key(keyboard->keymap, code);
	xkb_layout_index_t active =
		xkb_state_key_get_layout(keyboard->xkb_state, code);
	for (xkb_layout_index_t i = 0; i < count; i++) {
		const xkb_keysym_t *symbols = NULL;
		int found = xkb_keymap_key_get_syms_by_level(
			keyboard->keymap, code, (active + i) % count, 0, &symbols);
		// 0 for keys that are not a character.
		if (found == 1 && xkb_keysym_to_utf32(symbols[0]) < ASCII_END)
			return symbols[0];
	}
	return XKB_KEY_NoSymbol;
}

static enum poop_shortcut find_shortcut(
	struct wlr_keyboard *keyboard, uint32_t key) {
	static const struct {
		uint32_t theirs;
		unsigned ours;
	} names[] = {
		{WLR_MODIFIER_SHIFT, POOP_MODIFIER_SHIFT},
		{WLR_MODIFIER_CTRL, POOP_MODIFIER_CTRL},
		{WLR_MODIFIER_ALT, POOP_MODIFIER_ALT},
		{WLR_MODIFIER_LOGO, POOP_MODIFIER_LOGO},
	};
	uint32_t held = wlr_keyboard_get_modifiers(keyboard);
	unsigned modifiers = 0;
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		if ((held & names[i].theirs) != 0)
			modifiers |= names[i].ours;
	return poop_shortcut_find(plain_symbol(keyboard, key), modifiers);
}

static void handle_key(struct wl_listener *listener, void *data) {
	struct poop_keyboards *keyboards =
		wl_container_of(listener, keyboards, key);
	const struct wlr_keyboard_key_event *event = data;
	struct wlr_keyboard *keyboard = &keyboards->group->keyboard;
	bool is_press = event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
	if (is_press) {
		poop_press_begin(keyboards->press);
		enum poop_shortcut shortcut = find_shortcut(keyboard, event->keycode);
		if (shortcut != POOP_SHORTCUT_NONE && hide(keyboards, event->keycode)) {
			keyboards->handler.shortcut(keyboards->handler.data, shortcut);
			return;
		}
	} else {
		// wlroots lets go of the keys of an unplugged keyboard, but forgets
		// about modifiers among them.
		if (!event->update_state)
			(void)xkb_state_update_key(
				keyboard->xkb_state, event->keycode + XKB_OFFSET, XKB_KEY_UP);
		if (unhide(keyboards, event->keycode))
			return;
	}
	wlr_seat_keyboard_notify_key(
		keyboards->seat, event->time_msec, event->keycode, event->state);
	if (is_press)
		poop_press_give(
			keyboards->press, keyboards->seat->keyboard_state.focused_client);
}

static void handle_modifiers(struct wl_listener *listener, void *data) {
	(void)data;
	struct poop_keyboards *keyboards =
		wl_container_of(listener, keyboards, modifiers);
	wlr_seat_keyboard_notify_modifiers(
		keyboards->seat, &keyboards->group->keyboard.modifiers);
}

// Call this when a keyboard comes or goes. If one of them changes a modifier,
// wlroots takes all modifiers from it, so they have to agree on the others.
static void align(struct poop_keyboards *keyboards) {
	const struct wlr_keyboard_modifiers modifiers =
		keyboards->group->keyboard.modifiers;
	struct member *member = NULL;
	wl_list_for_each(member, &keyboards->members, link)
		wlr_keyboard_notify_modifiers(member->keyboard, modifiers.depressed,
			modifiers.latched, modifiers.locked, modifiers.group);

	poop_seat_offer(keyboards->seat, WL_SEAT_CAPABILITY_KEYBOARD,
		!wl_list_empty(&keyboards->members));
}

static void forget(struct member *member) {
	wl_list_remove(&member->destroy.link);
	wl_list_remove(&member->link);
	free(member);
}

// By now, its keys are released and it is no longer in the group.
static void handle_destroy(struct wl_listener *listener, void *data) {
	(void)data;
	struct member *member = wl_container_of(listener, member, destroy);
	struct poop_keyboards *keyboards = member->keyboards;
	forget(member);
	align(keyboards);
}

void poop_keyboards_add(
	struct poop_keyboards *keyboards, struct wlr_keyboard *keyboard) {
	struct member *member = calloc(1, sizeof(*member));
	if (member == NULL ||
		!wlr_keyboard_set_keymap(keyboard, keyboards->keymap) ||
		!wlr_keyboard_group_add_keyboard(keyboards->group, keyboard)) {
		wlr_log(WLR_ERROR, "Keyboard %s: cannot be used", keyboard->base.name);
		free(member);
		return;
	}
	member->keyboards = keyboards;
	member->keyboard = keyboard;
	member->destroy.notify = handle_destroy;
	// After the group's own listener.
	wl_signal_add(&keyboard->base.events.destroy, &member->destroy);
	wl_list_insert(&keyboards->members, &member->link);
	align(keyboards);
}

static struct xkb_keymap *load_keymap(enum xkb_context_flags flags) {
	struct xkb_context *context = xkb_context_new(flags);
	if (context == NULL)
		return NULL;
	// Without names, it takes them from the environment.
	struct xkb_keymap *keymap =
		xkb_keymap_new_from_names(context, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
	xkb_context_unref(context);
	return keymap;
}

// Fills in empty keyboards. On error, the caller releases what exists so far.
static enum poop_error init(struct poop_keyboards *keyboards) {
	keyboards->keymap = load_keymap(XKB_CONTEXT_NO_FLAGS);
	if (keyboards->keymap == NULL) {
		wlr_log(WLR_ERROR,
			"The keyboard layout in $XKB_DEFAULT_LAYOUT is not usable, "
			"taking the default one");
		keyboards->keymap = load_keymap(XKB_CONTEXT_NO_ENVIRONMENT_NAMES);
	}
	if (keyboards->keymap == NULL)
		return POOP_ERR_KEYMAP;
	keyboards->group = wlr_keyboard_group_create();
	if (keyboards->group == NULL)
		return POOP_ERR_MEMORY;
	struct wlr_keyboard *keyboard = &keyboards->group->keyboard;
	keyboards->key.notify = handle_key;
	wl_signal_add(&keyboard->events.key, &keyboards->key);
	keyboards->modifiers.notify = handle_modifiers;
	wl_signal_add(&keyboard->events.modifiers, &keyboards->modifiers);
	if (!wlr_keyboard_set_keymap(keyboard, keyboards->keymap))
		return POOP_ERR_MEMORY;
	wlr_keyboard_set_repeat_info(keyboard, REPEAT_RATE, REPEAT_DELAY_MS);
	wlr_seat_set_keyboard(keyboards->seat, keyboard);
	return POOP_OK;
}

enum poop_error poop_keyboards_create(struct poop_keyboards **out,
	struct wlr_seat *seat, struct poop_press *press,
	const struct poop_input_handler *handler) {
	*out = NULL;
	struct poop_keyboards *keyboards = calloc(1, sizeof(*keyboards));
	if (keyboards == NULL)
		return POOP_ERR_MEMORY;
	keyboards->seat = seat;
	keyboards->press = press;
	keyboards->handler = *handler;
	wl_list_init(&keyboards->members);
	enum poop_error error = init(keyboards);
	if (error != POOP_OK) {
		poop_keyboards_destroy(keyboards);
		return error;
	}
	*out = keyboards;
	return POOP_OK;
}

void poop_keyboards_focus(
	struct poop_keyboards *keyboards, struct wlr_surface *surface) {
	if (surface == NULL) {
		wlr_seat_keyboard_notify_clear_focus(keyboards->seat);
		return;
	}
	// The app learns which keys are held, but not about those of shortcuts.
	const struct wlr_keyboard *keyboard = &keyboards->group->keyboard;
	uint32_t held[WLR_KEYBOARD_KEYS_CAP] = {0};
	size_t count = 0;
	for (size_t i = 0; i < keyboard->num_keycodes; i++)
		if (!is_hidden(keyboards, keyboard->keycodes[i]))
			held[count++] = keyboard->keycodes[i];
	wlr_seat_keyboard_notify_enter(
		keyboards->seat, surface, held, count, &keyboard->modifiers);
}

void poop_keyboards_destroy(struct poop_keyboards *keyboards) {
	if (keyboards == NULL)
		return;
	struct member *member = NULL;
	struct member *next = NULL;
	wl_list_for_each_safe(member, next, &keyboards->members, link)
		forget(member);
	if (keyboards->group != NULL) {
		wl_list_remove(&keyboards->key.link);
		wl_list_remove(&keyboards->modifiers.link);
		wlr_keyboard_group_destroy(keyboards->group);
	}
	xkb_keymap_unref(keyboards->keymap);
	free(keyboards);
}
