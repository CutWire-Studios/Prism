pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    Component.onCompleted: TakeRecorder.refreshProbes()

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar {}

        ColumnLayout {
            id: column
            width: parent.width
            spacing: Theme.spacingMd

            Repeater {
                model: TakeRecorder.probes

                delegate: RowLayout {
                    id: probeRow

                    required property var modelData

                    Layout.fillWidth: true
                    spacing: Theme.spacingSm

                    IconGlyph {
                        Layout.alignment: Qt.AlignTop
                        glyph: probeRow.modelData.ok ? "circle-check" : "triangle-alert"
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 0

                        ThemedLabel {
                            tone: "default"
                            text: probeRow.modelData.label
                        }
                        ThemedLabel {
                            Layout.fillWidth: true
                            visible: text.length > 0
                            text: probeRow.modelData.hint
                        }
                    }
                    ThemedButton {
                        Layout.alignment: Qt.AlignTop
                        visible: probeRow.modelData.grantLabel.length > 0
                        text: probeRow.modelData.grantLabel
                        onClicked: TakeRecorder.grantPermission(probeRow.modelData.id)
                    }
                }
            }

            ThemedButton {
                text: qsTr("Check again")
                onClicked: TakeRecorder.refreshProbes()
            }
        }
    }
}
