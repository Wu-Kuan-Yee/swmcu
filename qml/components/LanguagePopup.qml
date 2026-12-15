import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Searchable language chooser used by the top bar and the settings page.
Popup {
    id: root

    property string currentMode: App.languageMode
    signal selected(string code)

    modal: false
    focus: true
    padding: 0
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    width: Math.min(330, parent ? parent.width - 24 : 330)
    height: 440
    background: Rectangle {
        color: Theme.colors.surfaceElevated
        radius: Theme.radiusLarge
        border.width: 1
        border.color: Theme.colors.borderStrong
    }

    onOpened: {
        search.text = ""
        search.forceActiveFocus()
    }

    function matches(entry, query) {
        if (query.length === 0)
            return true
        var q = query.toLowerCase()
        return (entry.nativeName || "").toLowerCase().indexOf(q) >= 0
            || (entry.englishName || "").toLowerCase().indexOf(q) >= 0
            || (entry.code || "").toLowerCase().indexOf(q) >= 0
    }

    readonly property var allLanguages: {
        var list = [{ code: "system", nativeName: qsTr("settings.language.auto"), englishName: "" }]
        var langs = App.languages
        for (var i = 0; i < langs.length; ++i)
            list.push(langs[i])
        return list
    }

    contentItem: ColumnLayout {
        spacing: 0

        Item {
            Layout.fillWidth: true
            Layout.margins: 12
            Layout.bottomMargin: 8
            implicitHeight: search.implicitHeight
            StyledTextField {
                id: search
                anchors.fill: parent
                dense: true
                leadingIcon: "search"
                placeholderText: qsTr("settings.language.search")
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 8
            Layout.rightMargin: 8
            Layout.bottomMargin: 8
            clip: true
            spacing: 2
            model: root.allLanguages.filter(function(e) { return root.matches(e, search.text) })
            ScrollBar.vertical: ScrollBar { policy: ScrollBar.AsNeeded }

            delegate: Rectangle {
                id: row
                required property var modelData
                width: list.width
                height: 42
                radius: 9
                color: hover.hovered ? Theme.colors.surfaceHover : (root.currentMode === modelData.code ? Theme.colors.accentSoft : "transparent")

                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 12
                    anchors.rightMargin: 10
                    spacing: 8
                    Text {
                        Layout.fillWidth: true
                        text: row.modelData.nativeName
                        color: root.currentMode === row.modelData.code ? Theme.colors.accent : Theme.colors.text
                        font.family: Theme.fontText
                        font.pixelSize: 14
                        font.weight: root.currentMode === row.modelData.code ? Font.DemiBold : Font.Normal
                        elide: Text.ElideRight
                    }
                    Text {
                        visible: row.modelData.englishName.length > 0 && row.modelData.englishName !== row.modelData.nativeName
                        text: row.modelData.englishName
                        color: Theme.colors.textMuted
                        font.family: Theme.fontText
                        font.pixelSize: 11
                        elide: Text.ElideRight
                        Layout.maximumWidth: 110
                    }
                    Icon {
                        visible: root.currentMode === row.modelData.code
                        name: "check"
                        size: 17
                        color: Theme.colors.accent
                    }
                }

                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        root.selected(row.modelData.code)
                        root.close()
                    }
                }
            }
        }
    }
}
