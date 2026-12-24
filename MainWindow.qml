import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Controls.Material 2.15
import QtQuick.Layouts 1.15
import parameters 1.0

import OpenGLUnderQML 1.0
import theme 1.0

Window {
    id: mainWindow
    width: Math.min(1280, Screen.desktopAvailableWidth > 0 ? Screen.desktopAvailableWidth - 40 : 1280)
    height: Math.min(640, Screen.desktopAvailableHeight > 0 ? Screen.desktopAvailableHeight - 60 : 640)
    color: Theme.c("#363636")
    // Small on purpose: below the layout's own minimum (pageMinWidth x
    // pageMinHeight, see the ScrollPage below) the window gets scroll bars
    // instead of refusing to shrink, so it still fits a small laptop screen or
    // a remote desktop shown in a browser tab.
    minimumHeight: 420
    minimumWidth: 640
    readonly property int pageMinWidth: 1000
    readonly property int pageMinHeight: 640
    title: qsTr("MatViz3D")
    readonly property var generationController: mainWindowWrapper

    // The Data panel shows the generator (algorithm + parameters), the dataset
    // browser (rows of a dataset folder), the property selector (target
    // properties -> closest cells; these two share the cell panel on the right)
    // or the neural generator (target properties -> a cell decoded by the network).
    property int dataTab: 0
    readonly property bool datasetMode: dataTab > 0

    // The "Field view" card (and the tensor card under it) on the right.
    // Dataset cells carry no per-voxel fields: no field panel while browsing them.
    readonly property bool fieldPanelShown: !datasetMode
        && (stressAnalysisController.hasResult || (hdf5ProjectController.isOpen && hdf5ProjectController.loadSteps.length > 0))

    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Material.Teal

    FontLoader {
        id: inter
        source: "qrc:/fonts/Inter-VariableFont_opsz,wght.ttf"
    }

    FontLoader {
        id: montserrat
        source: "qrc:/fonts/Montserrat-Regular.ttf"
    }

    Loader {
        id: aboutLoader
        source: "AboutView.qml"
        active: false
    }

    Loader {
        id: statisticsLoader
        source: "StatisticsView.qml"
        active: false
    }

    Loader {
        id: materialdataLoader
        source: "MaterialDatabaseView.qml"
        active: false
    }

    Loader {
        id: stressAnalysisLoader
        source: "StressAnalysisView.qml"
        active: false
    }

    Loader
    {
        id: textureLoader
        source: "TextureView.qml"
        active: false
        onLoaded: item.visible = true
    }

    Connections {
        target: datasetBrowserController
        function onShowRequested() { openDatasetBrowser() }
    }

    function openDatasetBrowser() {
        mainWindow.dataTab = 1
        _itemData.visible = true
        checkData.checked = true
    }

    // --select <targets>: show the Selector tab and run that search once the dataset is read.
    Connections {
        target: propertySelectorController
        function onShowRequested(spec) {
            mainWindow.dataTab = 2
            _itemData.visible = true
            checkData.checked = true
            if (spec.console === 0) {          // more room for the panels (documentation shots)
                _itemConsole.visible = false
                checkConsole.checked = false
            }
            selectorPanel.applySpec(spec)
        }
    }

    // --neural <seed>: show the Neural tab and decode that code with the form as it stands.
    Connections {
        target: neuralGeneratorController
        function onShowRequested(seed) {
            mainWindow.dataTab = 3
            _itemData.visible = true
            checkData.checked = true
            neuralPanel.generate(seed)
        }
    }

    function openTextureEditor() {
        textureLoader.active = true
        if (textureLoader.item) {
            textureLoader.item.visible = true
            textureLoader.item.raise()
        }
    }

    // Action fields in the algorithm parameter panel do not know about windows;
    // they raise an id and this is where it becomes a window.
    Connections {
        target: schemaController
        function onActionTriggered(action) {
            if (action === "open_texture_editor")
                mainWindow.openTextureEditor()
        }
    }

    // Everything below lives in one scrollable page: when the window is
    // smaller than pageMinWidth x pageMinHeight, scroll bars appear at the
    // bottom and on the right instead of the controls falling off the edge.
    // Not interactive (no drag-to-scroll, no wheel): dragging and the wheel
    // belong to the 3D view; the page scrolls by its scroll bars.
    // (Content is intentionally not re-indented under it.)
    ScrollPage {
        id: pageScroll
        anchors.fill: parent
        interactive: false
        minContentWidth: mainWindow.pageMinWidth
        minContentHeight: mainWindow.pageMinHeight

    ColumnLayout {
            id: mainLayout
            anchors.fill: parent
            spacing: 0

        Rectangle {
            id: menuBar_rec
            Layout.fillWidth: true
            Layout.preferredHeight: 67
            color: Theme.c("#282828")

            RowLayout {
                id: mb_row
                anchors.fill: parent
                anchors.leftMargin: 40
                anchors.rightMargin: 40
                spacing: 15

                Item {
                    id: _item1_menuBar
                    Layout.preferredWidth: 88
                    Layout.preferredHeight: 49
                    Layout.alignment: Qt.AlignVCenter

                    Image {
                        id: iconMenu_img
                        width: 48
                        height: 48
                        source: "qrc:/img/iconMenu.png"
                        fillMode: Image.PreserveAspectFit
                        anchors.centerIn: parent
                    }
                }

                Item {
                    id: _item2_menuBar
                    Layout.preferredWidth: 83
                    Layout.preferredHeight: 49
                    Layout.alignment: Qt.AlignVCenter

                    // The label lives outside the MenuBar: Qt 6.8+ no longer draws a
                    // Text given as a MenuBar's contentItem on macOS.
                    Text {
                        id: menuFileText
                        text: qsTr("File")
                        font.pixelSize: 24
                        font.family: montserrat.name
                        color: Theme.c("#CFCECE")
                        horizontalAlignment: Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        anchors.centerIn: parent
                    }

                    MenuBar {
                        id: fileMenuBar
                        width: 43
                        height: 49
                        background: Rectangle {
                            color: "#00000000"
                            border.color: "#00000000"
                            border.width: 0
                            width: 43
                            height: 49
                        }

                        padding: 0
                        contentItem: Item { }

                        ScrollMenu {
                            id: fileMenu
                            title: qsTr("   ")
                            font.pixelSize: 14
                            font.family: inter.name

                            Action
                            {
                                text: qsTr("Save as PNG");
                                icon.source: "qrc:/img/fileMenu/save_png.svg"
                                onTriggered: exportController.saveAsImage(glWidget, _itemFieldView.legendVertical, _itemFieldView.visible)
                            }
                            Action
                            {
                                // One page of the figure's size; legend and axes as vectors, the model
                                // as an image or as polygons (screenshot settings: PDF model).
                                text: qsTr("Save as PDF");
                                icon.source: "qrc:/img/fileMenu/save_pdf.svg"
                                onTriggered: exportController.saveAsPdf(glWidget, _itemFieldView.legendVertical, _itemFieldView.visible)
                            }
                            Action
                            {
                                text: qsTr("Save as SVG");
                                icon.source: "qrc:/img/fileMenu/save_svg.svg"
                                onTriggered: exportController.saveAsVectorSVG(glWidget)
                            }
                            Action
                            {
                                // The screenshot (legend, axes, DPI, width) in an SVG of its size in mm.
                                text: qsTr("Save as SVG (image)");
                                icon.source: "qrc:/img/fileMenu/save_svg.svg"
                                onTriggered: exportController.saveAsSVG(glWidget)
                            }
                            Action
                            {
                                text: qsTr("Make screenshot");
                                icon.source: "qrc:/img/fileMenu/make_screenshot.svg"
                                onTriggered: exportController.copyToClipboard(glWidget, _itemFieldView.legendVertical, _itemFieldView.visible)
                            }
                            MenuSeparator { }
                            Action
                            {
                                text: qsTr("Export to wrl");
                                icon.source: "qrc:/img/fileMenu/export_wrl.svg"
                                onTriggered: exportController.exportToVRML()
                            }
                            Action
                            {
                                text: qsTr("Export to csv");
                                icon.source: "qrc:/img/fileMenu/export_csv.svg"
                                onTriggered: exportController.exportToCSV()
                            }
                            Action
                            {
                                text: qsTr("Save as HDF5");
                                icon.source: "qrc:/img/fileMenu/save_hdf5.svg"
                                onTriggered: exportController.exportToHDF5()
                            }
                            Action
                            {
                                text: qsTr("Open project");
                                icon.source: "qrc:/img/fileMenu/open_project.svg"
                                onTriggered: hdf5ProjectController.openFileDialog()
                            }
                            Action
                            {
                                text: qsTr("Dataset browser");
                                icon.source: "qrc:/img/fileMenu/open_project.svg"
                                onTriggered: openDatasetBrowser()
                            }
                            MenuSeparator { }
                            Action {
                                text: qsTr("Estimate stresses")
                                icon.source: "qrc:/img/fileMenu/estimate_stresses.svg"
                                onTriggered: {
                                    stressAnalysisLoader.active = true;
                                    stressAnalysisLoader.item.visible = true;
                                }
                            }

                            Action {
                                text: qsTr("Texture Editor")
                                icon.source: "qrc:/img/fileMenu/grain_generator.svg"
                                onTriggered: {
                                    textureLoader.active = true
                                    if (textureLoader.item)
                                        textureLoader.item.visible = true
                                }
                            }

                            Action {
                                text: qsTr("Edit material data")
                                icon.source: "qrc:/img/fileMenu/edit_material_data.svg"
                                onTriggered: {
                                    materialdataLoader.active = true;
                                    materialdataLoader.item.visible = true;
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: hoverMenuFileText
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: menuFileText.font.weight = Font.Bold;
                        onExited: menuFileText.font.weight = Font.Normal;

                        onClicked: {
                            fileMenu.open()
                        }
                    }
                }

                Item {
                    id: _item3_menuBar
                    Layout.preferredWidth: 140
                    Layout.preferredHeight: 49
                    Layout.alignment: Qt.AlignVCenter

                    // The label lives outside the MenuBar: Qt 6.8+ no longer draws a
                    // Text given as a MenuBar's contentItem on macOS.
                    Text {
                        id: menuWindowText
                        text: qsTr("Window")
                        font.pixelSize: 24
                        font.family: montserrat.name
                        color: Theme.c("#CFCECE")
                        horizontalAlignment: Text.AlignLeft
                        verticalAlignment: Text.AlignVCenter
                        anchors.centerIn: parent
                    }

                    MenuBar {
                        id: windowMenuBar
                        width: 88
                        height: 49
                        background: Rectangle {
                            color: "#00000000"
                            border.color: "#00000000"
                            border.width: 0
                            width: 88
                            height: 49
                        }

                        padding: 0
                        contentItem: Item { }

                        ScrollMenu {
                            id: windowMenu
                            title: qsTr("   ")
                            font.pixelSize: 16
                            font.family: montserrat.name

                            MenuItem {
                                id: checkAll
                                text: qsTr("All")
                                checkable: true
                                checked: true
                                onTriggered: {
                                    checkConsole.checked = checked;
                                    checkData.checked = checked;
                                    checkToolBar.checked = checked;
                                    checkLoadStep.checked = checked;
                                    checkConsole.triggered();
                                    checkData.triggered();
                                    checkToolBar.triggered();
                                    checkLoadStep.triggered();
                                }
                            }
                            MenuItem { id: checkConsole; text: qsTr("Console"); checkable: true; checked: true; onTriggered: { _itemConsole.visible = checked; if (!checked) checkAll.checked = false; } }
                            MenuItem { id: checkData; text: qsTr("Data"); checkable: true; checked: true; onTriggered: { _itemData.visible = checked; if (!checked) checkAll.checked = false; } }
                            MenuItem { id: checkToolBar; text: qsTr("Tool Bar"); checkable: true; checked: true; onTriggered: { _itemToolBar.visible = checked; if (!checked) checkAll.checked = false; } }
                            MenuItem {
                                id: checkLoadStep
                                text: qsTr("Load Step Control")
                                checkable: true
                                checked: true
                                onTriggered: {
                                    if (!checked) checkAll.checked = false;
                                }
                            }
                        }
                    }

                    MouseArea {
                        id: hoverMenuWindowText
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onEntered: menuWindowText.font.weight = Font.Bold;
                        onExited: menuWindowText.font.weight = Font.Normal;

                        onClicked: {
                            windowMenu.open()
                        }
                    }
                }

                Item {
                    id: _item4_menuBar
                    Layout.preferredWidth: 146
                    Layout.preferredHeight: 49
                    Layout.alignment: Qt.AlignVCenter

                    Button {
                        id: buttonStatistics
                        x: 0
                        y: 0
                        width: 95
                        height: parent.height
                        text: qsTr("Statistics")

                        background: Rectangle {
                            id: buttonStatisticsBackground
                            width: 109
                            height: 49
                            color: "transparent"
                            border.color: "transparent"
                            border.width: 1

                            MouseArea {
                                id: hoverButtonStatistics
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: buttonStatisticsText.font.weight = Font.Bold;
                                onExited: buttonStatisticsText.font.weight = Font.Normal;
                            }
                        }

                        contentItem: Text {
                            id: buttonStatisticsText
                            text: buttonStatistics.text
                            font.pixelSize: 24
                            font.family: montserrat.name
                            color: Theme.c("#CFCECE")
                            horizontalAlignment: Text.AlignLeft
                            verticalAlignment: Text.AlignVCenter
                            anchors {
                                left: parent.left
                                leftMargin: 1
                                verticalCenter: parent.verticalCenter
                            }
                        }

                        onClicked: {
                            statisticsController.analyze()
                            statisticsLoader.active = true;
                            statisticsLoader.item.visible = true;
                        }
                    }
                }

                Item {
                    id: _item5_menuBar
                    Layout.preferredWidth: 115
                    Layout.preferredHeight: 49
                    Layout.alignment: Qt.AlignVCenter

                    Button {
                        id: buttonAbout
                        x: 0
                        y: 0
                        width: 75
                        height: parent.height
                        text: qsTr("About")

                        background: Rectangle {
                            id: buttonAboutBackground
                            width: 75
                            height: 49
                            color: "transparent"
                            border.color: "transparent"
                            border.width: 1

                            MouseArea {
                                id: hoverButtonAbout
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onEntered: buttonAboutText.font.weight = Font.Bold;
                                onExited: buttonAboutText.font.weight = Font.Normal;
                            }
                        }

                        contentItem: Text {
                            id: buttonAboutText
                            text: buttonAbout.text
                            font.pixelSize: 24
                            font.family: montserrat.name
                            color: Theme.c("#CFCECE")
                            horizontalAlignment: Text.AlignLeft
                            verticalAlignment: Text.AlignVCenter
                            anchors {
                                left: parent.left
                                leftMargin: 1
                                verticalCenter: parent.verticalCenter
                            }
                        }

                        onClicked: {
                            aboutLoader.active = true;
                            aboutLoader.item.visible = true;
                        }
                    }
                }

                Item {
                    Layout.fillWidth: true
                }

                // Dark / Light theme switch (Theme.qml; remembered between runs).
                Row {
                    id: themeSwitchRow
                    Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
                    Layout.rightMargin: 10
                    spacing: 2

                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\u2600"            // ☀
                        font.pixelSize: 18
                        color: Theme.dark ? Theme.c("#a3a3a3") : "#e0a000"
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Theme.dark = false
                        }
                    }
                    Switch {
                        id: themeSwitch
                        anchors.verticalCenter: parent.verticalCenter
                        checked: Theme.dark
                        onToggled: Theme.dark = checked
                        ToolTip.visible: hovered
                        ToolTip.delay: 400
                        ToolTip.text: Theme.dark ? qsTr("Dark theme (click for light)") : qsTr("Light theme (click for dark)")
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "\u263E"            // ☾
                        font.pixelSize: 18
                        color: Theme.dark ? "#4db6ac" : Theme.c("#a3a3a3")
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: Theme.dark = true
                        }
                    }
                }

                Text {
                    id: _text_menuBar
                    Layout.alignment: Qt.AlignVCenter | Qt.AlignRight
                    color: "#00897b"
                    textFormat: Text.RichText
                    text: qsTr("MatViz<span style='color: #00564D;'>3D</span>")
                    font.pixelSize: 36
                    font.styleName: "Bold"
                    font.family: inter.name
                }
            }
        }

        Item {
            id: workspaceArea
            Layout.fillWidth: true
            Layout.fillHeight: true

            OpenGLWidgetQML {
                id: glWidget
                anchors.fill: parent
                backgroundColor: Theme.viewBackground

                // Axis labels for the corner triad. Positions come from
                // glWidget, which projects the triad's own MVP -- anchors
                // would only pin them to a fixed corner, not to the axes.
                Item {
                    id: axisLabelOverlay
                    objectName: "axisLabelOverlay"
                    anchors.fill: parent

                    Text {
                        text: "X"
                        color: Theme.c("#FF4444")
                        font.pixelSize: 14
                        font.bold: true
                        x: glWidget.axisLabelX.x - width / 2
                        y: glWidget.axisLabelX.y - height / 2
                    }
                    Text {
                        text: "Y"
                        color: Theme.c("#44FF44")
                        font.pixelSize: 14
                        font.bold: true
                        x: glWidget.axisLabelY.x - width / 2
                        y: glWidget.axisLabelY.y - height / 2
                    }
                    Text {
                        text: "Z"
                        color: Theme.c("#4488FF")
                        font.pixelSize: 14
                        font.bold: true
                        x: glWidget.axisLabelZ.x - width / 2
                        y: glWidget.axisLabelZ.y - height / 2
                    }
                }
            }

            MouseArea {
                preventStealing: false
                propagateComposedEvents: true
                anchors.fill: parent
                hoverEnabled: true
                onPressed: (mouse) => {
                    glWidget.forceActiveFocus()
                    console.log("Force Active focus")
                    mouse.accepted = false
                }
            }

            Keys.onPressed: (event) => {
                console.log("Key pressed:", event.key, "Text:", event.text)
                if (event.key === Qt.Key_D && (event.modifiers & Qt.AltModifier)) {
                    glWidget.toggleDebugMode()
                }
                if (event.key === Qt.Key_D && (event.modifiers & Qt.ControlModifier)) {
                    glWidget.toggleFaceCulling()
                }
            }

            Item {
                id: _itemData
                // Anchored top-to-bottom rather than given a fixed height: the
                // parameter ScrollView below is the fillHeight item, so every
                // extra pixel of window height goes to the parameter list.
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.left: parent.left
                anchors.margins: 20
                width: mainWindow.datasetMode ? (mainWindow.width < 1440 ? 340 : 400)
                                              : (mainWindow.width < 1250 ? 310 : 350)
                visible: true

                Rectangle {
                    // Nearly opaque on the Dataset tab: the 3D axes would show through the list.
                    color: mainWindow.datasetMode ? Theme.c("#F2282828") : Theme.c("#d1282828")
                    radius: 13
                    anchors.fill: parent

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 0

                        RowLayout {
                            id: tabRow
                            // The four names have to fit the narrowest panel (310 px): a row wider
                            // than the panel widens every page under it past the panel's background.
                            readonly property bool narrow: _itemData.width < 330
                            Layout.fillWidth: true
                            Layout.preferredHeight: 32
                            Layout.leftMargin: 29
                            Layout.rightMargin: 16
                            Layout.topMargin: 10
                            spacing: 0

                            // Four pages: the generator, the dataset browser, the property selector and the neural generator.
                            Repeater {
                                model: [qsTr("Generator"), qsTr("Dataset"), qsTr("Selector"), qsTr("Neural")]
                                delegate: Text {
                                    required property int index
                                    required property string modelData
                                    readonly property bool active: index === mainWindow.dataTab
                                    Layout.rightMargin: tabRow.narrow ? 8 : 12
                                    text: modelData
                                    color: active ? Theme.c("#d9d9d9") : Theme.c("#a3a3a3")
                                    font.pixelSize: tabRow.narrow ? 13 : 14
                                    font.family: montserrat.name
                                    font.underline: active
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: mainWindow.dataTab = parent.index
                                    }
                                }
                            }
                            Item { Layout.fillWidth: true }

                            Image {
                                source: "qrc:/img/closeData.png"
                                Layout.preferredWidth: 10
                                Layout.preferredHeight: 10
                                fillMode: Image.PreserveAspectFit

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: {
                                        _itemData.visible = false
                                        checkData.checked = false
                                        checkAll.checked = false
                                    }
                                }
                            }
                        }

                        ColumnLayout {
                            id: generatorPage
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            spacing: 0
                            visible: !mainWindow.datasetMode

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 70

                            Column {
                                anchors.centerIn: parent
                                spacing: 10

                                Text {
                                    color: Theme.c("#c6c6c6")
                                    text: qsTr("Algorithm:")
                                    font.pixelSize: 20
                                    font.styleName: "Bold"
                                    font.family: inter.name
                                }

                                CappedComboBox {
                                    id: comboBox
                                    width: 224
                                    height: 28
                                    leftPadding: 10
                                    font.pointSize: 10
                                    font.family: montserrat.name
                                    editable: true
                                    currentIndex: -1
                                    displayText: currentIndex === -1 ? "---" : currentText
                                    background: Rectangle {
                                        color: Theme.c("#282828")
                                        radius: 11
                                        border.color: Theme.c("#969696")
                                    }
                                    // The registry is the list: an algorithm
                                    // that self-registers shows up here with
                                    // no edit to this file.
                                    model: schemaController.algorithmNames
                                    Connections {
                                        target: Parameters
                                        function onAlgorithmChanged() {
                                            var idx = comboBox.find(Parameters.algorithm)
                                            if (idx !== -1) comboBox.currentIndex = idx
                                        }
                                    }
                                    function applySelection(index) {
                                        if (index !== -1) {
                                            Qt.callLater(() => {
                                                Parameters.setAlgorithm(currentText)
                                                schemaController.onAlgorithmSelected(currentText)
                                            })
                                        }
                                    }
                                    onActivated: applySelection(currentIndex)
                                    onAccepted: {
                                        // Typing is a filter over the registry,
                                        // not a way to invent an algorithm the
                                        // factory cannot build.
                                        var idx = find(editText)
                                        if (idx === -1) {
                                            editText = currentIndex === -1 ? "" : currentText
                                        } else {
                                            currentIndex = idx
                                            applySelection(idx)
                                        }
                                    }
                                }
                            }
                        }

                        ScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 20
                            Layout.rightMargin: 20
                            clip: true
                            contentWidth: availableWidth
                            // Always visible while the list is longer than
                            // the panel, so it is obvious there is more below.
                            ScrollBar.vertical.policy: contentHeight > height ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                            // The seed block scrolls together with the algorithm's parameters.
                            Column {
                                width: parent.width
                                bottomPadding: 10

                                DynamicParamBlock {
                                    id: dataParamsBlock
                                    width: parent.width
                                }

                                // Placement of the initial crystallization seeds.
                                // Composite builds its fibers on a lattice and has none.
                                Item {
                                    width: parent.width
                                    height: visible ? seedColumn.implicitHeight + 10 : 0
                                    visible: comboBox.currentIndex !== -1 && Parameters.algorithm !== "Composite"

                                    Column {
                                        id: seedColumn
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        anchors.top: parent.top
                                        anchors.topMargin: 10
                                        width: 224
                                        spacing: 6

                                        Text {
                                            text: qsTr("Seed distribution:")
                                            color: Theme.c("#c6c6c6")
                                            font.pixelSize: 18
                                            font.styleName: "Bold"
                                            font.family: inter.name
                                        }

                                        CappedComboBox {
                                            id: seedMethodCombo
                                            width: 224
                                            height: 28
                                            leftPadding: 10
                                            font.pointSize: 10
                                            font.family: montserrat.name
                                            // Index == Parameters.SeedMethod value
                                            model: [qsTr("Random"), qsTr("Sobol")]
                                            currentIndex: Parameters.seed_method
                                            background: Rectangle {
                                                color: Theme.c("#282828"); radius: 11; border.color: Theme.c("#969696")
                                            }
                                            onActivated: (index) => Parameters.setSeedMethod(index)
                                        }

                                        Text {
                                            visible: Parameters.seed_method === Parameters.Sobol
                                            topPadding: 6
                                            text: qsTr("Dispersion σ:")
                                            color: Theme.c("#c6c6c6")
                                            font.pixelSize: 18
                                            font.styleName: "Bold"
                                            font.family: inter.name
                                        }

                                        // Integer SpinBox in hundredths: 0..100 step 5 == 0..1 step 0.05
                                        SpinBox {
                                            id: seedSigmaSpin
                                            visible: Parameters.seed_method === Parameters.Sobol
                                            width: 224
                                            height: 28
                                            from: 0
                                            to: 100
                                            stepSize: 5
                                            editable: true
                                            font.pointSize: 10
                                            font.family: montserrat.name
                                            value: Math.round(Parameters.seed_sigma * 100)
                                            validator: DoubleValidator { bottom: 0.0; top: 1.0; decimals: 2 }
                                            textFromValue: (value, locale) => (value / 100).toFixed(2)
                                            valueFromText: (text, locale) => Math.round(parseFloat(text.replace(",", ".")) * 100)
                                            onValueModified: Parameters.setSeedSigma(value / 100)
                                            background: Rectangle {
                                                color: Theme.c("#282828"); radius: 11; border.color: Theme.c("#969696")
                                            }

                                            hoverEnabled: true
                                            ToolTip.visible: hovered
                                            ToolTip.text: qsTr("0 = most uniform grains, 1 ≈ random")
                                        }
                                    }
                                }
                            }
                        }

                        Item {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 80

                            Button {
                                id: start_button
                                width: 105
                                height: 50
                                anchors.centerIn: parent
                                text: qsTr("START")

                                background: Rectangle {
                                    id: buttonBackground2
                                    radius: 12
                                    color: startHover.containsMouse ? Theme.c("#3a3a3a") : Theme.c("#282828")
                                    border.color: Theme.c("#969696")
                                    border.width: 1

                                    MouseArea {
                                        id: startHover
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                    }
                                }
                                contentItem: Text {
                                    text: start_button.text
                                    font.pixelSize: 20
                                    font.family: inter.name
                                    font.bold: true
                                    color: Theme.c("#CFCECE")
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                }

                                onClicked: {
                                    if (comboBox.currentIndex === -1) return
                                    mainWindow.generationController.onStartButton()
                                }
                            }
                        }
                        }

                        DatasetBrowserPanel {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 16
                            Layout.rightMargin: 16
                            Layout.topMargin: 6
                            Layout.bottomMargin: 14
                            visible: mainWindow.dataTab === 1
                            fontSans: inter.name
                            fontTitle: montserrat.name
                        }

                        PropertySelectorPanel {
                            id: selectorPanel
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 16
                            Layout.rightMargin: 16
                            Layout.topMargin: 6
                            Layout.bottomMargin: 14
                            visible: mainWindow.dataTab === 2
                            fontSans: inter.name
                            fontTitle: montserrat.name
                            // Same as "Reproduce Geometry" in the HDF5 view, then show the generator.
                            onGeneratorRequested: if (hdf5ProjectController.reproduceGeometry()) mainWindow.dataTab = 0
                        }

                        NeuralGeneratorPanel {
                            id: neuralPanel
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            Layout.leftMargin: 16
                            Layout.rightMargin: 16
                            Layout.topMargin: 6
                            Layout.bottomMargin: 14
                            visible: mainWindow.dataTab === 3
                            fontSans: inter.name
                            fontTitle: montserrat.name
                        }
                    }
                }
            }

            // Dataset and Selector tabs: the selected cell's parameters, full height on the
            // right, where the field panel sits otherwise (hidden for dataset cells).
            Item {
                id: _itemCellDetails
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                anchors.margins: 20
                width: mainWindow.width < 1440 ? 330 : 420
                visible: (mainWindow.dataTab === 1 || mainWindow.dataTab === 2) && _itemData.visible

                Rectangle {
                    color: Theme.c("#F2282828")
                    radius: 13
                    anchors.fill: parent

                    DatasetCellPanel {
                        anchors.fill: parent
                        anchors.leftMargin: 18
                        anchors.rightMargin: 14
                        anchors.topMargin: 14
                        anchors.bottomMargin: 14
                        fontSans: inter.name
                        fontTitle: montserrat.name
                    }
                }
            }

            Item {
                id: _itemToolBar
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                // Centred in the free strip between the Data panel and whatever is on
                // the right (the cell panel on the Dataset tab, the field-view column
                // after a stress run); never closer than 12 px to the left one.
                readonly property real freeLeft: _itemData.visible ? _itemData.x + _itemData.width + 12 : 0
                readonly property real freeRight: _itemCellDetails.visible ? _itemCellDetails.x - 12
                                                : _rightPanelScroll.visible ? _rightPanelScroll.x - 12
                                                : parent.width
                anchors.horizontalCenterOffset: Math.max(freeLeft + width / 2, (freeLeft + freeRight) / 2) - parent.width / 2
                anchors.margins: 20
                // As wide as its icons really are (they overflowed a fixed 450 px).
                width: Math.max(450, toolBarRow.implicitWidth)
                height: 26
                visible: true

                RowLayout {
                    id: toolBarRow
                    anchors.fill: parent
                    spacing: 15

                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        property bool widgetsHidden: false
                        source: widgetsHidden ? "qrc:/img/toolBar/viewIconHidden.svg" : "qrc:/img/toolBar/viewIcon.svg"
                        fillMode: Image.PreserveAspectFit

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Toggle sidebar panels")
                            onClicked: {
                                parent.widgetsHidden = !parent.widgetsHidden
                                _itemData.visible = !parent.widgetsHidden
                                _itemConsole.visible = !parent.widgetsHidden
                                checkData.checked = !parent.widgetsHidden
                                checkConsole.checked = !parent.widgetsHidden
                                checkAll.checked = !parent.widgetsHidden
                            }
                        }
                    }

                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        source: "qrc:/img/toolBar/saveIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        MouseArea { 
                            anchors.fill: parent; 
                            cursorShape: Qt.PointingHandCursor; 
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Export structure to HDF5")
                            onClicked: exportController.exportToHDF5(); 
                        }
                    }

                    Item {
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 26

                        Image {
                            id: gifToggle
                            objectName: "gifToggle"
                            width: 26
                            height: 26
                            readonly property bool isActive: Parameters.isGifRecording
                            source: isActive ? "qrc:/img/toolBar/gifIcon_on.svg" : "qrc:/img/toolBar/gifIcon_off.svg"
                            fillMode: Image.PreserveAspectFit
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Record the next generation as a GIF")
                                onClicked: Parameters.setIsGifRecording(!gifToggle.isActive)
                            }
                        }

                        MouseArea {
                            id: gifArrow
                            objectName: "gifArrow"
                            anchors.right: parent.right
                            width: 15
                            height: 26
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse && !gifPopup.visible
                            ToolTip.delay: 500
                            ToolTip.text: qsTr("GIF recording settings")
                            onClicked: gifPopup.visible ? gifPopup.close() : gifPopup.open()

                            Canvas {
                                anchors.centerIn: parent
                                width: 8
                                height: 5
                                readonly property color stroke: gifArrow.containsMouse || gifPopup.visible
                                                                ? Theme.accent : Theme.text
                                onStrokeChanged: requestPaint()
                                onPaint: {
                                    const ctx = getContext("2d")
                                    ctx.reset()
                                    ctx.beginPath()
                                    ctx.moveTo(1, 1)
                                    ctx.lineTo(4, 4)
                                    ctx.lineTo(7, 1)
                                    ctx.strokeStyle = stroke
                                    ctx.lineWidth = 1.5
                                    ctx.lineCap = "round"
                                    ctx.lineJoin = "round"
                                    ctx.stroke()
                                }
                            }

                            GifSettingsPopup {
                                id: gifPopup
                                controller: mainWindow.generationController
                                font.family: montserrat.name
                            }
                        }
                    }

                    Item {
                        id: screenshotGroup
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 42
                        Layout.preferredHeight: 26

                        Row {
                            anchors.fill: parent
                            spacing: 1

                            Item {
                                width: 26
                                height: 26

                                Image {
                                    anchors.fill: parent
                                    source: "qrc:/img/toolBar/screenIcon.svg"
                                    fillMode: Image.PreserveAspectFit
                                    scale: 1.2
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Copy screenshot to clipboard")
                                    onClicked: exportController.copyToClipboard(glWidget, _itemFieldView.legendVertical, _itemFieldView.visible)
                                }
                            }

                            Item {
                                id: screenshotDropdownBtn
                                width: 15
                                height: 26

                                Canvas {
                                    // Repaint on a theme switch: the colours are read in onPaint.
                                    readonly property bool themeDark: Theme.dark
                                    onThemeDarkChanged: requestPaint()
                                    id: dropdownChevron
                                    anchors.centerIn: parent
                                    width: 8
                                    height: 5
                                    onPaint: {
                                        var ctx = getContext("2d");
                                        ctx.reset();
                                        ctx.beginPath();
                                        ctx.moveTo(1, 1);
                                        ctx.lineTo(4, 4);
                                        ctx.lineTo(7, 1);
                                        ctx.strokeStyle = (screenshotDropdownArea.containsMouse || screenshotPopup.visible) ? "#00897b" : Theme.c("#CFCECE");
                                        ctx.lineWidth = 1.5;
                                        ctx.lineCap = "round";
                                        ctx.lineJoin = "round";
                                        ctx.stroke();
                                    }
                                }

                                MouseArea {
                                    id: screenshotDropdownArea
                                    anchors.fill: parent
                                    cursorShape: Qt.PointingHandCursor
                                    hoverEnabled: true
                                    ToolTip.visible: containsMouse
                                    ToolTip.text: qsTr("Screenshot settings")
                                    onEntered: dropdownChevron.requestPaint()
                                    onExited: dropdownChevron.requestPaint()
                                    onClicked: screenshotPopup.visible ? screenshotPopup.close() : screenshotPopup.open()
                                }
                            }
                        }

                        Popup {
                            id: screenshotPopup
                            x: (screenshotGroup.width - width) / 2
                            y: screenshotGroup.height + 8
                            width: 210
                            padding: 10
                            modal: false
                            focus: false
                            closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape
                            onVisibleChanged: dropdownChevron.requestPaint()

                            background: Rectangle {
                                color: Theme.c("#E6282828")
                                radius: 8
                                border.color: Theme.c("#5A5A5A")
                                border.width: 1
                            }

                            contentItem: Column {
                                spacing: 4

                                CheckBox {
                                    id: autoCropCheck
                                    text: qsTr("Auto-crop empty borders")
                                    checked: exportController.autoCrop
                                    font.family: montserrat.name
                                    font.pixelSize: 11
                                    spacing: 8
                                    padding: 4
                                    hoverEnabled: true

                                    indicator: Rectangle {
                                        implicitWidth: 15
                                        implicitHeight: 15
                                        x: autoCropCheck.leftPadding
                                        anchors.verticalCenter: parent.verticalCenter
                                        radius: 3
                                        color: autoCropCheck.checked ? "#00897b" : (autoCropCheck.hovered ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                        border.color: autoCropCheck.checked ? "#00897b" : (autoCropCheck.hovered ? Theme.c("#808080") : Theme.c("#555555"))
                                        border.width: 1.5

                                        Text {
                                            anchors.centerIn: parent
                                            text: "✓"
                                            font.pixelSize: 10
                                            font.bold: true
                                            color: "#ffffff"
                                            visible: autoCropCheck.checked
                                        }
                                    }

                                    contentItem: Text {
                                        text: autoCropCheck.text
                                        font: autoCropCheck.font
                                        color: autoCropCheck.hovered ? Theme.c("#ffffff") : Theme.c("#d0d0d0")
                                        verticalAlignment: Text.AlignVCenter
                                        leftPadding: autoCropCheck.indicator.width + autoCropCheck.spacing
                                    }

                                    onToggled: exportController.autoCrop = checked
                                }

                                // Background and overlay style: two small segmented rows.
                                // Auto keeps the old defaults (Save on the theme, Copy on white;
                                // labels dark on the theme, light otherwise).
                                Repeater {
                                    model: [
                                        { title: qsTr("Resolution"), prop: "resolution",
                                          items: [qsTr("Screen"), "150", "300", "600"],
                                          tips: [qsTr("The screen's own pixels"), qsTr("150 DPI"),
                                                 qsTr("300 DPI: print"), qsTr("600 DPI: line art, large prints")] },
                                        { title: qsTr("Background"), prop: "background",
                                          items: [qsTr("Auto"), qsTr("Theme"), qsTr("White"), qsTr("None")],
                                          tips: [qsTr("Save: theme colour, Copy: white"), qsTr("The 3D view's background colour"),
                                                 qsTr("White background"), qsTr("Transparent background (PNG with alpha)")] },
                                        { title: qsTr("PDF model"), prop: "pdfModel",
                                          items: [qsTr("Image"), qsTr("Vector")],
                                          tips: [qsTr("The rendered model as an image; legend and axes are vectors"),
                                                 qsTr("Every visible voxel face as a polygon: scales without limit, large files for big cells")] },
                                        { title: qsTr("Legend and axes"), prop: "overlayStyle",
                                          items: [qsTr("Auto"), qsTr("Light"), qsTr("Dark")],
                                          tips: [qsTr("Dark on the theme background, light on white or transparent"),
                                                 qsTr("Light card, dark text: for a white page"),
                                                 qsTr("Dark card, light text: for a dark slide")] }
                                    ]

                                    delegate: Column {
                                        id: optionGroup
                                        required property var modelData
                                        spacing: 3
                                        topPadding: 4
                                        leftPadding: 4

                                        Text {
                                            text: optionGroup.modelData.title
                                            font.family: montserrat.name
                                            font.pixelSize: 11
                                            color: Theme.c("#d0d0d0")
                                        }

                                        Row {
                                            spacing: 2
                                            Repeater {
                                                model: optionGroup.modelData.items
                                                delegate: Rectangle {
                                                    id: segment
                                                    required property int index
                                                    required property string modelData
                                                    readonly property bool selected:
                                                        exportController[optionGroup.modelData.prop] === index
                                                    width: (186 - 2 * (optionGroup.modelData.items.length - 1))
                                                           / optionGroup.modelData.items.length
                                                    height: 22
                                                    radius: 4
                                                    color: selected ? "#00897b" : (segmentArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                                    border.color: selected ? "#00897b" : Theme.c("#555555")
                                                    border.width: 1

                                                    Text {
                                                        anchors.centerIn: parent
                                                        text: segment.modelData
                                                        font.family: montserrat.name
                                                        font.pixelSize: 10
                                                        color: segment.selected ? "#ffffff" : (segmentArea.containsMouse ? Theme.c("#ffffff") : Theme.c("#d0d0d0"))
                                                    }

                                                    MouseArea {
                                                        id: segmentArea
                                                        anchors.fill: parent
                                                        hoverEnabled: true
                                                        cursorShape: Qt.PointingHandCursor
                                                        ToolTip.visible: containsMouse
                                                        ToolTip.delay: 500
                                                        ToolTip.text: optionGroup.modelData.tips[segment.index]
                                                        onClicked: exportController[optionGroup.modelData.prop] = segment.index
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }

                                // Physical width: the model is scaled to it and the legend
                                // and axis labels keep their size in points.
                                Column {
                                    spacing: 3
                                    topPadding: 4
                                    leftPadding: 4

                                    Text {
                                        text: exportController.widthCm > 0
                                              ? qsTr("Width: %1 cm at %2 DPI").arg(exportController.widthCm)
                                                    .arg(exportController.resolution > 0 ? exportController.dpi : 96)
                                              : qsTr("Width: as the view")
                                        font.family: montserrat.name
                                        font.pixelSize: 11
                                        color: Theme.c("#d0d0d0")
                                    }

                                    Row {
                                        spacing: 2
                                        Repeater {
                                            model: [
                                                { label: qsTr("View"),  cm: 0,    tip: qsTr("The size of the 3D view") },
                                                { label: "8.5 cm",      cm: 8.5,  tip: qsTr("One journal column") },
                                                { label: "17 cm",       cm: 17,   tip: qsTr("Full page width") }
                                            ]
                                            delegate: Rectangle {
                                                id: widthSegment
                                                required property var modelData
                                                readonly property bool selected: exportController.widthCm === modelData.cm
                                                width: 46
                                                height: 22
                                                radius: 4
                                                color: selected ? "#00897b" : (widthSegmentArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                                border.color: selected ? "#00897b" : Theme.c("#555555")
                                                border.width: 1

                                                Text {
                                                    anchors.centerIn: parent
                                                    text: widthSegment.modelData.label
                                                    font.family: montserrat.name
                                                    font.pixelSize: 10
                                                    color: widthSegment.selected ? "#ffffff" : (widthSegmentArea.containsMouse ? Theme.c("#ffffff") : Theme.c("#d0d0d0"))
                                                }

                                                MouseArea {
                                                    id: widthSegmentArea
                                                    anchors.fill: parent
                                                    hoverEnabled: true
                                                    cursorShape: Qt.PointingHandCursor
                                                    ToolTip.visible: containsMouse
                                                    ToolTip.delay: 500
                                                    ToolTip.text: widthSegment.modelData.tip
                                                    onClicked: exportController.widthCm = widthSegment.modelData.cm
                                                }
                                            }
                                        }

                                        TextField {
                                            id: widthField
                                            width: 42
                                            height: 22
                                            padding: 2
                                            horizontalAlignment: TextInput.AlignHCenter
                                            font.family: montserrat.name
                                            font.pixelSize: 10
                                            color: Theme.c("#ffffff")
                                            placeholderText: qsTr("cm")
                                            placeholderTextColor: Theme.c("#808080")
                                            validator: DoubleValidator { bottom: 0; top: 100; decimals: 1; notation: DoubleValidator.StandardNotation }
                                            text: (exportController.widthCm > 0 && exportController.widthCm !== 8.5
                                                   && exportController.widthCm !== 17) ? String(exportController.widthCm) : ""
                                            background: Rectangle {
                                                radius: 4
                                                color: Theme.c("#2A2A2A")
                                                border.color: widthField.activeFocus ? "#00897b" : Theme.c("#555555")
                                                border.width: 1
                                            }
                                            ToolTip.visible: hovered
                                            ToolTip.delay: 500
                                            ToolTip.text: qsTr("Any width in cm (Enter)")
                                            onEditingFinished: {
                                                var v = parseFloat(text.replace(",", "."))
                                                if (!isNaN(v)) exportController.widthCm = v
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        source: "qrc:/img/toolBar/zoom-inIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        scale: 1.2
                        MouseArea { 
                            anchors.fill: parent; 
                            cursorShape: Qt.PointingHandCursor; 
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Zoom in")
                            onClicked: glWidget.zoomIn(); 
                        }
                    }

                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        source: "qrc:/img/toolBar/zoom-outIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        scale: 1.2
                        MouseArea { 
                            anchors.fill: parent; 
                            cursorShape: Qt.PointingHandCursor; 
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Zoom out")
                            onClicked: glWidget.zoomOut(); 
                        }
                    }

                    Image {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26
                        source: "qrc:/img/toolBar/zoom-fitIcon.svg"
                        fillMode: Image.PreserveAspectFit
                        scale: 1.2
                        MouseArea { 
                            anchors.fill: parent; 
                            cursorShape: Qt.PointingHandCursor; 
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Zoom to fit")
                            onClicked: glWidget.zoomToFit(); 
                        }
                    }

                    Item {
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26

                        Image {
                            anchors.fill: parent
                            source: "qrc:/img/toolBar/cubeIcon.svg"
                            fillMode: Image.PreserveAspectFit

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Standard views")
                                onClicked: cubeMenu.popup()
                            }
                        }

                        ScrollMenu {
                            id: cubeMenu
                            width: 70

                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/isometric_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Isometric view")
                                onClicked: mainWindowWrapper.isometricViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/dimetric_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Dimetric view")
                                onClicked: mainWindowWrapper.dimetricViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/isometric_down_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Isometric view (down)")
                                onClicked: mainWindowWrapper.isometricDownViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/dimetric_down_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Dimetric view (down)")
                                onClicked: mainWindowWrapper.dimetricDownViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/front_Cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Front view")
                                onClicked: mainWindowWrapper.frontViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/back_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Back view")
                                onClicked: mainWindowWrapper.backViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/top_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Top view")
                                onClicked: mainWindowWrapper.topViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/bottom_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Bottom view")
                                onClicked: mainWindowWrapper.bottomViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/left_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Left view")
                                onClicked: mainWindowWrapper.leftViewButton()
                            }
                            MenuItem {
                                contentItem: Image {
                                    source: "qrc:/img/toolBar/views3d/rigft_cube.svg"
                                    fillMode: Image.PreserveAspectFit
                                }
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Right view")
                                onClicked: mainWindowWrapper.rightViewButton()
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 26
                        color: Theme.c("#5A5A5A")
                    }

                    RowLayout {
                        spacing: 15

                        Image {
                            id: animToggle
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26

                            property bool isActive: false

                            source: isActive ? "qrc:/img/toolBar/animation_on.svg" : "qrc:/img/toolBar/animation_off.svg"
                            fillMode: Image.PreserveAspectFit

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Toggle animation")
                                onClicked: {
                                    animToggle.isActive = !animToggle.isActive;
                                    Parameters.setIsAnimation(animToggle.isActive);

                                    if (!animToggle.isActive) {
                                        speedPopup.close();
                                    }
                                }
                            }
                        }

                        Item {
                            id: speedToggle
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 34
                            Layout.preferredHeight: 26
                            visible: animToggle.isActive

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Animation speed")
                                onClicked: speedPopup.visible ? speedPopup.close() : speedPopup.open()
                            }

                            Text {
                                anchors.centerIn: parent
                                text: (animationSpeedSlider.value / 250).toFixed(1) + "x"
                                font.family: montserrat.name
                                font.pixelSize: 13
                                font.bold: true
                                color: speedPopup.visible ? "#00897b" : Theme.c("#CFCECE")
                            }

                            Popup {
                                id: speedPopup
                                x: (speedToggle.width - width) / 2
                                y: speedToggle.height + 10
                                width: 200
                                padding: 14
                                modal: false
                                focus: false
                                closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape

                                background: Rectangle {
                                    color: Theme.c("#d1282828")
                                    radius: 13
                                    border.color: Theme.c("#5A5A5A")
                                    border.width: 1
                                }

                                contentItem: Column {
                                    spacing: 8

                                    Text {
                                        text: qsTr("Animation speed")
                                        color: Theme.c("#d9d9d9")
                                        font.pixelSize: 13
                                        font.family: montserrat.name
                                    }

                                    Slider {
                                        id: animationSpeedSlider
                                        width: 172
                                        height: 18
                                        from: 0
                                        to: 500
                                        value: 250
                                        onValueChanged: {
                                            var delay = Math.round(to - value)
                                            glWidget.setDelayAnimation(delay)
                                        }
                                        Component.onCompleted: glWidget.setDelayAnimation(Math.round(to - value))
                                    }
                                }
                            }
                        }

                        Image {
                            id: wireframeToggle
                            Layout.alignment: Qt.AlignVCenter
                            Layout.preferredWidth: 26
                            Layout.preferredHeight: 26

                            readonly property bool isActive: glWidget.outlines

                            source: isActive ? "qrc:/img/toolBar/wireframe_on.svg" : "qrc:/img/toolBar/wireframe_off.svg"
                            fillMode: Image.PreserveAspectFit

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Toggle outlines (kind and width: Shading and depth)")
                                onClicked: glWidget.outlines = !glWidget.outlines
                            }
                        }

                        Image {
                            id: orientationToggle
                            Layout.alignment: Qt.AlignVCenter

                            Layout.preferredWidth: 36
                            Layout.preferredHeight: 36

                            property bool isActive: false

                            source: isActive ? "qrc:/img/toolBar/orientation_on.svg" : "qrc:/img/toolBar/orientation_off.svg"
                            fillMode: Image.PreserveAspectFit

                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                hoverEnabled: true
                                ToolTip.visible: containsMouse
                                ToolTip.text: qsTr("Toggle grain orientations")
                                onClicked: {
                                    orientationToggle.isActive = !orientationToggle.isActive;
                                    glWidget.setShowOrientations(orientationToggle.isActive);
                                }
                            }
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: 1
                        Layout.preferredHeight: 26
                        color: Theme.c("#5A5A5A")
                    }

                    Item {
                        id: explodedToggle
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26

                        Image {
                            anchors.fill: parent
                            source: "qrc:/img/toolBar/exploded_view.svg"
                            fillMode: Image.PreserveAspectFit
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            color: "transparent"
                            border.width: 1
                            border.color: explodedPopup.visible ? "#00897b" : "transparent"
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Toggle exploded view")
                            onClicked: explodedPopup.visible ? explodedPopup.close() : explodedPopup.open()
                        }

                        Popup {
                            id: explodedPopup
                            x: (explodedToggle.width - width) / 2
                            y: explodedToggle.height + 10
                            width: 200
                            padding: 14
                            modal: false
                            focus: false
                            closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape

                            background: Rectangle {
                                color: Theme.c("#d1282828")
                                radius: 13
                                border.color: Theme.c("#5A5A5A")
                                border.width: 1
                            }

                            contentItem: Column {
                                spacing: 8

                                Text {
                                    text: qsTr("Exploded view")
                                    color: Theme.c("#d9d9d9")
                                    font.pixelSize: 13
                                    font.family: montserrat.name
                                }

                                Slider {
                                    id: explodedSlider
                                    width: 172
                                    height: 18
                                    from: 0
                                    to: 20
                                    value: 0
                                    onValueChanged: glWidget.explodedValueChanged(value)
                                }
                            }
                        }
                    }

                    Item {
                        id: shadingToggle
                        Layout.alignment: Qt.AlignVCenter
                        Layout.preferredWidth: 26
                        Layout.preferredHeight: 26

                        Image {
                            anchors.fill: parent
                            source: "qrc:/img/toolBar/shading.svg"
                            fillMode: Image.PreserveAspectFit
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: 6
                            color: "transparent"
                            border.width: 1
                            border.color: shadingPopup.visible ? "#00897b" : "transparent"
                        }

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            hoverEnabled: true
                            ToolTip.visible: containsMouse
                            ToolTip.text: qsTr("Shading and depth")
                            onClicked: shadingPopup.visible ? shadingPopup.close() : shadingPopup.open()
                        }

                        Popup {
                            id: shadingPopup
                            x: (shadingToggle.width - width) / 2
                            y: shadingToggle.height + 10
                            width: 220
                            padding: 14
                            modal: false
                            focus: false
                            closePolicy: Popup.CloseOnPressOutside | Popup.CloseOnEscape

                            background: Rectangle {
                                color: Theme.c("#E6282828")
                                radius: 13
                                border.color: Theme.c("#5A5A5A")
                                border.width: 1
                            }

                            contentItem: Column {
                                spacing: 6

                                Text {
                                    text: qsTr("Shading")
                                    color: Theme.c("#d9d9d9")
                                    font.pixelSize: 13
                                    font.family: montserrat.name
                                }

                                Row {
                                    spacing: 2
                                    Repeater {
                                        model: [
                                            { label: qsTr("Classic"), tip: qsTr("Six lights fixed to the model (the previous look)") },
                                            { label: qsTr("Depth"),   tip: qsTr("Lights fixed to the camera, ambient occlusion and depth cueing") }
                                        ]
                                        delegate: Rectangle {
                                            id: shadingSegment
                                            required property int index
                                            required property var modelData
                                            readonly property bool selected: glWidget.shadingModel === index
                                            width: 95
                                            height: 22
                                            radius: 4
                                            color: selected ? "#00897b" : (shadingSegmentArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                            border.color: selected ? "#00897b" : Theme.c("#555555")
                                            border.width: 1

                                            Text {
                                                anchors.centerIn: parent
                                                text: shadingSegment.modelData.label
                                                font.family: montserrat.name
                                                font.pixelSize: 10
                                                color: shadingSegment.selected ? "#ffffff" : (shadingSegmentArea.containsMouse ? Theme.c("#ffffff") : Theme.c("#d0d0d0"))
                                            }

                                            MouseArea {
                                                id: shadingSegmentArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                ToolTip.visible: containsMouse
                                                ToolTip.delay: 500
                                                ToolTip.text: shadingSegment.modelData.tip
                                                onClicked: glWidget.shadingModel = shadingSegment.index
                                            }
                                        }
                                    }
                                }

                                Text {
                                    topPadding: 4
                                    text: qsTr("Ambient occlusion: %1 %").arg(Math.round(aoSlider.value * 100))
                                    color: glWidget.shadingModel === 1 ? Theme.c("#d9d9d9") : Theme.c("#949494")
                                    font.pixelSize: 11
                                    font.family: montserrat.name
                                }
                                Slider {
                                    id: aoSlider
                                    width: 192
                                    height: 18
                                    enabled: glWidget.shadingModel === 1
                                    from: 0; to: 1; stepSize: 0.05
                                    value: glWidget.aoStrength
                                    onMoved: glWidget.aoStrength = value
                                }

                                Text {
                                    text: qsTr("Depth cueing: %1 %").arg(Math.round(depthCueSlider.value * 100))
                                    color: glWidget.shadingModel === 1 ? Theme.c("#d9d9d9") : Theme.c("#949494")
                                    font.pixelSize: 11
                                    font.family: montserrat.name
                                }
                                Slider {
                                    id: depthCueSlider
                                    width: 192
                                    height: 18
                                    enabled: glWidget.shadingModel === 1
                                    from: 0; to: 1; stepSize: 0.05
                                    value: glWidget.depthCue
                                    onMoved: glWidget.depthCue = value
                                }

                                Text {
                                    topPadding: 6
                                    text: qsTr("Outlines")
                                    color: Theme.c("#d9d9d9")
                                    font.pixelSize: 13
                                    font.family: montserrat.name
                                }

                                Row {
                                    spacing: 2
                                    Repeater {
                                        model: [
                                            { kind: 0, label: qsTr("Off"),        tip: qsTr("No outlines") },
                                            { kind: 2, label: qsTr("Boundaries"), tip: qsTr("Grain and pore boundaries and the edges of the solid") },
                                            { kind: 1, label: qsTr("Voxels"),     tip: qsTr("Every voxel edge (fades out where voxels get too small to show it)") }
                                        ]
                                        delegate: Rectangle {
                                            id: outlineSegment
                                            required property var modelData
                                            readonly property bool selected: modelData.kind === 0 ? !glWidget.outlines
                                                                                                   : (glWidget.outlines && glWidget.outlineKind === modelData.kind)
                                            width: 63
                                            height: 22
                                            radius: 4
                                            color: selected ? "#00897b" : (outlineSegmentArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                            border.color: selected ? "#00897b" : Theme.c("#555555")
                                            border.width: 1

                                            Text {
                                                anchors.centerIn: parent
                                                text: outlineSegment.modelData.label
                                                font.family: montserrat.name
                                                font.pixelSize: 10
                                                color: outlineSegment.selected ? "#ffffff" : (outlineSegmentArea.containsMouse ? Theme.c("#ffffff") : Theme.c("#d0d0d0"))
                                            }

                                            MouseArea {
                                                id: outlineSegmentArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                ToolTip.visible: containsMouse
                                                ToolTip.delay: 500
                                                ToolTip.text: outlineSegment.modelData.tip
                                                onClicked: {
                                                    if (outlineSegment.modelData.kind > 0)
                                                        glWidget.outlineKind = outlineSegment.modelData.kind
                                                    glWidget.outlines = outlineSegment.modelData.kind > 0
                                                }
                                            }
                                        }
                                    }
                                }

                                Text {
                                    text: qsTr("Line width: %1 px").arg(outlineWidthSlider.value.toFixed(2))
                                    color: glWidget.outlines ? Theme.c("#d9d9d9") : Theme.c("#949494")
                                    font.pixelSize: 11
                                    font.family: montserrat.name
                                }
                                Slider {
                                    id: outlineWidthSlider
                                    width: 192
                                    height: 18
                                    enabled: glWidget.outlines
                                    from: 0.5; to: 4; stepSize: 0.25
                                    value: glWidget.outlineWidth
                                    onMoved: glWidget.outlineWidth = value
                                }

                                Row {
                                    topPadding: 6
                                    spacing: 2
                                    Text {
                                        width: 90
                                        height: 22
                                        verticalAlignment: Text.AlignVCenter
                                        text: qsTr("Cell frame")
                                        color: Theme.c("#d9d9d9")
                                        font.pixelSize: 13
                                        font.family: montserrat.name
                                    }
                                    Repeater {
                                        model: [
                                            { on: false, label: qsTr("Off") },
                                            { on: true,  label: qsTr("On") }
                                        ]
                                        delegate: Rectangle {
                                            id: frameSegment
                                            required property var modelData
                                            readonly property bool selected: glWidget.cellFrame === modelData.on
                                            width: 50
                                            height: 22
                                            radius: 4
                                            color: selected ? "#00897b" : (frameSegmentArea.containsMouse ? Theme.c("#383838") : Theme.c("#2A2A2A"))
                                            border.color: selected ? "#00897b" : Theme.c("#555555")
                                            border.width: 1

                                            Text {
                                                anchors.centerIn: parent
                                                text: frameSegment.modelData.label
                                                font.family: montserrat.name
                                                font.pixelSize: 10
                                                color: frameSegment.selected ? "#ffffff" : (frameSegmentArea.containsMouse ? Theme.c("#ffffff") : Theme.c("#d0d0d0"))
                                            }

                                            MouseArea {
                                                id: frameSegmentArea
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                cursorShape: Qt.PointingHandCursor
                                                ToolTip.visible: containsMouse
                                                ToolTip.delay: 500
                                                ToolTip.text: qsTr("Thin grey lines along the twelve edges of the cell")
                                                onClicked: glWidget.cellFrame = frameSegment.modelData.on
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

        }

        Item {
            id: _itemConsole
            Layout.fillWidth: true
            Layout.preferredHeight: mainWindow.height < 780 ? 170 : 220
            visible: true

            Rectangle {
                anchors.fill: parent
                color: Theme.c("#282828")

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 15
                    spacing: 10

                    Image {
                        Layout.alignment: Qt.AlignRight
                        Layout.preferredWidth: 10
                        Layout.preferredHeight: 10
                        source: "qrc:/img/closeData.png"
                        fillMode: Image.PreserveAspectFit

                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                _itemConsole.visible = false
                                checkConsole.checked = false
                                checkAll.checked = false
                            }
                        }
                    }

                    Item {
                        Layout.fillWidth: true
                        Layout.fillHeight: true

                        ConsoleOutput {
                            id: consoleOutput_
                            anchors.fill: parent
                        }
                    }
                }
            }
        }
    }

    // The field-view and tensor cards on the right, stacked in a column that
    // scrolls once it is taller than the 3D view (small screens: the field
    // components, legend, deformed-shape and tensor controls used to run off
    // the bottom of the window). The column is only as tall as its cards, so
    // the 3D view below it still gets every mouse event.
    Flickable {
        id: _rightPanelScroll
        x: parent.width - (_itemFieldView.width + 30)
        y: menuBar_rec.height + 20
        width: _itemFieldView.width + 14          // the scroll bar sits in the right margin
        height: Math.max(0, Math.min(contentHeight, workspaceArea.height - 40))
        contentWidth: width
        contentHeight: rightPanelColumn.implicitHeight
        visible: mainWindow.fieldPanelShown
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        interactive: contentHeight > height + 1
        ScrollBar.vertical: ScrollBar {
            policy: _rightPanelScroll.contentHeight > _rightPanelScroll.height + 1 ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
        }

    Column {
        id: rightPanelColumn
        width: _itemFieldView.width
        spacing: 12

    Item {
        id: _itemFieldView
        width: mainWindow.width < 1250 ? 320 : 360
        height: fieldViewCol.implicitHeight + 30
        visible: mainWindow.fieldPanelShown

        property bool legendVertical: false
        onLegendVerticalChanged: exportController.legendVertical = legendVertical
        Component.onCompleted: exportController.legendVertical = legendVertical

        function levelVal(lvl) {
            var min = stressAnalysisController.fieldMin;
            var max = stressAnalysisController.fieldMax;
            if (min === undefined || isNaN(min)) min = 0;
            if (max === undefined || isNaN(max)) max = 0;
            return min + (max - min) * (lvl / 8.0);
        }

        // Legend ticks share one power of ten (shown in the title, "×10⁻³") and one number of decimals, so the
        // labels read as one scale instead of a mix of 0.0014383 and -3.124e-4.
        readonly property real legendAbsMax: {
            var lo = stressAnalysisController.fieldMin, hi = stressAnalysisController.fieldMax;
            if (lo === undefined || isNaN(lo)) lo = 0;
            if (hi === undefined || isNaN(hi)) hi = 0;
            return Math.max(Math.abs(lo), Math.abs(hi));
        }
        readonly property int legendExp: {
            if (!(legendAbsMax > 0) || !isFinite(legendAbsMax)) return 0;
            var e = Math.floor(Math.log(legendAbsMax) / Math.LN10 + 1e-9);
            return (e >= 0 && e <= 2) ? 0 : e;   // 1 .. 999 read fine as they are
        }
        readonly property int legendDecimals: {
            var lo = stressAnalysisController.fieldMin, hi = stressAnalysisController.fieldMax;
            if (lo === undefined || hi === undefined || isNaN(lo) || isNaN(hi)) return 2;
            var tick = Math.abs(hi - lo) / 4 / Math.pow(10, legendExp);   // the spacing of the labelled ticks
            if (!(tick > 0)) return 2;
            return Math.max(0, Math.min(4, 1 - Math.floor(Math.log(tick) / Math.LN10 + 1e-9)));
        }
        function superscript(n) {
            var digits = "⁰¹²³⁴⁵⁶⁷⁸⁹", out = "", t = String(Math.abs(n));
            for (var i = 0; i < t.length; ++i) out += digits[t.charCodeAt(i) - 48];
            return (n < 0 ? "⁻" : "") + out;
        }
        readonly property string legendScaleText: legendExp === 0 ? "" : "×10" + superscript(legendExp)
        function legendFmt(v) {
            if (v === undefined || v === null || isNaN(v)) return "0";
            var t = (v / Math.pow(10, legendExp)).toFixed(legendDecimals);
            if (parseFloat(t) === 0) t = (0).toFixed(legendDecimals);   // no "-0.00"
            return t.replace("-", "\u2212");
        }

        function fieldFmt(v) {
            if (v === undefined || v === null || isNaN(v)) return "0";
            if (Math.abs(v) >= 10000 || (Math.abs(v) < 0.001 && v !== 0))
                return v.toExponential(3);
            return parseFloat(v.toPrecision(5)).toString();
        }

        Rectangle {
            id: fieldView_rec
            color: Theme.c("#d1282828")
            radius: 13
            anchors.fill: parent

            Column {
                id: fieldViewCol
                anchors.fill: parent
                anchors.margins: 15
                spacing: 12

                Text {
                    color: Theme.c("#d9d9d9")
                    text: qsTr("Field view")
                    font.pixelSize: 14
                    font.family: montserrat.name
                }

                Row {
                    width: parent.width
                    spacing: 10
                    Text {
                        text: qsTr("Component:")
                        color: Theme.c("#c6c6c6")
                        font.pixelSize: 14
                        font.family: inter.name
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    CappedComboBox {
                        id: fieldComboBox
                        width: 190
                        height: 28
                        anchors.verticalCenter: parent.verticalCenter
                        model: stressAnalysisController.fieldComponents
                        currentIndex: stressAnalysisController.fieldComponentIndex
                        onActivated: (index) => stressAnalysisController.fieldComponentIndex = index
                    }
                }

                // ── Colormap Legend ───────────────────────────────────────────
                Item {
                    id: legendContainer
                    width: parent.width
                    height: legendCol.implicitHeight

                    property var paletteColors: {
                        glWidget.colorMapPalette;
                        return glWidget.getColorMap(9);
                    }

                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        cursorShape: Qt.PointingHandCursor
                        onClicked: colorMapMenu.popup()
                    }

                    Column {
                        id: legendCol
                        width: parent.width
                        spacing: 8

                        // Header with title, Palette button, and View Mode toggle
                        Item {
                            width: parent.width
                            height: 22

                            Text {
                                id: legendTitleText
                                text: qsTr("Colormap Legend") + (_itemFieldView.legendScaleText !== ""
                                      ? "  (" + _itemFieldView.legendScaleText + ")" : "")
                                color: Theme.c("#d9d9d9")
                                font.pixelSize: 13
                                font.family: inter.name
                                font.weight: Font.Medium
                                anchors.left: parent.left
                                anchors.verticalCenter: parent.verticalCenter
                            }

                            Row {
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 6

                                Rectangle {
                                    id: paletteBtn
                                    width: paletteBtnText.implicitWidth + 12
                                    height: 20
                                    radius: 10
                                    color: palMouse.containsMouse ? Theme.c("#3a3a3a") : Theme.c("#2a2a2a")
                                    border.color: Theme.c("#50ffffff")
                                    border.width: 1

                                    Text {
                                        id: paletteBtnText
                                        anchors.centerIn: parent
                                        text: qsTr("Palette...")
                                        color: Theme.c("#d0d0d0")
                                        font.pixelSize: 10
                                        font.family: inter.name
                                    }

                                    MouseArea {
                                        id: palMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: colorMapMenu.popup()
                                    }
                                }

                                Rectangle {
                                    id: legendToggleBtn
                                    width: legendToggleText.implicitWidth + 12
                                    height: 20
                                    radius: 10
                                    color: toggleMouse.containsMouse ? Theme.c("#3a3a3a") : Theme.c("#2a2a2a")
                                    border.color: Theme.c("#50ffffff")
                                    border.width: 1

                                    Text {
                                        id: legendToggleText
                                        anchors.centerIn: parent
                                        text: _itemFieldView.legendVertical ? qsTr("Vertical") : qsTr("Horizontal")
                                        color: Theme.c("#d0d0d0")
                                        font.pixelSize: 10
                                        font.family: inter.name
                                    }

                                    MouseArea {
                                        id: toggleMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        cursorShape: Qt.PointingHandCursor
                                        ToolTip.visible: containsMouse
                                        ToolTip.text: _itemFieldView.legendVertical ? qsTr("Switch to horizontal legend") : qsTr("Switch to vertical (9-level) legend")
                                        onClicked: _itemFieldView.legendVertical = !_itemFieldView.legendVertical
                                    }
                                }
                            }
                        }

                        // Detailed Vertical FEA View (Levels 8 down to 0)
                        Column {
                            id: verticalLegend
                            width: parent.width
                            visible: _itemFieldView.legendVertical
                            height: visible ? implicitHeight : 0
                            spacing: 3

                            Repeater {
                                model: 9
                                Item {
                                    width: parent.width
                                    height: 15
                                    property int level: 8 - index
                                    property real val: _itemFieldView.levelVal(level)

                                    Row {
                                        anchors.fill: parent
                                        spacing: 8

                                        Rectangle {
                                            id: swatchRect
                                            width: 26
                                            height: 13
                                            radius: 2
                                            color: (legendContainer.paletteColors && legendContainer.paletteColors.length > level)
                                                   ? legendContainer.paletteColors[level]
                                                   : "transparent"
                                            border.color: Theme.c("#40ffffff")
                                            border.width: 0.5
                                            anchors.verticalCenter: parent.verticalCenter

                                            MouseArea {
                                                id: swatchMouse
                                                anchors.fill: parent
                                                hoverEnabled: true
                                                acceptedButtons: Qt.NoButton
                                                ToolTip.visible: containsMouse
                                                ToolTip.text: (level === 8 ? "Max: " : (level === 0 ? "Min: " : "Level " + (level + 1) + ": ")) + _itemFieldView.fieldFmt(val)
                                            }
                                        }

                                        Text {
                                            width: 80
                                            text: _itemFieldView.legendFmt(val)
                                            color: (level === 8 || level === 0) ? Theme.c("#ffffff") : Theme.c("#c6c6c6")
                                            font.pixelSize: 11
                                            font.family: inter.name
                                            font.weight: (level === 8 || level === 0) ? Font.DemiBold : Font.Normal
                                            anchors.verticalCenter: parent.verticalCenter
                                        }

                                        Text {
                                            text: level === 8 ? qsTr("(Max)") : (level === 0 ? qsTr("(Min)") : "")
                                            color: Theme.c("#a3a3a3")
                                            font.pixelSize: 10
                                            font.family: inter.name
                                            anchors.verticalCenter: parent.verticalCenter
                                            visible: text !== ""
                                        }
                                    }
                                }
                            }
                        }

                        // Compact Horizontal View
                        Column {
                            id: horizontalLegend
                            width: parent.width
                            visible: !_itemFieldView.legendVertical
                            height: visible ? implicitHeight : 0
                            spacing: 5

                            // Color bar on its own row
                            Rectangle {
                                id: hColorBar
                                width: parent.width
                                height: 14
                                radius: 3
                                clip: true
                                border.color: Theme.c("#40ffffff")
                                border.width: 1

                                Row {
                                    anchors.fill: parent
                                    Repeater {
                                        model: 9
                                        Rectangle {
                                            width: hColorBar.width / 9
                                            height: parent.height
                                            color: (legendContainer.paletteColors && legendContainer.paletteColors.length > index)
                                                   ? legendContainer.paletteColors[index]
                                                   : "transparent"
                                        }
                                    }
                                }
                            }

                            // Values below the color bar: one scale (power of ten in the title), one style;
                            // the 25 / 75 % labels only when they keep clear of their neighbours.
                            Item {
                                id: hTicks
                                width: parent.width
                                height: 16

                                FontMetrics { id: hTickFm; font.pixelSize: 10; font.family: inter.name }
                                // left edge of tick k (0..4) as placed below: centred on its level, kept inside the bar
                                function tickX(k) {
                                    var w = hTickFm.advanceWidth(_itemFieldView.legendFmt(_itemFieldView.levelVal(2 * k)));
                                    return Math.round(Math.max(0, Math.min(width - w, width * k / 4 - w / 2)));
                                }
                                function tickRight(k) {
                                    return tickX(k) + hTickFm.advanceWidth(_itemFieldView.legendFmt(_itemFieldView.levelVal(2 * k)));
                                }

                                // levels 0, 2, 4, 6, 8 at 0, 25, 50, 75, 100 %
                                Repeater {
                                    model: 5
                                    Text {
                                        x: hTicks.tickX(index)
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: _itemFieldView.legendFmt(_itemFieldView.levelVal(2 * index))
                                        color: Theme.c("#c6c6c6")
                                        font.pixelSize: 10
                                        font.family: inter.name
                                        // an odd tick shows only when it keeps 8 px from both neighbours
                                        visible: index % 2 === 0
                                                 || (x > hTicks.tickRight(index - 1) + 8 && hTicks.tickRight(index) < hTicks.tickX(index + 1) - 8)
                                    }
                                }
                            }
                        }

                        Text {
                            text: qsTr("Right-click legend to change colormap palette")
                            color: Theme.c("#a3a3a3")
                            font.pixelSize: 10
                            font.family: inter.name
                        }
                    }

                    ScrollMenu {
                        id: colorMapMenu
                        title: qsTr("Colormap")

                        MenuItem {
                            text: qsTr("Rainbow")
                            checkable: true
                            checked: glWidget.colorMapPalette === 0
                            onTriggered: glWidget.colorMapPalette = 0
                        }
                        MenuItem {
                            text: qsTr("Turbo")
                            checkable: true
                            checked: glWidget.colorMapPalette === 5
                            onTriggered: glWidget.colorMapPalette = 5
                        }
                        MenuItem {
                            text: qsTr("Cool-Warm (blue-grey-red)")
                            checkable: true
                            checked: glWidget.colorMapPalette === 1
                            onTriggered: glWidget.colorMapPalette = 1
                        }
                        MenuItem {
                            text: qsTr("Red-Blue (red-grey-blue)")
                            checkable: true
                            checked: glWidget.colorMapPalette === 2
                            onTriggered: glWidget.colorMapPalette = 2
                        }
                        MenuItem {
                            text: qsTr("Viridis")
                            checkable: true
                            checked: glWidget.colorMapPalette === 3
                            onTriggered: glWidget.colorMapPalette = 3
                        }
                        MenuItem {
                            text: qsTr("Cividis")
                            checkable: true
                            checked: glWidget.colorMapPalette === 6
                            onTriggered: glWidget.colorMapPalette = 6
                        }
                        MenuItem {
                            text: qsTr("Grayscale")
                            checkable: true
                            checked: glWidget.colorMapPalette === 4
                            onTriggered: glWidget.colorMapPalette = 4
                        }
                    }
                }

                Row {
                    spacing: 10
                    Switch {
                        id: deformedSwitch
                        width: 50
                        height: 20
                        scale: 0.7
                        display: AbstractButton.IconOnly
                        checked: stressAnalysisController.showDeformed
                        onCheckedChanged: stressAnalysisController.showDeformed = checked
                    }
                    Text {
                        text: qsTr("Deformed shape")
                        color: Theme.c("#c6c6c6")
                        font.pixelSize: 14
                        font.family: inter.name
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                Row {
                    width: parent.width
                    visible: deformedSwitch.checked
                    spacing: 8
                    Slider {
                        id: deformedScaleSlider
                        width: parent.width - 60
                        from: 0
                        to: Math.max(stressAnalysisController.deformedScale * 4, 10)
                        value: stressAnalysisController.deformedScale
                        onMoved: stressAnalysisController.deformedScale = value
                    }
                    Text {
                        text: _itemFieldView.fieldFmt(stressAnalysisController.deformedScale) + "x"
                        color: Theme.c("#9e9e9e")
                        font.pixelSize: 12
                        font.family: inter.name
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                Row {
                    spacing: 10
                    Switch {
                        id: showFieldSwitch
                        width: 50
                        height: 20
                        scale: 0.7
                        display: AbstractButton.IconOnly
                        checked: stressAnalysisController.showField
                        onCheckedChanged: stressAnalysisController.showField = checked
                    }
                    Text {
                        text: showFieldSwitch.checked ? qsTr("Showing field (click to show grains)") : qsTr("Showing grains (click to show field)")
                        color: Theme.c("#c6c6c6")
                        font.pixelSize: 12
                        font.family: inter.name
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }
            }
        }
    }

    // Tensor overlays, stacked directly under the field-view card and shown
    // only while that card is, so the two read as one panel. On the Dataset /
    // Selector / Neural tabs the card is hidden and the cell panel takes the
    // right side; a stress result left over from the Generator tab showed this
    // panel on top of the cell panel there.
    TensorViewPanel {
        id: _itemTensorView
        width: _itemFieldView.width
        height: implicitHeight
        visible: mainWindow.fieldPanelShown && stressAnalysisController.hasResult

        target: glWidget
        titleFont: montserrat.name
        bodyFont: inter.name
        gridSize: Parameters.size
    }
    }   // rightPanelColumn
    }   // _rightPanelScroll

    // ═══════════════════════════════════════════════════════════════════
    //  Bottom Load Step Timeline Scrubber (Suggestion C)
    // ═══════════════════════════════════════════════════════════════════
    Rectangle {
        id: _itemLoadStepTimeline
        visible: !mainWindow.datasetMode && checkLoadStep.checked && hdf5ProjectController.isOpen
                 && (hdf5ProjectController.loadSteps.length > 1 || hdf5ProjectController.geomSets.length > 1)
        anchors {
            bottom: parent.bottom
            bottomMargin: (_itemConsole.visible ? _itemConsole.height : 0) + 14
            horizontalCenter: parent.horizontalCenter
        }
        height: 46
        width: Math.min(parent.width - 80, timelineRow.implicitWidth + 36)
        color: Theme.c("#d9202020")
        radius: 12
        border.color: Theme.c("#444444")
        border.width: 1

        RowLayout {
            id: timelineRow
            anchors.fill: parent
            anchors.leftMargin: 14
            anchors.rightMargin: 14
            spacing: 12

            Text {
                text: qsTr("Geom:")
                color: Theme.c("#c6c6c6")
                font.pixelSize: 12
                font.bold: true
                font.family: montserrat.name
                visible: hdf5ProjectController.geomSets.length > 1
            }

            CappedComboBox {
                id: timelineGeomCombo
                Layout.preferredWidth: 65
                Layout.preferredHeight: 28
                model: hdf5ProjectController.geomSets
                currentIndex: hdf5ProjectController.currentGeomIndex
                onActivated: (index) => hdf5ProjectController.selectGeomSet(index)
                visible: hdf5ProjectController.geomSets.length > 1
            }

            Rectangle {
                width: 1
                height: 22
                color: Theme.c("#555555")
                visible: hdf5ProjectController.geomSets.length > 1
            }

            Text {
                text: qsTr("Load Step:")
                color: Theme.c("#c6c6c6")
                font.pixelSize: 12
                font.bold: true
                font.family: montserrat.name
            }

            // Vector Prev Button (<)
            Rectangle {
                id: timelinePrevBtn
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: 6
                color: tlPrevMouse.pressed ? Theme.c("#161616") : (tlPrevMouse.containsMouse ? Theme.c("#3a3a3a") : Theme.c("#262626"))
                border.color: tlPrevMouse.containsMouse ? Theme.c("#666666") : Theme.c("#404040")
                border.width: 1
                opacity: hdf5ProjectController.currentLoadStepIndex > 0 ? 1.0 : 0.35

                Canvas {
                    // Repaint on a theme switch: the colours are read in onPaint.
                    readonly property bool themeDark: Theme.dark
                    onThemeDarkChanged: requestPaint()
                    anchors.centerIn: parent
                    width: 8; height: 12
                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.reset();
                        ctx.beginPath();
                        ctx.moveTo(6.5, 1);
                        ctx.lineTo(1.5, 6);
                        ctx.lineTo(6.5, 11);
                        ctx.strokeStyle = Theme.c("#e0e0e0");
                        ctx.lineWidth = 2.0;
                        ctx.lineCap = "round";
                        ctx.lineJoin = "round";
                        ctx.stroke();
                    }
                }

                ToolTip.visible: tlPrevMouse.containsMouse
                ToolTip.text: qsTr("Previous load step")

                MouseArea {
                    id: tlPrevMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: parent.opacity > 0.5 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: {
                        if (hdf5ProjectController.currentLoadStepIndex > 0)
                            hdf5ProjectController.prevStep();
                    }
                }
            }

            // Timeline Slider
            Slider {
                id: timelineSlider
                Layout.preferredWidth: Math.min(320, mainWindow.width * 0.28)
                Layout.alignment: Qt.AlignVCenter
                from: 0
                to: Math.max(0, hdf5ProjectController.loadSteps.length - 1)
                stepSize: 1
                value: hdf5ProjectController.currentLoadStepIndex
                onMoved: hdf5ProjectController.selectLoadStep(Math.round(value))
            }

            // Vector Next Button (>)
            Rectangle {
                id: timelineNextBtn
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                radius: 6
                color: tlNextMouse.pressed ? Theme.c("#161616") : (tlNextMouse.containsMouse ? Theme.c("#3a3a3a") : Theme.c("#262626"))
                border.color: tlNextMouse.containsMouse ? Theme.c("#666666") : Theme.c("#404040")
                border.width: 1
                opacity: hdf5ProjectController.currentLoadStepIndex < hdf5ProjectController.loadSteps.length - 1 ? 1.0 : 0.35

                Canvas {
                    // Repaint on a theme switch: the colours are read in onPaint.
                    readonly property bool themeDark: Theme.dark
                    onThemeDarkChanged: requestPaint()
                    anchors.centerIn: parent
                    width: 8; height: 12
                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.reset();
                        ctx.beginPath();
                        ctx.moveTo(1.5, 1);
                        ctx.lineTo(6.5, 6);
                        ctx.lineTo(1.5, 11);
                        ctx.strokeStyle = Theme.c("#e0e0e0");
                        ctx.lineWidth = 2.0;
                        ctx.lineCap = "round";
                        ctx.lineJoin = "round";
                        ctx.stroke();
                    }
                }

                ToolTip.visible: tlNextMouse.containsMouse
                ToolTip.text: qsTr("Next load step")

                MouseArea {
                    id: tlNextMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: parent.opacity > 0.5 ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: {
                        if (hdf5ProjectController.currentLoadStepIndex < hdf5ProjectController.loadSteps.length - 1)
                            hdf5ProjectController.nextStep();
                    }
                }
            }

            Text {
                text: hdf5ProjectController.currentLoadStepName + " (" + (hdf5ProjectController.currentLoadStepIndex + 1) + " / " + hdf5ProjectController.loadSteps.length + ")"
                color: Theme.c("#4fc3f7")
                font.pixelSize: 12
                font.bold: true
                font.family: "monospace"
            }

            Rectangle {
                width: 1
                height: 22
                color: Theme.c("#555555")
            }

            // Macro von Mises stress readout
            Text {
                text: qsTr("σ_vm: ") + (hdf5ProjectController.macroVonMises > 0 ? (hdf5ProjectController.macroVonMises >= 1e5 || hdf5ProjectController.macroVonMises < 1e-3 ? hdf5ProjectController.macroVonMises.toExponential(2) : hdf5ProjectController.macroVonMises.toFixed(2)) + " Pa" : "0")
                color: Theme.c("#ffb74d")
                font.pixelSize: 11
                font.family: inter.name
            }

            // Direct Statistics shortcut
            Rectangle {
                id: timelineStatsBtn
                Layout.preferredHeight: 28
                Layout.preferredWidth: tlStatsRow.implicitWidth + 20
                radius: 6
                color: tlStatsMouse.pressed ? Theme.c("#18242c") : (tlStatsMouse.containsMouse ? Theme.c("#273946") : Theme.c("#1f2e38"))
                border.color: tlStatsMouse.containsMouse ? Theme.c("#4fc3f7") : Theme.c("#37474f")
                border.width: 1

                Row {
                    id: tlStatsRow
                    anchors.centerIn: parent
                    spacing: 6

                    Canvas {
                        // Repaint on a theme switch: the colours are read in onPaint.
                        readonly property bool themeDark: Theme.dark
                        onThemeDarkChanged: requestPaint()
                        width: 13; height: 12
                        anchors.verticalCenter: parent.verticalCenter
                        onPaint: {
                            var ctx = getContext("2d");
                            ctx.reset();
                            ctx.fillStyle = Theme.c("#4fc3f7");
                            ctx.fillRect(0, 5, 3, 7);
                            ctx.fillRect(5, 0, 3, 12);
                            ctx.fillRect(10, 3, 3, 9);
                        }
                    }

                    Text {
                        text: qsTr("Statistics")
                        font.family: inter.name
                        font.pixelSize: 12
                        font.bold: true
                        color: tlStatsMouse.containsMouse ? Theme.c("#ffffff") : Theme.c("#cbe4f2")
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                ToolTip.visible: tlStatsMouse.containsMouse
                ToolTip.text: qsTr("Open Statistics window in Deformed State mode")

                MouseArea {
                    id: tlStatsMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        statisticsLoader.active = true;
                        if (statisticsLoader.item) {
                            statisticsLoader.item.visible = true;
                            statisticsLoader.item.raise();
                        }
                        statisticsController.setMode("Deformed");
                    }
                }
            }

            // Close button (x) to hide loadstep control window
            Rectangle {
                id: tlCloseBtn
                Layout.preferredWidth: 20
                Layout.preferredHeight: 20
                radius: 10
                color: tlCloseMouse.pressed ? Theme.c("#333333") : (tlCloseMouse.containsMouse ? Theme.c("#2a2a2a") : "transparent")
                border.color: tlCloseMouse.containsMouse ? Theme.c("#555555") : "transparent"
                border.width: 1

                Canvas {
                    // Repaint on a theme switch: the colours are read in onPaint.
                    readonly property bool themeDark: Theme.dark
                    onThemeDarkChanged: requestPaint()
                    anchors.centerIn: parent
                    width: 8; height: 8
                    onPaint: {
                        var ctx = getContext("2d");
                        ctx.reset();
                        ctx.beginPath();
                        ctx.moveTo(1.5, 1.5); ctx.lineTo(6.5, 6.5);
                        ctx.moveTo(6.5, 1.5); ctx.lineTo(1.5, 6.5);
                        ctx.strokeStyle = tlCloseMouse.containsMouse ? Theme.c("#ffffff") : Theme.c("#888888");
                        ctx.lineWidth = 1.6;
                        ctx.lineCap = "round";
                        ctx.stroke();
                    }
                }

                ToolTip.visible: tlCloseMouse.containsMouse
                ToolTip.text: qsTr("Hide load step control")

                MouseArea {
                    id: tlCloseMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        checkLoadStep.checked = false;
                        checkAll.checked = false;
                    }
                }
            }
        }
    }
    }   // pageScroll
}
