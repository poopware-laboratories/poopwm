// Test declarations for PoopWM.
//
// Every behavior needs at least one normal, one edge and one failure test.
// tools/dev tdd reads these declarations, so always use the macros.
// NOLINTNEXTLINE(llvm-header-guard): it wants the path of the checkout
#ifndef POOP_TEST_H
#define POOP_TEST_H

// cmocka.h needs these four first.
// clang-format off
#include <setjmp.h> // IWYU pragma: keep
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include <cmocka.h> // IWYU pragma: export
// clang-format on

#define POOP_KIND_normal 1
#define POOP_KIND_edge 1
#define POOP_KIND_failure 1

// Declares a test. An unknown kind does not compile, and a test missing from
// POOP_RUN is an unused function, which is an error.
#define POOP_TEST(behavior, kind, name) \
	_Static_assert(POOP_KIND_##kind, "kind must be normal, edge or failure"); \
	static void behavior##__##kind##__##name##_body(void); \
	static void behavior##__##kind##__##name(void **state) { \
		(void)state; \
		behavior##__##kind##__##name##_body(); \
	} \
	static void behavior##__##kind##__##name##_body(void)

#define POOP_CASE(behavior, kind, name) \
	cmocka_unit_test(behavior##__##kind##__##name)

// Runs an array of POOP_CASE entries. Use as: return POOP_RUN(cases);
#define POOP_RUN(cases) \
	(cmocka_set_message_output(CM_OUTPUT_TAP), \
		cmocka_run_group_tests(cases, NULL, NULL))

#endif
