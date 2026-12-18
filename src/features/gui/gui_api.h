#ifndef QYNO_GUI_API_H
#define QYNO_GUI_API_H

/* Keep public enum ordinals and model slots in sync with the native bridge.
 * Append new values at the end. 0x100 distinguishes extended Return. */
#define GUI_EVENT_KINDS(X) \
    X(opened) X(resized) X(close_requested) X(key_down) \
    X(key_up) X(text_input) X(mouse_move) X(mouse_down) \
    X(mouse_up) X(mouse_wheel) X(mouse_leave) X(mouse_cancelled) \
    X(focus_gained) X(focus_lost) X(frame) X(files_dropped) X(clicked) X(changed) X(submitted) X(command) X(activated) X(sorted) X(plot_resized) X(handler_completed)

#define GUI_SCALE_MODES(X) X(dynamic) X(fit) X(stretch) X(integer)

#define GUI_BUTTONS(X) \
    X(unknown) X(left) X(right) X(middle) X(x1) X(x2)

#define GUI_KEYS(X) \
    X(unknown, 0x00) X(a, 0x41) X(b, 0x42) X(c, 0x43) \
    X(d, 0x44) X(e, 0x45) X(f, 0x46) X(g, 0x47) \
    X(h, 0x48) X(i, 0x49) X(j, 0x4a) X(k, 0x4b) \
    X(l, 0x4c) X(m, 0x4d) X(n, 0x4e) X(o, 0x4f) \
    X(p, 0x50) X(q, 0x51) X(r, 0x52) X(s, 0x53) \
    X(t, 0x54) X(u, 0x55) X(v, 0x56) X(w, 0x57) \
    X(x, 0x58) X(y, 0x59) X(z, 0x5a) X(digit_0, 0x30) \
    X(digit_1, 0x31) X(digit_2, 0x32) X(digit_3, 0x33) X(digit_4, 0x34) \
    X(digit_5, 0x35) X(digit_6, 0x36) X(digit_7, 0x37) X(digit_8, 0x38) \
    X(digit_9, 0x39) X(numpad_0, 0x60) X(numpad_1, 0x61) X(numpad_2, 0x62) \
    X(numpad_3, 0x63) X(numpad_4, 0x64) X(numpad_5, 0x65) X(numpad_6, 0x66) \
    X(numpad_7, 0x67) X(numpad_8, 0x68) X(numpad_9, 0x69) X(numpad_add, 0x6b) \
    X(numpad_subtract, 0x6d) X(numpad_multiply, 0x6a) X(numpad_divide, 0x6f) X(numpad_decimal, 0x6e) \
    X(numpad_enter, 0x100) X(f1, 0x70) X(f2, 0x71) X(f3, 0x72) \
    X(f4, 0x73) X(f5, 0x74) X(f6, 0x75) X(f7, 0x76) \
    X(f8, 0x77) X(f9, 0x78) X(f10, 0x79) X(f11, 0x7a) \
    X(f12, 0x7b) X(f13, 0x7c) X(f14, 0x7d) X(f15, 0x7e) \
    X(f16, 0x7f) X(f17, 0x80) X(f18, 0x81) X(f19, 0x82) \
    X(f20, 0x83) X(f21, 0x84) X(f22, 0x85) X(f23, 0x86) \
    X(f24, 0x87) X(escape, 0x1b) X(enter, 0x0d) X(space, 0x20) \
    X(tab, 0x09) X(backspace, 0x08) X(insert, 0x2d) X(delete, 0x2e) \
    X(home, 0x24) X(end, 0x23) X(page_up, 0x21) X(page_down, 0x22) \
    X(left, 0x25) X(right, 0x27) X(up, 0x26) X(down, 0x28) \
    X(left_shift, 0xa0) X(right_shift, 0xa1) X(left_ctrl, 0xa2) X(right_ctrl, 0xa3) \
    X(left_alt, 0xa4) X(right_alt, 0xa5) X(caps_lock, 0x14) X(num_lock, 0x90) \
    X(scroll_lock, 0x91)

#define GUI_FIELDS(X) \
    X(EventKind, kind) X(int, width) X(int, height) \
    X(Key, key) X(bool, repeat) X(str, text) \
    X(bool, ctrl) X(bool, shift) X(bool, alt) \
    X(MouseButton, button) X(int, x) X(int, y) \
    X(double, wheel_x) X(double, wheel_y) X(double, delta) \
    X(double, elapsed) X(int_64, index) X(double, fps) \
    X(int, client_width) X(int, client_height) X(str[], paths) X(int, source_id) X(double, number) X(int, selected_index) X(bool, checked) X(int, row) X(int, column)

#endif
