#include "kitty_terminal_session.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <pty.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

/*
 * The input restore must not land inside a frame.
 *
 * The presenter writes frames from its own thread.  When stop wrote the
 * keyboard pop and mouse-mode resets while a frame's payload was still
 * going out, the terminal took them as graphics data and the program
 * exited with keyboard and mouse modes still set.
 */
typedef struct slow_capture {
    int master;
    int stop;
    unsigned char *buffer;
    size_t capacity;
    size_t used;
} slow_capture;

static void *slow_capture_reader(void *opaque)
{
    slow_capture *capture = opaque;
    const struct timespec pause = {0, 1000000L};

    for (;;) {
        unsigned char chunk[512];
        const ssize_t count = read(capture->master, chunk, sizeof chunk);

        if (count > 0) {
            const size_t room = capture->capacity - capture->used;
            const size_t keep = (size_t)count < room ? (size_t)count : room;

            memcpy(capture->buffer + capture->used, chunk, keep);
            capture->used += keep;
        } else if (__atomic_load_n(&capture->stop, __ATOMIC_ACQUIRE) != 0) {
            return NULL;
        }
        (void)nanosleep(&pause, NULL);
    }
    return NULL;
}

static bool inside_apc(const unsigned char *bytes, size_t end)
{
    bool open = false;
    size_t index;

    for (index = 0u; index + 1u < end; ++index) {
        if (bytes[index] != 0x1bu) continue;
        if (bytes[index + 1u] == '_') open = true;
        else if (bytes[index + 1u] == '\\') open = false;
    }
    return open;
}

static size_t find_bytes(const unsigned char *haystack, size_t haystack_size,
                         const char *needle, size_t needle_size)
{
    size_t index;

    if (needle_size == 0u || needle_size > haystack_size) return SIZE_MAX;
    for (index = 0u; index + needle_size <= haystack_size; ++index) {
        if (memcmp(haystack + index, needle, needle_size) == 0) return index;
    }
    return SIZE_MAX;
}

static void test_stop_does_not_restore_inside_a_frame(void)
{
    enum { FRAME_W = 640, FRAME_H = 360, ROUNDS = 12 };
    static uint8_t frame[(size_t)FRAME_W * (size_t)FRAME_H * 4u];
    static unsigned char captured[64u * 1024u * 1024u];
    const struct timespec pause = {0, 2000000L};
    const struct timespec settle = {0, 50000000L};
    struct winsize window = {45, 160, 1280, 720};
    kittyts_session session;
    kittyts_options options;
    slow_capture capture;
    pthread_t reader;
    uint32_t seed = 2463534242u;
    size_t index;
    size_t keyboard_pop_at;
    size_t mouse_off_at;
    int master = -1;
    int slave = -1;
    int flags;
    int round;

    for (index = 0u; index < sizeof frame; ++index) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        frame[index] = (uint8_t)seed;
    }
    assert(openpty(&master, &slave, NULL, NULL, &window) == 0);
    assert(ioctl(slave, TIOCSWINSZ, &window) == 0);
    flags = fcntl(master, F_GETFL);
    assert(flags >= 0 && fcntl(master, F_SETFL, flags | O_NONBLOCK) == 0);

    kittyts_session_init(&session);
    kittyts_options_init(&options);
    options.framebuffer.probe_graphics = false;
    options.framebuffer.install_winch_handler = false;
    options.framebuffer.transport = KITTYFB_TRANSPORT_INLINE;
    options.framebuffer.min_width = 1;
    options.framebuffer.min_height = 1;
    options.framebuffer.max_width = FRAME_W;
    options.framebuffer.max_height = FRAME_H;
    options.keyboard.probe_timeout_ms = 0;
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    assert(kittyts_start(&session, slave, slave, &options) == 0);

    capture.master = master;
    capture.stop = 0;
    capture.buffer = captured;
    capture.capacity = sizeof captured;
    capture.used = 0u;
    assert(pthread_create(&reader, NULL, slow_capture_reader, &capture) == 0);
    for (round = 0; round < ROUNDS; ++round) {
        assert(kittyts_present(&session, frame, kittyts_width(&session),
                               kittyts_height(&session)));
        (void)nanosleep(&pause, NULL);
    }
    kittyts_stop(&session);
    (void)nanosleep(&settle, NULL);
    __atomic_store_n(&capture.stop, 1, __ATOMIC_RELEASE);
    assert(pthread_join(reader, NULL) == 0);

    assert(capture.used < capture.capacity);
    assert(find_bytes(captured, capture.used, "\x1b_G", 3u) != SIZE_MAX);
    keyboard_pop_at = find_bytes(captured, capture.used, "\x1b[<u", 4u);
    mouse_off_at = find_bytes(captured, capture.used, "\x1b[?1003l", 8u);
    assert(keyboard_pop_at != SIZE_MAX && mouse_off_at != SIZE_MAX);
    assert(!inside_apc(captured, keyboard_pop_at));
    assert(!inside_apc(captured, mouse_off_at));
    assert(close(master) == 0);
    assert(close(slave) == 0);
}

int main(void)
{
    static const char mixed_input[] =
        "\x1b[<0;12;8M\x1b[I\x1b[200~hello\x1b[201~";
    kittyts_session session;
    kittyts_options options;
    kittykb_event event;
    kittyin_event input_event;
    struct winsize window = {24, 80, 640, 480};
    int master = -1;
    int slave = -1;

    kittyts_session_init(&session);
    kittyts_options_init(&options);
    assert(!options.keyboard.make_raw);
    assert(!options.keyboard.make_nonblocking);
    assert(options.keyboard.flags == KITTYKB_FLAGS_KEY_STATE);
    assert(options.mouse_tracking == KITTYIN_MOUSE_TRACKING_OFF);
    assert(!options.focus_events);
    assert(!options.bracketed_paste);
    assert(&session.keyboard == &session.input.keyboard);
    assert(kittyts_start(NULL, 0, 1, &options) == -1 && errno == EINVAL);

    assert(openpty(&master, &slave, NULL, NULL, &window) == 0);
    assert(ioctl(slave, TIOCSWINSZ, &window) == 0);
    options.framebuffer.probe_graphics = false;
    options.framebuffer.install_winch_handler = false;
    options.framebuffer.min_width = options.framebuffer.max_width = 320;
    options.framebuffer.min_height = options.framebuffer.max_height = 240;
    options.keyboard.probe_timeout_ms = 0;
    options.mouse_tracking = KITTYIN_MOUSE_TRACKING_MOTION;
    options.focus_events = true;
    options.bracketed_paste = true;
    assert(kittyts_start(&session, slave, slave, &options) == 0);
    assert(kittyts_width(&session) == 320);
    assert(kittyts_height(&session) == 240);
    assert(kittyts_start(&session, slave, slave, &options) == -1 &&
           errno == EBUSY);

    assert(write(master, "\x1b[119;1:1u", 10) == 10);
    assert(kittyts_read_input(&session) >= 0);
    assert(kittyts_next_key_event(&session, &event));
    assert(event.key == 'w');
    assert(event.action == KITTYKB_ACTION_PRESS);

    assert(write(master, mixed_input, sizeof mixed_input - 1u) ==
           (ssize_t)(sizeof mixed_input - 1u));
    assert(kittyts_read_input(&session) >= 0);
    assert(kittyts_next_event(&session, &input_event));
    assert(input_event.kind == KITTYIN_EVENT_MOUSE);
    assert(input_event.data.mouse.x == 11);
    assert(input_event.data.mouse.y == 7);
    assert(kittyts_next_event(&session, &input_event));
    assert(input_event.kind == KITTYIN_EVENT_FOCUS);
    assert(input_event.data.focus.focused);
    assert(kittyts_next_event(&session, &input_event));
    assert(input_event.kind == KITTYIN_EVENT_PASTE);
    assert(input_event.data.paste.final);
    assert(input_event.data.paste.length == 5u);
    assert(memcmp(input_event.data.paste.bytes, "hello", 5u) == 0);
    assert(!kittyts_next_event(&session, &input_event));

    /* The compatibility API skips non-key events in the unified queue. */
    assert(write(master, "\x1b[Ox", sizeof("\x1b[Ox") - 1u) ==
           (ssize_t)(sizeof("\x1b[Ox") - 1u));
    assert(kittyts_read_input(&session) >= 0);
    assert(kittyts_next_key_event(&session, &event));
    assert(event.key == 'x');
    assert(!kittyts_next_key_event(&session, &event));

    kittyts_suspend(&session);
    kittyts_suspend(&session);
    kittyts_suspend(NULL);
    assert(!session.framebuffer_active);
    assert(session.framebuffer_suspended);
    assert(!session.keyboard_active);
    assert(kittyts_width(&session) == 0);
    assert(kittyts_start(&session, slave, slave, &options) == 0);
    assert(session.framebuffer_active);
    assert(!session.framebuffer_suspended);
    assert(session.keyboard_active);

    kittyts_stop(&session);
    kittyts_stop(&session);
    assert(kittyts_width(&session) == 0);

    /* Emergency restoration must not suppress later resource reclamation or
     * permanently wedge this reusable aggregate object. */
    assert(kittyts_start(&session, slave, slave, &options) == 0);
    kittyts_emergency_restore(&session);
    kittyts_stop(&session);
    assert(!session.framebuffer_active);
    assert(!session.framebuffer_suspended);
    assert(!session.keyboard_active);
    assert(!session.framebuffer.presenter_started);
    assert(kittyts_start(&session, slave, slave, &options) == 0);
    kittyts_stop(&session);
    close(slave);
    close(master);
    test_stop_does_not_restore_inside_a_frame();
    puts("ok");
    return 0;
}
