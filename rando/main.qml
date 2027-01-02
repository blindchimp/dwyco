
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
import QtQuick
import QtQuick.Window
import QtQuick.Controls.Material
import QtQuick.Layouts
//import QtQuick.Dialogs
import QtCore
import dwyco

ApplicationWindow {
    property real contentScaleFactor: screenDpi / 160
    function dp(value) {
        return value
        //return value * contentScaleFactor
    }
    function dpi_to_str() {
        if(screenDpi <= 240)
            return "mdpi"
        else if(screenDpi <= 320)
            return "hdpi"
        else
            return "hdpi"
    }

    function mi(icon) {
        var str
        str = "qrc:/material/icons/material/"
        str += dpi_to_str()
        str += "/"
        str += icon
        return str
    }
    // attempt to convert an absolute length into the
    // number of pixels on the screen
    function cm(cm){
        if(Screen.pixelDensity)
            return cm*Screen.pixelDensity*10
        console.warn("Could not calculate 'cm' based on Screen.pixelDensity.")
        return 0
    }
    function mm(mm){
        if(Screen.pixelDensity)
            return mm*Screen.pixelDensity
        console.warn("Could not calculate 'mm' based on Screen.pixelDensity.")
        return 0
    }
    function inch(i){
        if(Screen.pixelDensity)
            return i*Screen.pixelDensity*10*2.54
        console.warn("Could not calculate 'inch' based on Screen.pixelDensity.")
        return 0
    }
    // takes a percent, and returns the number of pixels
    // corresponding that percentage of the given dimension
    // used when you just want to estimate that something should
    // take a certain percentage of the screen
    function vw(i){
        if(Screen.width)
            return i*(Screen.width/100)
        console.warn("Could not calculate 'vw' based on Screen.width.")
        return 0
    }
    function vh(i){
        if(Screen.height)
            return i*(Screen.height/100)
        console.warn("Could not calculate 'vh' based on Screen.height.")
        return 0
    }

    font.pixelSize: {is_mobile ? Screen.pixelDensity * 2.5 : font.pixelSize}
    font.weight: Font.Bold

    function sec_to_hours(s) {
        return Math.trunc(s / 3600)
    }
    function leftover_mins(s) {
        return Math.trunc((s % 3600) / 60)
    }
    function simple_time_left(s) {
        var h = sec_to_hours(s)
        if(h == 0) {
            var m = leftover_mins(s)
            return m.toString() + qsTr(" Minutes")
        } else {
            return h.toString() + qsTr(" Hours")
        }
    }
    
    
    property color primary : "#673AB7"
    property color primary_dark : "#512DA8"
    property color primary_light : "#D1C4E9"
    property color accent : "#009688"
    property color primary_text : "#212121"
    property color secondary_text : "#727272"
    property color icons : "#FFFFFF"
    property color divider : "#B6B6B6"

    property color amber_light : "#FFECB3"
    property color amber_dark : "#FF6F00"
    property color  amber_accent: "#FFAB00"
    property int pct: 20

    property bool sent_badge: false
    property bool recv_badge: false

    property string the_man: "5a098f3df49015331d74"
    property string redist: "13404a7fc7664a943a20"

    property int default_map_zoom: 5

    function picht() {
        return vh(pct) - mm(.5)
    }

    Material.theme: Material.Light
    Material.accent: "white"
    Material.primary: primary
    //Material.foreground: "white"

    property int profile_bootstrapped : 0
    property bool server_account_created: false
    property int android_img_pick_hack: 0

    property bool dwy_invis: false
    property bool dwy_quiet: false
    property bool dwy_freebies: true
    property bool show_unreviewed: false
    property bool expire_immediate: false
    property bool show_hidden: true
    property bool show_archived_users: false
    property bool is_mobile
    property bool hard_close: false

    // system bar safe area insets (status bar / navigation bar). edge-to-edge
    // is enforced on android api 35+ when targeting sdk 36, so without this
    // the qt quick content draws underneath the system bars. the QtQuick
    // SafeArea attached type (qt 6.9+) reflects the window insets reported by
    // the platform, and reports zero on desktop and once an ancestor has laid
    // out its children inside the safe area.
    property real safeTop: is_mobile ? contentItem.SafeArea.margins.top : 0
    property real safeBottom: is_mobile ? contentItem.SafeArea.margins.bottom : 0
    property real safeLeft: is_mobile ? contentItem.SafeArea.margins.left : 0
    property real safeRight: is_mobile ? contentItem.SafeArea.margins.right : 0

    is_mobile: {return Qt.platform.os === "android" || Qt.platform.os === "ios"}

    function datesec() {
        return Math.round(Date.now() / 1000)
    }

    id: applicationWindow1
    visible: true
    // android will override this and go full screen, which is
    // what we want. for desktop versions, not sure what might be
    // best.
    width: 800
    height: 600
    // this might be helpful for windows users, as they
    // seem to get confused with multiple windows running around
    // at the same time.
    //width: Screen.width
    //height: Screen.height
    title: qsTr("Dwyco Rando")
    // on mobile the window content extends edge-to-edge under the transparent
    // system bars. the default Material window background is white, which shows
    // through as a white strip behind the status/nav bars (and white icons on
    // white). paint the window itself in the brand color so the strip above the
    // status bar and below the nav bar matches the app and the (white) icons
    // contrast properly.
    color: is_mobile ? primary_dark : Material.backgroundColor

    MessageYN {
        id: confirm_delete2
        title: "Delete Non-favorites?"
        //icon: StandardIcon.Question
        text: "Delete Non-favorite pictures?"
        informativeText: "This KEEPS FAVORITE pictures"
        //standardButtons: StandardButton.Yes | StandardButton.No
        onYesClicked: {
            var i
            var u
            for(i = 0; i < ConvListModel.count; i++) {
                u = ConvListModel.get(i).uid
                core.clear_messages_unfav(u)
            }

            close()
        }
        onNoClicked: {
            close()
        }
    }

    MessageYN {
        id: confirm_delete
        title: "Delete all"
        //icon: StandardIcon.Question
        text: "Delete ALL pictures?"
        informativeText: "This REMOVES FAVORITE pictures too."
        //standardButtons: StandardButton.Yes | StandardButton.No
        onYesClicked: {
            ConvListModel.set_all_selected(true)
            ConvListModel.delete_all_selected()
            close()
        }
        onNoClicked: {
            close()
        }
    }

    property int close_bounce: 0

    // shared by the desktop window close event and the android back key.
    // since qt 6.12 a back press is no longer delivered as a close event on
    // android (it backgrounds the app instead), so the back shortcut below
    // has to do the same navigation the close handler used to do. pass null
    // when there is no close event to accept, and quit by hand when the user
    // confirms the exit.
    function handle_back(close) {
        var have_close = close !== null && close !== undefined

        if(hard_close) {
            if(have_close)
                close.accepted = true
            return
        }

        // special cases, don't let them navigate around the
        // initial app setup
        if(profile_bootstrapped === 0) {
            if(have_close)
                close.accepted = false
            return
        }

        if(!server_account_created && blank_page.visible) {
            if(have_close)
                close.accepted = false
            return
        }

        if(stack.depth > 1) {
            if(have_close)
                close.accepted = false
            stack.pop()
            return
        }

        if(bounce_opacity.running) {
            if(Qt.platform.os == "android") {
                notificationClient.start_background()
                notificationClient.set_lastrun()
            }
            if(have_close) {
                close.accepted = true
            } else {
                // there is no close event to accept for a back key, so quit
                // explicitly, the same way the app's other exit paths do.
                hard_close = true
                Qt.quit()
            }
            return
        }

        if(have_close)
            close.accepted = false
        bounce_opacity.start()
    }

    onClosing: (close) => handle_back(close)

    // qt 6.12: the android back gesture/key is a navigation request, not a
    // window close, so onClosing no longer fires for it. a window-level
    // shortcut sees the back key regardless of which item has focus, which
    // matches how the close handler used to behave.
    Shortcut {
        sequences: ["Back"]
        enabled: Qt.platform.os == "android"
        onActivated: handle_back(null)
    }

    Component.onCompleted: {
        // this is a bit of a kluge: we used to ask for permission
        // on startup. but android won't let us q-up multiple permission
        // requests at the same time. so we know we only need post_notifications
        // first, then camera when the user uses the camera button. which should
        // be an ok solution for now (maybe if they fiddle the permissions
        // directly, it could get into a weird situation, but that is unlikely.)

        // if(camera_permission.status != Qt.PermissionStatus.Granted) {
        //     console.log("CAMERA DENIED")
        //     camera_permission.request()
        // } else {
        //     console.log("CAMERA ALLOWED")
        // }

        // AndroidPerms.request_sync("android.permission.CAMERA")
        // AndroidPerms.request_sync("android.permission.POST_NOTIFICATIONS")
    }

    CameraPermission {
        id: camera_permission
        onStatusChanged: {
            if(status == Qt.PermissionStatus.Granted) {
                console.log("Camera now granted")
            } else {
                console.log("Camera denied again")
            }

        }
    }


    Label {
        id: close_bounce_msg
        text: "Back once more to exit..."
        color: "white"
        anchors.centerIn: parent
        z: 5
        background: Rectangle {
            radius: 3
            color: "black"
        }

        opacity: 0.0
        NumberAnimation {
               id: bounce_opacity
               target: close_bounce_msg
               properties: "opacity"
               from: 1.0
               to: 0.0
               duration: 3000
          }
    }

    
    Drawer {
        id: drawer
        interactive: {stack.depth === 1 && profile_bootstrapped === 1 && server_account_created}
        width: Math.min(applicationWindow1.width, applicationWindow1.height) / 3 * 2
        height: applicationWindow1.height

        AppDrawer {
            id: drawer_contents
            padding: 0
            //width: Math.min(applicationWindow1.width, applicationWindow1.height) / 3 * 2
            //height: applicationWindow1.height
            onClose: {
                drawer.close()
            }

            onVisibleChanged: {
                if(visible) {
                    //drawer_contents.circularImage.source = core.uid_to_profile_preview(core.get_my_uid())
                    drawer_contents.text1.text = core.uid_to_name(core.get_my_uid())
                    drawer_contents.tech_uid.text = "(#" + core.get_my_uid().substr(0, 8) + ")"
                    rando_status.refresh()
                }

            }
        }
    }


//    footer: RowLayout {
//            Item {
//                Layout.fillWidth: true
//            }

//            Label {
//                id: hwtext
//            }
//            Label {
//                id: db_status
//                text: core.is_database_online === 0 ? "db off" : "db on"
//            }
//        }

    Item {
        id: top_dispatch
        signal uid_selected(string uid, string action)
        signal profile_updated(int success)
        signal video_display(int ui_id, int frame_number, string img_path)
        signal camera_snapshot(string filename)
        signal uid_resolved(string uid)
        //signal image_picked(string fn)

        property string last_uid_selected: ""
        visible: false
        enabled: false

        onUid_selected: (uid, action) => {
            console.log("UID SELECTED", uid)
            last_uid_selected = uid
        }
    }

    // Loader {
    //     id: cam

    //     property string next_state
    //     property string ok_text: "Send"
    //     //anchors.fill: parent
    //     visible: false
    //     active: visible

    //     onLoaded: {
    //         item.state_on_close = cam.next_state
    //         item.ok_pv_text = cam.ok_text
    //     }

    //     onVisibleChanged: {
    //         if(visible) {
    //             source = "qrc:/DeclarativeCamera.qml"
    //             //vid_cam_preview.active = false
    //         }
    //     }

    // }

    DSettings {
        id: settings_dialog
        visible: false

    }

    Loader {
        id: about_dialog
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/About.qml"
            }
        }
    }

    Loader {
        id: restore_auto_backup
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/RestoreAutoBackup.qml"
            }
        }
    }

    Loader {
        id: help_dialog
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/Help.qml"
            }
        }
    }

    SimpleMsgList {
        id: simple_msg_list
        visible: false
    }

    DwycoMsgList {
        id: themsglist
        uid: top_dispatch.last_uid_selected
    }

    MsgView {
        id: themsgview
        //anchors.fill: parent
        visible: false
    }

    Loader {
        id: rando_status
        property int num_sent: 0
        property int num_recv: 0
        property int next_freebie: 0

        function refresh() {
            active = false
            source = ""
            source = core.get_msg_count_url(dwy_freebies ? 1 : 0)
            active = true
        }

        visible: false
        active: false

        onLoaded: {
            num_sent = item.num_sent
            num_recv = item.num_recv
            next_freebie = item.next_freebie
        }
    }

//    SimpleMsgBrowse {
//        id: simp_msg_browse
//        model: themsglist
//        to_uid: top_dispatch.last_uid_selected
//        visible: false

//    }

//    SimpleTagMsgBrowse {
//        id: simp_tag_browse
//        model: themsglist
//        visible: false
//    }

    ProfileDialog {
        id: profile_dialog
        visible: false
    }

    MapImage {
        id: mapimage
        //lat: 39.739200
        //lon: -104.984700
        visible: false
    }

    GeoListView {
        id: geolist
        visible: false
    }


    StackView {
        id: stack
        //initialItem: userlist
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
        anchors.bottomMargin: safeBottom
        visible: true
        onDepthChanged: {
//            if(depth === 1)
//                simp_tag_browse.to_tag = ""
        }

        
    }

    FName {
        id: fname
    }

    Reindex {
        id: background_reindex
        visible: false
    }

    DwycoCore {
        id: core
        property int is_database_online: -1
        property int is_chat_online: -1

        objectName: "dwyco_singleton"
        client_name: {"rando-" + Qt.platform.os + "-" + core.buildtime}
        Component.onCompleted: {
//            if(core.android_migrate === 1)
//            {
//                stack.push(migrate_page)
//                return
//            }

            var a
            a = get_local_setting("first-run")
            if(a === "") {
                //stack.push(simple_msg_list)
                //stack.push(blank_page)
                stack.push(profile_dialog)
                // don't need a reindex_complete
                set_local_setting("reindex1", "1")

            } else {
                a = get_local_setting("reindex1")
                if(a === "")
                {
                    stack.push(background_reindex)
                    return
                }

                init()
                stack.push(simple_msg_list)
                profile_bootstrapped = 1
            }
            a = get_local_setting("acct-created")
            if(a === "") {
                server_account_created = false
            } else {
                server_account_created = true
            }
            if(profile_bootstrapped === 1 && !server_account_created) {
                stack.push(blank_page)
            }

            if(Qt.platform.os == "android") {
                notificationClient.cancel()
            }

            a = get_local_setting("quiet")
            if(a === "" || a === "false") {
                dwy_quiet = false
                if(Qt.platform.os == "android") {
                notificationClient.set_quiet(0)
                }
            } else {
                dwy_quiet = true
                if(Qt.platform.os == "android") {
                notificationClient.set_quiet(1)
                }
            }


            a = get_local_setting("invis")
            if(a === "" || a === "false") {
                dwy_invis = false
            } else {
                dwy_invis = true
            }

            a = get_local_setting("show_unreviewed")
            if(a === "" || a === "0") {
                show_unreviewed = false
            } else {
                show_unreviewed = true
            }

            a = get_local_setting("send_freebies")
            if(a === "" || a === "true") {
                dwy_freebies = true
            } else {
                dwy_freebies = false
            }
        }


        Component.onDestruction: {
            console.log("die")
            if(Qt.platform.os == "android") {
                notificationClient.cancel()
                notificationClient.set_lastrun()
            }
            exit()
        }

//        onMigration_complete: {
//            Qt.quit()
//        }

        onServer_login: (msg, what)=> {
           
            console.log(msg)
            console.log(what)
            if(what === 1) {
                set_local_setting("acct-created", "true")
                server_account_created = true
                //rando_status.source = core.get_msg_count_url(dwy_freebies ? 1 : 0);
                rando_status.refresh()
            }
            if(Qt.platform.os == "android") {
                //notificationClient.set_msg_count_url(core.get_msg_count_url())
                notificationClient.log_event()
                notificationClient.set_lastrun()
            }
        }

        onNew_msg: (from_uid, txt, mid) => {
            console.log(from_uid)
            console.log(txt)
            console.log(mid)
            console.log("msglist", themsglist.uid)
            if(from_uid === themsglist.uid) {
                themsglist.reload_model();
                console.log("RELOAD nm")
            }
            if(from_uid === the_man) {
                if(from_uid !== themsglist.uid)
                    sent_badge = true
            } else {
                if(from_uid !== themsglist.uid)
                    recv_badge = true
            }

        }

        onSys_msg_idx_updated: (uid, prepend) => {
            console.log("update idx", uid)
            console.log("upd" + uid + " " + themsglist.uid)
            if(uid === themsglist.uid) {
                themsglist.reload_model()

                console.log("RELOAD msg_idx")
            }
            if(prepend === 1) {
                if(uid === the_man) {

                } else {

                }
            }
        }

        onMsg_send_status: (status, recipient, pers_id) => {
            console.log(pers_id, status, recipient)
            //hwtext.text = status
            if(status === DwycoCore.MSG_SEND_START ||
                    status === DwycoCore.MSG_SEND_FAIL ||
                    status === DwycoCore.MSG_SEND_CANCELED ||
                    status === DwycoCore.MSG_SEND_SUCCESS) {
                //sound_sent.play()
                if(recipient === "" || themsglist.uid === recipient) {
                    themsglist.reload_model()

                }

            }
        }

        onMsg_progress: (pers_id, recipient, msg, percent_done)=> {
            console.log(pers_id, msg, percent_done)
            //hwtext.text = msg + " " + String(percent_done) + "%"
        }

        onProfile_update: (success)=> {
            top_dispatch.profile_updated(success)
        }

        onQt_app_state_change: (app_state)=> {
            console.log("app state change ", app_state)
            if(app_state === 0) {
                // resuming
                themsglist.reload_model()
                //pwdialog.state = "resume"
            } else {
                drawer.close()
                //pwdialog.state = "pause"
            }
            if(Qt.platform.os == "android") {
                notificationClient.set_lastrun()
            }
                

        }

        onImage_picked: (fn)=> {
                            console.log("image " + fn)
                            simple_msg_list.snapshot(fn)

                        }

//        onAny_unviewedChanged: {
//            if(any_unviewed)
//                set_badge_number(1)
//            else
//                set_badge_number(0)
//        }

        onClient_nameChanged: (client_name) => {
            core.update_dwyco_client_name(core.client_name)
        }
    }

    Rectangle {
        id: blank_page
        visible: false
        color: "green"
        BusyIndicator {
           running: parent.visible
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
        }
        z: 5
    }

//    Migrate {
//        id: migrate_page
//        visible: false
//    }
    Rectangle {
        id: emergency_quit
        visible: core.emergency_exit !== 0
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
        anchors.bottomMargin: safeBottom
        color: "yellow"
        z: 10
        RowLayout {

            anchors.fill: parent
            anchors.margins: mm(2)

            spacing: mm(3)
            Button {
                text: "Quit"
                onClicked: {
                    expire_immediate = true
                    hard_close = true
                    Qt.quit()
                }
            }
            Label {
                text: "Message servers changed, Click QUIT and then restart."
                Layout.fillWidth: true
            }

        }
    }


    onServer_account_createdChanged: {
        if(server_account_created && blank_page.visible) {
            stack.pop()
        }
        if(server_account_created && profile_dialog.visible) {
            stack.replace(simple_msg_list)
        }
    }


    Timer {
        id: service_timer
        interval: 30; running:true; repeat:true
        onTriggered: {
            if(core.database_online() !== core.is_database_online) {
                core.is_database_online = core.database_online()
            }
            if(core.service_channels() === 1)
                service_timer.interval = 1
            else
                service_timer.interval = 30
        }
    }
}




