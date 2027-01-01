/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
;
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
import QtQuick
import QtQuick.Controls
import dwyco

// A horizontal text-editing menu shown above the editor. The Material style's
// built-in editing menu is a vertical column that is drawn over the text area;
// on a phone that hides the text the user is working on. This keeps the same
// actions but lays them out in one row above the field.
Popup {
    id: bar
    property var editor

    parent: editor
    x: editor ? Math.round((editor.width - width) / 2) : 0
    y: -height - mm(1)
    width: editor ? Math.min(editor.width, implicitWidth) : implicitWidth
    padding: mm(0.5)
    margins: mm(1)
    popupType: Popup.Item
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    readonly property bool has_selection: !!editor && editor.selectedText.length > 0

    function run(action) {
        if(!editor)
            return
        switch(action) {
        case "undo": editor.undo(); break
        case "redo": editor.redo(); break
        case "cut": editor.cut(); break
        case "copy": editor.copy(); break
        case "paste": editor.paste(); break
        case "delete": editor.remove(editor.selectionStart, editor.selectionEnd); break
        case "selectall": editor.selectAll(); break
        }
        bar.close()
    }

    background: Rectangle {
        color: "white"
        radius: mm(1)
        border.color: divider
        border.width: 1
    }

    contentItem: Flickable {
        implicitWidth: row.implicitWidth
        implicitHeight: row.implicitHeight
        contentWidth: row.implicitWidth
        contentHeight: row.implicitHeight
        flickableDirection: Flickable.HorizontalFlick
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Row {
            id: row
            spacing: 0

            ToolButton {
                text: "Undo"
                enabled: !!bar.editor && bar.editor.canUndo
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("undo")
            }

            ToolButton {
                text: "Redo"
                enabled: !!bar.editor && bar.editor.canRedo
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("redo")
            }

            ToolButton {
                text: "Cut"
                enabled: bar.has_selection
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("cut")
            }

            ToolButton {
                text: "Copy"
                enabled: bar.has_selection
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("copy")
            }

            ToolButton {
                text: "Paste"
                enabled: !!bar.editor && bar.editor.canPaste
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("paste")
            }

            ToolButton {
                text: "Delete"
                enabled: bar.has_selection
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("delete")
            }

            ToolButton {
                text: "Select All"
                enabled: !!bar.editor && bar.editor.length > 0
                font.pixelSize: dp(12)
                padding: mm(0.75)
                focusPolicy: Qt.NoFocus
                onClicked: bar.run("selectall")
            }
        }
    }
}
