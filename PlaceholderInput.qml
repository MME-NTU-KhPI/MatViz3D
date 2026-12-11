import QtQuick 2.15
import QtQuick.Controls 2.15
import theme 1.0

Item {
    id: root
    width: 224
    height: 28

    property string placeholderText: "0"
    property string value: ""
    property alias font: textInput.font

    property string initialValue: ""

    // Set by the owner when the typed text was refused (not a number, out of
    // range): the frame turns red and invalidHint shows while editing.
    property bool invalid: false
    property string invalidHint: ""

    ToolTip.visible: invalid && invalidHint !== "" && textInput.activeFocus
    ToolTip.text: invalidHint

    // textChanged is raised for what the user types only. Text put in from code
    // (the initial value when the panel is rebuilt, setText) shows a value the
    // program already holds; applying it again went through a lossy round trip
    // and, for the points field, through the wrong unit.
    property bool _settingFromCode: false

    function _putText(t) {
        invalid = false
        _settingFromCode = true
        textInput.text = t
        _settingFromCode = false
    }

    Component.onCompleted: {
        if (initialValue !== "") {
            _putText(initialValue)
        }
    }

    onInitialValueChanged: {
        if (initialValue !== "" && !textInput.activeFocus)
            _putText(initialValue)
    }

    signal textChanged(string text)

    // Replaces the contents from code, for values the UI recomputes rather
    // than the user typing them. Does not raise textChanged.
    function setText(t) {
        _putText(t)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.c("#282828")
        border.color: root.invalid ? "#e53935" : (textInput.activeFocus ? "#00897b" : Theme.c("#969696"))
        border.width: 1
        radius: 11

        Text {
            id: placeholder
            anchors.fill: parent
            leftPadding: 10
            verticalAlignment: Text.AlignVCenter
            text: root.placeholderText
            font: textInput.font
            color: Theme.c("#4a4a4a")
            visible: textInput.text === "" && !textInput.activeFocus
        }

        TextInput {
            id: textInput
            anchors.fill: parent
            anchors.margins: 5
            leftPadding: 10
            rightPadding: 10
            verticalAlignment: Text.AlignVCenter
            color: Theme.c("#969696")
            font.pixelSize: 12
            font.family: montserrat.name
            font.bold: true
            selectByMouse: true

            onActiveFocusChanged: {
                if (activeFocus) {
                    selectAll()
                }
            }

            onTextChanged: {
                if (!root._settingFromCode)
                    root.textChanged(text)
            }
        }
    }
}