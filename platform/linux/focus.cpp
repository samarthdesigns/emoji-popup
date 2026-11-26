#include "focus.h"
#undef signals   // GLib uses this word as a struct member
#include <atspi/atspi.h>
#include <unistd.h>

static AtspiAccessible *g_last = nullptr;

static void onFocus(const AtspiEvent *ev) {
    if (!ev || ev->detail1 != 1 || !ev->source) return;
    // Ignore our own windows. Ask the bus for the owner's PID; never call into our own
    // process from here (it would wait on itself and freeze the UI).
    GError *err = nullptr;
    const guint pid = atspi_accessible_get_process_id(ev->source, &err);
    if (err) { g_clear_error(&err); return; }
    if (pid == guint(getpid())) return;
    if (g_last) g_object_unref(g_last);
    g_last = ATSPI_ACCESSIBLE(g_object_ref(ev->source));
}

void Focus::start() {
    atspi_init();
    auto *l = atspi_event_listener_new_simple(onFocus, nullptr);
    atspi_event_listener_register(l, "object:state-changed:focused", nullptr);
}

FocusedField Focus::current() {
    FocusedField f;
    if (!g_last) return f;
    GError *err = nullptr;
    AtspiStateSet *st = atspi_accessible_get_state_set(g_last);
    const bool editable = st && atspi_state_set_contains(st, ATSPI_STATE_EDITABLE);
    const bool focused = st && atspi_state_set_contains(st, ATSPI_STATE_FOCUSED);
    if (st) g_object_unref(st);
    const AtspiRole role = atspi_accessible_get_role(g_last, &err);
    if (err) { g_clear_error(&err); return f; }
    f.terminal = role == ATSPI_ROLE_TERMINAL;
    f.password = role == ATSPI_ROLE_PASSWORD_TEXT;
    if (!focused || !(editable || f.terminal)) return f;
    f.found = true;
    if (f.password || f.terminal) return f;   // don't read passwords or terminal scrollback
    if (AtspiText *t = atspi_accessible_get_text_iface(g_last)) {
        const gint n = atspi_text_get_character_count(t, &err);
        if (!err && n > 0) {
            gchar *s = atspi_text_get_text(t, n > 500 ? n - 500 : 0, n, &err);
            if (!err && s) f.text = QString::fromUtf8(s);
            g_free(s);
        }
        if (err) g_clear_error(&err);
        g_object_unref(t);
    }
    return f;
}
