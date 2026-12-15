# kitty-terminal-session

`kitty-terminal-session` is a C11 library that gives a terminal game or app one
session object owning the whole terminal lifecycle: Kitty-graphics presentation
through kitty-framebuffer and ordered input through kitty-input, started,
suspended and stopped together.

It is not installed on its own. Kilix games and apps pin it as a Git submodule
(most of them through
[kilix-game-sdk](https://github.com/itsmygithubacct/kilix-game-sdk#readme)) and
link its static archive into their binaries. Most of those install on demand,
from the Kilix content catalog or the first time a Kilix command needs them; the
PDF Viewer (kilix-pdf) is installed at first boot.

## What it does

- Starts the framebuffer first, then keyboard, mouse, focus and paste modes, and
  shuts them down in exactly the reverse order.
- Suspends for job control while keeping high-water buffers for the next start,
  and restores the terminal from fatal-signal handlers.
- Borrows the input and output descriptors without closing them, and restores
  every saved mode on failure, suspend and stop.
- Forwards full, damage and scroll presents, including the region form that
  leaves toolbars and sidebars in place.
- Reads input into one ordered event queue; mouse, focus and paste are opt-in so
  existing games keep their wire behaviour.
- Builds one static archive containing itself, kitty-framebuffer, kitty-input and
  the bundled kitty-keyboard decoder; consumers add `-lz -pthread`.

It contains no rendering, sound, game bindings or game-loop policy.

## Quick start

```sh
git clone --recurse-submodules \
  https://github.com/itsmygithubacct/kitty-terminal-session.git
cd kitty-terminal-session
make            # build/libkitty-terminal-session.a
make test       # session tests on a PTY
```

```c
#include "kitty_terminal_session.h"

kittyts_options options;
kittyts_session session;
kittyts_options_init(&options);
kittyts_session_init(&session);
if (kittyts_start(&session, input_fd, output_fd, &options) != 0) {
    /* inspect errno */
}
/* each frame: kittyts_read_input(), kittyts_next_event(), kittyts_present() */
kittyts_stop(&session);
```

Version 0.4 requires kitty-framebuffer 0.5 or newer and kitty-input 0.2.1 or
newer; the pinned submodules satisfy both.

## Usage

| Area | Calls |
|---|---|
| Lifecycle | `kittyts_options_init`, `kittyts_session_init`, `kittyts_start`, `kittyts_suspend`, `kittyts_stop`, `kittyts_emergency_restore` |
| Geometry | `kittyts_width`, `kittyts_height`, `kittyts_check_resize`, `kittyts_notify_resize`, `kittyts_cell_width`, `kittyts_cell_height`, `kittyts_origin_x`, `kittyts_origin_y` |
| Presentation | `kittyts_present`, `kittyts_present_damage`, `kittyts_present_scroll`, `kittyts_present_scroll_region` |
| Health | `kittyts_failed`, `kittyts_get_stats`, `kittyts_active_transport`, `kittyts_reap_orphans` |
| Input | `kittyts_read_input`, `kittyts_next_event`, `kittyts_next_key_event`, `kittyts_get_input_stats` |
| Held keys | `kittyts_key_down`, `kittyts_held_count`, `kittyts_release_all_keys`, `kittyts_has_release_events` |

| Make target | What it does |
|---|---|
| `make` | the aggregate static archive |
| `make test` | the session test suite |
| `make sanitize` | the tests under sanitizers, in a separate nested build directory |
| `make benchmark` | the session benchmark |
| `make DESTDIR=... PREFIX=/usr install` | installs the archive and every public header it exposes |

`BUILD_DIR`, `KITTY_FRAMEBUFFER_DIR`, `KITTY_INPUT_DIR` and `KITTY_KEYBOARD_DIR`
can be overridden.

## How it works

```
                        kittyts_session
          ┌─────────────────────┴─────────────────────┐
   kitty-framebuffer                              kitty-input
   raw mode, alternate screen,                    Kitty keyboard flags, mouse,
   presenter thread, image ids                    focus, paste, ordered events
          └───────────── one start / suspend / stop boundary ─┘
```

A session wraps one kitty-framebuffer session and one kitty-input terminal. By
default the framebuffer owns raw mode on the input descriptor and non-blocking
mode on the output descriptor, and the input layer owns non-blocking mode on a
separate input descriptor; when both are the same descriptor the duplicate
bookkeeping is skipped. Lifecycle calls belong to one owning thread and are
idempotent. `kittyts_next_key_event()` is a compatibility helper that discards
non-key events, so a program uses either it or `kittyts_next_event()`, not both.

Depth: [docs/api.md](docs/api.md).

In raw mode, Ctrl+C reaches the application as a key. Pass a key event
to `kittyts_is_interrupt()` to recognize both the legacy ETX byte and
Ctrl+C reported through the logical, shifted or base-layout key. It ignores
key releases. The application decides when and how to exit.

## Documentation

- [docs/api.md](docs/api.md): lifecycle and descriptor ownership, presentation
  and input forwarding, and scope.
- [docs/building.md](docs/building.md): build, test, sanitizer, benchmark and
  install, and the overridable directories.
- [CHANGELOG.md](CHANGELOG.md): release history.

## Related repositories

Dependencies, pinned as submodules under `third_party/`:

- [kitty-framebuffer](https://github.com/itsmygithubacct/kitty-framebuffer#readme):
  presentation.
- [kitty-input](https://github.com/itsmygithubacct/kitty-input#readme): input,
  with its bundled kitty-keyboard decoder.

Projects that pin this session:

- [kilix-game-sdk](https://github.com/itsmygithubacct/kilix-game-sdk#readme), at
  `kilix-game-kit/third_party/kitty-terminal-session`, and through it the games
  in [kilix-games](https://github.com/itsmygithubacct/kilix-games#readme),
  [pleb-tower](https://github.com/itsmygithubacct/pleb-tower#readme),
  [super-kilix](https://github.com/itsmygithubacct/super-kilix#readme),
  [pleb-plant-grower](https://github.com/itsmygithubacct/pleb-plant-grower#readme)
  and [kilix-land](https://github.com/itsmygithubacct/kilix-land#readme).
- At `third_party/kitty-terminal-session`:
  [kilix-techno](https://github.com/itsmygithubacct/kilix-techno#readme),
  [kilix-pdf](https://github.com/itsmygithubacct/kilix-pdf#readme),
  [kilix-playalong](https://github.com/itsmygithubacct/kilix-playalong#readme),
  [kilix-rtsp](https://github.com/itsmygithubacct/kilix-rtsp#readme),
  [kilix-sound-detect](https://github.com/itsmygithubacct/kilix-sound-detect#readme)
  and [kilix-mask](https://github.com/itsmygithubacct/kilix-mask#readme).

## Part of Plebian-OS

kitty-terminal-session is one of the repositories behind
[Plebian-OS](https://github.com/itsmygithubacct/plebian-os#readme), a Debian
install whose desktop is [Kilix](https://github.com/itsmygithubacct/kilix#readme)
running the [Kilix 95](https://github.com/itsmygithubacct/kilix-95#readme)
desktop through [Pleb](https://github.com/itsmygithubacct/pleb#readme).
It reaches a user compiled into the Kilix games and apps that pin it: most
install on demand, and the PDF Viewer is installed at first boot. The map of
every repository and how it ships is on the
[components page](https://github.com/itsmygithubacct/plebian-os/blob/main/docs/components.md).

## License

MIT. See `LICENSE`. The bundled dependencies retain their own notices.
