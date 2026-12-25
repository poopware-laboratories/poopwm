#include "bus.h"

#include "poop_test.h"
#include "process.h"

#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/un.h>

static const char config[] =
	"<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-BUS Bus Configuration "
	"1.0//EN\" "
	"\"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
	"<busconfig><type>session</type><listen>unix:path=%s</listen>"
	"<servicedir>%s.d</servicedir>"
	"<auth>EXTERNAL</auth><policy context=\"default\">"
	"<allow send_destination=\"*\" eavesdrop=\"true\"/>"
	"<allow eavesdrop=\"true\"/><allow own=\"*\"/></policy></busconfig>\n";

struct poop_test_bus poop_test_bus_start(const char *name) {
	struct sockaddr_un socket = poop_socket_address(name);
	char path[sizeof(socket.sun_path) + 8];
	(void)snprintf(path, sizeof(path), "%s.conf", socket.sun_path);
	FILE *file = fopen(path, "w");
	assert_non_null(file);
	assert_true(fprintf(file, config, socket.sun_path, socket.sun_path) > 0);
	assert_int_equal(fclose(file), 0);

	setenv("SHELL_BINARY", "/bin/sh", 1);
	const char *const arguments[] = {"-c",
		"exec dbus-daemon --nofork --nopidfile --nosyslog --print-address "
		"--config-file=\"$0\"",
		path, NULL};
	const char *const none[] = {NULL};
	struct poop_test_bus bus = {
		.process = poop_process_start("SHELL_BINARY", arguments, none),
	};
	poop_read_text(bus.process.out, bus.address, sizeof(bus.address), true);
	assert_int_equal(strncmp(bus.address, "unix:path=", 10), 0);
	return bus;
}

void poop_test_bus_stop(const struct poop_test_bus *bus) {
	assert_int_equal(kill(bus->process.pid, SIGTERM), 0);
	(void)poop_process_finish(&bus->process);
}
