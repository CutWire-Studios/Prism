pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes
import Prism

// The Compose node editor. It is a separate view from the Live graph's NodeEditorPanel: that one
// is built around ClipGraph's node types, port kinds, groups and frames, so this panel reuses the
// theme and controls but draws its own nodes and wires from ComposeGraphController's model.
PanelFrame {
    id: root

    readonly property real nodeWidth: 168
    readonly property real headerHeight: 26
    readonly property real rowHeight: 20
    readonly property real portRadius: 5

    property real zoom: 1
    property real panX: 24
    property real panY: 24
    // node id -> point while a node is being dragged; committed to the controller on release
    property var overrides: ({})
    // {nodeId, port, isOutput, type}
    property var pending: null
    property point cursorWorld: Qt.point(0, 0)

    readonly property var nodeMap: {
        const m = {}
        for (const n of Compose.nodes)
            m[n.id] = n
        return m
    }

    readonly property var typeColors: ({
        video: "#50a8d8", cursor: "#e4b042", keys: "#e88030",
        audio: "#70c0a8", camera: "#b48ead", number: "#a0a0a0"
    })

    function nodeHeight(n) {
        return headerHeight + Math.max(n.inputs.length, n.outputs.length, 1) * rowHeight + 8
    }

    function nodePos(n) {
        return overrides[n.id] || Qt.point(n.x, n.y)
    }

    function portPoint(n, isOutput, index) {
        const p = nodePos(n)
        return Qt.point(p.x + (isOutput ? nodeWidth : 0), p.y + headerHeight + rowHeight * (index + 0.5))
    }

    function toWorld(sx, sy) {
        return Qt.point((sx - panX) / zoom, (sy - panY) / zoom)
    }

    function portAt(world) {
        const reach = 12 / zoom
        for (const n of Compose.nodes) {
            for (const isOutput of [false, true]) {
                const ports = isOutput ? n.outputs : n.inputs
                for (let i = 0; i < ports.length; ++i) {
                    const p = portPoint(n, isOutput, i)
                    if (Math.hypot(p.x - world.x, p.y - world.y) <= reach)
                        return { nodeId: n.id, port: i, isOutput: isOutput }
                }
            }
        }
        return null
    }

    function finishConnection(world) {
        const from = root.pending
        root.pending = null
        const target = portAt(world)
        if (!from || !target || target.isOutput === from.isOutput)
            return
        if (from.isOutput)
            Compose.connectPorts(from.nodeId, from.port, target.nodeId, target.port)
        else
            Compose.connectPorts(target.nodeId, target.port, from.nodeId, from.port)
    }

    function fitAll() {
        const nodes = Compose.nodes
        if (nodes.length === 0 || width <= 0 || height <= 0)
            return
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
        for (const n of nodes) {
            x0 = Math.min(x0, n.x)
            y0 = Math.min(y0, n.y)
            x1 = Math.max(x1, n.x + nodeWidth)
            y1 = Math.max(y1, n.y + nodeHeight(n))
        }
        const margin = 32
        zoom = Math.max(0.2, Math.min(1.0, (width - 2 * margin) / (x1 - x0), (height - 2 * margin) / (y1 - y0)))
        panX = (width - (x1 - x0) * zoom) / 2 - x0 * zoom
        panY = (height - (y1 - y0) * zoom) / 2 - y0 * zoom
    }

    function showAddMenu(px, py) {
        const w = toWorld(px, py)
        const groups = {}
        for (const d of Compose.catalog) {
            if (!groups[d.category])
                groups[d.category] = []
            groups[d.category].push({ text: d.label, action: () => Compose.selectedNode = Compose.addNode(d.type, w.x, w.y) })
        }
        addMenu.model = Object.keys(groups).map(c => ({ text: c, children: groups[c] }))
        addMenu.popupAt(canvas, px, py)
    }

    Connections {
        target: Compose
        function onOpenChanged() { Qt.callLater(root.fitAll) }
    }
    onWidthChanged: if (!canvas.userMoved) Qt.callLater(fitAll)
    onHeightChanged: if (!canvas.userMoved) Qt.callLater(fitAll)

    EmptyState {
        anchors.centerIn: parent
        visible: !Compose.isOpen
        compact: true
        glyph: "film"
        title: qsTr("No take open")
        hint: qsTr("Open a take from the Takes panel")
    }

    FocusScope {
        id: canvas
        anchors.fill: parent
        visible: Compose.isOpen
        clip: true
        focus: true

        property bool userMoved: false

        Keys.onDeletePressed: if (Compose.selectedNode > 0) Compose.removeNode(Compose.selectedNode)
        Keys.onPressed: event => {
            if (event.matches(StandardKey.Undo)) { Compose.undo(); event.accepted = true }
            else if (event.matches(StandardKey.Redo)) { Compose.redo(); event.accepted = true }
        }

        MouseArea {
            id: background
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.MiddleButton | Qt.RightButton
            property point last
            property bool panning: false

            onPressed: mouse => {
                canvas.forceActiveFocus()
                if (mouse.button === Qt.RightButton) {
                    root.showAddMenu(mouse.x, mouse.y)
                    return
                }
                Compose.selectedNode = 0
                last = Qt.point(mouse.x, mouse.y)
                panning = true
            }
            onPositionChanged: mouse => {
                if (!panning)
                    return
                canvas.userMoved = true
                root.panX += mouse.x - last.x
                root.panY += mouse.y - last.y
                last = Qt.point(mouse.x, mouse.y)
            }
            onReleased: panning = false
            onWheel: wheel => {
                const factor = wheel.angleDelta.y > 0 ? 1.1 : 1 / 1.1
                const z = Math.max(0.2, Math.min(3.0, root.zoom * factor))
                const wx = (wheel.x - root.panX) / root.zoom
                const wy = (wheel.y - root.panY) / root.zoom
                root.zoom = z
                root.panX = wheel.x - wx * z
                root.panY = wheel.y - wy * z
                canvas.userMoved = true
            }
        }

        Item {
            id: world
            x: root.panX
            y: root.panY
            scale: root.zoom
            transformOrigin: Item.TopLeft

            Repeater {
                model: Compose.edges

                delegate: Shape {
                    id: wire
                    required property var modelData
                    readonly property var from: root.nodeMap[modelData.fromNode]
                    readonly property var to: root.nodeMap[modelData.toNode]
                    readonly property point p1: from ? root.portPoint(from, true, modelData.fromPort) : Qt.point(0, 0)
                    readonly property point p2: to ? root.portPoint(to, false, modelData.toPort) : Qt.point(0, 0)
                    readonly property real bend: Math.max(Math.abs(p2.x - p1.x) * 0.4, 40)
                    visible: !!from && !!to
                    preferredRendererType: Shape.CurveRenderer

                    ShapePath {
                        strokeColor: root.typeColors[wire.modelData.type] || Theme.mutedForeground
                        strokeWidth: 2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        startX: wire.p1.x
                        startY: wire.p1.y
                        PathCubic {
                            x: wire.p2.x
                            y: wire.p2.y
                            control1X: wire.p1.x + wire.bend
                            control1Y: wire.p1.y
                            control2X: wire.p2.x - wire.bend
                            control2Y: wire.p2.y
                        }
                    }
                }
            }

            Shape {
                id: pendingWire
                visible: root.pending !== null
                preferredRendererType: Shape.CurveRenderer
                readonly property var from: root.pending ? root.nodeMap[root.pending.nodeId] : null
                readonly property point start: from ? root.portPoint(from, root.pending.isOutput, root.pending.port) : Qt.point(0, 0)
                readonly property real dir: root.pending && root.pending.isOutput ? 1 : -1
                readonly property real bend: Math.max(Math.abs(root.cursorWorld.x - start.x) * 0.4, 40)

                ShapePath {
                    strokeColor: root.pending ? (root.typeColors[root.pending.type] || Theme.mutedForeground) : "transparent"
                    strokeWidth: 2
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [4, 3]
                    fillColor: "transparent"
                    startX: pendingWire.start.x
                    startY: pendingWire.start.y
                    PathCubic {
                        x: root.cursorWorld.x
                        y: root.cursorWorld.y
                        control1X: pendingWire.start.x + pendingWire.dir * pendingWire.bend
                        control1Y: pendingWire.start.y
                        control2X: root.cursorWorld.x - pendingWire.dir * pendingWire.bend
                        control2Y: root.cursorWorld.y
                    }
                }
            }

            Repeater {
                model: Compose.nodes

                delegate: Rectangle {
                    id: card
                    required property var modelData
                    readonly property bool selected: Compose.selectedNode === modelData.id
                    readonly property point pos: root.nodePos(modelData)

                    x: pos.x
                    y: pos.y
                    width: root.nodeWidth
                    height: root.nodeHeight(modelData)
                    radius: Theme.radiusMd
                    color: Theme.panelBackground
                    border.width: selected ? 2 : 1
                    border.color: selected ? Theme.primary : Theme.panelBorder

                    Rectangle {
                        id: header
                        width: parent.width
                        height: root.headerHeight
                        radius: Theme.radiusMd
                        color: Theme.panelAccent

                        Rectangle {
                            anchors.bottom: parent.bottom
                            width: parent.width
                            height: parent.radius
                            color: parent.color
                        }
                        ThemedLabel {
                            anchors.fill: parent
                            anchors.leftMargin: Theme.spacingMd
                            anchors.rightMargin: Theme.spacingMd
                            verticalAlignment: Text.AlignVCenter
                            tone: "default"
                            wrapMode: Text.NoWrap
                            elide: Text.ElideRight
                            text: card.modelData.label
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.SizeAllCursor
                            property point origin
                            property point startWorld
                            property bool moved: false

                            onPressed: mouse => {
                                canvas.forceActiveFocus()
                                Compose.selectedNode = card.modelData.id
                                origin = Qt.point(card.modelData.x, card.modelData.y)
                                startWorld = mapToItem(world, mouse.x, mouse.y)
                                moved = false
                            }
                            onPositionChanged: mouse => {
                                if (!pressed)
                                    return
                                const w = mapToItem(world, mouse.x, mouse.y)
                                moved = true
                                const next = Object.assign({}, root.overrides)
                                next[card.modelData.id] = Qt.point(origin.x + w.x - startWorld.x, origin.y + w.y - startWorld.y)
                                root.overrides = next
                            }
                            onReleased: {
                                const p = root.overrides[card.modelData.id]
                                root.overrides = ({})
                                if (moved && p)
                                    Compose.moveNode(card.modelData.id, p.x, p.y)
                            }
                        }
                    }

                    Repeater {
                        model: card.modelData.inputs
                        delegate: PortRow {
                            required property var modelData
                            required property int index
                            ownerId: card.modelData.id
                            isOutput: false
                            portIndex: index
                            portType: modelData.type
                            label: modelData.label
                        }
                    }
                    Repeater {
                        model: card.modelData.outputs
                        delegate: PortRow {
                            required property var modelData
                            required property int index
                            ownerId: card.modelData.id
                            isOutput: true
                            portIndex: index
                            portType: modelData.type
                            label: modelData.label
                        }
                    }
                }
            }
        }
    }

    component PortRow: Item {
        id: row
        property int ownerId
        property bool isOutput
        property int portIndex
        property string portType
        property string label
        readonly property color hue: root.typeColors[portType] || Theme.mutedForeground
        readonly property bool compatible: {
            const p = root.pending
            if (!p || p.isOutput === isOutput || p.nodeId === ownerId)
                return false
            return isOutput ? Compose.canConnect(ownerId, portIndex, p.nodeId, p.port)
                            : Compose.canConnect(p.nodeId, p.port, ownerId, portIndex)
        }
        x: isOutput ? root.nodeWidth - width : 0
        y: root.headerHeight + root.rowHeight * portIndex
        width: root.nodeWidth / 2
        height: root.rowHeight

        Rectangle {
            x: row.isOutput ? row.width - root.portRadius : -root.portRadius
            anchors.verticalCenter: parent.verticalCenter
            width: root.portRadius * 2
            height: width
            radius: width / 2
            color: row.compatible || area.containsMouse ? row.hue : Theme.panelAccent
            border.width: 1.5
            border.color: row.hue
            opacity: root.pending && !row.compatible && !(root.pending.nodeId === row.ownerId) ? 0.35 : 1
        }
        ThemedLabel {
            anchors.verticalCenter: parent.verticalCenter
            x: row.isOutput ? 0 : Theme.spacingMd
            width: parent.width - Theme.spacingMd
            horizontalAlignment: row.isOutput ? Text.AlignRight : Text.AlignLeft
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            text: row.label
        }
        MouseArea {
            id: area
            x: row.isOutput ? row.width - 12 : -12
            y: 0
            width: 24
            height: parent.height
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            cursorShape: Qt.CrossCursor
            preventStealing: true

            onPressed: mouse => {
                if (mouse.button === Qt.RightButton) {
                    if (!row.isOutput) {
                        for (const e of Compose.edges) {
                            if (e.toNode === row.ownerId && e.toPort === row.portIndex)
                                Compose.disconnectEdge(e.fromNode, e.fromPort, e.toNode, e.toPort)
                        }
                    }
                    return
                }
                root.pending = { nodeId: row.ownerId, port: row.portIndex, isOutput: row.isOutput, type: row.portType }
                root.cursorWorld = mapToItem(world, mouse.x, mouse.y)
            }
            onPositionChanged: mouse => {
                if (pressed && root.pending)
                    root.cursorWorld = mapToItem(world, mouse.x, mouse.y)
            }
            onReleased: mouse => {
                if (root.pending)
                    root.finishConnection(mapToItem(world, mouse.x, mouse.y))
            }
            onCanceled: root.pending = null

            ThemedToolTip {
                visible: area.containsMouse && !area.pressed
                text: row.label + " - " + row.portType
            }
        }
    }

    Rectangle {
        visible: Compose.isOpen
        x: Theme.spacingLg
        y: Theme.spacingLg
        width: toolRow.width + 2 * Theme.spacingSm
        height: toolRow.height + 2 * Theme.spacingSm
        radius: Theme.radiusMd
        color: Qt.alpha(Theme.panelBackground, 0.9)
        border.width: 1
        border.color: Theme.panelBorder

        Row {
            id: toolRow
            anchors.centerIn: parent
            spacing: Theme.spacingXs

            IconButton {
                glyph: "undo"
                tooltip: qsTr("Undo (Ctrl+Z)")
                focusPolicy: Qt.NoFocus
                enabled: Compose.canUndo
                onClicked: Compose.undo()
            }
            IconButton {
                glyph: "redo"
                tooltip: qsTr("Redo (Ctrl+Shift+Z)")
                focusPolicy: Qt.NoFocus
                enabled: Compose.canRedo
                onClicked: Compose.redo()
            }
            IconButton {
                glyph: "plus"
                tooltip: qsTr("Add node")
                focusPolicy: Qt.NoFocus
                onClicked: root.showAddMenu(Theme.spacingLg, 52)
            }
            IconButton {
                glyph: "trash-2"
                tooltip: qsTr("Delete selected node (Delete)")
                focusPolicy: Qt.NoFocus
                enabled: Compose.selectedNode > 0
                onClicked: Compose.removeNode(Compose.selectedNode)
            }
            IconButton {
                glyph: "maximize"
                tooltip: qsTr("Frame all")
                focusPolicy: Qt.NoFocus
                onClicked: {
                    canvas.userMoved = false
                    root.fitAll()
                }
            }
        }
    }

    CascadeMenu {
        id: addMenu
        onClosed: canvas.forceActiveFocus()
    }
}
