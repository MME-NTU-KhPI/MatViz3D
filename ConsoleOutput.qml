import QtQuick 2.15
import QtQuick.Controls 2.15
import theme 1.0

Item {
    id: root

    // Colour per message type. Looked up in the delegate rather than stored
    // with the message, so already-printed lines follow a theme switch.
    function typeColor(type) {
        switch(type) {
            case "debug":    return Theme.c("#969696");
            case "info":     return Theme.c("#4fc3f7");
            case "warning":  return Theme.c("#ffb74d");
            case "critical": return Theme.c("#ff7a77");
            case "fatal":    return "#b71c1c";
            default:         return Theme.c("#969696");
        }
    }

    // Called from outside to append messages
    function appendMessage(type, text) {
        var prefix;
        switch(type) {
            case "debug":    prefix = "[DBG] ";  break;
            case "info":     prefix = "[INF] ";  break;
            case "warning":  prefix = "[WRN] ";  break;
            case "critical": prefix = "[CRT] ";  break;
            case "fatal":    prefix = "[FTL] ";  break;
            default:         prefix = "[LOG] ";  break;
        }

        messagesModel.append({
            "msgType": type,
            "msgPrefix": prefix,
            "msgText": text
        })

        // Auto-scroll to bottom
        Qt.callLater(() => listView.positionViewAtEnd())
    }

    function clear() {
        messagesModel.clear()
    }

    // Highlight numbers and booleans in a message string → returns RichText
    function highlightValues(text) {
        // Highlight booleans
        text = text.replace(/\b(true|false)\b/g,
            "<font color='" + (Theme.dark ? "#ce93d8" : "#8e24aa") + "'>$1</font>")

        // Highlight numbers (int and float)
        text = text.replace(/\b(\d+\.?\d*)\b/g,
            "<font color='" + (Theme.dark ? "#80cbc4" : "#00796b") + "'>$1</font>")

        return text
    }

    Connections {
        target: ConsoleLogger
        function onNewMessage(type, text) {
            root.appendMessage(type, text)
        }
        function onClearRequested() {
                root.clear()
        }
    }

    ListModel {
        id: messagesModel
    }

    ListView {
        id: listView
        anchors.fill: parent
        model: messagesModel
        clip: true
        spacing: 0

        ScrollBar.vertical: ScrollBar {
            policy: ScrollBar.AsNeeded
            contentItem: Rectangle {
                implicitWidth: 4
                implicitHeight: 100
                radius: 2
                color: Theme.c("#555555")
            }
        }

        delegate: Item {
            width: listView.width
            height: rowContent.implicitHeight

            Row {
                id: rowContent
                width: parent.width
                spacing: 4

                Text {
                    id: prefixText
                    text: msgPrefix
                    color: root.typeColor(msgType)
                    font.pixelSize: 12
                    font.family: montserrat.name
                    font.bold: true
                    verticalAlignment: Text.AlignVCenter
                }

                Text {
                    id: messageText
                    width: parent.width - prefixText.width - 4
                    text: root.highlightValues(msgText)
                    textFormat: Text.RichText
                    color: root.typeColor(msgType)
                    font.pixelSize: 12
                    font.family: montserrat.name
                    wrapMode: Text.WrapAnywhere
                    verticalAlignment: Text.AlignVCenter
                }
            }
        }
    }
}