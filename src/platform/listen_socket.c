#include "poopwm/platform/listen_socket.h"

#include "poopwm/core/error.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

// The same names, lock files and backlog as in libwayland. Locking has to be
// flock() too: the other kinds of lock don't exclude it.
enum { MAX_DISPLAY = 32, BACKLOG = 128 };
#define LOCK_SUFFIX ".lock"

struct lock_path {
	char
		text[sizeof(((struct sockaddr_un *)0)->sun_path) + sizeof(LOCK_SUFFIX)];
};

static struct lock_path lock_path(const struct sockaddr_un *address) {
	struct lock_path path;
	(void)snprintf(
		path.text, sizeof(path.text), "%s" LOCK_SUFFIX, address->sun_path);
	return path;
}

static int take_lock(const struct sockaddr_un *address) {
	int fd = open(lock_path(address).text, O_CREAT | O_CLOEXEC | O_RDWR,
		S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP);
	if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static int listen_at(const struct sockaddr_un *address) {
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	// We hold the lock, so whatever has this name is left from a crash.
	(void)unlink(address->sun_path);
	if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 ||
		bind(fd, (const struct sockaddr *)address, sizeof(*address)) != 0 ||
		listen(fd, BACKLOG) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static bool try_name(struct poop_listen_socket *out) {
	out->lock_fd = take_lock(&out->address);
	if (out->lock_fd < 0)
		return false;
	out->fd = listen_at(&out->address);
	if (out->fd >= 0)
		return true;
	poop_listen_socket_close(out);
	return false;
}

enum poop_error poop_listen_socket_open(
	const char *runtime_dir, struct poop_listen_socket *out) {
	*out = (struct poop_listen_socket){
		.fd = -1, .lock_fd = -1, .address = {.sun_family = AF_UNIX}};
	char *path = out->address.sun_path;
	for (int display = 0; display <= MAX_DISPLAY; display++) {
		int length = snprintf(path, sizeof(out->address.sun_path),
			"%s/wayland-%d", runtime_dir, display);
		if (length < 0 || (size_t)length >= sizeof(out->address.sun_path))
			return POOP_ERR_SOCKET;
		if (try_name(out)) {
			out->name = strrchr(path, '/') + 1;
			return POOP_OK;
		}
	}
	return POOP_ERR_SOCKET;
}

void poop_listen_socket_close(struct poop_listen_socket *listener) {
	// The lock goes last, so that nobody takes the name before it is free.
	(void)unlink(listener->address.sun_path);
	if (listener->fd >= 0)
		close(listener->fd);
	(void)unlink(lock_path(&listener->address).text);
	close(listener->lock_fd);
	listener->fd = -1;
	listener->lock_fd = -1;
}
