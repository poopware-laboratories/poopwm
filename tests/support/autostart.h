// Autostart entries for the session under test, in folders of our own.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_AUTOSTART_H
#define POOP_AUTOSTART_H

enum poop_owner { POOP_OF_THE_USER, POOP_OF_THE_SYSTEM };

// Begins with none, and with an empty log.
void poop_autostart_begin(void);
void poop_autostart_end(void);

// Writes a file with this text into the folder of its owner.
void poop_autostart_add(
	enum poop_owner owner, const char *file, const char *text);

// Adds an entry of the system, NAME.desktop. It starts a fake service with that
// name, see fake_service.c. keys are more lines for the entry.
void poop_autostart_add_service(
	const char *name, const char *action, const char *keys);

#endif
