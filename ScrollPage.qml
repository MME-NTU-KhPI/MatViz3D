import QtQuick
import QtQuick.Controls

// ============================================================================
//  ScrollPage.qml -- lets a window's content be larger than the window.
//
//  The content is laid out at least minContentWidth x minContentHeight; when
//  the window is smaller than that (small laptop screen, a remote desktop in
//  a browser tab, a window that is not maximised) a scroll bar appears at the
//  bottom and/or on the right instead of the controls silently falling off
//  the edge. When the window is big enough the content simply fills it and no
//  scroll bar is shown.
//
//  Put the page's content inside as children and anchor it to `parent`
//  (the content item); it gets the full scrollable size.
// ============================================================================
Flickable {
    id: page

    property real minContentWidth: 0
    property real minContentHeight: 0

    readonly property bool needsVertical:   minContentHeight > height + 0.5
    readonly property bool needsHorizontal: minContentWidth  > width  + 0.5

    // The content is narrowed by a visible bar so the bar never covers it.
    contentWidth:  Math.max(width  - (needsVertical   ? vbar.width   : 0), minContentWidth)
    contentHeight: Math.max(height - (needsHorizontal ? hbar.height  : 0), minContentHeight)

    clip: true
    boundsBehavior: Flickable.StopAtBounds
    flickableDirection: Flickable.AutoFlickIfNeeded

    ScrollBar.vertical: ScrollBar {
        id: vbar
        policy: page.needsVertical ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        minimumSize: 0.05
    }
    ScrollBar.horizontal: ScrollBar {
        id: hbar
        policy: page.needsHorizontal ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        minimumSize: 0.05
    }
}
