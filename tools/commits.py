"""Checks commit messages against Conventional Commits 1.0.0, and for a description.

https://www.conventionalcommits.org/en/v1.0.0/
"""

import re

# The standard defines feat and fix, and leaves other types to each project.
TYPES = ("feat", "fix", "test", "refactor", "perf", "style", "docs", "build", "ci", "chore")
HEADER = re.compile(r"(?P<type>[a-z]+)(\([a-z0-9][a-z0-9-]*\))?!?: \S.*")
BREAKING = re.compile(r"breaking[ -]change\s*:", re.IGNORECASE)
FOOTER = re.compile(r"(BREAKING CHANGE|[A-Za-z][A-Za-z0-9-]*)(: | #)\S.*")


def kind_of(header):
    """Returns the commit type, or None if the header is not valid."""
    match = HEADER.fullmatch(header)
    return match["type"] if match and match["type"] in TYPES else None


def message_problems(message):
    header, *rest = message.rstrip("\n").split("\n")
    problems = []
    match = HEADER.fullmatch(header)
    if not match:
        problems.append(
            "the first line must look like 'type(scope): description'; the scope is optional"
        )
    elif match["type"] not in TYPES:
        problems.append(f"unknown type '{match['type']}'; use {', '.join(TYPES)}")
    if rest and rest[0]:
        problems.append("leave a blank line after the first line")
    for line in rest:
        if BREAKING.match(line) and not re.match(r"BREAKING[ -]CHANGE: \S", line):
            problems.append("write breaking changes as 'BREAKING CHANGE: description'")
    return problems


def _description(message):
    """Returns what stands between the title and the footers."""
    _title, _, body = message.partition("\n")
    paragraphs = [p.strip() for p in re.split(r"\n\s*\n", body) if p.strip()]
    if paragraphs and all(FOOTER.fullmatch(line) for line in paragraphs[-1].split("\n")):
        paragraphs.pop()
    return "\n\n".join(paragraphs)


def commit_problems(message):
    """Like message_problems, but a commit also has to say more than its title."""

    def words(text):
        return re.findall(r"\w+", text.lower())

    problems = message_problems(message)
    title = message.split("\n", 1)[0]
    description = words(_description(message))
    if not description or description == words(title.partition(": ")[2]):
        problems.append("add a description after a blank line: what changes, and why")
    return problems
