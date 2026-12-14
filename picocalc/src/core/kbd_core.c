/*
 * core/kbd_core.c — portable state machine for the PicoCalc STM32 keyboard.
 */

#include "core/kbd_core.h"

#include <stddef.h>

static void _clear_repeat(kbd_state_t *s) {
    s->last_key = -1;
    s->key_consumed = false;
}

void kbd_core_reset(kbd_state_t *s) {
    if (!s) return;
    *s = (kbd_state_t){
        .last_key = -1,
        .resync_key = -1,
        .controller_ok = true,
    };
}

void kbd_core_reset_input(kbd_state_t *s) {
    if (!s) return;
    s->ctrl_held = 0;
    _clear_repeat(s);
}

void kbd_core_prepare_recovery(kbd_state_t *s) {
    if (!s) return;
    /* A second reset before a clean read must preserve the held key. */
    if (s->last_key >= 0) s->resync_key = s->last_key;
    kbd_core_reset_input(s);
}

void kbd_core_clear_repeat(kbd_state_t *s) {
    if (!s) return;
    _clear_repeat(s);
}

bool kbd_core_should_recover(kbd_state_t *s, uint32_t now_ms) {
    if (!s) return false;
    if (s->recovered && (uint32_t)(now_ms - s->last_recover_ms) < KBD_CORE_RECOVER_INTERVAL_MS)
        return false;
    s->recovered = true;
    s->last_recover_ms = now_ms;
    return true;
}

bool kbd_core_controller_ok(const kbd_state_t *s) {
    return s ? s->controller_ok : false;
}

uint32_t kbd_core_transport_errors(const kbd_state_t *s) {
    return s ? s->failed_polls : 0;
}

uint32_t kbd_core_recoveries(const kbd_state_t *s) {
    return s ? s->recoveries : 0;
}

void kbd_core_note_transport(kbd_state_t *s, bool ok) {
    if (!s) return;
    s->controller_ok = ok;
    if (ok) s->failed_polls = 0;
    else if (s->failed_polls != UINT32_MAX)
        s->failed_polls++;
}

static int _decode(kbd_state_t *s, uint16_t raw, uint32_t now_ms, bool terminal) {
    /* A successful zero read means no key is held. The controller repeats the
     * pressed key while it is down, so this also covers a lost release event:
     * clearing the timer here prevents a phantom repeat that never ends. */
    if (raw == 0) {
        s->resync_key = -1;
        _clear_repeat(s);
        return -1;
    }

    if (raw == KBD_CORE_CTRL_RELEASE) {
        s->ctrl_held = 0;
        return -1;
    }
    if (raw == KBD_CORE_CTRL_HELD) {
        s->ctrl_held = 1;
        return -1;
    }

    uint8_t status = (uint8_t)(raw & 0xFF);
    uint8_t keycode = (uint8_t)(raw >> 8);

    /* ClockworkPi STM32 keyboard.h reports Ctrl separately from the legacy
     * 0x7E hold/release events above. */
    if (keycode == KBD_CORE_KEY_CTRL) {
        s->ctrl_held = status == KBD_CORE_STAT_PRESSED || status == 2;
        return -1;
    }

    if (status != KBD_CORE_STAT_PRESSED) {
        s->resync_key = -1;
        _clear_repeat(s);
        return -1;
    }

    if (keycode == KBD_CORE_KEY_ESC) keycode = 27;
    bool is_break = keycode == KBD_CORE_KEY_BREAK;
    if (!is_break) {
        /* Printable ASCII, or the physical arrow key range. */
        if (keycode == 0 || (keycode > 0x7E && (keycode < 0xB4 || keycode > 0xB7))) return -1;

        /* Normalize physical Left (B4) and Down (B6) to the historical OS key ABI. */
        if (keycode == 0xB4) keycode = 0xB6;
        else if (keycode == 0xB6)
            keycode = 0xB4;
    }

    int cooked = is_break ? (terminal ? 0x1D : 3) : (int)keycode;
    if (s->resync_key >= 0) {
        /* Swallow a key that was already down before the controller reset. */
        if (cooked == s->resync_key) return -1;
        s->resync_key = -1;
    }
    if (is_break) { /* Shift+Esc, never auto-repeats */
        _clear_repeat(s);
        return cooked;
    }

    /* Caps Lock and Shift can produce upper-case codes even with Ctrl held. */
    if (s->ctrl_held && keycode >= 'A' && keycode <= 'Z') keycode = (uint8_t)(keycode + 'a' - 'A');
    if (s->ctrl_held && ((keycode >= 'a' && keycode <= 'z') || keycode == ']')) {
        _clear_repeat(s); /* control chars do not repeat */
        return keycode == ']' ? 0x1D : keycode - 'a' + 1;
    }

    if ((int)keycode == s->last_key) {
        s->last_held_ms = now_ms;
        if (s->key_consumed) return -1;
    } else {
        s->last_key = (int)keycode;
        s->last_press_ms = now_ms;
        s->last_repeat_ms = 0;
        s->last_held_ms = now_ms;
    }
    s->key_consumed = true;
    return (int)keycode;
}

int kbd_core_poll(kbd_state_t *s, const kbd_io_t *io, uint32_t now_ms, bool terminal) {
    if (!s || !io || !io->read) return -1;

    uint16_t raw = 0;
    int rc = -1;
    for (int attempt = 0; attempt < KBD_CORE_READ_ATTEMPTS; ++attempt) {
        rc = io->read(io->ctx, &raw);
        if (rc == 0) break;
    }

    if (rc != 0) {
        kbd_core_note_transport(s, false);
        if (kbd_core_should_recover(s, now_ms) && io->recover) {
            kbd_core_prepare_recovery(s);
            if (io->recover(io->ctx)) {
                if (s->recoveries != UINT32_MAX) s->recoveries++;
                s->controller_ok = true;
            }
        }
        return -1;
    }

    s->failed_polls = 0;
    s->controller_ok = true;
    return _decode(s, raw, now_ms, terminal);
}

int kbd_core_repeat(kbd_state_t *s, uint32_t now_ms) {
    if (!s || s->last_key < 0 || !s->controller_ok) return -1;

    /* Only repeat while the controller keeps confirming the key is held.
     * A long gap without confirmation pauses repeat; the next successful
     * poll decides whether the key is still down. */
    if ((uint32_t)(now_ms - s->last_held_ms) > KBD_CORE_HOLD_TIMEOUT_MS) return -1;

    uint32_t elapsed = now_ms - s->last_press_ms;
    if (elapsed < KBD_CORE_REPEAT_DELAY_MS) return -1;
    if (s->last_repeat_ms == 0 || (now_ms - s->last_repeat_ms) >= KBD_CORE_REPEAT_RATE_MS) {
        s->last_repeat_ms = now_ms;
        return s->last_key;
    }
    return -1;
}
