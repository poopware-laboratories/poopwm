#include <stdint.h>
#include <stdlib.h>

#include <mimalloc.h>
#include <wayland-server-core.h>

#include "poop_test.h"

POOP_TEST(allocator, normal, malloc_is_mimalloc)
{
	void *block = malloc(64);
	assert_non_null(block);
	assert_true(mi_is_in_heap_region(block));
	free(block);
}

POOP_TEST(allocator, edge, libwayland_uses_mimalloc)
{
	struct wl_display *display = wl_display_create();
	assert_non_null(display);
	assert_true(mi_is_in_heap_region(display));
	wl_display_destroy(display);
}

POOP_TEST(allocator, failure, impossible_size_is_null)
{
	volatile size_t impossible = PTRDIFF_MAX;
	void *block = malloc(impossible);
	assert_null(block);
	free(block);
}

int main(void)
{
	const struct CMUnitTest cases[] = {
		POOP_CASE(allocator, normal, malloc_is_mimalloc),
		POOP_CASE(allocator, edge, libwayland_uses_mimalloc),
		POOP_CASE(allocator, failure, impossible_size_is_null),
	};
	return POOP_RUN(cases);
}
