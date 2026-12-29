
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
import QtQuick
import dwyco
import QtQuick.Layouts
import QtQuick.Dialogs
import QtQuick.Controls
//import QtGraphicalEffects 1.0

Item {
    id: bare_conv_list
    //anchors.fill: parent
    property bool multiselect_mode : false
    property var model
    property string current_uid: ""

   signal uid_selected(string uid, string action)

    function star_fun(b) {
        console.log("convlist star")
        ConvListModel.pal_all_selected(b)
    }

    // the list view's currentIndex is just a row number; when the model
    // re-sorts or rows are inserted/removed behind the scenes that row can
    // become a different conversation. keep the highlight pinned to the
    // conversation that is actually being displayed.
    function sync_current_uid() {
        if (current_uid === "")
            return
        var i = listView2.model.get_by_uid(current_uid)
        if (i >= 0) {
            if (listView2.currentIndex !== i)
                listView2.currentIndex = i
        } else if (listView2.currentIndex !== -1) {
            listView2.currentIndex = -1
        }
    }

   Component {
       id: convlist_delegate

       Rectangle {
           height: 30 //vh(pct)
           width: ListView.view.width
           opacity: {multiselect_mode && selected ? 0.5 : 1.0}
           color: primary_dark
           border.width: 6
           border.color: primary_dark
//           gradient: Gradient {
//               GradientStop { position: 0.0; color: primary_light }
//               GradientStop { position: 1.0; color: primary_dark}
//           }

           RowLayout {
               id: drow
               spacing: mm(1)
               anchors.fill: parent
               property bool censor_it
               censor_it: censor && !regular_profile(REVIEWED, REGULAR)

               CircularImage2 {
                   id: ppic
                   //width: dp(80)
                   //height: dp(60)
                   source : { 
                       (!invalid && !is_blocked && !drow.censor_it && resolved_counter > -1) ?
                                   core.uid_to_profile_preview(uid) :
                                   "qrc:/new/red32/icons/red-32x32/exclamation-32x32.png" 
                   }
                   //anchors.verticalCenter: parent.verticalCenter
                   fillMode: Image.PreserveAspectCrop
                   Layout.minimumWidth: 24
                   Layout.maximumWidth: 24
                   Layout.minimumHeight: 24
                   Layout.maximumHeight: 24
                   Layout.margins: mm(.125)

                   Image {
                       id: ggtiny
                       width: ppic.height
                       height: ppic.height
                       source: "qrc:/new/prefix1/icons/ggtiny.png"
                       anchors.top: parent.top
                       anchors.left: parent.left
                       visible: selected
                       z: 4
                       opacity: 1.0
                   }
                   Image {
                       id: has_msgs
                       width: ppic.height
                       height: ppic.height
                       source: "qrc:/new/red32/icons/red-32x32/arrow right-32x32.png"
                       z:3
                       anchors.top:parent.top
                       anchors.left:parent.left
                       visible: any_unread
                   }
                   Rectangle {
                       id: ispal
                       width: .3 * ppic.height
                       height: .3 * ppic.height
                       anchors.top: parent.top
                       anchors.left: parent.left
                       visible: pal
                       z: 2
                       color: primary_light
                       radius: width / 2
                       Image {
                           anchors.fill: parent
                           anchors.margins: 2
                           source: mi("ic_star_black_24dp.png")
                       }
                   }
                   Rectangle {
                       id: blocked
                       width: ppic.height
                       height: ppic.height
                       anchors.top: parent.top
                       anchors.left: parent.left
                       visible: is_blocked
                       z: 2
                       color: primary_dark
                       radius: width / 2
                       Image {
                           anchors.fill: parent
                           anchors.margins: 2
                           source: mi("ic_visibility_off_white_24dp.png")
                       }
                   }
                    Rectangle {
                        id: hidden
                        width: .3 * ppic.height
                        height: .3 * ppic.height
                        anchors.right:parent.right
                        anchors.top:parent.top
                        visible: show_hidden && has_hidden
                        z: 2
                        radius: width
                        color: "orange"
                    }
                 }

                ToxBadge {
                    friendUid: uid
                    Layout.minimumWidth: 14
                    Layout.maximumWidth: 14
                    Layout.minimumHeight: 14
                    Layout.maximumHeight: 14
                    Layout.alignment: Qt.AlignVCenter
                }

                 Text {
                    // note: we don't censor the text on desktop, if they are already in your
                    // list, being able to see the text is a little more important.
                    text: display
                    elide: Text.ElideRight
                    clip: true
                    Layout.alignment: Qt.AlignLeft
                    Layout.fillWidth: true
                    color: "white"
                    font.weight: Font.Light
                    font.pixelSize: applicationWindow1.font.pixelSize
                    renderType: Text.QtRendering
                }
           }
           MouseArea {
               anchors.fill: drow
               acceptedButtons: Qt.LeftButton|Qt.RightButton
               onClicked: (mouse)=> {
                   console.log("click")
                   console.log(index)
                   listView2.currentIndex = index
                   if(multiselect_mode) {
                       listView2.model.toggle_selected(uid)
                       if(!listView2.model.at_least_one_selected())
                           multiselect_mode = false
                   }   else {                     
                       if(mouse.button === Qt.LeftButton) {
                           uid_selected(uid, "clicked-nopush")
                       } else if(mouse.button === Qt.RightButton) {
                           uid_selected(uid, "hold")
                       }
                   }

               }
               onPressAndHold:  {
                   listView2.currentIndex = index
                   multiselect_mode = true
                   listView2.model.toggle_selected(uid)
                   if(Qt.platform.os == "android") {
                   notificationClient.vibrate(50)
                   }
               }


           }

       }

   }
   
   onMultiselect_modeChanged: {
       listView2.model.set_all_selected(false)
   }

   Component.onCompleted: {
       model = ConvListModel
       bare_conv_list.uid_selected.connect(top_dispatch.uid_selected)
       current_uid = top_dispatch.last_uid_selected
       sync_current_uid()
   }

   onVisibleChanged: {
       multiselect_mode = false
       sync_current_uid()
   }

   Connections {
       target: top_dispatch
       function onUid_selected(uid, action) {
           bare_conv_list.current_uid = uid
           bare_conv_list.sync_current_uid()
       }
   }

   Connections {
       target: ConvListModel
       function onLayoutChanged() { bare_conv_list.sync_current_uid() }
       function onRowsInserted(parent, first, last) { bare_conv_list.sync_current_uid() }
       function onRowsRemoved(parent, first, last) { bare_conv_list.sync_current_uid() }
       function onRowsMoved(parent, start, end, destination, row) { bare_conv_list.sync_current_uid() }
       function onModelReset() { bare_conv_list.sync_current_uid() }
       function onDataChanged(topLeft, bottomRight, roles) { bare_conv_list.sync_current_uid() }
   }
   
   Rectangle {
       color: "dimgray"
       anchors.fill: parent
   ListView {
       id: listView2
       anchors.fill:parent

       //visible: !show_grid.grid_checked

       model: ConvListModel
        delegate: convlist_delegate
        clip: true
        section.property: "tox_section"
        section.delegate: Rectangle {
            id: sectionRoot
            height: 24
            visible: section !== ""
            color: "#444444"

            property string localToxUserStatus: core.tox_get_user_status()

            Rectangle {
                height: 1
                color: "#666666"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.bottom: parent.bottom
            }
            Row {
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                anchors.leftMargin: 8
                spacing: 6
                Image {
                    width: 16
                    height: 16
                    anchors.verticalCenter: parent.verticalCenter
                    fillMode: Image.PreserveAspectFit
                    source: {
                        if (!core.tox_enabled) return "qrc:/new/prefix1/icons/tox-icon-purple.svg"
                        if (localToxUserStatus === "busy") return "qrc:/new/prefix1/icons/tox-icon-red.svg"
                        if (localToxUserStatus === "away") return "qrc:/new/prefix1/icons/tox-icon-orange.svg"
                        return "qrc:/new/prefix1/icons/tox-icon-green.svg"
                    }
                }
                Text {
                    text: section
                    color: "white"
                    font.bold: true
                    font.pixelSize: applicationWindow1.font.pixelSize
                }
            }
            Connections {
                target: core
                function onTox_user_status_changed(status) {
                    localToxUserStatus = status
                }
            }
        }
        highlight: Rectangle { z:3 ; color: primary_light; opacity: .3}
       highlightMoveDuration: 200
       highlightMoveVelocity: -1
       //spacing: 3

       ScrollBar.vertical: ScrollBar { 
           background: Rectangle {
               color: "lightgreen"
           }

       }

   }
   }

   Label {
       id: empty_help
       anchors.fill: parent

       anchors.margins: mm(3)
       wrapMode: Text.WordWrap

       text: qsTr("(NO DM's yet)")
       z: 5
       visible: {ConvListModel.count === 0}
   }

}
