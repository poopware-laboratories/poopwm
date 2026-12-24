# Only for installing. Everything else is in tools/dev.
.POSIX:

# DESTDIR is empty unless given.
PREFIX ?= /usr/local

help:
	@echo 'make install      build PoopWM for this computer and install it'
	@echo 'make uninstall    remove it again'
	@echo 'Set PREFIX to use another place than /usr/local. See docs/installing.md.'

install:
	tools/dev install --prefix '$(PREFIX)' --destdir '$(DESTDIR)'

uninstall:
	tools/dev uninstall --prefix '$(PREFIX)' --destdir '$(DESTDIR)'

.PHONY: help install uninstall
