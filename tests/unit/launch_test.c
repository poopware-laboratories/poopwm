#include "poopwm/core/launch.h"

#include "poop_test.h"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

POOP_TEST(launch, normal, arguments_arrive_as_they_were) {
	static const char *const sent[] = {"/bin/x", "", "a b", "--c=\n", NULL};
	char data[64];
	size_t length = poop_launch_encode(sent, data, sizeof(data));
	assert_int_equal(length, sizeof("/bin/x\0\0a b\0--c=\n"));
	char *argv[POOP_LAUNCH_ARGUMENTS + 1];
	assert_true(poop_launch_decode(data, length, argv));
	for (size_t i = 0; i < 4; i++)
		assert_string_equal(argv[i], sent[i]);
	assert_null(argv[4]);
}

POOP_TEST(launch, edge, takes_as_many_as_allowed) {
	const char *sent[POOP_LAUNCH_ARGUMENTS + 2];
	for (size_t i = 0; i <= POOP_LAUNCH_ARGUMENTS; i++)
		sent[i] = "a";
	sent[POOP_LAUNCH_ARGUMENTS] = NULL;
	char data[2 * (POOP_LAUNCH_ARGUMENTS + 1)];
	size_t length = poop_launch_encode(sent, data, sizeof(data));
	assert_int_equal(length, 2 * POOP_LAUNCH_ARGUMENTS);
	char *argv[POOP_LAUNCH_ARGUMENTS + 1];
	assert_true(poop_launch_decode(data, length, argv));
	assert_string_equal(argv[POOP_LAUNCH_ARGUMENTS - 1], "a");
	assert_null(argv[POOP_LAUNCH_ARGUMENTS]);

	sent[POOP_LAUNCH_ARGUMENTS] = "a";
	sent[POOP_LAUNCH_ARGUMENTS + 1] = NULL;
	assert_int_equal(poop_launch_encode(sent, data, sizeof(data)), 0);
	memcpy(data + length, "a", 2);
	assert_false(poop_launch_decode(data, length + 2, argv));
}

POOP_TEST(launch, edge, fills_the_message_to_the_last_byte) {
	static const char *const sent[] = {"ab", "c", NULL};
	char data[5];
	assert_int_equal(poop_launch_encode(sent, data, sizeof(data)), 5);
	assert_memory_equal(data, "ab\0c", 5);
	assert_int_equal(poop_launch_encode(sent, data, sizeof(data) - 1), 0);
}

POOP_TEST(launch, failure, refuses_what_starts_nothing) {
	static const char *const usual[] = {"x", NULL};
	static const char *const nothing[] = {NULL};
	static const char *const no_name[] = {"", "x", NULL};
	char data[8];
	assert_int_equal(poop_launch_encode(usual, data, sizeof(data)), 2);
	assert_int_equal(poop_launch_encode(nothing, data, sizeof(data)), 0);
	assert_int_equal(poop_launch_encode(no_name, data, sizeof(data)), 0);

	char *argv[POOP_LAUNCH_ARGUMENTS + 1];
	char empty[] = "\0x";
	char unfinished[] = {'x', '\0', 'y'};
	assert_false(poop_launch_decode(data, 0, argv));
	assert_false(poop_launch_decode(empty, sizeof(empty), argv));
	assert_false(poop_launch_decode(unfinished, sizeof(unfinished), argv));
}

POOP_TEST(launch_token, normal, arrives_as_it_was) {
	char data[16];
	size_t length = poop_launch_encode_token("abc", data, sizeof(data));
	assert_int_equal(length, 5);
	assert_memory_equal(data, "\0abc", 5);
	const char *token = poop_launch_decode_token(data, length);
	assert_non_null(token);
	assert_string_equal(token, "abc");
}

POOP_TEST(launch_token, edge, has_a_limit) {
	char token[POOP_LAUNCH_TOKEN_SIZE + 1];
	memset(token, 'a', sizeof(token) - 1);
	token[sizeof(token) - 1] = '\0';
	char data[POOP_LAUNCH_TOKEN_SIZE + 8];
	assert_int_equal(poop_launch_encode_token(token, data, sizeof(data)), 0);
	const char *longest = token + 1;
	size_t length = poop_launch_encode_token(longest, data, sizeof(data));
	assert_int_equal(length, POOP_LAUNCH_TOKEN_SIZE + 1);
	assert_string_equal(poop_launch_decode_token(data, length), longest);
	assert_int_equal(poop_launch_encode_token(longest, data, length - 1), 0);
	memset(data + length - 1, 'a', 2);
	data[length] = '\0';
	assert_null(poop_launch_decode_token(data, length + 1));
}

// A session from before an update knows only requests.
POOP_TEST(launch_token, edge, is_no_request) {
	char data[16];
	size_t length = poop_launch_encode_token("abc", data, sizeof(data));
	assert_int_equal(length, 5);
	char *argv[POOP_LAUNCH_ARGUMENTS + 1];
	assert_false(poop_launch_decode(data, length, argv));
}

POOP_TEST(launch_token, failure, refuses_anything_else) {
	char data[16];
	assert_int_equal(poop_launch_encode_token("a", data, sizeof(data)), 3);
	assert_non_null(poop_launch_decode_token(data, 3));
	assert_int_equal(poop_launch_encode_token("", data, sizeof(data)), 0);
	assert_null(poop_launch_decode_token("\0a", 2));
	assert_null(poop_launch_decode_token("\0\0", 2));
	assert_null(poop_launch_decode_token("\0a\0b", 5));
	assert_null(poop_launch_decode_token("foot", 5));
	assert_null(poop_launch_decode_token("", 0));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(launch, normal, arguments_arrive_as_they_were),
		POOP_CASE(launch, edge, takes_as_many_as_allowed),
		POOP_CASE(launch, edge, fills_the_message_to_the_last_byte),
		POOP_CASE(launch, failure, refuses_what_starts_nothing),
		POOP_CASE(launch_token, normal, arrives_as_it_was),
		POOP_CASE(launch_token, edge, has_a_limit),
		POOP_CASE(launch_token, edge, is_no_request),
		POOP_CASE(launch_token, failure, refuses_anything_else),
	};
	return POOP_RUN(cases);
}
