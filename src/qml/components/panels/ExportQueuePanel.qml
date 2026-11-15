pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    function fmtEta(ms) {
        if (ms < 0)
            return ""
        const s = Math.ceil(ms / 1000)
        return qsTr("%1 left").arg(Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0"))
    }

    function stateText(state) {
        switch (state) {
        case "queued": return qsTr("Queued")
        case "running": return qsTr("Exporting")
        case "done": return qsTr("Done")
        case "cancelled": return qsTr("Cancelled")
        }
        return qsTr("Failed")
    }

    FileDialog {
        id: saveDialog
        title: qsTr("Export to")
        fileMode: FileDialog.SaveFile
        onAccepted: {
            if (!ExportQueue.enqueue(AppController.localPath(selectedFile)))
                Toasts.error(ExportQueue.lastError)
        }
    }

    Connections {
        target: ExportQueue
        function onErrorChanged() {
            if (ExportQueue.lastError.length > 0)
                Toasts.error(ExportQueue.lastError)
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        spacing: Theme.spacingSm

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            ThemedButton {
                text: qsTr("Export…")
                enabled: Compose.isOpen
                onClicked: {
                    saveDialog.currentFile = "file://" + ExportQueue.defaultPath()
                    saveDialog.open()
                }
            }
            Item { Layout.fillWidth: true }
            ThemedButton {
                text: qsTr("Clear finished")
                enabled: list.count > 0
                onClicked: ExportQueue.clearFinished()
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            EmptyState {
                anchors.centerIn: parent
                visible: list.count === 0
                compact: true
                glyph: "download"
                title: qsTr("No exports")
                hint: Compose.isOpen ? qsTr("Export the open take as MP4 or GIF") : qsTr("Open a take from the Takes panel")
            }

            ListView {
                id: list
                anchors.fill: parent
                clip: true
                spacing: Theme.spacingSm
                boundsBehavior: Flickable.StopAtBounds
                model: ExportQueue
                ScrollBar.vertical: AppScrollBar {}

                delegate: RowLayout {
                    id: row

                    required property int jobId
                    required property string name
                    required property string path
                    required property string state
                    required property real progress
                    required property var etaMs
                    required property string error

                    readonly property bool active: state === "queued" || state === "running"

                    width: ListView.view.width
                    spacing: Theme.spacingSm

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: Theme.spacingXs

                        ThemedLabel {
                            Layout.fillWidth: true
                            tone: "default"
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            text: row.name
                        }
                        ThemedProgressBar {
                            Layout.fillWidth: true
                            visible: row.state === "running"
                            value: row.progress
                        }
                        ThemedLabel {
                            Layout.fillWidth: true
                            elide: Text.ElideRight
                            wrapMode: Text.NoWrap
                            text: row.state === "failed" && row.error.length > 0
                                  ? root.stateText(row.state) + "  ·  " + row.error
                                  : row.state === "running"
                                    ? Math.round(row.progress * 100) + "%  ·  " + root.fmtEta(Number(row.etaMs))
                                    : root.stateText(row.state)
                        }
                    }
                    IconButton {
                        glyph: "x"
                        visible: row.active
                        tooltip: qsTr("Cancel")
                        onClicked: ExportQueue.cancel(row.jobId)
                    }
                    IconButton {
                        glyph: "folder-open"
                        visible: row.state === "done"
                        tooltip: qsTr("Show in file manager")
                        onClicked: ExportQueue.reveal(row.jobId)
                    }
                    IconButton {
                        glyph: "trash-2"
                        visible: !row.active
                        tooltip: qsTr("Remove from list")
                        onClicked: ExportQueue.remove(row.jobId)
                    }
                }
            }
        }
    }
}
