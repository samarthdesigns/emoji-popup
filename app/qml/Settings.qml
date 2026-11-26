// Settings window, opened from the app launcher: AI connection, look, shortcuts, login.
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: w
    title: "Emoji Popup"
    width: 480
    minimumWidth: 420
    height: col.implicitHeight + 48
    minimumHeight: height
    visible: false

    property var s: brain.settings()
    property string status: ""         // "ok" | "error" | "busy" | ""
    property string statusText: ""

    readonly property var providers: [
        { id: "anthropic",  name: "Anthropic (Claude)",       keyUrl: "https://console.anthropic.com/settings/keys" },
        { id: "openai",     name: "OpenAI",                   keyUrl: "https://platform.openai.com/api-keys" },
        { id: "gemini",     name: "Google Gemini",            keyUrl: "https://aistudio.google.com/apikey" },
        { id: "openrouter", name: "OpenRouter",               keyUrl: "https://openrouter.ai/settings/keys" },
        { id: "ollama",     name: "Ollama (on this computer)", keyUrl: "https://ollama.com/download" }
    ]
    readonly property var current: providers[Math.max(0, providerBox.currentIndex - 1)]
    readonly property bool chosen: providerBox.currentIndex > 0
    readonly property bool isOllama: chosen && current.id === "ollama"
    readonly property bool hasKey: chosen && s.keys && s.keys[current.id] === true

    function providerIndex(id) {
        for (let i = 0; i < providers.length; ++i) if (providers[i].id === id) return i + 1
        return 0
    }

    Connections {
        target: brain
        function onTested(r) {
            if (r.error) { w.status = "error"; w.statusText = r.error }
            else { w.status = "ok"; w.statusText = "Connected · " + r.model + "   " + (r.emojis || []).join(" ") }
        }
        function onSettingsChanged() { w.s = brain.settings() }
    }

    onVisibleChanged: if (visible) {
        s = brain.settings()
        providerBox.currentIndex = providerIndex(s.provider)
        if (chosen && (hasKey || isOllama)) { status = "busy"; statusText = "Checking connection…"; brain.test() }
        else { status = ""; statusText = "" }
    }

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 24 }
        spacing: 18

        // ---- AI ----
        Label { text: "AI connection"; font.bold: true; font.pointSize: Qt.application.font.pointSize * 1.15 }

        GridLayout {
            columns: 2
            columnSpacing: 12; rowSpacing: 10
            Layout.fillWidth: true

            Label { text: "Service" }
            ComboBox {
                id: providerBox
                Layout.fillWidth: true
                model: ["Choose…"].concat(w.providers.map(p => p.name))
                onActivated: {
                    keyField.text = ""
                    w.status = ""; w.statusText = ""
                    if (currentIndex > 0) brain.save({ provider: w.current.id })
                }
                Accessible.name: "AI service"
            }

            Label { text: w.isOllama ? "Address" : "API key"; visible: w.chosen }
            RowLayout {
                visible: w.chosen
                Layout.fillWidth: true
                TextField {
                    id: keyField
                    Layout.fillWidth: true
                    visible: !w.isOllama
                    echoMode: TextInput.Password
                    placeholderText: w.hasKey ? "Saved securely on this computer ✓" : "Paste your key"
                    onAccepted: saveBtn.clicked()
                    Accessible.name: "API key"
                }
                TextField {
                    id: urlField
                    Layout.fillWidth: true
                    visible: w.isOllama
                    text: w.s.ollama_url || "http://localhost:11434"
                    onAccepted: saveBtn.clicked()
                    Accessible.name: "Ollama address"
                }
            }

            Item { width: 1; visible: w.chosen }
            RowLayout {
                visible: w.chosen
                spacing: 8
                Button {
                    id: saveBtn
                    text: w.isOllama ? "Connect" : (keyField.text.length ? "Save & test" : "Test")
                    highlighted: true
                    enabled: w.isOllama || keyField.text.length > 0 || w.hasKey
                    onClicked: {
                        w.status = "busy"; w.statusText = "Checking connection…"
                        if (w.isOllama) brain.save({ ollama_url: urlField.text })
                        else if (keyField.text.length) { brain.save({ key: keyField.text }); keyField.text = "" }
                        else brain.test()
                    }
                }
                Button {
                    text: w.isOllama ? "Get Ollama" : "Get a key"
                    flat: true
                    icon.name: "internet-services"
                    onClicked: brain.openUrl(w.current.keyUrl)
                }
                Button {
                    text: "Forget key"
                    flat: true
                    visible: w.hasKey && !w.isOllama
                    onClicked: { brain.save({ forget_key: true }); w.status = ""; w.statusText = "" }
                }
            }
        }

        // status line
        RowLayout {
            visible: w.statusText.length > 0
            Layout.fillWidth: true
            spacing: 8
            BusyIndicator { running: w.status === "busy"; visible: running; implicitWidth: 20; implicitHeight: 20 }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: (w.status === "ok" ? "✓  " : w.status === "error" ? "⚠  " : "") + w.statusText
                color: w.status === "error" ? "#d64545" : w.status === "ok" ? "#2e9e5b" : palette.windowText
            }
        }

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            opacity: 0.65
            font.pointSize: Qt.application.font.pointSize * 0.92
            text: w.s.local_only
                ? "Nothing leaves this computer. Emojis come from a built-in list of about 6,000 words and slang, "
                  + "matched to the last words you typed."
                : "Uses the newest small, low-cost model from the service you pick. When you open the popup, "
                  + "the last 500 characters of the text box are sent to it. Password fields are never read. "
                  + "If you're offline or no AI is set up, the built-in word list is used instead."
        }

        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { text: "Truly local" }
                Label {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    opacity: 0.65
                    font.pointSize: Qt.application.font.pointSize * 0.92
                    text: "Never send text to an AI. Match emojis on this computer only."
                }
            }
            Switch {
                id: localSwitch
                checked: w.s.local_only === true
                onToggled: { brain.save({ local_only: checked }); w.status = ""; w.statusText = "" }
                Accessible.name: "Truly local"
            }
        }

        MenuSeparator { Layout.fillWidth: true }

        // ---- look + shortcut ----
        GridLayout {
            columns: 2
            columnSpacing: 12; rowSpacing: 10
            Layout.fillWidth: true

            Label { text: "Appearance" }
            ComboBox {
                Layout.fillWidth: true
                model: ["Match system", "Light", "Dark"]
                readonly property var ids: ["system", "light", "dark"]
                currentIndex: Math.max(0, ids.indexOf(w.s.theme))
                onActivated: brain.save({ theme: ids[currentIndex] })
                Accessible.name: "Appearance"
            }

            Label { text: "Shortcuts" }
            RowLayout {
                Label {
                    readonly property var k: { w.s; return brain.shortcuts() }
                    text: brain.shortcutText(k[0]) + "  AI\n" + brain.shortcutText(k[1]) + "  on this computer"
                    font.family: "monospace"
                }
                Item { Layout.fillWidth: true }
                Button { text: "Change…"; flat: true; onClicked: brain.runSetup() }
            }

            Label { text: "Popup delay" }
            RowLayout {
                Layout.fillWidth: true
                Slider {
                    id: delaySlider
                    Layout.fillWidth: true
                    from: 0; to: 5; stepSize: 0.1; snapMode: Slider.SnapAlways
                    value: (w.s.popup_delay_ms || 0) / 1000
                    onMoved: brain.save({ popup_delay_ms: Math.round(value * 1000) })
                    Accessible.name: "Popup delay"
                    Accessible.description: delayLabel.text + " seconds"
                }
                Label {
                    id: delayLabel
                    text: delaySlider.value.toFixed(1) + " s"
                    font.family: "monospace"
                    Layout.minimumWidth: implicitWidth
                }
            }

            Item { width: 1; height: 1 }
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                opacity: 0.65
                font.pointSize: Qt.application.font.pointSize * 0.92
                text: "How long to wait after the shortcut before reading your text. If your shortcut uses several keys, "
                      + "over 1 second is suggested, so the keys you're still holding don't get mixed into the text sent to the AI."
            }
        }

        MenuSeparator { Layout.fillWidth: true }

        RowLayout {
            Layout.fillWidth: true
            Label { text: "Start when I log in"; Layout.fillWidth: true }
            Switch {
                checked: w.s.autostart !== false
                onToggled: brain.save({ autostart: checked })
                Accessible.name: "Start when I log in"
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Label {
                Layout.fillWidth: true
                opacity: 0.65
                font.pointSize: Qt.application.font.pointSize * 0.92
                text: "Emoji Popup keeps running in the background so the shortcut works."
                wrapMode: Text.Wrap
            }
            Button { text: "Quit Emoji Popup"; flat: true; onClicked: brain.quit() }
        }
    }
}
