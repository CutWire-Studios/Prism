pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Prism

// Edits the selected Compose node's params from the registry's schema.
PanelFrame {
    id: root

    readonly property var info: Compose.selectedNodeInfo
    readonly property bool hasNode: info.id !== undefined

    EmptyState {
        anchors.centerIn: parent
        visible: !root.hasNode
        compact: true
        glyph: "sliders-horizontal"
        title: Compose.isOpen ? qsTr("No node selected") : qsTr("No take open")
        hint: Compose.isOpen ? qsTr("Select a node in the graph to edit it") : qsTr("Open a take from the Takes panel")
    }

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.spacingMd
        visible: root.hasNode
        contentWidth: width
        contentHeight: column.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: AppScrollBar {}

        ColumnLayout {
            id: column
            width: parent.width
            spacing: Theme.spacingSm

            ThemedLabel {
                Layout.fillWidth: true
                tone: "default"
                size: "base"
                text: root.info.label ?? ""
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: (root.info.params ?? []).length === 0
                text: qsTr("This node has no settings")
            }

            Repeater {
                model: root.info.params ?? []

                delegate: RowLayout {
                    id: row
                    required property var modelData
                    readonly property string kind: modelData.type
                    readonly property var value: (root.info.values ?? {})[modelData.name]

                    Layout.fillWidth: true
                    spacing: Theme.spacingSm

                    ThemedLabel {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 1
                        visible: row.kind !== "action"
                        tone: "default"
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                        text: row.modelData.label
                    }

                    ThemedSwitch {
                        visible: row.kind === "bool"
                        checked: !!row.value
                        onToggled: Compose.setParam(root.info.id, row.modelData.name, checked)
                    }
                    ThemedNumberField {
                        visible: row.kind === "int" || row.kind === "real"
                        Layout.preferredWidth: 84
                        from: row.modelData.min
                        to: row.modelData.max
                        step: row.modelData.step
                        decimals: row.kind === "int" ? 0 : (row.modelData.step >= 1 ? 0 : 2)
                        value: Number(row.value ?? 0)
                        onEdited: v => Compose.setParam(root.info.id, row.modelData.name, v)
                    }
                    ThemedComboBox {
                        visible: row.kind === "enum"
                        Layout.preferredWidth: 120
                        model: row.modelData.optionLabels
                        currentIndex: Math.max(0, row.modelData.options.indexOf(row.value))
                        onActivated: index => Compose.setParam(root.info.id, row.modelData.name, row.modelData.options[index])
                    }
                    Rectangle {
                        visible: row.kind === "color"
                        Layout.preferredWidth: 20
                        Layout.preferredHeight: 20
                        radius: 4
                        color: row.kind === "color" && row.value ? row.value : "transparent"
                        border.width: 1
                        border.color: Theme.panelBorder
                    }
                    ThemedTextField {
                        visible: row.kind === "color" || row.kind === "string" || row.kind === "path"
                        Layout.preferredWidth: row.kind === "color" ? 84 : 140
                        text: String(row.value ?? "")
                        onEditingFinished: {
                            if (text !== String(row.value ?? ""))
                                Compose.setParam(root.info.id, row.modelData.name, text)
                        }
                    }
                    ThemedLabel {
                        visible: row.kind === "list"
                        text: qsTr("%n item(s)", "", (row.value ?? []).length)
                    }
                    ThemedButton {
                        visible: row.kind === "action"
                        Layout.fillWidth: true
                        text: row.modelData.label
                        onClicked: Compose.runAction(root.info.id, row.modelData.name)
                    }
                }
            }
        }
    }
}
