pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Dialogs
import QtQuick.Layouts
import Prism

PanelFrame {
    id: root

    readonly property bool idle: TakeRecorder.state === TakeRecorder.Idle
    readonly property bool live: TakeRecorder.state === TakeRecorder.Recording
                                 || TakeRecorder.state === TakeRecorder.Paused
    readonly property var micDevices: catalog.inputDevices()
    readonly property var playbackDevices: catalog.playbackDevices()

    readonly property var targetChoices: TakeRecorder.targets.filter(
        t => (t.kind & TakeRecorder.targetKind) !== 0)

    function ensureTarget() {
        if (!TakeRecorder.hasTargetList)
            return
        if (root.targetChoices.some(t => t.id === TakeRecorder.targetId))
            return
        TakeRecorder.targetId = root.targetChoices.length > 0 ? root.targetChoices[0].id : ""
    }

    property var ndiNames: []
    property var addChoices: []
    readonly property var shapes: [
        { id: "rect", label: qsTr("Rectangle") },
        { id: "rounded", label: qsTr("Rounded") },
        { id: "circle", label: qsTr("Circle") }
    ]

    function refreshChoices() {
        const out = [{ text: qsTr("Media file…"), act: "file" }]
        for (const c of TakeRecorder.cameraDevices())
            out.push({ text: qsTr("Camera: %1").arg(c.label), act: "camera", id: c.id, name: c.label })
        for (const s of AppController.sceneChoices())
            out.push({ text: qsTr("Scene: %1").arg(s.name), act: "scene", id: s.id, name: s.name })
        for (const n of root.ndiNames)
            out.push({ text: qsTr("NDI: %1").arg(n), act: "ndi", name: n })
        if (TakeRecorder.ndiAvailable)
            out.push({ text: qsTr("Scan for NDI sources"), act: "scan" })
        root.addChoices = out
    }

    function addChoice(choice) {
        if (choice.act === "file")
            fileDialog.open()
        else if (choice.act === "camera")
            TakeRecorder.addCameraSource(choice.id, choice.name)
        else if (choice.act === "scene")
            TakeRecorder.addSceneSource(choice.id, choice.name)
        else if (choice.act === "ndi")
            TakeRecorder.addNdiSource(choice.name)
        else if (choice.act === "scan")
            TakeRecorder.discoverNdi()
    }

    function layoutOf(id) {
        return TakeRecorder.layout.find(e => e.streamId === id) || ({ shape: "rounded" })
    }

    function fmtElapsed(ms) {
        const s = Math.floor(ms / 1000)
        const pad = n => (n < 10 ? "0" : "") + n
        return pad(Math.floor(s / 3600)) + ":" + pad(Math.floor(s / 60) % 60) + ":" + pad(s % 60)
    }

    AudioDeviceCatalog {
        id: catalog
    }

    FileDialog {
        id: fileDialog
        title: qsTr("Add a media file")
        onAccepted: TakeRecorder.addFileSource(AppController.localPath(selectedFile))
    }

    Connections {
        target: TakeRecorder
        function onNdiDiscovered(names) {
            root.ndiNames = names
            root.refreshChoices()
        }
        function onTargetsChanged() {
            root.ensureTarget()
        }
    }

    onTargetChoicesChanged: ensureTarget()

    Component.onCompleted: {
        TakeRecorder.refreshProbes()
        TakeRecorder.refreshDiskSpace()
        TakeRecorder.refreshTargets()
        root.refreshChoices()
    }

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
                visible: root.live && TakeRecorder.dropCounts.some(d => d.dropped > 0)
                color: Theme.c.themedButton.destructiveForeground
                text: qsTr("The encoder is falling behind and is dropping frames.")
            }
            Repeater {
                model: root.live ? TakeRecorder.dropCounts : []
                delegate: ThemedLabel {
                    id: dropRow
                    required property var modelData
                    Layout.fillWidth: true
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    color: dropRow.modelData.dropped > 0 ? Theme.c.themedButton.destructiveForeground : Theme.c.themedLabel.foregroundMuted
                    text: qsTr("%1: %n dropped frame(s)", "", dropRow.modelData.dropped).arg(dropRow.modelData.label)
                }
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: root.idle && TakeRecorder.lowDiskSpace
                color: Theme.c.themedButton.destructiveForeground
                text: qsTr("Low disk space: %1 free is about %2 minute(s) of recording with this setup.")
                          .arg(TakeRecorder.freeSpaceText).arg(Math.max(0, Math.floor(TakeRecorder.minutesLeft)))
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
                visible: !TakeRecorder.hasTargetList
                text: qsTr("The system asks which display or window to record when you press Record.")
            }
            RowLayout {
                Layout.fillWidth: true
                visible: TakeRecorder.hasTargetList
                spacing: Theme.spacingSm

                ThemedComboBox {
                    Layout.fillWidth: true
                    enabled: root.idle
                    textRole: "label"
                    model: root.targetChoices
                    currentIndex: Math.max(0, root.targetChoices.findIndex(t => t.id === TakeRecorder.targetId))
                    onActivated: index => TakeRecorder.targetId = root.targetChoices[index].id
                }
                ThemedButton {
                    enabled: root.idle
                    text: qsTr("Refresh")
                    onClicked: TakeRecorder.refreshTargets()
                }
            }
            RowLayout {
                Layout.fillWidth: true
                visible: !TakeRecorder.nativeSelfExclusion
                spacing: Theme.spacingSm
                ThemedLabel { Layout.fillWidth: true; tone: "default"; text: qsTr("Minimize Prism while recording") }
                ThemedSwitch {
                    enabled: root.idle
                    checked: TakeRecorder.minimizeWhileRecording
                    onToggled: TakeRecorder.minimizeWhileRecording = checked
                }
            }
            ThemedLabel {
                Layout.fillWidth: true
                visible: !TakeRecorder.nativeSelfExclusion && TakeRecorder.minimizeWhileRecording
                text: qsTr("Prism has no way to hide itself from the capture on this system, so its windows are minimized. Pause or stop from the tray icon, or bring Prism back from the taskbar or dock.")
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

            Rectangle { Layout.fillWidth: true; height: 1; color: Theme.panelBorder }

            ThemedLabel { tone: "default"; text: qsTr("Sources") }
            ThemedLabel {
                Layout.fillWidth: true
                text: qsTr("Each source is recorded as its own file next to the screen. Arrange them in the Record preview.")
            }
            Repeater {
                model: TakeRecorder.sources
                delegate: RowLayout {
                    id: srcRow
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: Theme.spacingSm

                    ThemedLabel {
                        Layout.fillWidth: true
                        tone: "default"
                        elide: Text.ElideRight
                        text: srcRow.modelData.label
                    }
                    ThemedComboBox {
                        Layout.preferredWidth: 110
                        textRole: "label"
                        model: root.shapes
                        currentIndex: Math.max(0, root.shapes.findIndex(sh => sh.id === root.layoutOf(srcRow.modelData.id).shape))
                        onActivated: index => TakeRecorder.setLayoutEntry(srcRow.modelData.id, { shape: root.shapes[index].id })
                    }
                    ThemedButton {
                        enabled: root.idle
                        text: qsTr("Remove")
                        onClicked: TakeRecorder.removeSource(srcRow.modelData.id)
                    }
                }
            }
            ThemedComboBox {
                Layout.fillWidth: true
                enabled: root.idle
                textRole: "text"
                displayText: qsTr("Add source…")
                model: root.addChoices
                currentIndex: -1
                onActivated: index => root.addChoice(root.addChoices[index])
            }
        }
    }
}
