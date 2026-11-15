import QtQuick
import Prism

// A draggable, resizable span on the time strip. Edits are live while dragging and reported once
// on release through committed(); the owner decides what the final span becomes.
Item {
    id: root

    property real pxPerNs: 1e-6
    property real originNs: 0
    property real startNs: 0
    property real endNs: 0
    property color fill: Theme.primary
    property string text: ""
    property bool selected: false
    property bool movable: true
    property bool striped: false

    property real moveDelta: 0
    property real leftDelta: 0
    property real rightDelta: 0
    readonly property real liveStart: startNs + moveDelta + leftDelta
    readonly property real liveEnd: endNs + moveDelta + rightDelta

    signal committed(real startNs, real endNs)
    signal activated()

    x: (liveStart - originNs) * pxPerNs
    width: Math.max(6, (liveEnd - liveStart) * pxPerNs)
    height: parent ? parent.height : 24

    function commit() {
        const s = liveStart
        const e = liveEnd
        moveDelta = 0
        leftDelta = 0
        rightDelta = 0
        if (s !== startNs || e !== endNs)
            committed(s, e)
    }

    Rectangle {
        anchors.fill: parent
        anchors.topMargin: 2
        anchors.bottomMargin: 2
        radius: Theme.radiusSm
        color: Qt.alpha(root.fill, root.selected ? 0.75 : 0.45)
        border.width: root.selected ? 2 : 1
        border.color: root.selected ? Theme.primary : root.fill

        ThemedLabel {
            anchors.fill: parent
            anchors.leftMargin: 8
            anchors.rightMargin: 8
            verticalAlignment: Text.AlignVCenter
            tone: "default"
            wrapMode: Text.NoWrap
            elide: Text.ElideRight
            text: root.text
        }
    }

    MouseArea {
        anchors.fill: parent
        anchors.leftMargin: 8
        anchors.rightMargin: 8
        cursorShape: root.movable ? Qt.SizeAllCursor : Qt.ArrowCursor
        property real pressX

        onPressed: mouse => {
            root.activated()
            pressX = mapToItem(root.parent, mouse.x, mouse.y).x
        }
        onPositionChanged: mouse => {
            if (pressed && root.movable)
                root.moveDelta = (mapToItem(root.parent, mouse.x, mouse.y).x - pressX) / root.pxPerNs
        }
        onReleased: root.commit()
    }

    MouseArea {
        width: 8
        height: parent.height
        cursorShape: Qt.SizeHorCursor
        property real pressX

        onPressed: mouse => {
            root.activated()
            pressX = mapToItem(root.parent, mouse.x, mouse.y).x
        }
        onPositionChanged: mouse => {
            if (pressed)
                root.leftDelta = (mapToItem(root.parent, mouse.x, mouse.y).x - pressX) / root.pxPerNs
        }
        onReleased: root.commit()
    }

    MouseArea {
        x: parent.width - width
        width: 8
        height: parent.height
        cursorShape: Qt.SizeHorCursor
        property real pressX

        onPressed: mouse => {
            root.activated()
            pressX = mapToItem(root.parent, mouse.x, mouse.y).x
        }
        onPositionChanged: mouse => {
            if (pressed)
                root.rightDelta = (mapToItem(root.parent, mouse.x, mouse.y).x - pressX) / root.pxPerNs
        }
        onReleased: root.commit()
    }
}
