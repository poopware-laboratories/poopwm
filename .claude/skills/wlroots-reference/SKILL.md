---
name: wlroots-reference
description: Use when calling, wrapping or debugging any wlr_ or wl_ API, or when unsure of a wlroots signature, event, lifetime or destroy order
---

# wlroots reference

We build a development snapshot of wlroots. What you remember, and what online
documentation says, is probably about a different version. Read the pinned source.
If `subprojects/wlroots` is missing, run `tools/dev build`.

| Question | Look in |
|---|---|
| Signature, fields, events | `subprojects/wlroots/include/wlr/` |
| What it really does, who frees it | `subprojects/wlroots/{types,backend,render,util}/` |
| How to use it in a compositor | `subprojects/wlroots/tinywl/tinywl.c` |
| Small examples | `subprojects/wlroots/examples/` |

```sh
grep -rn "wlr_output_commit_state" subprojects/wlroots/include subprojects/wlroots/tinywl
```

## Check before using an API

1. **Who owns the result?** Follow the `_destroy` function and the `destroy` event.
2. **What happens on failure?** `NULL`, `false`, or an abort?
3. **Which listeners must go first?** wlroots asserts that many objects have no
   listeners left when they are destroyed. Remove ours in the `destroy` handler.
4. **Is it a global?** Those live until the `wl_display` is destroyed. Don't free them.

`subprojects/wlroots` is not in Git, and an edit there does not last. To fix a mistake in
wlroots, add a patch as in `docs/building.md`. Don't report it upstream unless the user
asks.
