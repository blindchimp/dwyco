import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Dialog {
    id: root
    signal noClicked
    signal yesClicked

    property alias text: textLabel.text
    property alias informativeText: informativeLabel.text

    parent: applicationWindow1.contentItem
    modal: true
    closePolicy: Popup.CloseOnEscape
    standardButtons: Dialog.Yes | Dialog.No
    width: Math.min(Math.max(implicitWidth, mm(70)), applicationWindow1.width - mm(4))

    ColumnLayout {
        width: parent.width
        spacing: mm(1)

        Label {
            id: textLabel
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        Label {
            id: informativeLabel
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
            visible: text.length > 0
        }
    }

    footer: DialogButtonBox {
        defaultStandardButton: DialogButtonBox.No
        onClicked: function(button) {
            if (button === standardButton(DialogButtonBox.Yes)) {
                root.yesClicked()
            } else if (button === standardButton(DialogButtonBox.No)) {
                root.noClicked()
            }
        }
    }

    onAboutToShow: {
        if (Overlay.overlay)
            anchors.centerIn = Overlay.overlay
    }

    onOpened: footer.forceActiveFocus()
}
