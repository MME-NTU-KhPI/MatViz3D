import QtQuick
import QtQuick.Controls

// ============================================================================
//  ScrollMenu.qml -- a Menu that shows a real scroll bar when it is taller
//  than its window.
//
//  The stock menu already shrinks to the window, but only scrolls by wheel or
//  drag with a transient indicator, so on a small screen the bottom entries
//  (Texture editor, Material database, ...) just looked missing.
// ============================================================================
Menu {
    id: control

    contentItem: ListView {
        id: menuList
        implicitHeight: contentHeight
        model: control.contentModel
        interactive: Window.window ? contentHeight + control.topPadding + control.bottomPadding > Window.window.height : false
        clip: true
        currentIndex: control.currentIndex
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {
            policy: menuList.contentHeight > menuList.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }
    }
}
