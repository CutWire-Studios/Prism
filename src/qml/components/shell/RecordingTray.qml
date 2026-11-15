import QtQuick
import Qt.labs.platform as Platform
import Prism

Item {
    id: root

    property Window window: null

    function restore() {
        if (!root.window)
            return
        root.window.show()
        root.window.showNormal()
        root.window.raise()
        root.window.requestActivate()
    }

    readonly property bool live: TakeRecorder.state === TakeRecorder.Recording
                                 || TakeRecorder.state === TakeRecorder.Paused

    Platform.SystemTrayIcon {
        visible: TakeRecorder.active
        icon.source: "qrc:/Prism_icon.png"
        tooltip: TakeRecorder.state === TakeRecorder.Paused
                 ? qsTr("Prism: recording paused, %1").arg(TakeRecorder.elapsedText)
                 : TakeRecorder.state === TakeRecorder.Recording
                   ? qsTr("Prism: recording, %1").arg(TakeRecorder.elapsedText)
                   : qsTr("Prism: preparing to record")

        onActivated: reason => {
            if (reason !== Platform.SystemTrayIcon.Context)
                root.restore()
        }

        menu: Platform.Menu {
            Platform.MenuItem {
                enabled: false
                text: qsTr("Recording %1").arg(TakeRecorder.elapsedText)
                visible: root.live
            }
            Platform.MenuItem {
                visible: root.live
                text: TakeRecorder.state === TakeRecorder.Paused ? qsTr("Resume") : qsTr("Pause")
                onTriggered: TakeRecorder.state === TakeRecorder.Paused ? TakeRecorder.resume() : TakeRecorder.pause()
            }
            Platform.MenuItem {
                visible: TakeRecorder.state === TakeRecorder.Arming || root.live
                text: TakeRecorder.state === TakeRecorder.Arming ? qsTr("Cancel") : qsTr("Stop recording")
                onTriggered: TakeRecorder.stop()
            }
            Platform.MenuItem {
                text: qsTr("Show Prism")
                onTriggered: root.restore()
            }
        }
    }
}
