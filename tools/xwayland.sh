#!/bin/sh
# What the tests start as Xwayland. Each test has a display :0 in a folder of its own, but the
# keymap of every server goes to server-<display>.xkm in a shared one. Two that start at the
# same time would take it away from each other, so each gets a number that nobody else has: a
# display can be at most 59535, with two digits after a dot, and a process id has seven.
for word; do
	shift
	case $word in
	:*) word=$(printf ':%d.%02d' $(($$ / 100)) $(($$ % 100))) ;;
	esac
	set -- "$@" "$word"
done
exec "$REAL_XWAYLAND" "$@"
