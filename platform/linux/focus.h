// Remembers the text box the person was typing in (via the accessibility bus),
// so the popup can read its text and know how to paste into it.
#pragma once
#include <QString>

struct FocusedField {
    bool found = false;      // an editable text field had focus
    bool password = false;   // never read these
    bool terminal = false;   // paste with Ctrl+Shift+V
    QString text;            // last ~500 chars, empty if none
};

namespace Focus {
void start();                // begin listening for focus changes
FocusedField current();      // snapshot of the field focused right before the hotkey
}
