# Accessibility

## Status

PoopWM has **no accessibility features yet**. It does not show windows, so nobody
can use it as a desktop so far. Its shortcuts are fixed, and there are no sticky
keys. This page will list features only once they work.

## What later work must account for

Whoever designs input, window management or rendering should cover these in the
design, not add them afterwards:

- **Keyboard:** every action is possible without a pointer. Bindings can be
  changed, and none requires pressing several keys at once if sticky keys are on.
- **Pointer:** every action is possible without precise movement or dragging.
- **Screen readers:** focus changes can be announced, and global shortcuts of
  assistive technology can work.
- **Vision:** focus is never shown by color alone. Contrast, border width, cursor
  size and output scale can be set. Magnification is possible.
- **Motion:** every animation can be turned off, and nothing flashes.
- **Hearing:** no information is given by sound alone.

## Reporting

If something blocks you, open an issue. Say what you were trying to do and which
assistive technology you use. Treat these as bugs, not feature requests.
