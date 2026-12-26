# Short names for what people do most. The work is in tools/dev, which has more
# commands and options: tools/dev --help
.POSIX:
.NOTPARALLEL:

PREFIX ?= /usr/local
# DESTDIR and ARGS are empty unless given.

help: ## show this list
	@awk 'BEGIN { FS = ":.*## " } \
		/^##@ / { printf "\n%s\n", substr($$0, 5) } \
		/^[a-z]+:.*## / { printf "  make %-11s %s\n", $$1, $$2 }' Makefile
	@echo
	@echo 'PREFIX=/opt/poopwm installs to another place than /usr/local.'
	@echo 'ARGS passes options on, such as: make sanitize ARGS=address'

##@ Use PoopWM

install: ## build PoopWM for this computer and install it
	tools/dev install --prefix '$(PREFIX)' --destdir '$(DESTDIR)' $(ARGS)

uninstall: ## remove it again
	tools/dev uninstall --prefix '$(PREFIX)' --destdir '$(DESTDIR)' $(ARGS)

run: ## try it in a window of your desktop, without installing it
	tools/dev run $(ARGS)

##@ Work on PoopWM

build: ## build it for debugging
	tools/dev build $(ARGS)

test: ## build it and run all tests
	tools/dev test $(ARGS)

lint: ## look for mistakes and wrong format
	tools/dev lint $(ARGS)

format: ## fix the format
	tools/dev format $(ARGS)

sanitize: ## run the tests under Clang's sanitizers
	tools/dev sanitize $(ARGS)

check: ## run all checks that a pull request has to pass
	tools/dev check $(ARGS)

release: ## build the optimized version, but don't install it
	tools/dev release $(ARGS)

##@ Clean up

clean: ## remove everything that was built
	tools/dev clean $(ARGS)

distclean: ## also remove the downloaded libraries
	tools/dev clean --downloads $(ARGS)

.PHONY: help install uninstall run build test lint format sanitize check release \
	clean distclean
