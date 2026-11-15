import QtQuick
import Prism

PanelFrame {
    id: root

    RecordPreviewItem {
        anchors.fill: parent
        anchors.margins: Theme.spacingSm
    }

    EmptyState {
        anchors.centerIn: parent
        visible: TakeRecorder.state === TakeRecorder.Idle
        compact: true
        glyph: "monitor"
        title: qsTr("Nothing is being captured")
        hint: qsTr("The raw screen appears here while a take is armed or recording")
    }
}
