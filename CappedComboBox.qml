import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

// ============================================================================
//  CappedComboBox.qml -- a ComboBox whose drop-down list never takes more
//  than `maxPopupFraction` of its window's height.
//
//  The stock Material popup grows to the full window height and only shows a
//  transient scroll *indicator*, so on a small screen (or a window not
//  maximised, e.g. a remote desktop in a browser) a long list such as the
//  field components ran off the bottom with no hint that more was there.
//  Here the list is capped (70 % of the window by default) and carries a
//  real scroll bar that is always visible whenever the list is longer than
//  the popup.
// ============================================================================
ComboBox {
    id: control

    property real maxPopupFraction: 0.7

    popup: Popup {
        y: control.height
        width: Math.max(control.width, implicitContentWidth + leftPadding + rightPadding)
        height: Math.min(contentItem.implicitHeight + topPadding + bottomPadding,
                         Math.max(80, (control.Window.height > 0 ? control.Window.height : 600) * control.maxPopupFraction))
        topMargin: 8
        bottomMargin: 8
        padding: 1
        topPadding: 4
        bottomPadding: 4

        Material.theme: control.Material.theme
        Material.accent: control.Material.accent

        contentItem: ListView {
            id: list
            clip: true
            implicitHeight: contentHeight
            model: control.popup.visible ? control.delegateModel : null
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {
                policy: list.contentHeight > list.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
            }
        }

        background: Rectangle {
            radius: 4
            color: control.Material.dialogColor
            border.color: control.Material.dividerColor
            border.width: 1
        }
    }
}
