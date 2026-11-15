pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    readonly property bool idle: TakeRecorder.state === TakeRecorder.Idle
    readonly property bool live: TakeRecorder.state === TakeRecorder.Recording
                                 || TakeRecorder.state === TakeRecorder.Paused
    readonly property var micDevices: catalog.inputDevices()
    readonly property var playbackDevices: catalog.playbackDevices()

    function fmtElapsed(ms) {
        const s = Math.floor(ms / 1000)
        const pad = n => (n < 10 ? "0" : "") + n
        return pad(Math.floor(s / 3600)) + ":" + pad(Math.floor(s / 60) % 60) + ":" + pad(s % 60)
    }

    AudioDeviceCatalog {
        id: catalog
    }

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

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm

                ThemedButton {
                    visible: root.idle
                    enabled: TakeRecorder.captureAvailable
                    text: qsTr("Record")
                    variant: "primary"
                    glyph: "circle"
                    onClicked: TakeRecorder.start()
                }
                ThemedButton {
                    visible: TakeRecorder.state === TakeRecorder.Arming
                    text: qsTr("Cancel")
                    onClicked: TakeRecorder.stop()
                }
                ThemedButton {
                    visible: root.live
                    text: TakeRecorder.state === TakeRecorder.Paused ? qsTr("Resume") : qsTr("Pause")
                    glyph: TakeRecorder.state === TakeRecorder.Paused ? "play" : "pause"
                    onClicked: TakeRecorder.state === TakeRecorder.Paused ? TakeRecorder.resume() : TakeRecorder.pause()
                }
                ThemedButton {
                    visible: root.live
                    text: qsTr("Stop")
                    variant: "destructive"
                    glyph: "square"
                    onClicked: TakeRecorder.stop()
                }
                ThemedLabel {
                    visible: root.live
                    tone: "default"
                    font.family: Theme.monoFontFamily
                    text: root.fmtElapsed(TakeRecorder.elapsedMs)
                }
                ThemedLabel {
                    visible: TakeRecorder.state === TakeRecorder.Arming
                    tone: "default"
                    text: TakeRecorder.countdownRemaining > 0
                          ? qsTr("Starting in %1").arg(TakeRecorder.countdownRemaining)
                          : qsTr("Waiting for the screen picker")
                }
                Item { Layout.fillWidth: true }
            }

            ThemedLabel {
                Layout.fillWidth: true
                visible: TakeRecorder.lastError.length > 0
                color: Theme.c.themedButton.destructiveForeground
                text: TakeRecorder.lastError
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: !TakeRecorder.captureAvailable
                text: qsTr("Screen capture is unavailable. See the Permissions panel.")
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.panelBorder }

            ThemedLabel { tone: "default"; text: qsTr("Screen") }
            ThemedComboBox {
                Layout.fillWidth: true
                enabled: root.idle
                model: [qsTr("Display"), qsTr("Window"), qsTr("Display or window")]
                currentIndex: TakeRecorder.targetKind - 1
                onActivated: index => TakeRecorder.targetKind = index + 1
            }
            ThemedLabel {
                Layout.fillWidth: true
                text: qsTr("The system asks which display or window to record when you press Record.")
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Countdown (seconds)") }
                ThemedNumberField {
                    Layout.preferredWidth: 72
                    enabled: root.idle
                    from: 0
                    to: 30
                    value: TakeRecorder.countdownSeconds
                    onEdited: v => TakeRecorder.countdownSeconds = Math.round(v)
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Frame rate") }
                ThemedNumberField {
                    Layout.preferredWidth: 72
                    enabled: root.idle
                    from: 10
                    to: 120
                    value: TakeRecorder.fps
                    onEdited: v => TakeRecorder.fps = Math.round(v)
                }
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.panelBorder }

            ThemedLabel { tone: "default"; text: qsTr("Audio") }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Microphone") }
                ThemedSwitch {
                    enabled: root.idle
                    checked: TakeRecorder.micEnabled
                    onToggled: TakeRecorder.micEnabled = checked
                }
            }
            ThemedComboBox {
                Layout.fillWidth: true
                visible: TakeRecorder.micEnabled
                enabled: root.idle
                textRole: "label"
                model: root.micDevices
                currentIndex: Math.max(0, root.micDevices.findIndex(d => d.id === TakeRecorder.micDeviceId))
                onActivated: index => TakeRecorder.micDeviceId = root.micDevices[index].id
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("System audio") }
                ThemedSwitch {
                    enabled: root.idle && root.playbackDevices.length > 0
                    checked: TakeRecorder.systemAudio
                    onToggled: {
                        TakeRecorder.systemAudio = checked
                        if (checked && TakeRecorder.systemDeviceId.length === 0 && root.playbackDevices.length > 0)
                            TakeRecorder.systemDeviceId = root.playbackDevices[0].id
                    }
                }
            }
            ThemedComboBox {
                Layout.fillWidth: true
                visible: TakeRecorder.systemAudio
                enabled: root.idle
                textRole: "label"
                model: root.playbackDevices
                currentIndex: Math.max(0, root.playbackDevices.findIndex(d => d.id === TakeRecorder.systemDeviceId))
                onActivated: index => TakeRecorder.systemDeviceId = root.playbackDevices[index].id
            }

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.panelBorder }

            ThemedLabel { tone: "default"; text: qsTr("Input") }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Cursor and clicks") }
                ThemedSwitch {
                    enabled: root.idle
                    checked: TakeRecorder.cursorTelemetry
                    onToggled: TakeRecorder.cursorTelemetry = checked
                }
            }
            RowLayout {
                Layout.fillWidth: true
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Keystrokes") }
                ThemedSwitch {
                    enabled: root.idle && TakeRecorder.clicksAvailable
                    checked: TakeRecorder.keystrokes
                    onToggled: TakeRecorder.keystrokes = checked
                }
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: TakeRecorder.keystrokes
                text: qsTr("Every key you press is logged with its time, including passwords, while keystrokes are on. The log stays in the take folder.")
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: !TakeRecorder.clicksAvailable
                text: qsTr("Clicks and keystrokes are unavailable. See the Permissions panel.")
            }
        }
    }
}
