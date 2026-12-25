// xdg-activation-v1. wlroots has it, too, but drops a request without a valid
// token and tells nobody. We want to mark those windows.
#include "poopwm/platform/activation.h"

#include "poopwm/core/error.h"
#include "poopwm/platform/press.h"

#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/util/log.h>

#include <fcntl.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>
#include <xdg-activation-v1-protocol.h>

enum {
	VERSION = 1,
	RANDOM_SIZE = 16, // nobody guesses that many bytes
	TOKEN_SIZE = 2 * RANDOM_SIZE + 1,
};

struct poop_activation {
	struct wl_global *global;
	const struct poop_press *press;
	void (*handler)(void *data, struct wlr_surface *surface, bool is_wanted);
	void *data;
	// Proves that the user's last press is the reason for something. Whoever
	// has it may pass it on to another app.
	char token[TOKEN_SIZE];
	uint64_t token_press; // which press it is for, or 0
};

// An app that wants a token, and what it has said so far.
struct request {
	struct poop_activation *activation;
	bool has_serial;
	uint32_t serial;
	bool is_done;
};

static bool fill_token(char *token) {
	unsigned char bytes[RANDOM_SIZE];
	int file = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (file < 0)
		return false;
	bool has_all = read(file, bytes, sizeof(bytes)) == (ssize_t)sizeof(bytes);
	close(file);
	if (!has_all)
		return false;
	for (size_t i = 0; i < RANDOM_SIZE; i++)
		(void)snprintf(token + 2 * i, 3, "%02x", bytes[i]);
	return true;
}

// The one for the last press. NULL if there is no randomness.
static const char *find_token(struct poop_activation *activation) {
	uint64_t press = poop_press_count(activation->press);
	if (activation->token_press == press)
		return activation->token;
	if (!fill_token(activation->token)) {
		wlr_log(WLR_ERROR,
			"Cannot read /dev/urandom, so no app can pass on the focus");
		return NULL;
	}
	activation->token_press = press;
	return activation->token;
}

static void handle_destroy(
	struct wl_client *client, struct wl_resource *resource) {
	(void)client;
	wl_resource_destroy(resource);
}

// NULL if the app already has its token. That is a mistake, and ends it.
static struct request *find_request(struct wl_resource *resource) {
	struct request *request = wl_resource_get_user_data(resource);
	if (!request->is_done)
		return request;
	wl_resource_post_error(resource, XDG_ACTIVATION_TOKEN_V1_ERROR_ALREADY_USED,
		"The app has this token already");
	return NULL;
}

static void handle_set_serial(struct wl_client *client,
	struct wl_resource *resource, uint32_t serial, struct wl_resource *seat) {
	(void)client;
	(void)seat; // there is only one
	struct request *request = find_request(resource);
	if (request == NULL)
		return;
	request->has_serial = true;
	request->serial = serial;
}

static void handle_set_app_id(struct wl_client *client,
	struct wl_resource *resource, const char *app_id) {
	(void)client;
	(void)app_id; // we don't show what is about to start
	(void)find_request(resource);
}

// Which surface asks makes no difference to us, only which app.
static void handle_set_surface(struct wl_client *client,
	struct wl_resource *resource, struct wl_resource *surface) {
	(void)client;
	(void)surface;
	(void)find_request(resource);
}

static void handle_commit(
	struct wl_client *client, struct wl_resource *resource) {
	struct request *request = find_request(resource);
	if (request == NULL)
		return;
	request->is_done = true;
	struct poop_activation *activation = request->activation;
	const char *token = NULL;
	if (request->has_serial &&
		poop_press_reached(activation->press, client, request->serial))
		token = find_token(activation);
	// The app may not learn that its token is worth nothing, but has to be able
	// to use it. We still want to hear from the window.
	xdg_activation_token_v1_send_done(
		resource, token != NULL ? token : "worthless");
}

static const struct xdg_activation_token_v1_interface request_calls = {
	.set_serial = handle_set_serial,
	.set_app_id = handle_set_app_id,
	.set_surface = handle_set_surface,
	.commit = handle_commit,
	.destroy = handle_destroy,
};

static void handle_request_destroy(struct wl_resource *resource) {
	free(wl_resource_get_user_data(resource));
}

static void handle_get_token(
	struct wl_client *client, struct wl_resource *resource, uint32_t id) {
	struct request *request = calloc(1, sizeof(*request));
	if (request == NULL) {
		wl_client_post_no_memory(client);
		return;
	}
	request->activation = wl_resource_get_user_data(resource);
	struct wl_resource *created =
		wl_resource_create(client, &xdg_activation_token_v1_interface,
			wl_resource_get_version(resource), id);
	if (created == NULL) {
		free(request);
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(
		created, &request_calls, request, handle_request_destroy);
}

static void handle_activate(struct wl_client *client,
	struct wl_resource *resource, const char *token,
	struct wl_resource *surface) {
	(void)client;
	const struct poop_activation *activation =
		wl_resource_get_user_data(resource);
	bool is_wanted = activation->token_press != 0 &&
		activation->token_press == poop_press_count(activation->press) &&
		strcmp(token, activation->token) == 0;
	activation->handler(
		activation->data, wlr_surface_from_resource(surface), is_wanted);
}

static const struct xdg_activation_v1_interface calls = {
	.destroy = handle_destroy,
	.get_activation_token = handle_get_token,
	.activate = handle_activate,
};

static void handle_bind(
	struct wl_client *client, void *data, uint32_t version, uint32_t id) {
	struct wl_resource *resource = wl_resource_create(
		client, &xdg_activation_v1_interface, (int)version, id);
	if (resource == NULL) {
		wl_client_post_no_memory(client);
		return;
	}
	wl_resource_set_implementation(resource, &calls, data, NULL);
}

enum poop_error poop_activation_create(struct poop_activation **out,
	struct wl_display *display, const struct poop_press *press,
	void (*handler)(void *data, struct wlr_surface *surface, bool is_wanted),
	void *data) {
	*out = NULL;
	struct poop_activation *activation = calloc(1, sizeof(*activation));
	if (activation == NULL)
		return POOP_ERR_MEMORY;
	activation->press = press;
	activation->handler = handler;
	activation->data = data;
	activation->global = wl_global_create(display, &xdg_activation_v1_interface,
		VERSION, activation, handle_bind);
	if (activation->global == NULL) {
		free(activation);
		return POOP_ERR_MEMORY;
	}
	*out = activation;
	return POOP_OK;
}

void poop_activation_destroy(struct poop_activation *activation) {
	if (activation == NULL)
		return;
	wl_global_destroy(activation->global);
	free(activation);
}
