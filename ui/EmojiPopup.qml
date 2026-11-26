// The popup: glass card, 3 emoji tiles, vibe field that grows from the middle out.
// Keyboard: the vibe field is focused on open. Tab / Shift+Tab cycle field → 🙂 → 🙂 → 🙂.
// Enter on an emoji inserts it; Enter in the field asks the AI (or inserts the first emoji if empty).
// New results move the selection to the first emoji. Esc closes.
import QtQuick
import QtQuick.Effects

FocusScope {
    id: root
    // ---- public API ----
    property string themeMode: "system"          // "system" | "light" | "dark"
    property var emojis: []                       // set by the app when the AI answers
    property bool loading: true
    property Item backdrop: null                  // preview only: what to blur behind the card
    property bool systemBlur: false               // true when the OS compositor blurs behind us
    property string note: ""                      // short message shown in the field (e.g. AI error)
    signal picked(string emoji)
    signal vibeSubmitted(string vibe)
    signal closed()

    readonly property bool dark: themeMode === "dark"
        || (themeMode === "system" && Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
    readonly property int shadowPad: 32
    implicitWidth: card.width + shadowPad * 2
    implicitHeight: card.height + shadowPad * 2

    // ---- design tokens ----
    QtObject {
        id: t
        readonly property bool glass: root.backdrop !== null || root.systemBlur
        readonly property color tint: root.dark
            ? Qt.rgba(0.10, 0.10, 0.12, glass ? 0.55 : 0.94)
            : Qt.rgba(1, 1, 1, glass ? 0.52 : 0.96)
        readonly property color cardStroke: root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(1, 1, 1, 0.85)
        readonly property color tile: root.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.55)
        readonly property color tileHover: root.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(1, 1, 1, 0.92)
        readonly property color tileStroke: root.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0.35, 0.25, 0.6, 0.08)
        readonly property color ring: root.dark ? Qt.rgba(0.70, 0.64, 1, 0.75) : Qt.rgba(0.36, 0.25, 0.84, 0.55)
        readonly property color skeleton: root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0.36, 0.25, 0.84, 0.10)
        readonly property color field: root.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(1, 1, 1, 0.70)
        readonly property color text: root.dark ? "#F3F2F7" : "#1D1B24"
        readonly property color placeholder: root.dark ? Qt.rgba(1, 1, 1, 0.42) : Qt.rgba(0.11, 0.10, 0.14, 0.42)
        readonly property color shadow: root.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0.30, 0.15, 0.55, 0.20)
    }

    // Where the compositor should blur, in this item's coordinates (follows the open/close scale).
    readonly property rect glassRect: Qt.rect(
        card.x + card.width * (1 - card.scale) / 2, card.y + card.height * (1 - card.scale) / 2,
        card.width * card.scale, card.height * card.scale)
    readonly property real glassRadius: card.radius * card.scale
    readonly property real glassOpacity: card.opacity

    property int currentIndex: 0
    property bool _closing: false
    property bool _awaitingVibe: false
    readonly property var tiles: [tile0, tile1, tile2]

    // ---- behaviour ----
    function open(prefill) {
        _closing = false
        closeAnim.stop()
        card.opacity = 0
        card.scale = 0.94
        field.grow = 0
        input.text = prefill || ""
        input.cursorPosition = input.text.length
        currentIndex = 0
        for (let i = 0; i < 3; ++i) tiles[i].enter = 0
        _syncBackdrop()
        openAnim.restart()
        _awaitingVibe = input.text.length > 0     // prefilled: results hand focus to the first emoji
        input.forceActiveFocus()
        if (!loading && emojis.length === 3) _reveal()
    }
    function fill(prefill) {                      // text read after an early open
        input.text = prefill
        input.cursorPosition = input.text.length
        _awaitingVibe = input.text.length > 0
        input.forceActiveFocus()
    }
    function close() {
        if (_closing) return
        _closing = true
        openAnim.stop()
        closeAnim.restart()
    }
    function pick(i) {
        if (loading || i < 0 || i > 2 || _closing) return
        currentIndex = i
        tiles[i].pop()
        pickTimer.emoji = emojis[i]
        pickTimer.restart()
    }
    function submitVibe() {
        const v = input.text.trim()
        if (v.length === 0) return
        loading = true
        note = ""
        _awaitingVibe = true
        for (let i = 0; i < 3; ++i) tiles[i].hideGlyph()
        root.vibeSubmitted(v)
    }
    function _reveal() {
        for (let i = 0; i < 3; ++i) tiles[i].reveal(i * 55)
    }
    function _syncBackdrop() {
        if (!backdrop) return
        const p = card.mapToItem(backdrop, 0, 0)
        glassSource.sourceRect = Qt.rect(p.x, p.y, card.width, card.height)
    }

    onEmojisChanged: {
        if (emojis && emojis.length === 3) {
            loading = false
            if (!_closing) _reveal()
            if (_awaitingVibe) {              // fresh results: hand the selection to the first emoji
                _awaitingVibe = false
                currentIndex = 0
                tileRow.forceActiveFocus()
            }
        }
    }

    Timer {
        id: pickTimer
        property string emoji: ""
        interval: 170
        onTriggered: { root.picked(emoji); root.close() }
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation { target: card; property: "opacity"; to: 1; duration: 170; easing.type: Easing.OutCubic }
        NumberAnimation { target: card; property: "scale"; to: 1; duration: 300; easing.type: Easing.OutBack; easing.overshoot: 0.7 }
        SequentialAnimation {
            PauseAnimation { duration: 120 }
            NumberAnimation { target: field; property: "grow"; to: 1; duration: 420; easing.type: Easing.OutQuint }
        }
    }
    SequentialAnimation {
        id: closeAnim
        ParallelAnimation {
            NumberAnimation { target: card; property: "opacity"; to: 0; duration: 130; easing.type: Easing.InCubic }
            NumberAnimation { target: card; property: "scale"; to: 0.97; duration: 130; easing.type: Easing.InCubic }
        }
        ScriptAction { script: root.closed() }
    }

    Keys.onEscapePressed: close()

    // ---- visuals ----
    RectangularShadow {
        anchors.fill: card
        radius: card.radius
        blur: 48
        spread: -6
        offset.y: 16
        color: t.shadow
        opacity: card.opacity
        scale: card.scale
    }

    Rectangle {
        id: card
        x: root.shadowPad; y: root.shadowPad
        width: 14 * 2 + 96 * 3 + 10 * 2
        height: 14 + 88 + 12 + 40 + 14
        radius: 26
        color: "transparent"
        opacity: 0
        // fade the card as one flat layer while animating, so inner layers don't wash out
        layer.enabled: openAnim.running || closeAnim.running
        layer.smooth: true

        // Preview glass: blur whatever sits behind the card. In the real app the
        // compositor (KWin / macOS / Windows Acrylic) does this instead.
        Item {
            anchors.fill: parent
            visible: root.backdrop !== null
            layer.enabled: visible
            layer.effect: MultiEffect {
                maskEnabled: true
                maskSource: cardMask
                maskThresholdMin: 0.5
                maskSpreadAtMin: 1.0
            }
            ShaderEffectSource {
                id: glassSource
                anchors.fill: parent
                sourceItem: root.backdrop
                live: true
                visible: false
            }
            MultiEffect {
                anchors.fill: parent
                source: glassSource
                blurEnabled: true
                blur: 1.0
                blurMax: 64
                saturation: 0.25
                autoPaddingEnabled: false
            }
        }
        Rectangle {
            id: cardMask
            anchors.fill: parent
            radius: card.radius
            visible: false
            layer.enabled: true
        }
        Rectangle {               // tint + hairline edge
            anchors.fill: parent
            radius: card.radius
            color: t.tint
            border.width: 1
            border.color: t.cardStroke
            Behavior on color { ColorAnimation { duration: 200 } }
        }

        FocusScope {
            id: tileRow
            x: 14; y: 14
            width: 96 * 3 + 20; height: 88
            focus: true
            Accessible.role: Accessible.List
            Accessible.name: "Emoji suggestions"

            Row {
                spacing: 10
                EmojiTile {
                    id: tile0; theme: t
                    emoji: root.emojis[0] || ""; loading: root.loading
                    current: root.currentIndex === 0 && tileRow.activeFocus
                    onActivated: root.pick(0); onHovered: root.currentIndex = 0
                }
                EmojiTile {
                    id: tile1; theme: t
                    emoji: root.emojis[1] || ""; loading: root.loading
                    current: root.currentIndex === 1 && tileRow.activeFocus
                    onActivated: root.pick(1); onHovered: root.currentIndex = 1
                }
                EmojiTile {
                    id: tile2; theme: t
                    emoji: root.emojis[2] || ""; loading: root.loading
                    current: root.currentIndex === 2 && tileRow.activeFocus
                    onActivated: root.pick(2); onHovered: root.currentIndex = 2
                }
            }

            Keys.onLeftPressed: root.currentIndex = Math.max(0, root.currentIndex - 1)
            Keys.onRightPressed: root.currentIndex = Math.min(2, root.currentIndex + 1)
            Keys.onDownPressed: input.forceActiveFocus()
            Keys.onTabPressed: {
                if (root.currentIndex < 2) root.currentIndex++
                else input.forceActiveFocus()
            }
            Keys.onBacktabPressed: {
                if (root.currentIndex > 0) root.currentIndex--
                else input.forceActiveFocus()
            }
            Keys.onReturnPressed: root.pick(root.currentIndex)
            Keys.onEnterPressed: root.pick(root.currentIndex)
            Keys.onPressed: (e) => {
                if (e.key >= Qt.Key_1 && e.key <= Qt.Key_3 && !(e.modifiers & ~Qt.KeypadModifier)) {
                    root.pick(e.key - Qt.Key_1); e.accepted = true
                } else if (e.text.length > 0 && e.text.charCodeAt(0) >= 32 && !(e.modifiers & (Qt.ControlModifier | Qt.MetaModifier))) {
                    // start typing anywhere -> it lands in the vibe field
                    input.forceActiveFocus(); input.insert(input.cursorPosition, e.text); e.accepted = true
                }
            }
        }

        Rectangle {
            id: field
            property real grow: 0
            y: 14 + 88 + 12
            height: 40
            width: (card.width - 28) * grow
            x: (card.width - width) / 2           // expands from the middle outwards
            radius: 20
            color: t.field
            border.width: 1
            border.color: input.activeFocus ? t.ring : t.tileStroke
            opacity: Math.min(1, grow * 2)
            clip: true
            Behavior on border.color { ColorAnimation { duration: 140 } }

            TextInput {
                id: input
                anchors.fill: parent
                anchors.leftMargin: 16; anchors.rightMargin: 38
                verticalAlignment: TextInput.AlignVCenter
                color: t.text
                selectionColor: t.ring
                font.pixelSize: 14
                selectByMouse: true
                opacity: field.grow > 0.55 ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 160 } }
                Accessible.role: Accessible.EditableText
                Accessible.name: "Describe a vibe"
                Keys.onReturnPressed: input.text.trim().length ? root.submitVibe() : root.pick(root.currentIndex)
                Keys.onEnterPressed: input.text.trim().length ? root.submitVibe() : root.pick(root.currentIndex)
                Keys.onUpPressed: tileRow.forceActiveFocus()
                Keys.onTabPressed: { root.currentIndex = 0; tileRow.forceActiveFocus() }
                Keys.onBacktabPressed: { root.currentIndex = 2; tileRow.forceActiveFocus() }
                onTextChanged: if (text.length) root.note = ""

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.note.length ? root.note : "Describe a vibe…"
                    color: t.placeholder
                    elide: Text.ElideRight
                    width: input.width
                    font: input.font
                    visible: input.text.length === 0
                }
            }
            Text {                                  // enter hint
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: "↵"
                color: t.placeholder
                font.pixelSize: 14
                opacity: input.text.length > 0 ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: 140 } }
            }
        }
    }
}
