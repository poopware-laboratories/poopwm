#include "poopwm/platform/compositor_log.h"

#include "poopwm/core/log_tail.h"

#include <errno.h>
#include <stddef.h>
#include <sys/types.h>
#include <unistd.h>

// Together more than what a pipe holds, which is 64 KiB on Linux.
enum { READ_SIZE = 4096, READS = 32 };

static void pass_on(const char *text, size_t length) {
	while (length > 0) {
		ssize_t written = write(STDERR_FILENO, text, length);
		if (written < 0 && errno == EINTR)
			continue;
		if (written <= 0)
			return; // nobody reads our messages
		text += written;
		length -= (size_t)written;
	}
}

static void stop(struct poop_compositor_log *log) {
	if (log->fd >= 0)
		close(log->fd);
	log->fd = -1;
}

void poop_compositor_log_begin(struct poop_compositor_log *log, int fd) {
	stop(log);
	log->fd = fd;
	log->tail.next = 0;
	log->tail.count = 0;
}

void poop_compositor_log_read(struct poop_compositor_log *log) {
	for (int i = 0; i < READS && log->fd >= 0; i++) {
		char text[READ_SIZE];
		ssize_t length = read(log->fd, text, sizeof(text));
		if (length < 0 && errno == EINTR)
			continue;
		if (length < 0)
			return;
		if (length == 0) {
			stop(log);
			return;
		}
		pass_on(text, (size_t)length);
		poop_log_tail_add(&log->tail, text, (size_t)length);
	}
}

void poop_compositor_log_end(struct poop_compositor_log *log) {
	poop_compositor_log_read(log);
	stop(log);
}
