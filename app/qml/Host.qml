// Full-screen transparent overlay on the screen with the mouse. The card sits in the middle;
// a click anywhere else lands on this window's empty area and closes the popup.
import QtQuick
import "../../ui"

Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    property string themeMode: "system"
    property string pendingEmoji: ""         // read by the app after the overlay hides, then pasted
    property bool setupMode: false           // first-run setup card instead of the emoji card
    readonly property Item card: setupMode ? setup : popup
    // card rect in window coordinates, for KWin's blur
    readonly property rect glassRect: Qt.rect(card.x + card.glassRect.x, card.y + card.glassRect.y,
                                              card.glassRect.width, card.glassRect.height)
    readonly property real glassRadius: card.glassRadius
    readonly property real glassOpacity: card.glassOpacity
    signal finished()

    // initial: 3 emojis to show right away (history), or [] while the AI works
    // text: what was in the app's text box; shown in the popup's field and searched right away
    function openPopup(initial, text) {
        setupMode = false
        pendingEmoji = ""
        popup.note = ""
        popup.loading = initial.length !== 3
        popup.emojis = initial.length === 3 ? initial : []
        popup.open(text || "")
    }
    // after the popup opened early: the text that was read, and emojis if the box was empty
    function fillPopup(initial, text) {
        popup.fill(text || "")
        popup.loading = initial.length !== 3
        if (initial.length === 3) popup.emojis = initial
    }
    function pickEmoji(i) { popup.pick(i) }

    function closePopup() { if (setupMode) setup.close(); else popup.close() }
    function openSetup() {
        pendingEmoji = ""
        setupMode = true
        setup.open()
        setup.forceActiveFocus()
    }

    Connections {
        target: brain
        function onSuggestions(list) { if (win.visible) popup.emojis = list }
        function onProblem(why) { if (win.visible) popup.note = why.length > 60 ? "AI unavailable · check settings" : why }
    }

    MouseArea { anchors.fill: parent; onPressed: win.closePopup() }

    EmojiPopup {
        id: popup
        focus: !win.setupMode
        visible: !win.setupMode
        themeMode: win.themeMode
        systemBlur: platformBlur
        width: implicitWidth; height: implicitHeight
        x: Math.round((win.width - width) / 2)
        y: Math.round((win.height - height) / 2)
        onPicked: (e) => win.pendingEmoji = e
        onVibeSubmitted: (v) => brain.suggest(v)
        onClosed: win.finished()
    }

    Setup {
        id: setup
        objectName: "setup"
        focus: win.setupMode
        visible: win.setupMode
        themeMode: win.themeMode
        systemBlur: platformBlur
        width: implicitWidth; height: implicitHeight
        x: Math.round((win.width - width) / 2)
        y: Math.round((win.height - height) / 2)
        onClosed: win.finished()
    }
}
