import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

// The plan's layers: new fixtures go in the current one, a hidden one is
// left off the plan, the 3D view and the PDF.
ColumnLayout {
    id: panel
    spacing: 4

    // The layer whose name is being edited, if any.
    property string editing: ""
    // The list's height set by dragging the handle above; -1 fits up to five rows.
    property real listHeight: -1
    readonly property real autoListHeight: Math.min(layerList.count, 5) * 34
    readonly property real currentListHeight: layerList.height

    // The layer groups folded away, by uuid: the panel's own, not the plan's.
    property var folded: ({})
    readonly property var layers: plan.layers
    // The list: each group over its layers. `at` is a layer's place in the
    // plan, a group's `from` and `to` those of its first and last.
    readonly property var rows: {
        const list = []
        let head = null
        layers.forEach((l, i) => {
            if (l.group === "") {
                head = null
            } else if (!head || head.uuid !== l.group) {
                const g = plan.layerGroups.find(g => g.uuid === l.group)
                head = { isGroup: true, uuid: g.uuid, name: g.name, visible: g.visible, shown: g.visible,
                         current: false, color: "", held: 0, from: i, to: i }
                list.push(head)
            }
            const held = l.count + l.pipes + l.tapes
            if (head) {
                head.held += held
                head.to = i
                // Folded, it stands for the current layer inside it.
                if (folded[l.group]) {
                    if (l.current) head.current = true
                    return
                }
            }
            list.push(Object.assign({ isGroup: false, at: i, held: held }, l))
        })
        return list
    }
    function fold(uuid) {
        const next = Object.assign({}, folded)
        next[uuid] = !next[uuid]
        folded = next
    }

    // The CAD drawings under the plan: each shown or not, set up in its own window.
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: qsTr("Drawings")
            font.bold: true
            font.pixelSize: 14
        }
        ToolButton {
            objectName: "addDrawing"
            text: "+"
            font.pixelSize: 18
            implicitWidth: 32
            implicitHeight: 32
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Lay a DWG or DXF drawing under the plan")
            ToolTip.delay: 600
            onClicked: backend.chooseDrawing()
        }
    }
    Repeater {
        model: plan.drawings
        delegate: Rectangle {
            id: drawingRow
            required property var modelData
            required property int index
            Layout.fillWidth: true
            Layout.preferredHeight: 34
            radius: Math.min(4, theme.radius)
            color: drawingHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05) : "transparent"
            HoverHandler { id: drawingHover }
            TapHandler { onTapped: win.openDrawing(drawingRow.modelData.uuid) }
            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 6
                anchors.rightMargin: 2
                spacing: 8
                Rectangle {
                    objectName: "drawingEye_" + drawingRow.index
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    radius: 4
                    color: drawingRow.modelData.visible ? theme.accent : "transparent"
                    border.width: drawingRow.modelData.visible ? 0 : 1.5
                    border.color: win.muted
                    Rectangle {
                        visible: drawingRow.modelData.visible
                        anchors.centerIn: parent
                        width: 6
                        height: 6
                        radius: 3
                        color: theme.accentForeground
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: plan.setUnderlay(drawingRow.modelData.uuid, "visible", !drawingRow.modelData.visible) }
                }
                Label {
                    Layout.fillWidth: true
                    text: drawingRow.modelData.name
                    elide: Text.ElideMiddle
                    font.pixelSize: 13
                    opacity: drawingRow.modelData.visible ? 1 : 0.5
                }
                ToolButton {
                    text: "⋯"
                    implicitWidth: 28
                    implicitHeight: 28
                    focusPolicy: Qt.NoFocus
                    onClicked: win.openDrawing(drawingRow.modelData.uuid)
                }
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: qsTr("Layers")
            font.bold: true
            font.pixelSize: 14
        }
        ToolButton {
            objectName: "addLayerGroup"
            text: qsTr("Group")
            font.pixelSize: 12
            implicitHeight: 32
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: qsTr("Group layers, to show or hide them together")
            ToolTip.delay: 600
            onClicked: groupEditor.edit("", "", [])
        }
        ToolButton {
            id: addButton
            objectName: "addLayer"
            text: "+"
            font.pixelSize: 18
            implicitWidth: 32
            implicitHeight: 32
            focusPolicy: Qt.NoFocus
            ToolTip.visible: hovered
            ToolTip.text: qsTr("New layer")
            ToolTip.delay: 600
            onClicked: panel.editing = plan.addLayer()
        }
    }
    // What is hidden one by one (Ctrl+H): here, or it could be forgotten.
    Button {
        objectName: "showHidden"
        readonly property int hidden: plan.revision >= 0 ? plan.hiddenCount() : 0
        Layout.fillWidth: true
        visible: hidden > 0
        text: qsTr("Show the %1 hidden things again").arg(hidden)
        font.pixelSize: 12
        implicitHeight: 32
        focusPolicy: Qt.NoFocus
        onClicked: plan.showHidden()
    }

    ListView {
        id: layerList
        objectName: "layerList"
        Layout.fillWidth: true
        Layout.preferredHeight: panel.listHeight >= 0 ? panel.listHeight : panel.autoListHeight
        clip: true
        interactive: contentHeight > height
        ScrollBar.vertical: ScrollBar {}

        // Given by hand: a new model takes the list back to its top, and one
        // comes with every change to the plan. It stays where it was.
        function refill() {
            const y = contentY
            model = panel.rows
            forceLayout()
            contentY = Math.max(0, Math.min(y, contentHeight - height))
        }
        Component.onCompleted: refill()
        Connections {
            target: panel
            function onRowsChanged() { layerList.refill() }
            // The layer being named, one just added among them, comes into view.
            function onEditingChanged() {
                const at = panel.rows.findIndex(r => r.uuid === panel.editing)
                if (at >= 0) layerList.positionViewAtIndex(at, ListView.Contain)
            }
        }

        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property bool isGroup: modelData.isGroup
            readonly property bool editingThis: panel.editing === modelData.uuid
            // Its place in names: a layer's in the plan, a group's first layer's.
            readonly property string tag: isGroup ? "Group_" + modelData.from : "_" + modelData.at
            function canMove(by) {
                const next = panel.layers[isGroup ? (by < 0 ? modelData.from : modelData.to) + by : modelData.at + by]
                if (!next) return false
                if (isGroup || modelData.group === "" || next.group === modelData.group) return true
                // The only layer of a group takes the group along.
                return panel.layers.filter(l => l.group === modelData.group).length === 1
            }
            function openMenu() { (isGroup ? groupMenu : layerMenu).popup() }
            function editGroup() {
                groupEditor.edit(modelData.uuid, modelData.name, panel.layers.filter(l => l.group === modelData.uuid).map(l => l.uuid))
            }
            width: ListView.view.width
            height: 34
            radius: Math.min(4, theme.radius)
            color: modelData.current ? theme.colors.selection || Qt.rgba(theme.accent.r, theme.accent.g, theme.accent.b, 0.25)
                 : rowHover.hovered ? Qt.rgba(theme.foreground.r, theme.foreground.g, theme.foreground.b, 0.05) : "transparent"

            HoverHandler { id: rowHover }
            TapHandler {
                acceptedButtons: Qt.LeftButton
                onTapped: if (row.isGroup) panel.fold(row.modelData.uuid); else plan.currentLayer = row.modelData.uuid
                onDoubleTapped: if (!row.isGroup) panel.editing = row.modelData.uuid
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: row.openMenu()
            }

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: !row.isGroup && row.modelData.group !== "" ? 24 : 6
                anchors.rightMargin: 2
                spacing: 8

                // Shown or hidden; Alt shows this one alone.
                Rectangle {
                    id: eye
                    objectName: "layerEye" + row.tag
                    Layout.preferredWidth: 18
                    Layout.preferredHeight: 18
                    radius: 4
                    color: row.modelData.visible ? theme.accent : "transparent"
                    border.width: row.modelData.visible ? 0 : 1.5
                    border.color: win.muted
                    // Paler when only its group hides it.
                    opacity: row.modelData.visible && !row.modelData.shown ? 0.4 : 1
                    Rectangle {
                        visible: row.modelData.visible
                        anchors.centerIn: parent
                        width: 6
                        height: 6
                        radius: 3
                        color: theme.accentForeground
                    }
                    HoverHandler { id: eyeHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        id: eyeTap
                        // The handler's own point carries the modifiers; the tapped one does not.
                        onTapped: {
                            const alone = eyeTap.point.modifiers & (Qt.AltModifier | Qt.GroupSwitchModifier)
                            if (row.isGroup && alone) plan.soloLayerGroup(row.modelData.uuid)
                            else if (row.isGroup) plan.setLayerGroupVisible(row.modelData.uuid, !row.modelData.visible)
                            else if (alone) plan.soloLayer(row.modelData.uuid)
                            else plan.setLayerVisible(row.modelData.uuid, !row.modelData.visible)
                        }
                    }
                    ToolTip.visible: eyeHover.hovered
                    ToolTip.text: qsTr("Show or hide. Alt-click shows only this one.")
                    ToolTip.delay: 600
                }

                Label {
                    visible: row.isGroup
                    Layout.preferredWidth: 14
                    horizontalAlignment: Text.AlignHCenter
                    text: panel.folded[row.modelData.uuid] ? "▸" : "▾"
                    font.pixelSize: 18
                    color: win.muted
                }

                // The layer's color, for its fixtures that have none of their own.
                Rectangle {
                    id: layerColor
                    visible: !row.isGroup
                    Layout.preferredWidth: 14
                    Layout.preferredHeight: 14
                    radius: 7
                    color: row.modelData.color !== "" ? row.modelData.color : "transparent"
                    border.width: row.modelData.color !== "" ? 0 : 1
                    border.color: win.muted
                    HoverHandler { id: colorHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: colorPopup.open() }
                    ToolTip.visible: colorHover.hovered && !colorPopup.opened
                    ToolTip.text: qsTr("Layer color")
                    ToolTip.delay: 600
                    Popup {
                        id: colorPopup
                        y: layerColor.height + 6
                        x: -10
                        padding: 10
                        ColorSwatches {
                            width: 11 * 24
                            current: row.modelData.color
                            onPicked: (c) => { plan.setLayerColor(row.modelData.uuid, c); colorPopup.close() }
                        }
                    }
                }

                Label {
                    id: nameLabel
                    objectName: "layerName" + row.tag
                    Layout.fillWidth: true
                    visible: !row.editingThis
                    text: row.modelData.name
                    elide: Text.ElideRight
                    font.pixelSize: 13
                    font.bold: row.modelData.current
                    opacity: row.modelData.shown ? 1 : 0.5
                    // A name cut short reads whole under the pointer.
                    HoverHandler { id: nameHover }
                    ToolTip.visible: nameHover.hovered && nameLabel.truncated && !layerMenu.visible && !groupMenu.visible
                    ToolTip.text: row.modelData.name
                    ToolTip.delay: 400
                }
                TextField {
                    id: nameField
                    Layout.fillWidth: true
                    visible: row.editingThis
                    text: row.modelData.name
                    font.pixelSize: 13
                    topPadding: 2
                    bottomPadding: 2
                    implicitHeight: 28
                    onVisibleChanged: if (visible) { forceActiveFocus(); selectAll() }
                    onAccepted: { plan.renameLayer(row.modelData.uuid, text); panel.editing = "" }
                    Keys.onEscapePressed: panel.editing = ""
                    onActiveFocusChanged: if (!activeFocus && row.editingThis) { plan.renameLayer(row.modelData.uuid, text); panel.editing = "" }
                }
                Label {
                    visible: !row.editingThis
                    text: row.modelData.held
                    font.pixelSize: 11
                    color: win.muted
                }
                ToolButton {
                    text: "⋯"
                    implicitWidth: 28
                    implicitHeight: 28
                    focusPolicy: Qt.NoFocus
                    visible: !row.editingThis
                    onClicked: row.openMenu()
                }
            }

            AppMenu {
                id: layerMenu
                MenuItem { text: qsTr("Rename"); onTriggered: panel.editing = row.modelData.uuid }
                MenuItem {
                    text: qsTr("Select what it holds")
                    enabled: row.modelData.held > 0 && row.modelData.shown
                    onTriggered: plan.selectLayer(row.modelData.uuid)
                }
                MenuItem {
                    text: qsTr("Move the selection here")
                    enabled: (plan.selectionInfo.fixtures || 0) + (plan.selectionInfo.pipes || 0) + (plan.selectionInfo.tapes || 0) > 0
                    onTriggered: plan.setSelected("layer", row.modelData.uuid)
                }
                MenuItem { text: qsTr("Show only this one"); onTriggered: plan.soloLayer(row.modelData.uuid) }
                MenuItem { text: qsTr("Group with other layers…"); onTriggered: groupEditor.edit("", "", [row.modelData.uuid]) }
                MenuSeparator {}
                MenuItem { text: qsTr("Move up"); enabled: row.canMove(-1); onTriggered: plan.moveLayer(row.modelData.uuid, -1) }
                MenuItem { text: qsTr("Move down"); enabled: row.canMove(1); onTriggered: plan.moveLayer(row.modelData.uuid, 1) }
                MenuSeparator {}
                MenuItem {
                    text: qsTr("Delete, keeping what it holds")
                    enabled: panel.layers.length > 1
                    onTriggered: plan.deleteLayer(row.modelData.uuid)
                }
            }

            AppMenu {
                id: groupMenu
                MenuItem { text: qsTr("Name and layers…"); onTriggered: row.editGroup() }
                MenuItem { text: qsTr("Show only this one"); onTriggered: plan.soloLayerGroup(row.modelData.uuid) }
                MenuSeparator {}
                MenuItem { text: qsTr("Move up"); enabled: row.canMove(-1); onTriggered: plan.moveLayerGroup(row.modelData.uuid, -1) }
                MenuItem { text: qsTr("Move down"); enabled: row.canMove(1); onTriggered: plan.moveLayerGroup(row.modelData.uuid, 1) }
                MenuSeparator {}
                MenuItem { text: qsTr("Ungroup, keeping its layers"); onTriggered: plan.ungroupLayers(row.modelData.uuid) }
            }
        }
    }

    // A layer group's name and which layers are in it.
    Popup {
        id: groupEditor
        objectName: "layerGroupEditor"
        property string group: ""
        property var ticked: []
        function edit(uuid, name, layers) {
            group = uuid
            ticked = layers
            groupName.text = name
            open()
            groupName.forceActiveFocus()
        }
        function accept() {
            if (ticked.length === 0) return
            plan.setLayerGroup(group, groupName.text, ticked)
            close()
        }
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        padding: 14
        Material.roundedScale: theme.radius
        background: Rectangle {
            color: theme.background
            border.color: win.line
            radius: theme.radius
        }
        contentItem: ColumnLayout {
            spacing: 8
            Label {
                text: qsTr("Layer group")
                font.bold: true
                font.pixelSize: 14
                color: theme.foreground
            }
            TextField {
                id: groupName
                objectName: "layerGroupName"
                Layout.preferredWidth: 300
                Layout.fillWidth: true
                placeholderText: qsTr("Group name")
                font.pixelSize: 13
                onAccepted: groupEditor.accept()
            }
            ListView {
                Layout.fillWidth: true
                Layout.preferredHeight: Math.min(contentHeight, 320)
                clip: true
                model: groupEditor.visible ? panel.layers : []
                ScrollBar.vertical: ScrollBar {}
                delegate: CheckBox {
                    required property var modelData
                    required property int index
                    readonly property var other: plan.layerGroups.find(g => g.uuid === modelData.group && g.uuid !== groupEditor.group)
                    objectName: "layerGroupTick_" + index
                    width: ListView.view.width
                    height: 32
                    font.pixelSize: 13
                    focusPolicy: Qt.NoFocus
                    // Ticking a layer of another group takes it from there.
                    text: modelData.name + (other ? "  (" + other.name + ")" : "")
                    checked: groupEditor.ticked.includes(modelData.uuid)
                    onToggled: {
                        groupEditor.ticked = checked ? groupEditor.ticked.concat(modelData.uuid)
                                                     : groupEditor.ticked.filter(u => u !== modelData.uuid)
                        checked = Qt.binding(() => groupEditor.ticked.includes(modelData.uuid))
                    }
                }
            }
            RowLayout {
                Layout.alignment: Qt.AlignRight
                Button { text: qsTr("Cancel"); flat: true; onClicked: groupEditor.close() }
                Button {
                    objectName: "layerGroupAccept"
                    text: groupEditor.group === "" ? qsTr("Group") : qsTr("OK")
                    highlighted: true
                    enabled: groupEditor.ticked.length > 0
                    onClicked: groupEditor.accept()
                }
            }
        }
    }
}
