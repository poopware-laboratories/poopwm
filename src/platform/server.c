#include "poopwm/platform/server.h"

#include <stddef.h>

#include "poopwm/core/error.h"

enum poop_error poop_server_create(struct poop_server **out)
{
	*out = NULL;
	return POOP_ERR_MEMORY;
}

enum poop_error poop_server_start(struct poop_server *server)
{
	(void)server;
	return POOP_ERR_MEMORY;
}

const char *poop_server_socket(const struct poop_server *server)
{
	(void)server;
	return NULL;
}

int poop_server_run(struct poop_server *server)
{
	(void)server;
	return 0;
}

void poop_server_destroy(struct poop_server *server)
{
	(void)server;
}
