// One emoji suggestion. The tile is static; only the glyph animates (fade in up).
import QtQuick

Item {
    id: tile
    property string emoji: ""
    property bool loading: true
    property bool current: false
    property var theme
    property real enter: 0          // 0 = hidden below, 1 = settled
    property real pulse: 1          // pick feedback
    signal activated()
    signal hovered()

    width: 96; height: 88
    Accessible.role: Accessible.Button
    Accessible.name: tile.loading ? "Loading suggestion" : "Insert " + tile.emoji

    function reveal(delay) {
        hideAnim.stop()
        enter = 0
        revealPause.duration = delay
        revealAnim.restart()
    }
    function hideGlyph() { revealAnim.stop(); hideAnim.restart() }
    function pop() { popAnim.restart() }

    SequentialAnimation {
        id: revealAnim
        PauseAnimation { id: revealPause; duration: 0 }
        NumberAnimation { target: tile; property: "enter"; to: 1; duration: 360; easing.type: Easing.OutCubic }
    }
    NumberAnimation { id: hideAnim; target: tile; property: "enter"; to: 0; duration: 110; easing.type: Easing.InCubic }
    SequentialAnimation {
        id: popAnim
        NumberAnimation { target: tile; property: "pulse"; to: 1.12; duration: 110; easing.type: Easing.OutCubic }
        NumberAnimation { target: tile; property: "pulse"; to: 1.0; duration: 160; easing.type: Easing.OutBack }
    }

    Rectangle {
        id: bg
        anchors.fill: parent
        radius: 18
        color: (tile.current || ma.containsMouse) ? theme.tileHover : theme.tile
        border.width: 1
        border.color: tile.current ? theme.ring : theme.tileStroke
        scale: (ma.pressed ? 0.95 : (ma.containsMouse ? 1.03 : 1.0)) * tile.pulse
        Behavior on color { ColorAnimation { duration: 140 } }
        Behavior on border.color { ColorAnimation { duration: 140 } }
        Behavior on scale { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
    }

    // Loading placeholder: soft breathing dot
    Rectangle {
        anchors.centerIn: parent
        width: 38; height: 38; radius: 19
        color: theme.skeleton
        opacity: tile.loading ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 160 } }
        SequentialAnimation on scale {
            running: tile.loading; loops: Animation.Infinite
            NumberAnimation { from: 0.85; to: 1.0; duration: 650; easing.type: Easing.InOutSine }
            NumberAnimation { from: 1.0; to: 0.85; duration: 650; easing.type: Easing.InOutSine }
        }
    }

    Text {
        anchors.centerIn: parent
        text: tile.emoji
        font.family: typeof emojiFamily !== "undefined" ? emojiFamily : "Noto Color Emoji"
        font.pixelSize: 46
        renderType: Text.QtRendering
        opacity: tile.enter
        scale: (0.92 + 0.08 * tile.enter) * bg.scale
        transform: Translate { y: (1 - tile.enter) * 16 }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        enabled: !tile.loading
        onEntered: tile.hovered()
        onClicked: tile.activated()
    }
}
