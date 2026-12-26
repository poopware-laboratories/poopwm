#include "poopwm/platform/x11_socket.h"

#include "poopwm/core/error.h"
#include "poopwm/core/number.h"
#include "poopwm/platform/probe.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

enum {
	MAX_DISPLAY = 32,
	BACKLOG = 128,
	// The process that has the display, in 10 columns and a line of its own.
	LOCK_LENGTH = 11,
};

// Only the owner of a file may remove it. POSIX has it only as an extension.
#define STICKY 01000U
#define WRITABLE_FOR_OTHERS 0022U

// Everybody can list the sockets, but only their owners may replace them.
static bool prepare_folder(const char *folder) {
	const mode_t open_to_all = S_IRWXU | S_IRWXG | S_IRWXO | STICKY;
	if (mkdir(folder, S_IRWXU) == 0 && chmod(folder, open_to_all) != 0)
		return false;
	struct stat status;
	if (lstat(folder, &status) != 0 || !S_ISDIR(status.st_mode) ||
		(status.st_uid != 0 && status.st_uid != getuid()))
		return false;
	return (status.st_mode & WRITABLE_FOR_OTHERS) == 0 ||
		(status.st_mode & STICKY) != 0;
}

// Whether the process that has made this lock is gone.
static bool is_left_over(const char *lock) {
	int fd = open(lock, O_CLOEXEC | O_NOFOLLOW);
	if (fd < 0)
		return false;
	char text[LOCK_LENGTH + 1] = "";
	ssize_t length = read(fd, text, LOCK_LENGTH);
	close(fd);
	if (length != LOCK_LENGTH || text[LOCK_LENGTH - 1] != '\n')
		return false;
	text[LOCK_LENGTH - 1] = '\0';
	int owner = 0;
	return poop_number_parse(text + strspn(text, " "), 1, INT_MAX, &owner) &&
		kill(owner, 0) != 0 && errno == ESRCH;
}

static int create_lock(const char *path) {
	return open(path, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
		S_IRUSR | S_IRGRP | S_IROTH);
}

static bool take_lock(const char *path) {
	int fd = create_lock(path);
	if (fd < 0 && errno == EEXIST && is_left_over(path) && unlink(path) == 0)
		fd = create_lock(path);
	if (fd < 0)
		return false;
	bool is_written = dprintf(fd, "%10ld\n", (long)getpid()) == LOCK_LENGTH;
	close(fd);
	if (!is_written)
		(void)unlink(path);
	return is_written;
}

static int bind_to(const struct sockaddr_un *address, size_t length) {
	int fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0)
		return -1;
	if (fcntl(fd, F_SETFD, FD_CLOEXEC) != 0 ||
		bind(fd, (const struct sockaddr *)address, (socklen_t)length) != 0) {
		close(fd);
		return -1;
	}
	return fd;
}

// On Linux, X11 apps first try a socket that has this name, but no file. It has
// no permissions either: apps in a sandbox could connect there, or another user
// could wait for our apps. So we take the name, but don't listen. Apps get
// refused at once, and go on with the file.
static bool reserve_name(struct poop_x11_socket *out) {
#ifdef __linux__
	struct sockaddr_un hidden = {.sun_family = AF_UNIX};
	size_t length = strlen(out->address.sun_path);
	if (length + 1 >= sizeof(hidden.sun_path))
		return false;
	memcpy(hidden.sun_path + 1, out->address.sun_path, length);
	out->reserved_fd =
		bind_to(&hidden, offsetof(struct sockaddr_un, sun_path) + 1 + length);
	return out->reserved_fd >= 0;
#else
	(void)out;
	return true;
#endif
}

static bool open_socket(struct poop_x11_socket *out) {
	const char *path = out->address.sun_path;
	// An X server without a lock.
	if (poop_socket_answers(path) || !reserve_name(out))
		return false;
	(void)unlink(path);
	out->fd = bind_to(&out->address, sizeof(out->address));
	// Nobody can connect before we listen, so this is not too late.
	return out->fd >= 0 && chmod(path, S_IRWXU) == 0 &&
		listen(out->fd, BACKLOG) == 0;
}

static void close_sockets(struct poop_x11_socket *listener) {
	if (listener->fd >= 0) {
		(void)unlink(listener->address.sun_path);
		close(listener->fd);
	}
	if (listener->reserved_fd >= 0)
		close(listener->reserved_fd);
	listener->fd = -1;
	listener->reserved_fd = -1;
}

const char *poop_x11_socket_folder(void) {
	const char *folder = getenv("POOPWM_X11_SOCKETS");
	return folder != NULL ? folder : "/tmp/.X11-unix";
}

enum poop_error poop_x11_socket_open(
	const char *folder, struct poop_x11_socket *out) {
	*out = (struct poop_x11_socket){
		.fd = -1, .reserved_fd = -1, .address = {.sun_family = AF_UNIX}};
	if (!prepare_folder(folder))
		return POOP_ERR_SOCKET;
	char *path = out->address.sun_path;
	for (int display = 0; display <= MAX_DISPLAY; display++) {
		int length = snprintf(
			path, sizeof(out->address.sun_path), "%s/X%d", folder, display);
		int lock_length = snprintf(
			out->lock, sizeof(out->lock), "%s/../.X%d-lock", folder, display);
		if (length < 0 || (size_t)length >= sizeof(out->address.sun_path) ||
			lock_length < 0 || (size_t)lock_length >= sizeof(out->lock))
			return POOP_ERR_SOCKET;
		if (!take_lock(out->lock))
			continue;
		if (open_socket(out)) {
			(void)snprintf(out->name, sizeof(out->name), ":%d", display);
			return POOP_OK;
		}
		close_sockets(out);
		(void)unlink(out->lock);
	}
	return POOP_ERR_SOCKET;
}

void poop_x11_socket_close(struct poop_x11_socket *listener) {
	if (listener->fd < 0)
		return;
	close_sockets(listener);
	// The lock goes last, so that nobody takes the name before it is free.
	(void)unlink(listener->lock);
}
