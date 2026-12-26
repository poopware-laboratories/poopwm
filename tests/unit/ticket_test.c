#include "poopwm/core/ticket.h"

#include "poop_test.h"

#include <stdint.h>
#include <stdio.h>

static struct poop_tickets tickets;

static void set_up(void) { tickets = (struct poop_tickets){0}; }

static void add(const char *text, const char *program, int64_t time_ms) {
	struct poop_ticket ticket = {
		.press = 5,
		.time_ms = time_ms,
		.place = {2, 3},
	};
	(void)snprintf(ticket.text, sizeof(ticket.text), "%s", text);
	const struct poop_ticket *added =
		poop_tickets_add(&tickets, &ticket, program);
	assert_non_null(added);
	assert_string_equal(added->text, text);
}

static void expect_program(const char *program, const char *text) {
	const struct poop_ticket *found =
		poop_tickets_find_program(&tickets, program, 1000);
	assert_non_null(found);
	assert_string_equal(found->text, text);
}

POOP_TEST(ticket, normal, remembers_where_the_user_was) {
	set_up();
	add("abc", NULL, 1000);
	add("def", NULL, 1000);
	const struct poop_ticket *found = poop_tickets_find(&tickets, "abc");
	assert_non_null(found);
	assert_string_equal(found->text, "abc");
	assert_int_equal(found->place.monitor, 2);
	assert_int_equal(found->place.number, 3);
	assert_int_equal(found->press, 5);
	assert_false(found->is_used);
}

POOP_TEST(ticket, edge, only_the_newest_count) {
	set_up();
	char text[8];
	for (int i = 0; i <= POOP_TICKETS; i++) {
		(void)snprintf(text, sizeof(text), "t%d", i);
		add(text, NULL, 1000);
	}
	assert_null(poop_tickets_find(&tickets, "t0"));
	assert_non_null(poop_tickets_find(&tickets, "t1"));
	assert_non_null(poop_tickets_find(&tickets, text));
}

POOP_TEST(ticket, failure, nobody_finds_what_is_not_there) {
	set_up();
	assert_null(poop_tickets_find(&tickets, ""));
	add("abc", NULL, 1000);
	assert_non_null(poop_tickets_find(&tickets, "abc"));
	assert_null(poop_tickets_find(&tickets, "ab"));
	assert_null(poop_tickets_find(&tickets, "abcd"));
	assert_null(poop_tickets_find(&tickets, ""));
}

// Such as a terminal that knows nothing about tickets.
POOP_TEST(ticket_program, normal, its_name_is_enough) {
	set_up();
	add("abc", "/usr/bin/term", 1000);
	add("def", "other", 1000);
	expect_program("term", "abc");
	expect_program("other", "def");
}

POOP_TEST(ticket_program, edge, windows_come_in_the_order_of_their_starts) {
	set_up();
	for (int i = 0; i < POOP_TICKETS; i++)
		add("old", "old", 1000);
	add("first", "term", 1000);
	add("second", "term", 1000);
	expect_program("term", "first");
	poop_tickets_find(&tickets, "first")->is_used = true;
	expect_program("term", "second");
}

POOP_TEST(ticket_program, edge, linux_shortens_long_names) {
	set_up();
	add("abc", "/opt/a-very-long-program", 1000);
	expect_program("a-very-long-pro", "abc");
	assert_null(
		poop_tickets_find_program(&tickets, "a-very-long-program", 1000));
}

POOP_TEST(ticket_program, edge, it_has_a_minute) {
	set_up();
	add("abc", "term", 1000);
	assert_non_null(poop_tickets_find_program(
		&tickets, "term", 1000 + POOP_TICKET_PATIENCE_MS));
	assert_null(poop_tickets_find_program(
		&tickets, "term", 1001 + POOP_TICKET_PATIENCE_MS));
}

POOP_TEST(ticket_program, failure, others_have_no_name) {
	set_up();
	add("abc", NULL, 1000);
	add("def", "term", 1000);
	expect_program("term", "def");
	assert_null(poop_tickets_find_program(&tickets, "", 1000));
	assert_null(poop_tickets_find_program(&tickets, "ter", 1000));
	poop_tickets_find(&tickets, "def")->is_used = true;
	assert_null(poop_tickets_find_program(&tickets, "term", 1000));
}

int main(void) {
	const struct CMUnitTest cases[] = {
		POOP_CASE(ticket, normal, remembers_where_the_user_was),
		POOP_CASE(ticket, edge, only_the_newest_count),
		POOP_CASE(ticket, failure, nobody_finds_what_is_not_there),
		POOP_CASE(ticket_program, normal, its_name_is_enough),
		POOP_CASE(
			ticket_program, edge, windows_come_in_the_order_of_their_starts),
		POOP_CASE(ticket_program, edge, linux_shortens_long_names),
		POOP_CASE(ticket_program, edge, it_has_a_minute),
		POOP_CASE(ticket_program, failure, others_have_no_name),
	};
	return POOP_RUN(cases);
}
