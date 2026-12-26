# Architecture

```
src/session.c       poopwm-session: options, reports errors
src/main.c          poopwm: options, environment, reports errors
src/x11.c           poopwm-x11: options, reports errors
   |
src/x11/            everything that speaks X11, only for poopwm-x11
   |
src/platform/       the system, Wayland and wlroots: session, server, input, windows
   |
src/core/           pure logic: errors, desk, layout, when to restart, later config
```

Dependencies point down only. `core` knows nothing about the layers above it.

## Three programs

A login manager starts `poopwm-session`. It owns the Wayland socket and runs `poopwm`,
the compositor, as its direct child:

```
poopwm-session      owns the socket, restarts poopwm, ends the session
   |  --socket-fd, --ready-fd, --parent-fd, --launch-fd, --safe
poopwm              the compositor: everything on screen
```

The third one, `poopwm-x11`, is a child of the session, too. It is there for
[X11 apps](#x11-apps), and `poopwm` works without it.

The session program does little, so that it has little to crash on. When `poopwm`
fails:

| Failure within a minute | The session |
|---|---|
| First | Starts it again at once |
| Second | Starts it again after a second |
| Third | Starts it with `--safe`: software rendering, nothing optional |
| Third in safe mode | Gives up and exits with status 1 |

- `poopwm` also counts as failed if it doesn't announce itself within 30 seconds
  (`--ready-timeout`). The minute doesn't include the time spent on starting, so that
  one that hangs each time reaches safe mode too.
- Exit statuses 2 and 3 of `poopwm`, or a missing program, end the session at once.
- The socket survives, so an app that connects during a restart only waits. **Apps that
  were already connected lose their connection, and most of them close.** Only toolkits
  that can reconnect, such as Qt 6, may keep their windows.
- SIGTERM, SIGINT and SIGHUP log out: first the [services](#services) stop, then
  `poopwm` gets SIGTERM, and SIGKILL five seconds later.
- If the session program itself dies, `poopwm` logs out too. It could not be restarted
  any more, and the next session would take its socket name.
- `poopwm` prints its `WAYLAND_DISPLAY=` line after each start. The session prints
  only errors.
- The session reads what `poopwm` writes to stderr, passes it on, and keeps the last
  32 KiB in memory. After a crash, they go into a
  [record](installing.md#if-it-crashes) with the reason. The session does that because it
  is still there, whatever happened to `poopwm`. A crash during a logout counts too.

### The message bus

Before the first program, the session looks for a message bus: the one in
`DBUS_SESSION_BUS_ADDRESS`, then the one in the runtime directory. If there is none, it
starts `dbus-daemon`, and ends it at logout. Nothing waits for a bus for longer than two
seconds, and the session goes on without one.

Programs that the bus or systemd start don't inherit our environment. So once `poopwm`
is ready, the session tells both about `WAYLAND_DISPLAY`, `DISPLAY` and the `XDG_`
variables. At logout, systemd forgets them again, each only if it still has our value. **A
bus has no way to do that,** so one that outlives the session keeps them until the next
session replaces them.

The sessions of a user usually share the bus and systemd. If there is another one, we
leave both alone, and programs they start keep opening there. Signs of one are an
inherited display, another Wayland socket or X server of ours that answers, an X11 session
that logind knows, and an active `graphical-session.target`, unless a PoopWM that was
killed has left it. Only a bus that we started ourselves always learns about us.

logind matters for login managers that run the X server as root, such as LightDM and SDDM,
because then its socket doesn't tell whose session it is. We ask each time that `poopwm`
becomes ready, and once more at logout, so that an X11 session that has begun since then
keeps what it needs. Sessions that are about to end don't count, nor does our own one. A
logind that doesn't answer costs two seconds.

**Known gap:** without logind, an X11 session whose server runs as root goes unnoticed.
Its apps that the bus or systemd start would then open in PoopWM.

### Services

Autostart apps, portals and other programs of the session start once `poopwm` is ready,
and stop at logout before it, so that apps can still save their work.

| | With systemd | Without |
|---|---|---|
| Runs autostart apps | systemd, each with a cgroup and a log of its own | The session, as its children |
| Runs portals | systemd | The message bus, when an app needs one |
| An app crashes | It stays closed | It starts again after 1, 2, 4 and 8 seconds. The fifth crash within a minute is the last |
| At logout | Stops what is ordered after `graphical-session.target` | SIGTERM to every program of the session, also detached ones. SIGKILL after five seconds |

After five seconds, the logout goes on either way. For both:

- **After a crash of `poopwm`,** all that have ended start again, two seconds later: some
  need a moment to notice, and what still runs is not started twice. Without systemd, an
  app counts as ended once its first process has, so one that detaches can run twice.
- **In safe mode,** nothing starts, because an app may be what crashes `poopwm`.
- **If another session shares our bus,** nothing starts, because its apps run there
  already. This includes the session around a `poopwm` in a window. If one begins later,
  apps that systemd runs don't start again, and a logout stops only our own target.

**With systemd,** the session starts `poopwm-session.target`, which brings up
`graphical-session.target` and the autostart apps. To stop them, it starts
`poopwm-session-shutdown.target`, which conflicts with our targets. Its start is over when
they have stopped. If the bus gets lost, the apps go on under systemd, and we don't start
them a second time.

**Without systemd,** the session reads the
[autostart entries](https://specifications.freedesktop.org/autostart-spec/latest/) itself.
As a subreaper, it becomes the parent of every program that detaches, so it finds them
all. An app gets our environment, no input and none of our open files. An entry that
can't be used costs one line, and the others still start.

### Starting apps

`poopwm` never starts apps itself, or they would inherit its realtime priority and its
files. It sends the program and its arguments over `--launch-fd`, one message for each app,
and never waits. The session starts the app, either way with its own environment and the
name of our display:

- **Through systemd,** in a unit such as `app-poopwm-foot@4711x1.service`, which lasts until
  its last process ends. Portals read the name of the app from that. All apps of a session are
  in a slice such as `app-poopwm-4711.slice`. Logout stops it, even in safe mode, without our
  units, or next to another session. What only describes the process of the session, such as
  `INVOCATION_ID` and `PWD`, stays out of the environment, and so does what systemd refuses.
- **Without systemd,** as a child of the session.

So apps are still there after a crash of `poopwm`, if their toolkit can connect again, and
they end at logout. A program that can't be found costs one line. If systemd finds it but
can't run it, only the journal says so.

Super+Return sends such a message for `poopterm`. Without a session, it only logs that.

Another message right before it can hold a token, which the app finds in
`XDG_ACTIVATION_TOKEN`. It says [where its window opens](#where-a-window-opens). An older
session that still runs after an update refuses that message, and starts the app without it.

### Priority

`poopwm` gives itself realtime priority if the user's limits allow it. If they don't, it
adds `PRIORITY=normal` to its message on `--ready-fd`. The session then asks rtkit, over
the system bus, for a nice level of -10. **`poopwm` doesn't ask itself,** because its main
loop must never wait for an answer. With `--safe`, it wants neither.

## The compositor

### Monitors

Every output of the backend is switched on and placed left to right in an output layout, in
the order it arrives. `wlr_scene` draws each one at its own scale. On every frame the scene is committed, and clients are told that
their frame is done. Those that ask, such as video players, also learn when it was
visible. A monitor that cannot be set up costs one line, and the others still work. A
monitor that arrives later is added, and one that goes away is forgotten. Apps can ask
where monitors are and how much fits on them.

**The mode** is the fastest one at the size that the monitor prefers, because many prefer 60 Hz
and can do more. If the cable or the GPU can't do that, `poopwm` tries slower ones, and then
other sizes, the largest first. `src/core/mode.c` has the order, `src/platform/monitor.c` tries
them, and the log says what works.

**10 bits for each color** instead of 8 make gradients smoother, such as a sky. `poopwm` tries
them first in each mode. Speed goes before colors: a monitor that can't have both keeps the
faster mode with 8 bits. In software, drawing takes many times as long with 10 bits, so there
it is always 8. That a mode works doesn't mean that the panel has 10 bits. If it has fewer,
the GPU or the monitor rounds.

**A variable refresh rate** (VRR, FreeSync, G-Sync) lets a monitor wait for the next picture of
a game or a video. `poopwm` uses it while the monitor shows a
[fullscreen window](#fullscreen-windows), and keeps a fixed rate otherwise: on some monitors, the
brightness flickers when the rate changes. If the monitor refuses, it gets its pictures at a
fixed rate.

**Tearing** shows a picture at once, even if the monitor is in the middle of the last one. The
upper part is then older than the lower one, but a fast game reacts sooner. It happens only
while a fullscreen window asks for it through `tearing-control-v1`, which games do if you turn
off "VSync" in them. If a variable refresh rate is on, too, only pictures that come faster than
the monitor can show them tear. The driver may refuse any picture, and that one waits as usual.

### The TTY

Without a desktop around it, PoopWM takes the screen of the computer. wlroots asks logind
or seatd for it, through libseat. `core/host.c` decides whether there is a screen at all: a
login that logind knows, but that has no seat, came from afar. Repeating the start would
not help then, so it has an [exit status](#conventions) of its own.

Shortcuts show another TTY, since the kernel leaves all keys to us. Meanwhile, wlroots takes
the monitors and input devices away. When the TTY comes back, they do too, as new ones, and
the windows return to them. If `poopwm` dies, logind resets the TTY, so that the console
works again.

**logind says that the TTY is back slightly before we may use the GPU.** wlroots looked for
monitors in between, was denied every mode, and ended up with a wrong one. A
[patch](building.md#patches) makes it wait, for a second at most.

### Input

One seat gets the input of all devices, `src/platform/input.c`. Touchscreens, tablets and
lid switches are ignored so far.

- **Keyboards** act as one: Shift on one of them also counts for a key on another. The
  layout comes from `XKB_DEFAULT_LAYOUT` and its relatives. If it makes no sense, it is the
  American one, so that a typing error locks nobody out. Without any layout, `poopwm` does
  not start.
- **Shortcuts** are a table in `src/core/shortcut.c`. They go by the letter on the key, not
  by its place. If the active layout has no Latin letter there, the next one that has decides.
  Digits also count where they need Shift, as on a French keyboard.
  Apps see neither the press nor the release of the key. Until there is a config file, a test
  makes sure that a 60 % keyboard has the keys for all of them.
- **Logging out takes the same keys twice** within two seconds, because it ends every app and
  a slip is easy. Another shortcut in between starts over. Nothing on the screen asks for the
  second press yet, only the log.
- **Pointers** move one cursor across all monitors. It is hidden while there is none. The
  app below it gets what they do, and decides how it looks there: with a picture, or with
  the name of a cursor from our theme. While a button is held, it keeps getting that,
  wherever the cursor goes. After each frame we look again what is below the cursor,
  because windows also move without it.
- **While a window follows the mouse,** no app gets it, and menus are closed. That ends when
  the button is released, or earlier if the window closes. See
  [floating windows](#floating-windows).
- **The focus** gets the keys. Only a click or a shortcut moves it, never the cursor alone.
  The app that was clicked learns about the click afterwards.
- **An app that asks for the focus,** `src/platform/activation.c`, gets it only if the user's
  last key or button press went to the app that passes it on, such as a click on a link. The
  next press ends that, so that no window takes the keys from somebody who types. Everybody
  else gets an orange border until the window has the focus. We handle this protocol
  ourselves, because wlroots drops such requests without telling us.

When a device is unplugged, its keys and buttons are released. wlroots forgets modifiers
there and does not end the frame of the buttons, so we do both.

### Programs that type and click

Programs such as `wtype` and remote control such as `wayvnc` bring a keyboard and a mouse of
their own, `src/platform/virtual_input.c`, through `virtual-keyboard-unstable-v1` and
`wlr-virtual-pointer-unstable-v1`. What they do counts as if the user did it: shortcuts work,
a click moves the focus, and a key lights dark monitors. Apps in a sandbox don't get these
protocols.

- **Each such keyboard has its own layout and modifiers,** so it can type letters that ours
  lacks, and Shift on the real one doesn't change them. Apps know one keyboard only. At each
  key, they get the layout of the one that was used, if that is another one than before.
- **Their mice move the same cursor.** If a program ties one to a monitor, its positions are
  about that one. When the monitor goes, they are about all of them.
- **A program that ends or crashes lets go of everything,** and the real layout is back.

A program tells the size of its layout. wlroots believed that, and one that was wrong ended
`poopwm`. That is one of [our patches](building.md#patches).

### Nobody there

Programs such as `swayidle` lock the screen or switch it off when nobody has used the
computer for a while. `src/platform/idle.c` tells them, and does nothing else by itself.

- **Somebody is there** if a key, a button, the pointer or the wheel of any device moves.
  Shortcuts count, too. Touchscreens and tablets don't yet, as we ignore them.
- **A video keeps the screen on** if its app asks for that, but only while at least a part of
  it can be seen. A covered or hidden one doesn't count, nor does any without a monitor. We
  look again after each frame, and when monitors change.
- **A video that starts when nobody is there** counts as if somebody came back, unless its
  monitor is off already. The protocol doesn't want that. wlroots does it this way.

### Monitors that are off

`src/platform/power.c` lets programs such as `wlopm` switch monitors off and on, through
`wlr-output-power-management-unstable-v1`. With `swayidle`, the screen goes dark
[by itself](installing.md#switch-the-screen-off).

- **Windows stay where they are.** Their apps aren't asked for pictures meanwhile, so they
  rest. A video there can't be seen, so it no longer counts as somebody watching.
- **A key or a click lights all monitors if every one is off.** Normally, the program does
  that, but it may have crashed. The key or the click also reaches the app that has the
  focus, or the window below the cursor.
- **Letting go of a key and moving the mouse don't.** So a shortcut can switch the screen off,
  and nobody lights it by bumping into the table. `swayidle` can still do that, because it
  hears of both.
- **A single monitor that is off stays off,** until a program changes that.

### Colors at night

`src/platform/gamma.c` lets programs such as `gammastep` and `wlsunset` make the light of a
monitor warmer, through `wlr-gamma-control-unstable-v1`. The monitor's part of the GPU does
the work, so it costs nothing, and screenshots keep the real colors. When the program ends or
crashes, everything looks normal again. Without such hardware, for example in a window of
another desktop, the program is told that it doesn't work.

### Screenshots and screen sharing

`src/platform/capture.c` lets programs such as `grim` and OBS take pictures of a monitor,
through `ext-image-copy-capture-v1`, or the older `wlr-screencopy-unstable-v1` and
`wlr-export-dmabuf-unstable-v1`. Every program outside a [sandbox](#sandboxed-apps) can do
that. PoopWM doesn't ask, and doesn't show it.

- **A program gets the finished picture,** as the monitor does, in all its pixels. Windows
  that nobody can see are not in it.
- **To share the screen,** it asks for one picture after the other. The next one comes with
  the next change, so a screen where nothing moves costs nothing.
- **8 bits for each color can always be had,** also if the monitor shows 10, because many
  programs know nothing else. With `ext-image-copy-capture-v1`, a program can choose.
- **Meanwhile, the monitor shows less by itself.** The picture of a game that covers it takes
  the longer way through our drawing, and so does the cursor, if the program wants that. A
  crash of the program ends this, too.
- **The cursor can be on a picture that is meant to be without it:** while another program
  takes pictures with the cursor, and after that until the cursor changes its look. wlroots
  does it this way.
- **Single windows** can't be captured yet. That needs the list of windows for taskbars.

Apps in a sandbox, and browsers, ask through a portal. That one has to ask the user which
monitor to share, and it can't yet, see [Share the screen](installing.md#share-the-screen).

### Copy and paste

Apps hand the data to each other. We only say who may offer it and who hears of it.

- **Copied and selected things** are separate, `src/platform/selection.c`. The middle button
  pastes the latter. Of the apps, only the one with the focus learns what there is: it could
  be a password. Both go when the app that offers them does.
- **Clipboard managers,** such as `cliphist` or `wl-paste`, may read and replace both at any
  time, without a window. So one can keep what an app leaves behind. Every program outside a
  [sandbox](#sandboxed-apps) can do that, through `ext-data-control-v1` or its older version
  `wlr-data-control-unstable-v1`.
- **Dragging,** `src/platform/drag.c`, takes a held button on the app that asks for it.
  Meanwhile, no app gets keys or the pointer, and a new focus has to wait. Shortcuts still
  work. Dropping something on a window doesn't focus it, because that is not a click.
- **A drag ends early** if its app goes, or if any app opens a menu that takes the pointer.
  wlroots would let it go on without the pointer, and so forever.

An app can also drag something that is only for itself, such as a tab. No other app hears
of it. Of its own windows, wlroots tells it how the cursor moves there, but not which one
that is.

### Sandboxed apps

Some protocols let an app watch or control others, for example to take screenshots. Every
program may use those, except in a sandbox: there, an app has to ask through a portal.

- **Who is in a sandbox,** we learn from the program that makes it, such as Flatpak. It gives
  us a socket through `security-context-v1`, `src/platform/sandbox.c`, and all that connect
  there count as sandboxed. Other sandboxes look to us like any other program.
- **What they may use** is a list in `src/core/protocol.c`. All else is hidden from them, and
  an app that takes it anyway is disconnected. So a new protocol stays hidden until somebody
  has decided, and `tests/headless/sandbox_test.c` fails until then.
- **They can't make a sandbox** in turn, or they could call themselves something else.
- **After a crash of `poopwm`,** nobody listens on these sockets any more. A sandboxed app has
  to be started again, even if its toolkit could connect again.

### Windows

Five parts work together:

| Part | Knows |
|---|---|
| `src/platform/xdg_windows.c` | How Wayland apps talk about their windows, with `xdg-shell` |
| `src/platform/x11_windows.c` | The same for [X11 apps](#x11-apps), through a helper |
| `src/platform/windows.c` | All windows, whatever protocol they come from. It asks the desk what to do and draws the answer |
| `src/core/desk.c` | Which window is on which monitor and [workspace](#workspaces), which ones float, and which one has the focus |
| `src/core/layout.c` | How the windows of one workspace share the monitor |

- **Between these two and the rest** is `include/poopwm/platform/view.h`. A protocol fills in what an
  app wants, and gets told where its window is. So another kind of app needs a file of its
  own, but no change to focus, tiles or workspaces.
- **What apps can draw with** is in `src/platform/surfaces.c`: pictures in shared memory or
  on the GPU, in any size, areas of one color, transparency, and [color spaces](#colors).
- **Each window** has a tile, or [floats](#floating-windows). A border of 2 pixels goes around it on the inside, and the app
  fills the rest. What it draws beyond that, such as a shadow, is cut off. If it draws
  less, a dark background shows.
- **Title bars:** we tell apps that we draw them, and then draw none. Some draw one anyway,
  such as those made with GTK.
- **An app that wants to be maximized** gets an answer, as it has to, but stays as it is. One
  that wants to cover the monitor [can do that](#fullscreen-windows).
- **Scale:** each window and menu learns the scale of its monitor before it draws the first
  time, so that it is sharp from the start. Later, `wlr_scene` tells it when that changes.
- **Menus** are above all windows, and may cover a neighbor. They move or flip to stay on the
  monitor. A click elsewhere closes them, and so does a new focus.
- **When a monitor goes,** its windows move to the closest one, and keep the numbers of their
  workspaces. Without any, they wait.
- **Without memory for a window,** that app is disconnected. The others go on.

### X11 apps

They need an X server and a window manager for it. See
[the decision](decisions/0012-x11-helper.md) for why it is made this way.

| Part | Does |
|---|---|
| Xwayland | Is the X server. It hands the pictures of all X11 apps to `poopwm`, and passes on keys and clicks |
| `poopwm-x11`, the helper | Is the window manager there. It says which windows there are, and tells the apps where those are |
| `src/platform/x11_service.c` | Opens the display for the session, and keeps the helper running |
| `src/x11/helper.c` | Starts Xwayland, and notices when it ends |
| `src/x11/manager.c` | Reacts to what apps do. `traits.c` reads what they say about a window, and `src/core/x11_hints.c` knows what that means |
| `src/x11/clipboard.c` | Connects the clipboard of X11 apps with that of all others. `from_x11.c` and `to_x11.c` carry the data |
| `src/x11/drops.c` | Passes on what is dragged from a Wayland app over an X11 app, with the drag and drop protocol of X11, XDND |
| `src/x11/drags.c` | The other way: passes on what is dragged out of an X11 app |
| `src/platform/xwayland.c` | Takes the pictures, with `xwayland-shell-v1` |
| `src/platform/x11_windows.c` | Brings pictures and windows together, with [a protocol of ours](../protocols/poopwm-x11-v1.xml) |

- **The session owns the display,** such as `:0`. It is there from login to logout, whatever
  crashes meanwhile. Only the user can connect.
- **Xwayland starts with the first X11 app,** and ends ten seconds after the last one. So it
  costs nothing as long as nobody needs it.
- **The helper starts again** after 1, 2, 4 and 8 seconds if it or Xwayland crashes. After the
  fifth crash within a minute, the display goes away, so that apps fail at once instead of
  waiting for nobody.
- **At logout,** the helper ends after all apps, so that they can still save their work.
- **The keys** are only for the window that has the focus in `poopwm`. If an app gives them to
  itself, the helper takes them back. It can ask for them, which turns its border orange.
- **A serial** belongs to each picture. Xwayland tells it to us, and the X server to the
  helper. The two have connections of their own, so the picture or the window can come first.
- **The place comes before the picture.** The helper asks where a window goes, and only then
  lets the app draw. So nothing flashes up in a wrong size.
- **A window that is hidden and shown again** is a new one for us, as in X11.
- **Menus and tooltips** are where the app puts them, and we don't touch them. They get
  clicks, but the keys stay with the window. They are gone while their window is on a
  workspace that nobody sees.
- **All X11 apps share the connection of Xwayland.** So the process tells them apart: for
  [where they open](#where-a-window-opens), and for whether an app may take the focus. If we
  don't know its process, its border turns orange instead.
- **The clipboard** is a matter between the helper and the apps. In `poopwm`, the helper is
  one more [clipboard manager](#copy-and-paste). In the X server, it stands for all Wayland
  apps. The last one who copies something has it, on both sides, and nobody else.
- **Data goes in parts** if there is much of it, and never faster than the reader takes it.
  An X11 app that doesn't answer for five seconds is given up. So nobody waits forever, and
  the windows of other apps go on meanwhile.
- **X11 apps can paste without the focus,** as clipboard managers can. Many are used that
  way, such as `xclip` in a script. In an X server, every app sees all others anyway.
- **Something dragged over an X11 app** goes to the helper, because Xwayland takes no part in
  that. For each window, the helper has an invisible surface. During a drag, we act as if that
  was below the cursor instead of the picture. To the Wayland app, the helper is a target like
  any other, and to the X11 app a source like any other.
- **A slow X11 app** only hears of the last place, not of all on the way there. If the user
  lets go before it has answered, the drop waits for that.
- **Something dragged out of an X11 app** takes a detour, because the app only finds windows
  of its X server. While a button is held, we tell the helper whether the cursor is over one
  of those. If not, the helper lays an invisible window over everything. The app talks to that
  one, and the helper drags the same for us.
- **The X11 app keeps the mouse and the keys** meanwhile. It draws the cursor, it hears of
  Escape and Shift, and it says when to drop. If it doesn't within five seconds after the
  button is up, that was it. The next click ends it, too.
- **What follows the cursor,** such as a picture of a dragged file, is an X11 window like any
  other. If one moves while a button is held on another one, the mouse goes through it.
- **`xwayland-shell-v1` is hidden** from all but X servers that the helper has connected.
  Another app could otherwise pass off its own picture as one of an X11 app.
- **If Xwayland ends,** its windows disappear. If the helper ends, we disconnect Xwayland,
  because nobody could place or close its windows any more.

**Missing:** sharp text on monitors with a scale, an X server of its own for each Flatpak app,
and games that switch the monitor to another resolution. Until then, an X11 app from Flatpak
can read the clipboard like any other one.

### Colors

`poopwm` draws with Vulkan if it can, see [the decision](decisions/0011-vulkan-first.md). Then
apps can use these protocols, and `wlr_scene` does the conversion:

- **`color-management-v1`:** an app says in which color space a picture is, sRGB or BT.2020,
  and how its brightness is stored, such as the PQ curve of HDR videos. An app that says
  nothing gets sRGB. It can also ask what suits the monitor. Without Vulkan, this is not
  offered, so that no app relies on it.
- **`color-representation-v1`:** a player hands over a video as it is, and says which matrix
  and range it uses. Without Vulkan, only RGB is offered.

**Missing:** every monitor is taken for sRGB. There is no HDR output yet, and wlroots does not
read the ICC profiles that some apps send.

### Workspaces

Each monitor has nine workspaces of its own and shows one of them. Super and a digit switch
the monitor with the focus, and the others stay as they are. In i3 and Sway, all monitors
share the numbers instead.

- **Each workspace** has its own layout, floating windows, fullscreen window and focus. The
  desk creates it when it is needed first, and keeps it as long as the monitor is there. So
  switching back needs no memory.
- **With Shift,** the window with the focus goes there, and the user stays. Its dialogs go
  along, and so does the window that a dialog belongs to: nobody could answer a dialog that
  stays behind.
- **Hidden windows** learn at once if their size changes, so they are ready when the user
  comes back. A new dialog opens where its window is, even if that is hidden.
- **An app that may get the focus,** such as after a click on a link, brings its workspace
  along. Any other one gets its orange border, which can be seen once the user goes there.
- **What the mouse holds** comes along if it floats. A tile can be dropped on the workspace
  that is shown then. A side that the mouse pulls is let go.
- **When a monitor goes,** each workspace joins the one with the same number on the closest
  monitor. If it had the focus, that one shows the same workspace, so that the user can go
  on, but it does not interrupt a fullscreen window.

### Where a window opens

A window opens where the user has started its app. If they have gone on to another workspace
by then, they stay there with their focus, and the window waits with an orange border.
`src/platform/starts.c` finds out where that was, in this order:

1. **By the token** of `xdg-activation-v1`. Each start has a ticket in `src/core/ticket.c`,
   and the token is its text. If an app starts another one, the workspace of that app counts.
2. **By the process.** The first window of an app without a token opens at the closest
   process above it that has windows: a command at its terminal, for example.
3. **By the name of the program,** if we have started it within the last minute. `poopterm`
   needs that, because it ignores tokens.

- **A ticket counts for one window.** A shell has the token of its terminal, and would
  otherwise send all later apps to where that was opened.
- **All other windows** open where the user is: further ones of the same app, those of a
  program that was started in another way, and those whose monitor is gone. A dialog opens
  where its window is.
- **A window that opens fullscreen** covers its own workspace, not that of the user.
- **Inside of `tmux`,** a command has no terminal above it, only the server of `tmux`. So its
  window opens where the user is.
- **We read only `/proc/<pid>/stat`.** The token is in `/proc/<pid>/environ`, too, but the
  kernel can make us wait there for the memory of the app.

### Floating windows

Dialogs, and windows that can't be resized in some direction, float above the tiles. So
does any other window after Super+Shift+Space.

- **The place** is the middle of the window they belong to, or of the monitor. They never
  leave the monitor. The desk remembers what they would like, so one that was cut gets its
  full size on a larger monitor.
- **Dialogs of other apps** count, too: an app can share its window with another one, such
  as the program that shows the file chooser of a sandboxed app.
- **Dialogs that block their window** get the focus if the user clicks on that window, so
  that they see what waits for an answer. The app still learns of the click and ignores it.
  Shortcuts can go to the blocked window, so an app can't lock the user in.
- **The size** is up to the app. We only tell it how large it can be. If the user changes
  it, the app hears that and may still draw another size. The border follows what it draws,
  but not before it has seen our last message: a picture that was on its way in the old
  size would undo what the user did.
- **The order:** the one with the focus is on top, but below its own dialogs. Otherwise it
  would hide what it asks.
- **The focus** goes back to where it was when a floating window closes. In a direction, it
  goes to the closest one whose middle is on that side, and then to the next monitor.
- **Moving and resizing** with keys work by 50 pixels. Resizing moves the right or the lower
  border.
- **With the mouse,** Super and the left button move a window, and Super and the right button
  resize it. The closest corner follows the mouse, or only the closest side in the middle
  third between two corners. An app can start both from its own title bar or edges, but only
  while the user holds a button that they have pressed in it. The arithmetic is in
  `src/core/pull.c`, and the desk knows which window follows the mouse.
- **At the side of a monitor,** a window stops, so that all of it can be seen. It jumps to the
  next one as soon as the mouse is there.
- **While the left or the upper side moves,** the last picture of the app stays at the
  opposite one. The app always draws the new size a moment later, so it would shake otherwise.
- **Without a dark background:** what is below shows where the app draws nothing, such as in
  round corners.

### Fullscreen windows

An app can ask to cover its monitor, also before its window opens, and Super+F does the
same for any window. There is at most one on each workspace: the next one replaces it.

- **It keeps its place** in the layout, or its size if it floats, and goes back there. The
  others learn at once if their size changes behind it, so they are ready afterwards.
- **An app can name another monitor,** such as the TV for a film. The window then belongs to
  the workspace shown there, with its dialogs, so everything else here holds for it. The
  others use its space meanwhile. The desk remembers how the old workspace was arranged and
  restores that. If it has changed, the window goes next to an old neighbor.
- **It comes back** however that ends: by the app, a shortcut, another window that covers the
  TV, or because that is unplugged. A dialog goes to its window instead. If the user moves
  the window or its old monitor is gone, it stays.
- **An app in the background** can't cover the window with the focus, or it would get what
  the user types. Its border changes color instead. It can if the last click or key went to
  the same app, such as for the slides of a talk after a click in the notes. What counts is
  the monitor that it would cover.
- **Only its own dialogs** can be seen above it. Other windows open behind it, and don't get
  the focus.
- **The focus** is never on a window that is covered. If it goes to one all the same, such
  as after a click on a link, the fullscreen window goes back to its place. Directions lead
  to other monitors only.
- **Super+Shift with a direction** moves it to the next monitor, where it is fullscreen too.
  Another window that comes to its monitor like that ends it.
- **If its monitor is unplugged** and its workspace joins another one, it becomes a normal
  window, because it would cover what is there. Without any monitor, it waits, because some
  are gone while they sleep.
- **A picture that is smaller** is in the middle, with black around it. wlroots can show it
  on the monitor directly, without drawing anything.

### Layout

The windows of a workspace that don't float form a tree in `src/core/layout.c`, as in i3. Leaves hold
windows, and containers split their space horizontally or vertically.

- **A new window** takes half of the focused one: beside it if that is wide, below it if it
  is tall. When it closes, the others are as before. That is `open`. With `add`, it gets an
  equal share of the container instead, as in i3. Nothing uses that alone yet.
- **`split`** decides where the next window goes. It wraps the focused window in a new
  container, so the next one joins it there. A window that is alone in its container only
  turns that.
- **The focus** moves in tree order, or to the window beside it. If there are several, it
  goes to the one that had it last. So it does when a window closes, within the same
  container first.
- **Moving** a window swaps it with the one that would get the focus in that direction. At
  the edge, it takes all of that side.
- **Resizing** moves one border by whole pixels, and leaves each side at least a twentieth
  of the container. With `push`, a key always moves a border to the same side: the one
  there, or at the edge the opposite one.
- **With the mouse,** Super and the left button move a tile. It stays where it is until the
  button is released. Within 30 % of the shorter length of another tile, it goes to that side
  and takes half of the space, like a new window. In the middle, both trade places. It can
  also go to another monitor, and gets all of an empty one.
- **An area** shows the exact result before that. The other tiles move as well, so the desk
  tries it out on a copy of the layout. The area has a border as bright as that of the focus,
  because its color alone is too faint for some people.
- **Super and the right button** move the borders between tiles, those of the closest corner
  or side. Where there is none, it is the opposite one, as with `push`. A tile without any
  gets the click instead.

The tree stores shares, not sizes, and rounds the borders, so the rectangles have no gaps
at any size.

## Core

Plain C11 that takes values and returns values. It doesn't read the environment,
open files or call Wayland, so its tests are fast and need no compositor. The
build gives it no wlroots dependency, and `tools/dev lint` rejects Wayland,
wlroots and platform headers in it.

## Platform

Owns every wlroots object and translates between wlroots types and `core` types.
Keep decisions out of it: gather the facts, ask `core`, apply the answer.

## Conventions

- **Threads:** everything that touches Wayland or wlroots runs on the main thread, which
  never waits for slow work. See
  [the decision](decisions/0006-processes-and-threads.md).
- **Errors:** functions that can fail return `enum poop_error` and hand results
  back through an `out` parameter, which is `NULL` on error. Each error has one
  description in `src/core/error.c`.
- **Ownership:** a `_create` function has a matching `_destroy` that accepts `NULL`
  and partly built objects. A failed `_create` releases everything itself.
- **Signals:** SIGINT and SIGTERM are handled by the event loop, and are blocked
  as soon as the server exists. One that arrives during startup stops the server
  as soon as it runs.
- **Backend loss:** if the parent session ends, the server stops and `poopwm`
  exits with an error.
- **Socket handover:** `--socket-fd` passes in a bound Wayland socket. `poopwm`
  calls `listen()` on it again, because clients and tools such as fastfetch take
  the last process that did so for the compositor. The path stays when `poopwm`
  exits, so that a new one can continue on it.
- **Readiness:** `--ready-fd` receives one `KEY=VALUE` per line and an empty line.
- **Parent:** `--parent-fd` is the read end of a pipe. `poopwm` logs out when its other
  end is closed, which the system also does if the parent dies.
- **Exit status:** 0 after SIGINT or SIGTERM, 1 for errors, 2 for bad arguments,
  3 if there is nowhere to run. Repeating the last two cannot help.
- **Realtime priority:** entered right before announcing readiness, unless `--safe`.
  Code that computes for 100 ms without a pause loses it. Children don't inherit it.
- **Explicit sync:** offered if renderer, backend and GPU support it. It only works
  for surfaces drawn through the scene graph.
