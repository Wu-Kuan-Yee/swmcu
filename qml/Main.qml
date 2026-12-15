import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import "components"
import "pages"

ApplicationWindow {
    id: window

    readonly property var pageNames: ["workbench", "firmware", "monitor", "library", "settings", "help"]

    property bool compact: width < 760
    property bool medium: width >= 760 && width < 1180
    property bool expanded: width >= 1180
    property string currentPage: pageNames.indexOf(Startup.page) >= 0 ? Startup.page : "workbench"
    property string pendingAction: ""
    property var pendingData: null

    function pageValid(name) {
        return pageNames.indexOf(name) >= 0
    }

    function navigate(page) {
        if (!pageValid(page))
            return
        currentPage = page
    }

    function showToast(message, level) {
        toastHost.show(message, level || "info")
    }

    function loadExampleNow(id) {
        var err = Editor.loadExample(id)
        if (err && err.length > 0) {
            App.notify(err, "error")
            return
        }
        navigate("workbench")
    }

    function requestExample(id) {
        if (Editor.dirty) {
            pendingAction = "example"
            pendingData = id
            confirmDialog.open()
        } else {
            loadExampleNow(id)
        }
    }

    function newNow(boardId) {
        var target = boardId && boardId.length > 0 ? boardId : Editor.boardId
        if (Editor.newProject(target)) {
            App.notify(qsTr("toast.newProject"), "info")
            navigate("workbench")
        }
    }

    function requestNewBlank(boardId) {
        if (Editor.dirty) {
            pendingAction = "new"
            pendingData = boardId || Editor.boardId
            confirmDialog.open()
        } else {
            newNow(boardId || Editor.boardId)
        }
    }

    function requestOpen() {
        if (Editor.dirty) {
            pendingAction = "open"
            pendingData = null
            confirmDialog.open()
        } else {
            openDialog.open()
        }
    }

    function requestSave() {
        if (Editor.currentFilePath.length > 0) {
            var err = Editor.saveCurrentProject()
            if (err && err.length > 0)
                App.notify(err, "error")
            else
                App.notify(qsTr("project.saved"), "success")
        } else {
            saveDialog.open()
        }
    }

    function runPendingAction() {
        var action = pendingAction
        var data = pendingData
        pendingAction = ""
        pendingData = null
        if (action === "example") {
            loadExampleNow(data)
        } else if (action === "new") {
            newNow(data)
        } else if (action === "open") {
            openDialog.open()
        }
    }

    function workbenchKey(event) {
        if (window.currentPage !== "workbench")
            return false
        if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return false
        var handled = true
        switch (event.key) {
        case Qt.Key_Left:
            workbenchPage.orbitBy(-8, 0)
            break
        case Qt.Key_Right:
            workbenchPage.orbitBy(8, 0)
            break
        case Qt.Key_Up:
            workbenchPage.orbitBy(0, 5)
            break
        case Qt.Key_Down:
            workbenchPage.orbitBy(0, -5)
            break
        case Qt.Key_Plus:
        case Qt.Key_Equal:
            workbenchPage.zoomBy(0.88)
            break
        case Qt.Key_Minus:
        case Qt.Key_Underscore:
            workbenchPage.zoomBy(1.14)
            break
        case Qt.Key_0:
            workbenchPage.resetView()
            break
        case Qt.Key_1:
            workbenchPage.setView("perspective")
            break
        case Qt.Key_2:
            workbenchPage.setView("top")
            break
        case Qt.Key_3:
            workbenchPage.setView("front")
            break
        case Qt.Key_4:
            workbenchPage.setView("back")
            break
        case Qt.Key_F:
            workbenchPage.focusSelection()
            break
        case Qt.Key_V:
            Editor.setTool("select")
            break
        case Qt.Key_W:
            Editor.setTool("wire")
            break
        case Qt.Key_S:
            Editor.setTool("solder")
            break
        case Qt.Key_E:
            Editor.setTool("erase")
            break
        case Qt.Key_R:
            if (Editor.selectedKind === "component")
                Editor.rotateSelected(90)
            else
                handled = false
            break
        case Qt.Key_Delete:
        case Qt.Key_Backspace:
            if (Editor.selectedKind !== "")
                Editor.removeSelected()
            else
                handled = false
            break
        case Qt.Key_Escape:
            if (workbenchPage.partsDrawerOpen) {
                workbenchPage.partsDrawerOpen = false
            } else if (workbenchPage.inspectorDrawerOpen) {
                workbenchPage.inspectorDrawerOpen = false
            } else if (Editor.wireStartKey.length > 0) {
                Editor.cancelWire()
            } else if (Editor.selectedKind !== "") {
                Editor.clearSelection()
            }
            break
        default:
            handled = false
        }
        return handled
    }

    visible: true
    width: Startup.width > 0 ? Startup.width : 1440
    height: Startup.height > 0 ? Startup.height : 900
    minimumWidth: 360
    minimumHeight: 560
    title: Editor.projectName + (Editor.dirty ? " •" : "") + " · swmcu"
    color: Theme.colors.bg

    Rectangle {
        anchors.fill: parent
        color: Theme.colors.bg
    }

    FocusScope {
        id: rootScope
        anchors.fill: parent
        focus: true

        Keys.onPressed: function(event) {
            if (window.workbenchKey(event)) {
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape && window.currentPage === "help") {
                window.navigate("workbench")
                event.accepted = true
                return
            }
            if (event.key === Qt.Key_Escape && window.currentPage === "settings" && window.compact) {
                window.navigate("workbench")
                event.accepted = true
                return
            }
        }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        TopBar {
            id: topBar
            Layout.fillWidth: true
            Layout.preferredHeight: window.compact ? 56 : 64
            compact: window.compact
            medium: window.medium
            currentPage: window.currentPage
            onNavigate: function(page) { window.navigate(page) }
            onNewProjectRequested: window.requestNewBlank("")
            onOpenProjectRequested: window.requestOpen()
            onSaveProjectRequested: window.requestSave()
            onSaveProjectAsRequested: saveDialog.open()
            onLoadExampleRequested: function(id) { window.requestExample(id) }
            onRenameRequested: function(name) { Editor.setProjectName(name) }
            onFlashRequested: window.navigate("firmware")
            onHelpRequested: window.navigate("help")
            onSettingsRequested: window.navigate("settings")
        }

        Item {
            id: contentArea
            Layout.fillWidth: true
            Layout.fillHeight: true

            StackLayout {
                anchors.fill: parent
                currentIndex: window.pageNames.indexOf(window.currentPage)

                WorkbenchPage {
                    id: workbenchPage
                    onNavigateRequested: function(page) { window.navigate(page) }
                }

                FirmwarePage {
                    id: firmwarePage
                    onLoadExampleRequested: function(id) { window.requestExample(id) }
                    onNavigateRequested: function(page) { window.navigate(page) }
                }

                MonitorPage {
                    id: monitorPage
                    onNavigateRequested: function(page) { window.navigate(page) }
                }

                LibraryPage {
                    id: libraryPage
                    onLoadExampleRequested: function(id) { window.requestExample(id) }
                    onNewProjectRequested: function(boardId) { window.requestNewBlank(boardId) }
                    onNavigateRequested: function(page) { window.navigate(page) }
                }

                SettingsPage {
                    id: settingsPage
                    onNavigateRequested: function(page) { window.navigate(page) }
                }

                HelpPage {
                    id: helpPage
                    onNavigateRequested: function(page) { window.navigate(page) }
                }
            }
        }

        BottomNav {
            visible: window.compact
            Layout.fillWidth: true
            Layout.preferredHeight: 64
            currentPage: window.currentPage
            onNavigate: function(page) { window.navigate(page) }
        }
    }

    ToastHost {
        id: toastHost
        anchors.fill: parent
        compact: window.compact
        bottomInset: window.compact ? 78 : 22
    }

    Connections {
        target: App
        function onToastRequested(message, level) {
            toastHost.show(message, level)
        }
    }

    Connections {
        target: Sim
        function onStateChanged() {
            if (Sim.state === "fault")
                App.notify(Sim.faultMessage.length > 0 ? Sim.faultMessage : qsTr("monitor.fault.title"), "error")
        }
    }

    }

    Component.onCompleted: rootScope.forceActiveFocus()

    // ------------------------------------------------------------------
    // Keyboard
    // ------------------------------------------------------------------
    Shortcut { sequences: [StandardKey.New]; onActivated: window.requestNewBlank("") }
    Shortcut { sequences: [StandardKey.Open]; onActivated: window.requestOpen() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: window.requestSave() }
    Shortcut { sequences: [StandardKey.SaveAs, "Ctrl+Shift+S"]; onActivated: saveDialog.open() }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: Editor.undo() }
    Shortcut { sequences: [StandardKey.Redo]; onActivated: Editor.redo() }
    Shortcut { sequences: ["F5"]; onActivated: Sim.toggleRun() }
    Shortcut { sequences: ["Ctrl+R"]; onActivated: Sim.reset() }
    Shortcut { sequences: ["Ctrl+D"]; onActivated: Editor.duplicateSelected() }
    Shortcut { sequences: ["Ctrl+1"]; onActivated: window.navigate("workbench") }
    Shortcut { sequences: ["Ctrl+2"]; onActivated: window.navigate("firmware") }
    Shortcut { sequences: ["Ctrl+3"]; onActivated: window.navigate("monitor") }
    Shortcut { sequences: ["Ctrl+4"]; onActivated: window.navigate("library") }
    Shortcut { sequences: [StandardKey.Preferences, "Ctrl+,"]; onActivated: window.navigate("settings") }
    Shortcut { sequences: ["F1"]; onActivated: window.navigate("help") }

    // ------------------------------------------------------------------
    // Dialogs
    // ------------------------------------------------------------------
    FileDialog {
        id: openDialog
        title: qsTr("project.open")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("project.fileFilter"), "All files (*)"]
        onAccepted: {
            var err = Editor.openProject(selectedFile)
            if (err && err.length > 0) {
                App.notify(err, "error")
            } else {
                window.navigate("workbench")
            }
        }
    }

    FileDialog {
        id: saveDialog
        title: qsTr("project.saveAs")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "swmcu"
        nameFilters: [qsTr("project.fileFilter"), "All files (*)"]
        onAccepted: {
            var err = Editor.saveProject(selectedFile)
            if (err && err.length > 0)
                App.notify(err, "error")
            else
                App.notify(qsTr("project.saved"), "success")
        }
    }

    ModalDialog {
        id: confirmDialog
        title: qsTr("project.confirmDiscardTitle")
        message: qsTr("project.confirmDiscardBody")
        confirmText: qsTr("project.confirmDiscardAction")
        cancelText: qsTr("common.cancel")
        iconName: "warning"
        danger: true
        onAccepted: window.runPendingAction()
        onRejected: {
            window.pendingAction = ""
            window.pendingData = null
        }
    }
}
