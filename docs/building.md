# Building, testing and installing kitty-terminal-session

Build, test, benchmark and install instructions, moved here from the README.

## Build, test, and install

Clone with submodules, then use the maintained entry points:

```sh
git clone --recurse-submodules \
  https://github.com/itsmygithubacct/kitty-terminal-session.git
cd kitty-terminal-session
make test
make sanitize
make benchmark
make DESTDIR="$staging" PREFIX=/usr install
```

`BUILD_DIR`, `KITTY_FRAMEBUFFER_DIR`, `KITTY_INPUT_DIR`, and
`KITTY_KEYBOARD_DIR` are overridable. Sanitizers use a separate nested build
directory and do not replace the normal artifacts. Installation provides the
aggregate static archive and every public dependency header it exposes; link
consumers with `-lz -pthread`.
