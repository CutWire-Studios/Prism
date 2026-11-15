pragma ComponentBehavior: Bound
import QtQuick
import Prism

PanelFrame {
    id: root

    function labelOf(id) {
        const source = TakeRecorder.sources.find(s => s.id === id)
        return source ? source.label : ""
    }

    function topZ() {
        return TakeRecorder.layout.reduce((top, e) => Math.max(top, e.z), 0)
    }

    Item {
        id: area
        anchors.fill: parent
        anchors.margins: Theme.spacingSm

        Item {
            id: stage
            readonly property real aspect: screenPreview.frameAspect
            width: Math.min(area.width, area.height * aspect)
            height: width / aspect
            anchors.centerIn: parent

            Rectangle {
                anchors.fill: parent
                color: Theme.panelBorder
                opacity: 0.35
            }

            RecordPreviewItem {
                id: screenPreview
                anchors.fill: parent
            }

            Repeater {
                model: TakeRecorder.layout
                delegate: Item {
                    id: pip
                    required property var modelData
                    readonly property string sid: modelData.streamId
                    property real gx: modelData.x
                    property real gy: modelData.y
                    property real gw: modelData.w
                    property real gh: modelData.h
                    property bool dragging: false

                    x: gx * stage.width
                    y: gy * stage.height
                    width: gw * stage.width
                    height: gh * stage.height
                    z: dragging ? 1000 : modelData.z

                    function commit() {
                        dragging = false
                        TakeRecorder.setLayoutEntry(sid, { x: gx, y: gy, w: gw, h: gh, z: root.topZ() + 1 })
                    }

                    Rectangle {
                        anchors.fill: parent
                        color: Theme.panelBorder
                        radius: pip.modelData.shape === "circle" ? Math.min(width, height) / 2
                                : pip.modelData.shape === "rounded" ? Math.min(width, height) * 0.12 : 0
                        border.width: 1
                        border.color: Theme.panelAccent

                        ThemedLabel {
                            anchors.centerIn: parent
                            width: parent.width - 2 * Theme.spacingSm
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: root.labelOf(pip.sid)
                        }
                    }

                    RecordPreviewItem {
                        anchors.fill: parent
                        streamId: pip.sid
                        shape: pip.modelData.shape
                    }

                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.SizeAllCursor
                        property point origin
                        onPressed: mouse => {
                            origin = Qt.point(mouse.x, mouse.y)
                            pip.dragging = true
                        }
                        onPositionChanged: mouse => {
                            if (!pressed)
                                return
                            const dx = (mouse.x - origin.x) / stage.width
                            const dy = (mouse.y - origin.y) / stage.height
                            pip.gx = Math.max(0, Math.min(1 - pip.gw, pip.gx + dx))
                            pip.gy = Math.max(0, Math.min(1 - pip.gh, pip.gy + dy))
                        }
                        onReleased: pip.commit()
                    }

                    Rectangle {
                        width: 14
                        height: 14
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        color: Theme.panelAccent

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.SizeFDiagCursor
                            property point origin
                            onPressed: mouse => {
                                origin = Qt.point(mouse.x, mouse.y)
                                pip.dragging = true
                            }
                            onPositionChanged: mouse => {
                                if (!pressed)
                                    return
                                const dx = (mouse.x - origin.x) / stage.width
                                const dy = (mouse.y - origin.y) / stage.height
                                pip.gw = Math.max(0.05, Math.min(1 - pip.gx, pip.gw + dx))
                                pip.gh = Math.max(0.05, Math.min(1 - pip.gy, pip.gh + dy))
                            }
                            onReleased: pip.commit()
                        }
                    }
                }
            }
        }
    }

    EmptyState {
        anchors.centerIn: parent
        visible: TakeRecorder.state === TakeRecorder.Idle && TakeRecorder.layout.length === 0
        compact: true
        glyph: "monitor"
        title: qsTr("Nothing is being captured")
        hint: qsTr("The raw screen appears here while a take is armed or recording")
    }
}
