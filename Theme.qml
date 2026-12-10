pragma Singleton
import QtQuick

// ============================================================================
//  Theme.qml -- the application-wide Dark/Light switch.
//
//  Registered from main.cpp as `import theme 1.0` -> `Theme`. `Theme.dark` is
//  the one source of truth: every window binds its Material.theme and its
//  colours to it, the switch on the right of the main menu bar flips it, and
//  main.cpp restores/saves it with QSettings so the choice survives a restart.
//
//  Most of the UI was written against a dark palette with literal colours.
//  Rather than invent a role name for every one of them, those literals are
//  wrapped as Theme.c("#282828"): in dark mode c() returns its argument
//  unchanged (so the dark theme is pixel-identical to what it was), in light
//  mode it returns the counterpart from `lightOf` below. Because c() reads
//  `dark`, any binding that calls it re-evaluates when the theme flips.
//  A literal that has no entry falls through unchanged in both themes, which
//  is what accent colours meant to look the same everywhere rely on.
// ============================================================================
QtObject {
    id: theme

    property bool dark: true

    // Background of the 3D view (OpenGLWidgetQML.backgroundColor). The dark
    // value is the historical renderer clear colour (0.21, 0.21, 0.21).
    readonly property color viewBackground: dark ? Qt.rgba(0.21, 0.21, 0.21, 1.0) : "#d6d8da"

    // A few named roles for new code.
    readonly property color windowBackground: c("#363636")
    readonly property color panel:            c("#282828")
    readonly property color panelTranslucent: c("#d1282828")
    readonly property color text:             c("#cfcece")
    readonly property color textStrong:       c("#d9d9d9")
    readonly property color textMuted:        c("#9e9e9e")
    readonly property color border:           c("#969696")
    readonly property color divider:          c("#3a3a3a")
    readonly property color accent:           "#00897b"

    // dark literal (lower case) -> light counterpart
    readonly property var lightOf: ({
        // window / panel backgrounds
        "#363636": "#dcdee0",
        "#282828": "#f4f4f4",
        "#80282828": "#e6f4f4f4",
        "#d1282828": "#ebf4f4f4",
        "#e6282828": "#f2f8f8f8",
        "#f2282828": "#f8f8f8f8",
        "#d9202020": "#eef6f6f6",
        "#202020": "#e8e8e8",
        "#1e1e1e": "#ffffff",
        "#1c1c1c": "#ffffff",
        "#161616": "#c4c4c4",
        "#262626": "#ececec",
        "#2a2a2a": "#e6e6e6",
        "#2f2f2f": "#e3e3e3",
        "#303030": "#e0e0e0",
        "#333333": "#d6d6d6",
        "#333":    "#d6d6d6",
        "#383838": "#d8d8d8",
        "#3a3a3a": "#d0d0d0",
        "#3c3c3c": "#c8c8c8",
        "#404040": "#c0c0c0",
        "#444444": "#bcbcbc",
        "#4a4a4a": "#b4b4b4",
        "#3d4d4a": "#cfe3df",
        "#33000000": "#22000000",
        "#22ffffff": "#14000000",
        "#40ffffff": "#30000000",
        "#50ffffff": "#40000000",

        // borders / muted strokes
        "#555":    "#a8a8a8",
        "#555555": "#a8a8a8",
        "#5a5a5a": "#a0a0a0",
        "#666666": "#8c8c8c",
        "#6a6a6a": "#7a7a7a",

        // text, from strongest to weakest
        "#ffffff": "#111111",
        "#e0e0e0": "#222222",
        "#d9d9d9": "#1e1e1e",
        "#d0d0d0": "#2e2e2e",
        "#cfcece": "#2a2a2a",
        "#c6c6c6": "#383838",
        "#9e9e9e": "#5c5c5c",
        "#969696": "#666666",
        "#888888": "#666666",
        "#8a8a8a": "#666666",
        "#808080": "#6a6a6a",
        "#7a7a7a": "#6e6e6e",
        "#a3a3a3": "#5e5e5e",
        "#949494": "#6a6a6a",
        "#707070": "#8a8a8a",

        // accents that are too pale on a light background
        "#4fc3f7": "#01579b",
        "#81c784": "#2e7d32",
        "#ffb74d": "#a14e00",
        "#e0a04a": "#8a5200",
        "#ef5350": "#c62828",
        "#3b1f1f": "#fdecea",   // background of the "not on the GPU" alert
        "#ff7a77": "#c62828",
        "#e57373": "#c62828",
        "#ef6f62": "#c62828",
        "#22c3a6": "#00796b",
        "#3322c3a6": "#3300796b",
        "#ff4444": "#d32f2f",
        "#44ff44": "#2e7d32",
        "#4488ff": "#1565c0",

        // the timeline "statistics" chip (blue-grey)
        "#1f2e38": "#dceaf3",
        "#273946": "#c9def0",
        "#18242c": "#b3d0e6",
        "#37474f": "#90a4ae",
        "#cbe4f2": "#0d3c5c"
    })

    function c(hex) {
        if (dark)
            return hex
        var key = String(hex).toLowerCase()
        var v = lightOf[key]
        return v !== undefined ? v : hex
    }
}
