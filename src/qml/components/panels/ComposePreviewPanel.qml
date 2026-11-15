pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    function fmt(ns) {
        const ms = Math.max(0, Math.round(ns / 1e6))
        const s = Math.floor(ms / 1000)
        const pad = (n, w) => String(n).padStart(w, "0")
        return Math.floor(s / 60) + ":" + pad(s % 60, 2) + "." + pad(Math.floor((ms % 1000) / 10), 2)
    }

    EmptyState {
        anchors.centerIn: parent
        visible: !Compose.isOpen
        compact: true
        glyph: "film"
        title: qsTr("No take open")
        hint: qsTr("Open a take from the Takes panel")
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingSm
        spacing: Theme.spacingSm
        visible: Compose.isOpen

        ComposePreviewItem {
            Layout.fillWidth: true
            Layout.fillHeight: true
            controller: Compose
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            IconButton {
                glyph: Compose.playing ? "pause" : "play"
                tooltip: Compose.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
                onClicked: Compose.togglePlay()
            }
            ThemedLabel {
                tone: "default"
                font.family: Theme.monoFontFamily
                text: root.fmt(Compose.currentTimeNs)
            }

            Item {
                id: scrub
                Layout.fillWidth: true
                Layout.preferredHeight: 20

                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width
                    height: 4
                    radius: 2
                    color: Theme.sliderTrack
                    Rectangle {
                        width: Compose.durationNs > 0 ? parent.width * Compose.currentTimeNs / Compose.durationNs : 0
                        height: parent.height
                        radius: 2
                        color: Theme.primary
                    }
                }
                Rectangle {
                    x: (Compose.durationNs > 0 ? scrub.width * Compose.currentTimeNs / Compose.durationNs : 0) - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10
                    height: 10
                    radius: 5
                    color: Theme.primary
                }
                MouseArea {
                    anchors.fill: parent
                    function seekTo(x) {
                        Compose.seek(Math.max(0, Math.min(1, x / width)) * Compose.durationNs)
                    }
                    onPressed: mouse => seekTo(mouse.x)
                    onPositionChanged: mouse => { if (pressed) seekTo(mouse.x) }
                }
            }

            ThemedLabel {
                font.family: Theme.monoFontFamily
                text: root.fmt(Compose.durationNs)
            }
        }
    }

    Shortcut {
        enabled: root.visible && Compose.isOpen
        sequence: "Space"
        onActivated: Compose.togglePlay()
    }
}
