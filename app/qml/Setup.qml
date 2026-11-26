// First-run setup, inside the same glass card as the popup: shortcuts → popup delay → AI → done.
// macOS adds a first step for the Accessibility permission (needed to type the emoji).
// Keyboard: Tab moves, Enter / Space activates, Enter on a step goes Next, Esc closes.
import QtQuick
import QtQuick.Effects

FocusScope {
    id: root
    property string themeMode: "system"
    property bool systemBlur: false
    signal closed()

    readonly property bool dark: themeMode === "dark"
        || (themeMode === "system" && Qt.styleHints.colorScheme === Qt.ColorScheme.Dark)
    readonly property bool mac: brain.platform === "macos"
    readonly property int shadowPad: 32
    implicitWidth: card.width + shadowPad * 2
    implicitHeight: card.height + shadowPad * 2

    QtObject {
        id: t
        readonly property color tint: root.dark ? Qt.rgba(0.10, 0.10, 0.12, root.systemBlur ? 0.62 : 0.96)
                                                : Qt.rgba(1, 1, 1, root.systemBlur ? 0.62 : 0.97)
        readonly property color cardStroke: root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(1, 1, 1, 0.85)
        readonly property color tile: root.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(1, 1, 1, 0.60)
        readonly property color tileHover: root.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(1, 1, 1, 0.95)
        readonly property color tileStroke: root.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(0.35, 0.25, 0.6, 0.12)
        readonly property color ring: root.dark ? Qt.rgba(0.70, 0.64, 1, 0.85) : Qt.rgba(0.36, 0.25, 0.84, 0.70)
        readonly property color accent: root.dark ? "#8F7CFF" : "#5B40D6"
        readonly property color accentInk: "#FFFFFF"
        readonly property color text: root.dark ? "#F3F2F7" : "#1D1B24"
        readonly property color sub: root.dark ? Qt.rgba(1, 1, 1, 0.62) : Qt.rgba(0.11, 0.10, 0.14, 0.62)
        readonly property color faint: root.dark ? Qt.rgba(1, 1, 1, 0.40) : Qt.rgba(0.11, 0.10, 0.14, 0.42)
        readonly property color bad: root.dark ? "#FF8A8A" : "#C23B3B"
        readonly property color good: root.dark ? "#7EE0A6" : "#1F8A4C"
        readonly property color shadow: root.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(0.30, 0.15, 0.55, 0.20)
    }

    readonly property rect glassRect: Qt.rect(
        card.x + card.width * (1 - card.scale) / 2, card.y + card.height * (1 - card.scale) / 2,
        card.width * card.scale, card.height * card.scale)
    readonly property real glassRadius: card.radius * card.scale
    readonly property real glassOpacity: card.opacity

    // ---- state ----
    readonly property var steps: (mac && brain.needsPermission() ? ["permission"] : []).concat(["shortcuts", "delay", "ai", "done"])
    property int stepIndex: 0
    readonly property string step: steps[Math.min(stepIndex, steps.length - 1)]
    property var s: ({})
    property string aiKeys: ""
    property string localKeys: ""
    property string shortcutError: ""
    property real delay: 0
    property string provider: ""          // "" = not chosen yet, "local" = Truly local
    property string status: ""            // "" | busy | ok | error
    property string statusText: ""
    property bool _closing: false

    readonly property var providers: [
        { id: "gemini",     name: "Gemini",     key: "https://aistudio.google.com/apikey" },
        { id: "anthropic",  name: "Claude",     key: "https://console.anthropic.com/settings/keys" },
        { id: "openai",     name: "OpenAI",     key: "https://platform.openai.com/api-keys" },
        { id: "openrouter", name: "OpenRouter", key: "https://openrouter.ai/settings/keys" },
        { id: "ollama",     name: "Ollama",     key: "https://ollama.com/download" },
        { id: "local",      name: "No AI",      key: "" }
    ]
    function providerInfo(id) { for (const p of providers) if (p.id === id) return p; return null }
    readonly property bool needsKey: provider !== "" && provider !== "local" && provider !== "ollama"
    readonly property bool hasKey: needsKey && s.keys && s.keys[provider] === true

    function open() {
        _closing = false
        closeAnim.stop()
        s = brain.settings()
        const keys = brain.shortcuts(), d = brain.defaultShortcuts()
        aiKeys = keys[0] || s.shortcut_ai || d[0]
        localKeys = keys[1] || s.shortcut_local || d[1]
        shortcutError = ""
        delay = (s.popup_delay_ms || 0) / 1000
        provider = s.local_only ? "local" : (s.provider || "")
        status = ""; statusText = ""
        stepIndex = 0
        card.opacity = 0; card.scale = 0.94
        openAnim.restart()
        Qt.callLater(focusStep)
    }
    function close() {
        if (_closing) return
        aiRec.stop(); localRec.stop()
        _closing = true
        closeAnim.restart()
    }
    function focusStep() {
        if (step === "shortcuts") aiRec.forceActiveFocus()
        else if (step === "delay") slider.forceActiveFocus()
        else if (step === "ai") (provider === "" ? chipRepeater.itemAt(0) : chipFor(provider)).forceActiveFocus()
        else nextBtn.forceActiveFocus()
    }
    function chipFor(id) { for (let i = 0; i < chipRepeater.count; ++i) if (providers[i].id === id) return chipRepeater.itemAt(i); return chipRepeater.itemAt(0) }

    function next() {
        if (step === "permission") {
            if (brain.needsPermission()) { brain.requestPermission(); return }
        } else if (step === "shortcuts") {
            aiRec.stop(); localRec.stop()
            if (!aiKeys) { shortcutError = "Pick a shortcut for AI emojis"; return }
            const err = brain.saveShortcuts(aiKeys, localKeys)
            if (err) { shortcutError = err; return }
            shortcutError = ""
        } else if (step === "delay") {
            brain.save({ popup_delay_ms: Math.round(delay * 1000) })
        } else if (step === "ai") {
            if (needsKey && keyInput.text.trim().length) { saveKey(); return }   // test first, then Next again
            brain.finishSetup()
        } else if (step === "done") {
            close(); return
        }
        stepIndex = Math.min(stepIndex + 1, steps.length - 1)
        Qt.callLater(focusStep)
    }
    function back() {
        if (stepIndex === 0 || step === "done") return
        aiRec.stop(); localRec.stop()
        stepIndex--
        Qt.callLater(focusStep)
    }
    function choose(id) {
        provider = id
        keyInput.text = ""
        status = ""; statusText = ""
        if (id === "local") { brain.save({ local_only: true }); return }
        brain.save({ provider: id, local_only: false })   // also starts a connection check
        s = brain.settings()
        if (id === "ollama" || hasKey) { status = "busy"; statusText = "Checking connection…" }
    }
    function saveKey() {
        status = "busy"; statusText = "Checking your key…"
        brain.save({ key: keyInput.text.trim() })
        keyInput.text = ""
        s = brain.settings()
    }

    Connections {
        target: brain
        function onTested(r) {
            if (root.status !== "busy") return          // a check we didn't ask to show
            if (r.error) { root.status = "error"; root.statusText = r.error }
            else { root.status = "ok"; root.statusText = "Connected · " + r.model + "   " + (r.emojis || []).join(" ") }
            root.s = brain.settings()
        }
    }
    Timer {   // macOS: move on by itself once the permission is granted
        running: root.step === "permission" && !root._closing
        interval: 800; repeat: true
        onTriggered: if (!brain.needsPermission()) { root.stepIndex++; Qt.callLater(root.focusStep) }
    }

    ParallelAnimation {
        id: openAnim
        NumberAnimation { target: card; property: "opacity"; to: 1; duration: 170; easing.type: Easing.OutCubic }
        NumberAnimation { target: card; property: "scale"; to: 1; duration: 300; easing.type: Easing.OutBack; easing.overshoot: 0.7 }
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
    Keys.onReturnPressed: next()
    Keys.onEnterPressed: next()

    // ---- visuals ----
    RectangularShadow {
        anchors.fill: card
        radius: card.radius
        blur: 48; spread: -6; offset.y: 16
        color: t.shadow
        opacity: card.opacity
        scale: card.scale
    }

    Rectangle {
        id: card
        x: root.shadowPad; y: root.shadowPad
        width: 420
        height: content.implicitHeight + 48
        radius: 26
        color: t.tint
        border.width: 1
        border.color: t.cardStroke
        opacity: 0
        layer.enabled: openAnim.running || closeAnim.running
        layer.smooth: true
        Behavior on height { NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }

        Column {
            id: content
            x: 24; y: 24
            width: card.width - 48
            spacing: 16

            // step dots
            Row {
                spacing: 6
                visible: root.step !== "done"
                Repeater {
                    model: root.steps.length - 1
                    Rectangle {
                        width: index === root.stepIndex ? 18 : 6; height: 6; radius: 3
                        color: index <= root.stepIndex ? t.accent : t.tileStroke
                        Behavior on width { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                    }
                }
            }

            Column {
                width: parent.width
                spacing: 6
                Text {
                    width: parent.width
                    color: t.text
                    font.pixelSize: 19; font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    text: ({ permission: "Let Emoji Popup type for you",
                             shortcuts: "Pick your shortcuts",
                             delay: "Popup delay",
                             ai: "Connect an AI",
                             done: "You're all set ✨" })[root.step]
                    Accessible.role: Accessible.Heading
                }
                Text {
                    width: parent.width
                    color: t.sub
                    font.pixelSize: 14
                    lineHeight: 1.2
                    wrapMode: Text.Wrap
                    text: ({ permission: "macOS asks once. Emoji Popup copies the text you're typing and adds the emoji you pick, "
                                         + "so it needs Accessibility access. Turn on Emoji Popup in the list, then come back.",
                             shortcuts: "Press one in any text box to get three emojis for what you wrote. Click a key to change it.",
                             delay: "How long to wait after the shortcut before reading your text.",
                             ai: "Emojis are picked by the AI you choose, using its newest low-cost model. "
                                 + "Your key stays in this computer's keychain.",
                             done: "Press " + brain.shortcutText(root.aiKeys) + " in any text box. "
                                   + "Open Emoji Popup again any time to change these settings." })[root.step]
                }
            }

            // ---- shortcuts ----
            Column {
                visible: root.step === "shortcuts"
                width: parent.width
                spacing: 10
                Item {
                    width: parent.width; height: 52
                    RowLabel { label: "AI emojis"; hint: "Uses the AI you connect next" }
                    KeyRecorder {
                        id: aiRec
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        sequence: root.aiKeys
                        onRecorded: (sq) => { root.aiKeys = sq; root.shortcutError = "" }
                        onFailed: (w) => root.shortcutError = w
                        KeyNavigation.tab: localRec
                    }
                }
                Item {
                    width: parent.width; height: 52
                    RowLabel { label: "On this computer only"; hint: "Never sends your text anywhere" }
                    KeyRecorder {
                        id: localRec
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        sequence: root.localKeys
                        onRecorded: (sq) => { root.localKeys = sq; root.shortcutError = "" }
                        onFailed: (w) => root.shortcutError = w
                        KeyNavigation.tab: nextBtn
                    }
                }
                Text {
                    width: parent.width
                    visible: text.length > 0
                    text: root.shortcutError
                    color: t.bad; font.pixelSize: 13; wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
            }

            // ---- delay ----
            Column {
                visible: root.step === "delay"
                width: parent.width
                spacing: 12
                Row {
                    width: parent.width
                    spacing: 14
                    Item {
                        id: slider
                        width: parent.width - valueText.width - 14
                        height: 28
                        activeFocusOnTab: true
                        readonly property real frac: root.delay / 5
                        Accessible.role: Accessible.Slider
                        Accessible.name: "Popup delay"
                        Accessible.description: root.delay.toFixed(1) + " seconds"
                        Keys.onLeftPressed: root.delay = Math.max(0, Math.round((root.delay - 0.1) * 10) / 10)
                        Keys.onRightPressed: root.delay = Math.min(5, Math.round((root.delay + 0.1) * 10) / 10)
                        Keys.onUpPressed: root.delay = Math.min(5, Math.round((root.delay + 0.5) * 10) / 10)
                        Keys.onDownPressed: root.delay = Math.max(0, Math.round((root.delay - 0.5) * 10) / 10)
                        KeyNavigation.tab: nextBtn
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width; height: 6; radius: 3
                            color: t.tile; border.width: 1; border.color: t.tileStroke
                            Rectangle { width: parent.width * slider.frac; height: parent.height; radius: 3; color: t.accent }
                        }
                        Rectangle {
                            x: (slider.width - width) * slider.frac
                            anchors.verticalCenter: parent.verticalCenter
                            width: 22; height: 22; radius: 11
                            color: "#FFFFFF"
                            border.width: slider.activeFocus ? 3 : 1
                            border.color: slider.activeFocus ? t.ring : t.tileStroke
                        }
                        MouseArea {
                            anchors.fill: parent
                            function setFrom(mx) { root.delay = Math.round(Math.max(0, Math.min(1, mx / width)) * 50) / 10 }
                            onPressed: (m) => { slider.forceActiveFocus(); setFrom(m.x) }
                            onPositionChanged: (m) => { if (pressed) setFrom(m.x) }
                        }
                    }
                    Text {
                        id: valueText
                        anchors.verticalCenter: parent.verticalCenter
                        text: root.delay.toFixed(1) + " s"
                        color: t.text; font.pixelSize: 15; font.weight: Font.Medium
                        width: 46; horizontalAlignment: Text.AlignRight
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    color: t.sub; font.pixelSize: 13; lineHeight: 1.2
                    text: "If your shortcut uses several keys, over 1 second is suggested, so the keys you're still holding "
                          + "don't get mixed into the text sent to the AI. A single key like F7 works at 0 s."
                }
            }

            // ---- AI ----
            Column {
                visible: root.step === "ai"
                width: parent.width
                spacing: 12
                Grid {
                    columns: 3
                    spacing: 8
                    Repeater {
                        id: chipRepeater
                        model: root.providers
                        delegate: Pill {
                            required property var modelData
                            required property int index
                            width: (content.width - 16) / 3
                            text: modelData.name
                            selected: root.provider === modelData.id
                            onClicked: root.choose(modelData.id)
                            KeyNavigation.tab: index < 5 ? chipRepeater.itemAt(index + 1)
                                                         : (root.needsKey ? keyInput : nextBtn)
                        }
                    }
                }

                // key field
                Column {
                    visible: root.needsKey
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: parent.width; height: 40; radius: 20
                        color: t.tile
                        border.width: 1
                        border.color: keyInput.activeFocus ? t.ring : t.tileStroke
                        TextInput {
                            id: keyInput
                            anchors.fill: parent
                            anchors.leftMargin: 16; anchors.rightMargin: 16
                            verticalAlignment: TextInput.AlignVCenter
                            echoMode: TextInput.Password
                            color: t.text; font.pixelSize: 14
                            selectionColor: t.ring
                            clip: true
                            Accessible.role: Accessible.EditableText
                            Accessible.name: "API key"
                            KeyNavigation.tab: getKey
                            Keys.onReturnPressed: text.trim().length ? root.saveKey() : root.next()
                            Keys.onEnterPressed: text.trim().length ? root.saveKey() : root.next()
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                visible: keyInput.text.length === 0
                                color: t.faint; font: keyInput.font
                                text: root.hasKey ? "Key saved ✓  (paste a new one to replace it)" : "Paste your API key"
                            }
                        }
                    }
                    Text {
                        id: getKey
                        text: "Get a " + (root.providerInfo(root.provider) || {}).name + " key ↗"
                        color: t.accent; font.pixelSize: 13; font.underline: activeFocus || keyLink.containsMouse
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Link
                        Accessible.name: text
                        KeyNavigation.tab: nextBtn
                        Keys.onReturnPressed: brain.openUrl(root.providerInfo(root.provider).key)
                        Keys.onSpacePressed: brain.openUrl(root.providerInfo(root.provider).key)
                        MouseArea { id: keyLink; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: brain.openUrl(root.providerInfo(root.provider).key) }
                    }
                }
                Text {
                    width: parent.width
                    visible: root.provider === "local" || root.provider === "ollama" || root.provider === ""
                    wrapMode: Text.Wrap
                    color: t.sub; font.pixelSize: 13; lineHeight: 1.2
                    text: root.provider === "local"
                        ? "Emojis come from a built-in list of about 6,000 words and slang. Nothing leaves this computer."
                        : root.provider === "ollama"
                          ? "Uses Ollama running on this computer at " + (root.s.ollama_url || "http://localhost:11434") + "."
                          : "Pick one. You can change it later."
                }
                // connection status
                Row {
                    visible: root.statusText.length > 0
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        width: 8; height: 8; radius: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: root.status === "ok" ? t.good : root.status === "error" ? t.bad : t.accent
                        SequentialAnimation on opacity {
                            running: root.status === "busy"; loops: Animation.Infinite
                            NumberAnimation { to: 0.3; duration: 450 } NumberAnimation { to: 1; duration: 450 }
                        }
                    }
                    Text {
                        width: parent.width - 16
                        wrapMode: Text.Wrap
                        text: root.statusText
                        color: root.status === "error" ? t.bad : t.text
                        font.pixelSize: 13
                        Accessible.role: Accessible.StaticText
                    }
                }
            }

            // ---- buttons ----
            Item {
                width: parent.width
                height: 40
                Pill {
                    anchors.left: parent.left
                    visible: root.stepIndex > 0 && root.step !== "done"
                    width: 84
                    text: "Back"
                    flat: true
                    onClicked: root.back()
                }
                Pill {
                    id: nextBtn
                    anchors.right: parent.right
                    width: 132
                    primary: true
                    enabled: !(root.step === "ai" && root.status === "busy")
                    text: root.step === "permission" ? (brain.needsPermission() ? "Open Settings" : "Next")
                        : root.step === "done" ? "Done"
                        : root.step === "ai" ? (root.needsKey && keyInput.text.trim().length ? "Check key"
                                                : root.provider === "" ? "Skip for now" : "Finish")
                        : "Next"
                    onClicked: root.next()
                }
            }
        }
    }

    // ---- small components ----
    component Pill: Rectangle {
        id: pill
        property string text
        property bool primary: false
        property bool selected: false
        property bool flat: false
        signal clicked()
        height: 40; radius: 20
        activeFocusOnTab: true
        opacity: enabled ? 1 : 0.5
        color: primary ? t.accent : selected ? Qt.alpha(t.accent, root.dark ? 0.28 : 0.14)
             : flat ? "transparent" : (ma.containsMouse ? t.tileHover : t.tile)
        border.width: activeFocus ? 2 : (flat || primary ? 0 : 1)
        border.color: activeFocus ? (primary ? t.text : t.ring) : selected ? t.accent : t.tileStroke
        Behavior on color { ColorAnimation { duration: 120 } }
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.checkable: !primary && !flat
        Accessible.checked: selected
        Keys.onSpacePressed: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Keys.onEnterPressed: if (enabled) clicked()
        Text {
            anchors.centerIn: parent
            text: pill.text
            color: pill.primary ? t.accentInk : t.text
            font.pixelSize: 14; font.weight: pill.primary || pill.selected ? Font.DemiBold : Font.Normal
        }
        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: if (pill.enabled) { pill.forceActiveFocus(); pill.clicked() } }
    }

    component RowLabel: Column {
        property string label
        property string hint
        anchors.verticalCenter: parent.verticalCenter
        spacing: 2
        Text { text: parent.label; color: t.text; font.pixelSize: 14; font.weight: Font.Medium }
        Text { text: parent.hint; color: t.faint; font.pixelSize: 12 }
    }

    component KeyRecorder: Rectangle {
        id: rec
        property string sequence
        property bool recording: false
        signal recorded(string seq)
        signal failed(string why)
        function stop() { if (recording) { recording = false; brain.pauseShortcuts(false) } }
        function begin() { recording = true; brain.pauseShortcuts(true); forceActiveFocus() }
        width: Math.max(110, keyText.implicitWidth + 32)
        height: 40; radius: 12
        activeFocusOnTab: true
        color: recording ? Qt.alpha(t.accent, root.dark ? 0.25 : 0.12) : (rma.containsMouse ? t.tileHover : t.tile)
        border.width: activeFocus ? 2 : 1
        border.color: recording || activeFocus ? t.ring : t.tileStroke
        Behavior on width { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }
        Accessible.role: Accessible.Button
        Accessible.name: recording ? "Press the new shortcut" : "Shortcut " + brain.shortcutText(sequence) + ". Press Enter to change"
        onActiveFocusChanged: if (!activeFocus) stop()
        Keys.onPressed: (e) => {
            if (!recording) {
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) { begin(); e.accepted = true }
                return
            }
            if ((e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))) {
                stop(); return            // never trap keyboard focus; Tab moves on as usual
            }
            e.accepted = true
            if (e.key === Qt.Key_Escape && !e.modifiers) { stop(); return }
            const r = brain.recordKey(e.key, e.modifiers)
            if (r.error) { failed(r.error); return }
            if (r.seq) { stop(); recorded(r.seq) }
        }
        Text {
            id: keyText
            anchors.centerIn: parent
            text: rec.recording ? "Press keys…" : brain.shortcutText(rec.sequence)
            color: rec.recording ? t.accent : t.text
            font.pixelSize: 14; font.weight: Font.DemiBold
            font.family: rec.recording ? Qt.application.font.family : "monospace"
            SequentialAnimation on opacity {
                running: rec.recording; loops: Animation.Infinite
                NumberAnimation { to: 0.45; duration: 500 } NumberAnimation { to: 1; duration: 500 }
                onRunningChanged: if (!running) keyText.opacity = 1
            }
        }
        MouseArea { id: rma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: rec.recording ? rec.stop() : rec.begin() }
    }
}
