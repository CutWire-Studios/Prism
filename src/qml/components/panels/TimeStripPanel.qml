pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Layouts
import Prism

// Tracks of the open take on its own clock: screen thumbnails, click and key ticks, audio
// waveforms, the TimeMap's segments and AutoZoom's regions. Gaps between segments are cuts.
PanelFrame {
    id: root

    readonly property real labelWidth: 96
    readonly property var range: { void Compose.isOpen; return Compose.takeRange() }
    readonly property real spanNs: Math.max(1, range.endNs - range.startNs)
    readonly property real trackWidth: Math.max(1, strip.width)
    readonly property real pxPerNs: trackWidth / spanNs
    readonly property var segs: { void Compose.timelineRevision; return Compose.segments() }
    readonly property var regions: { void Compose.timelineRevision; return Compose.zoomRegions() }
    readonly property var clicks: Compose.isOpen ? Compose.clickTimes() : []
    readonly property var keys: Compose.isOpen ? Compose.keyTimes() : []
    readonly property var streams: Compose.isOpen ? Compose.streams() : []
    readonly property var audioStreams: streams.filter(s => s.audio)
    readonly property real playheadSource: Compose.outputToSource(Compose.currentTimeNs)

    property int selSegment: -1
    property int selRegion: -1

    function xOf(ns) { return (ns - range.startNs) * pxPerNs }

    function seekToX(x) {
        const src = range.startNs + Math.max(0, Math.min(trackWidth, x)) / pxPerNs
        Compose.seek(Compose.sourceToOutput(src))
    }

    readonly property var selectedSegment: selSegment >= 0 && selSegment < segs.length ? segs[selSegment] : null
    readonly property var selectedRegion: selRegion >= 0 && selRegion < regions.length ? regions[selRegion] : null

    EmptyState {
        anchors.centerIn: parent
        visible: !Compose.isOpen
        compact: true
        glyph: "film"
        title: qsTr("No take open")
        hint: qsTr("Open a take from the Takes panel")
    }

    component TrackRow: Item {
        id: trackRow
        property string label
        default property alias content: lane.data
        width: trackColumn.width
        height: 28

        ThemedLabel {
            width: root.labelWidth - Theme.spacingSm
            height: parent.height
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            text: trackRow.label
        }
        Item {
            id: lane
            x: root.labelWidth
            width: parent.width - root.labelWidth
            height: parent.height
            clip: true
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.spacingSm
        spacing: Theme.spacingXs
        visible: Compose.isOpen

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.spacingSm

            IconButton {
                glyph: "scissors"
                tooltip: qsTr("Split at playhead")
                onClicked: Compose.splitAt(root.playheadSource)
            }
            ThemedLabel { text: qsTr("Speed"); visible: root.selectedSegment !== null }
            ThemedNumberField {
                visible: root.selectedSegment !== null
                Layout.preferredWidth: 64
                from: 0.1
                to: 16
                step: 0.25
                decimals: 2
                value: root.selectedSegment ? root.selectedSegment.speed : 1
                onEdited: v => Compose.setSegmentSpeed(root.selSegment, v)
            }
            IconButton {
                visible: root.selectedSegment !== null
                glyph: "trash-2"
                tooltip: qsTr("Cut this segment")
                enabled: root.segs.length > 1
                onClicked: {
                    Compose.deleteSegment(root.selSegment)
                    root.selSegment = -1
                }
            }

            Rectangle { Layout.preferredWidth: 1; Layout.preferredHeight: 16; color: Theme.panelBorder }

            ThemedLabel { text: qsTr("Zoom"); visible: root.selectedRegion !== null }
            ThemedNumberField {
                visible: root.selectedRegion !== null
                Layout.preferredWidth: 64
                from: 1
                to: 6
                step: 0.1
                decimals: 2
                value: root.selectedRegion ? root.selectedRegion.scale : 1
                onEdited: v => Compose.updateZoomRegion(root.selRegion, { scale: v })
            }
            IconButton {
                visible: root.selectedRegion !== null
                glyph: root.selectedRegion && root.selectedRegion.locked ? "lock" : "lock-open"
                tooltip: qsTr("Keep this region when regenerating")
                active: !!root.selectedRegion && root.selectedRegion.locked
                onClicked: Compose.updateZoomRegion(root.selRegion, { locked: !root.selectedRegion.locked })
            }
            IconButton {
                visible: root.selectedRegion !== null
                glyph: "trash-2"
                tooltip: qsTr("Delete zoom region")
                onClicked: {
                    Compose.removeZoomRegion(root.selRegion)
                    root.selRegion = -1
                }
            }
            Item { Layout.fillWidth: true }
            IconButton {
                glyph: "undo"
                tooltip: qsTr("Undo")
                enabled: Compose.canUndo
                onClicked: Compose.undo()
            }
            IconButton {
                glyph: "redo"
                tooltip: qsTr("Redo")
                enabled: Compose.canRedo
                onClicked: Compose.redo()
            }
        }

        Flickable {
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: tracks.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Item {
                id: tracks
                width: parent.width
                implicitHeight: trackColumn.implicitHeight

                Column {
                    id: trackColumn
                    width: parent.width
                    spacing: 2

                    TrackRow {
                        label: qsTr("Screen")
                        height: 40
                        Row {
                            anchors.fill: parent
                            Repeater {
                                model: 12
                                delegate: Image {
                                    required property int index
                                    width: parent.width / 12
                                    height: parent.height
                                    fillMode: Image.PreserveAspectCrop
                                    asynchronous: true
                                    source: "image://composethumb/" + index + "?" + encodeURIComponent(Compose.takePath)
                                }
                            }
                        }
                    }

                    TrackRow {
                        label: qsTr("Clicks")
                        height: 16
                        Repeater {
                            model: root.clicks
                            delegate: Rectangle {
                                required property var modelData
                                x: root.xOf(modelData)
                                width: 2
                                height: parent.height
                                color: Theme.primary
                            }
                        }
                    }

                    TrackRow {
                        label: qsTr("Keys")
                        height: 16
                        Repeater {
                            model: root.keys
                            delegate: Rectangle {
                                required property var modelData
                                x: root.xOf(modelData)
                                width: 1
                                height: parent.height
                                color: Theme.warning
                            }
                        }
                    }

                    Repeater {
                        model: root.audioStreams
                        delegate: TrackRow {
                            id: audioRow
                            required property var modelData
                            label: modelData.label
                            height: 32

                            Canvas {
                                id: wave
                                anchors.fill: parent
                                onWidthChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.clearRect(0, 0, width, height)
                                    const peaks = Compose.audioPeaks(audioRow.modelData.id)
                                    ctx.fillStyle = Theme.clipAudio
                                    const mid = height / 2
                                    for (let i = 0; i < peaks.length; ++i) {
                                        const x = root.xOf(audioRow.modelData.t0Ns + i * 5e7)
                                        const h = Math.max(1, peaks[i] * height)
                                        ctx.fillRect(x, mid - h / 2, Math.max(1, root.pxPerNs * 5e7), h)
                                    }
                                }
                                Connections {
                                    target: Compose
                                    function onPeaksReady(streamId) {
                                        if (streamId === audioRow.modelData.id)
                                            wave.requestPaint()
                                    }
                                }
                                Component.onCompleted: requestPaint()
                            }
                        }
                    }

                    TrackRow {
                        label: qsTr("Time map")
                        height: 30
                        Repeater {
                            model: root.segs
                            delegate: TimeStripBlock {
                                required property var modelData
                                required property int index
                                pxPerNs: root.pxPerNs
                                originNs: root.range.startNs
                                startNs: modelData.srcStartNs
                                endNs: modelData.srcEndNs
                                fill: Theme.accentOnPanel
                                selected: root.selSegment === index
                                movable: false
                                text: modelData.speed === 1 ? "" : modelData.speed.toFixed(2) + "x"
                                onActivated: { root.selSegment = index; root.selRegion = -1 }
                                onCommitted: (s, e) => Compose.setSegmentRange(index, s, e)
                            }
                        }
                    }

                    TrackRow {
                        label: qsTr("Auto zoom")
                        height: 30
                        Repeater {
                            model: root.regions
                            delegate: TimeStripBlock {
                                required property var modelData
                                required property int index
                                pxPerNs: root.pxPerNs
                                originNs: root.range.startNs
                                startNs: modelData.startNs
                                endNs: modelData.endNs
                                fill: Theme.constructive
                                selected: root.selRegion === index
                                text: modelData.scale.toFixed(1) + "x" + (modelData.locked ? " " + qsTr("locked") : "")
                                onActivated: { root.selRegion = index; root.selSegment = -1 }
                                onCommitted: (s, e) => Compose.updateZoomRegion(index, { startNs: s, endNs: e })
                            }
                        }
                    }
                }

                Item {
                    id: strip
                    x: root.labelWidth
                    width: parent.width - root.labelWidth
                    height: parent.height
                    z: -1

                    MouseArea {
                        anchors.fill: parent
                        onPressed: mouse => {
                            root.selSegment = -1
                            root.selRegion = -1
                            root.seekToX(mouse.x)
                        }
                        onPositionChanged: mouse => { if (pressed) root.seekToX(mouse.x) }
                    }
                }

                Rectangle {
                    x: root.labelWidth + root.xOf(root.playheadSource) - 1
                    width: 2
                    height: parent.height
                    color: Theme.destructive
                    z: 10
                }
            }
        }
    }
}
