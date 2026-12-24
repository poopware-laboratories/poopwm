// Built without _POSIX_C_SOURCE, which hides what this file needs.
#include "peer.h"

#include "client.h"

#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#ifdef __FreeBSD__
#include <sys/ucred.h>
#include <sys/un.h>
#endif

pid_t poop_peer_pid(const char *path) {
	int client = poop_client_connect(path);
	if (client < 0)
		return -1;
#ifdef __FreeBSD__
	struct xucred peer;
	socklen_t size = sizeof(peer);
	int result = getsockopt(client, SOL_LOCAL, LOCAL_PEERCRED, &peer, &size);
	pid_t pid = peer.cr_pid;
#else
	struct ucred peer;
	socklen_t size = sizeof(peer);
	int result = getsockopt(client, SOL_SOCKET, SO_PEERCRED, &peer, &size);
	pid_t pid = peer.pid;
#endif
	close(client);
	return result == 0 ? pid : -1;
}
