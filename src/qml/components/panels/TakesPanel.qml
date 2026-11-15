pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    property int renamingRow: -1

    function fmtDuration(ms) {
        const s = Math.round(ms / 1000)
        const pad = n => (n < 10 ? "0" : "") + n
        return Math.floor(s / 60) + ":" + pad(s % 60)
    }

    EmptyState {
        anchors.centerIn: parent
        visible: list.count === 0
        compact: true
        glyph: "video"
        title: qsTr("No takes yet")
        hint: qsTr("Recorded takes appear here")
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        clip: true
        spacing: Theme.spacingSm
        boundsBehavior: Flickable.StopAtBounds
        model: Takes
        ScrollBar.vertical: AppScrollBar {}

        delegate: RowLayout {
            id: row

            required property int index
            required property string name
            required property string path
            required property string created
            required property var durationMs
            required property int warnings
            required property bool recovered
            required property bool recovering

            width: ListView.view.width
            spacing: Theme.spacingSm

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                ThemedLabel {
                    Layout.fillWidth: true
                    visible: root.renamingRow !== row.index
                    tone: "default"
                    elide: Text.ElideRight
                    wrapMode: Text.NoWrap
                    text: row.name
                }
                ThemedTextField {
                    id: nameField
                    Layout.fillWidth: true
                    visible: root.renamingRow === row.index
                    text: row.name
                    onVisibleChanged: if (visible) forceActiveFocus()
                    onAccepted: {
                        Takes.rename(row.index, text)
                        root.renamingRow = -1
                    }
                    Keys.onEscapePressed: root.renamingRow = -1
                }
                ThemedLabel {
                    Layout.fillWidth: true
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    text: root.fmtDuration(row.durationMs) + "  ·  " + Qt.formatDateTime(new Date(row.created), Locale.ShortFormat)
                          + (row.recovering ? "  ·  " + qsTr("Recovering…") : row.recovered ? "  ·  " + qsTr("Recovered") : "")
                          + (row.warnings > 0 ? "  ·  " + qsTr("%n warning(s)", "", row.warnings) : "")
                }
            }
            IconButton {
                glyph: "clapperboard"
                tooltip: qsTr("Open in Compose")
                onClicked: {
                    if (Compose.openTake(row.path))
                        Workspaces.activeId = "compose"
                }
            }
            IconButton {
                glyph: "pencil"
                tooltip: qsTr("Rename")
                onClicked: root.renamingRow = row.index
            }
            IconButton {
                glyph: "folder-open"
                tooltip: qsTr("Show in file manager")
                onClicked: Takes.reveal(row.index)
            }
            IconButton {
                glyph: "trash-2"
                tooltip: qsTr("Move to trash")
                onClicked: Takes.remove(row.index)
            }
        }
    }
}
