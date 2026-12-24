pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import theme 1.0

Popup {
    id: popup
    objectName: "gifPopup"
    x: (parent.width - width) / 2
    y: parent.height + 8
    width: 324
    margins: 8
    readonly property bool compact: parent.Window.height < 480
    padding: compact ? 10 : 14
    modal: false
    focus: true
    closePolicy: Popup.CloseOnPressOutsideParent | Popup.CloseOnEscape
    onAboutToHide: panel.forceActiveFocus()
    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Material.Teal

    required property var controller
    readonly property var settings: popup.controller.gifSettings
    readonly property bool turntable: settings.mode === "turntable"

    background: Rectangle {
        color: Theme.panel
        radius: 8
        border.color: Theme.c("#5A5A5A")
    }

    component Caption: Text {
        font.family: popup.font.family
        font.pixelSize: 11
        color: Theme.textStrong
    }

    // Only the text currently being edited is local. Presets and switches
    // always read back the validated settings used by the next run.
    component Presets: Column {
        id: group
        required property string title
        required property string option
        required property var values
        property var labels: values
        property var tips: []
        property string hint: ""
        property string rangeHint: ""
        readonly property var value: popup.settings[option]
        readonly property bool custom: values.indexOf(value) < 0
        width: popup.availableWidth
        spacing: 4

        Item {
            width: parent.width
            height: titleText.implicitHeight
            Caption { id: titleText; text: group.title }
            Caption {
                anchors.right: parent.right
                text: editor.activeFocus ? group.rangeHint : group.hint
                color: editor.activeFocus && !editor.valid ? "#e53935" : Theme.textMuted
                font.pixelSize: 10
            }
        }

        Row {
            id: segments
            spacing: 2
            readonly property int count: group.values.length + (customBox.visible ? 1 : 0)
            readonly property real segmentWidth: (group.width - spacing * (count - 1)) / count

            Repeater {
                model: group.values
                delegate: Rectangle {
                    id: segment
                    required property int index
                    required property var modelData
                    objectName: "gif-" + group.option + "-" + modelData
                    readonly property bool selected: group.value === modelData
                    width: segments.segmentWidth
                    height: 24
                    radius: 4
                    color: selected ? Theme.accent : area.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A")
                    border.color: selected ? Theme.accent : Theme.c("#555555")
                    Caption {
                        anchors.centerIn: parent
                        font.pixelSize: 10
                        text: group.labels[segment.index]
                        color: segment.selected ? "#ffffff" : Theme.text
                    }
                    MouseArea {
                        id: area
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        ToolTip.visible: containsMouse && ToolTip.text.length > 0
                        ToolTip.delay: 450
                        ToolTip.text: group.tips[segment.index] || ""
                        onClicked: {
                            panel.forceActiveFocus()
                            popup.controller.setGifSetting(group.option, String(segment.modelData))
                        }
                    }
                }
            }

            Rectangle {
                id: customBox
                visible: group.option !== "mode"
                width: segments.segmentWidth
                height: 24
                radius: 4
                color: editor.activeFocus ? Theme.panel : group.custom ? Theme.accent
                       : editArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A")
                border.color: editor.activeFocus && !editor.valid ? "#e53935"
                              : editor.activeFocus || group.custom ? Theme.accent : Theme.c("#555555")
                Caption {
                    anchors.centerIn: parent
                    visible: !editor.activeFocus
                    font.pixelSize: 10
                    text: group.custom ? String(group.value) : qsTr("Custom")
                    color: group.custom ? "#ffffff" : Theme.text
                }
                TextInput {
                    id: editor
                    objectName: "gif-" + group.option + "-custom"
                    anchors.fill: parent
                    horizontalAlignment: TextInput.AlignHCenter
                    verticalAlignment: TextInput.AlignVCenter
                    color: Theme.textStrong
                    font.family: popup.font.family
                    font.pixelSize: 11
                    opacity: activeFocus ? 1 : 0
                    selectByMouse: true
                    inputMethodHints: Qt.ImhDigitsOnly
                    readonly property bool valid: !activeFocus || popup.controller.validGifSetting(group.option, text)
                    onActiveFocusChanged: {
                        if (activeFocus) {
                            text = String(group.value)
                            selectAll()
                        } else {
                            popup.controller.setGifSetting(group.option, text)
                        }
                    }
                    onAccepted: panel.forceActiveFocus()
                }
                MouseArea {
                    id: editArea
                    anchors.fill: parent
                    enabled: !editor.activeFocus
                    hoverEnabled: true
                    cursorShape: Qt.IBeamCursor
                    ToolTip.visible: containsMouse
                    ToolTip.delay: 450
                    ToolTip.text: group.rangeHint
                    onClicked: editor.forceActiveFocus()
                }
            }
        }
    }

    component Toggle: Row {
        id: toggle
        required property string option
        required property string label
        spacing: 1
        Switch {
            objectName: "gif-" + toggle.option
            width: 46
            height: 22
            scale: 0.72
            enabled: !(toggle.option === "rotate" && popup.turntable)
            checked: !enabled || popup.settings[toggle.option]
            onToggled: popup.controller.setGifSetting(toggle.option, checked ? "1" : "0")
        }
        Caption {
            anchors.verticalCenter: parent.verticalCenter
            text: toggle.label
        }
    }

    contentItem: Column {
        id: panel
        spacing: popup.compact ? 2 : 10
        Item {
            width: popup.availableWidth
            height: heading.implicitHeight
            Caption {
                id: heading
                text: qsTr("GIF recording")
                font.pixelSize: 13
                font.bold: true
            }
            Caption {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                visible: popup.settings.lastDuration > 0
                text: qsTr("Last GIF %1 s").arg(popup.settings.lastDuration.toFixed(2))
                color: Theme.textMuted
            }
        }
        Presets {
            id: mode
            title: qsTr("Mode")
            option: "mode"
            values: ["generation", "animation", "turntable"]
            labels: [qsTr("Generation"), qsTr("Animation"), qsTr("Turntable")]
            tips: [qsTr("Record the initial grid and completed generation steps."),
                   qsTr("Record the algorithm’s demonstration, including simulated reveals."),
                   qsTr("Rotate the camera around the finished structure.")]

            // Overlap the captions so the tallest translation reserves the space.
            Item {
                width: parent.width
                height: childrenRect.height
                Repeater {
                    model: [qsTr("Records the actual generation process using completed algorithm states."),
                            qsTr("Records the algorithm’s built-in visualization, which may differ from the actual generation process."),
                            qsTr("Rotates the camera 360° around the final structure.")]
                    delegate: Caption {
                        required property int index
                        required property string modelData
                        width: mode.width
                        visible: mode.value === mode.values[index]
                        text: modelData
                        color: Theme.textMuted
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
        Presets {
            title: qsTr("Resolution")
            option: "size"
            values: [480, 720, 1080]
            labels: ["480 × 480", "720 × 720", "1080 × 1080"]
            hint: qsTr("%1 × %1 px").arg(value)
            rangeHint: qsTr("16–4096 px")
        }
        Presets {
            title: popup.turntable ? qsTr("Frames") : qsTr("Max frames")
            option: "frames"
            values: [0, 30, 60, 120]
            labels: [popup.turntable ? qsTr("1 view") : qsTr("All"), "30", "60", "120"]
            hint: popup.turntable ? qsTr("Camera views")
                  : popup.settings.endpoints ? qsTr("Initial and final grids only") : qsTr("Available states only")
            rangeHint: qsTr("2–10000")
        }
        Presets {
            title: qsTr("FPS")
            option: "fps"
            values: [5, 10, 15, 20, 30]
            hint: qsTr("Playback only")
            rangeHint: qsTr("1–100 FPS")
        }
        Item {
            width: popup.availableWidth
            height: 22
            Toggle { option: "rotate"; label: qsTr("Rotate camera") }
            Toggle { anchors.right: parent.right; option: "loop"; label: qsTr("Loop") }
        }
        Rectangle { width: popup.availableWidth; height: 1; color: Theme.divider }
        Item {
            width: popup.availableWidth
            height: duration.implicitHeight
            Caption { text: qsTr("Duration") }
            Caption {
                id: duration
                objectName: "gifDuration"
                anchors.right: parent.right
                font.bold: true
                text: popup.turntable || popup.settings.endpoints ? qsTr("%1 s").arg(popup.settings.duration.toFixed(2))
                      : popup.settings.frames === 0 ? qsTr("Known after generation")
                      : qsTr("Up to %1 s").arg(popup.settings.duration.toFixed(2))
            }
        }
    }
}
