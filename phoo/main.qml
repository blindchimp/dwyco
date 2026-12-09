/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0.
*/
//import QtQml
import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts
import QtQuick.Dialogs
import QtMultimedia
import QtCore
import dwyco
//import Qt.labs.platform as Mumble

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
    
    property color primary : "#673AB7"
    property color primary_dark : core.this_uid === the_man ? "#512D18" : "#512DA8"
    property color primary_light : core.this_uid === the_man ? "#D1CA39" : "#D1C4E9"
    property color accent : "#009688"
    property color primary_text : "#212121"
    property color secondary_text : "#727272"
    property color icons : "#FFFFFF"
    property color divider : "#B6B6B6"

    property color amber_light : "#FFECB3"
    property color amber_dark : "#FF6F00"
    property color  amber_accent: "#FFAB00"
    property int pct: 20

    property string the_man: "5a098f3df49015331d74"

    function picht() {
        return vh(pct) - mm(.5)
    }

    function maybeAutoLoginTox() {
        if(core.get_local_setting("tox_auto_login") !== "1")
            return
        tox_state.refresh()
        if(core.tox_enabled && core.tox_needs_password())
            openToxSignIn()
    }

    function openToxSignIn() {
        if (!core.tox_enabled)
            core.enable_tox()
        tox_state.refresh()
        if (core.tox_needs_password()) {
            toxAutoLoginInput.text = ""
            toxAutoLoginError.text = ""
            toxAutoLoginDialog.open()
            toxAutoLoginInput.forceActiveFocus()
        } else {
            // enable_tox() above did not go through a sign in, so the
            // sticky setting has to be set here too or the next start
            // won't come back up signed in.
            core.set_local_setting("tox_enabled", "1")
        }
    }

    // ---- single source of truth for tox state ----
    //
    // the tox page and the tox save page each show a status panel, and
    // they have to agree. they used to each sample core on their own into
    // their own cached properties, which drifted apart: core's
    // tox_save_exists() / tox_save_is_encrypted() / tox_needs_password()
    // are invokable methods with no notify signal, and some mutating
    // calls (tox_set_save_password) emit nothing at all,
    // so neither page can be driven by bindings alone.
    //
    // so the state is sampled here, once, and both pages read it. any
    // operation that changes the state without emitting a signal still has
    // to call tox_state.refresh() by hand.

    QtObject {
        id: tox_state

        property bool present: false
        property bool encrypted: false
        property bool enabled: false
        property bool needsPassword: false
        property bool connected: false
        property string selfName: ""
        property string selfAddress: ""
        // "empty" | "locked" | "signedout" | "signedin"
        property string state: "empty"
        // short form of the address. signed out there is no live address,
        // so fall back to the last one this device used, so both pages
        // always show the same id.
        property string displayId: "-"
        property bool displayIdCached: false
        property string cachedName: core.get_local_setting("cached_tox_name")
        property string cachedAddress: core.get_local_setting("cached_tox_address")

        // one place to ask "is a save loaded but not running", regardless
        // of whether it is sitting behind a password.
        readonly property bool signedOut: state === "signedout" || state === "locked"

        // single wording for the status line, shared so it cannot disagree
        readonly property string statusText: {
            if (state === "empty")
                return "No Tox save on this device"
            if (state === "signedin")
                return connected ? "Signed in · Connected"
                                 : "Signed in · Connecting…"
            return "Signed out"
        }

        readonly property color dotColor: {
            if (state === "signedin")
                return connected ? "green" : "orange"
            if (state === "empty")
                return "#999"
            return "red"
        }

        // ---- how the save on disk compares to the copy on your devices ----
        //
        // this reports the actual differences between the two copies -- friend
        // list, profile name, status, nospam, password protection -- instead
        // of inferring which is "newer" from timestamps. that was both noisy
        // (toxcore rewrites connection state constantly, so the two saves
        // rarely matched byte for byte) and undecidable for a password
        // protected save, where a fresh encryption nonce on every write meant
        // the bytes could never match at all.
        //
        // lives here rather than on either page because both the tox page and
        // the tox save page show it, and they must never disagree.
        //
        // named so the switches below don't read as a table of magic numbers.
        // these mirror TOX_DIFF_* in bld/cdc32/toxbridge.h and must stay in step
        // with it.
        readonly property int diffSame: 0
        readonly property int diffDifferent: 1
        readonly property int diffNotShared: 2
        readonly property int diffUnreadable: 3
        readonly property int diffDifferentId: 4

        property var diff: ({})
        readonly property int diffState:
            diff.state !== undefined ? Number(diff.state) : diffSame
        readonly property var differences:
            diff.differences !== undefined ? diff.differences : []

        // the backend decodes names and aliases to QString before handing them over,
        // so this arrives as a plain string already. the byte branches that used
        // to be here called String.fromUtf8(), which is a qt 4/qtscript thing
        // that does not exist in qt 6 -- it threw a TypeError and blanked every
        // diff line that quoted a name.
        function asText(v) {
            if (v === undefined || v === null)
                return ""
            return String(v)
        }

        // identify a friend by the name the user gave them, falling back to a
        // short slice of the tox-id so the line still says who.
        function friendLabel(d) {
            var alias = asText(d.detail)
            if (alias.length > 0)
                return alias
            var pk = d.who !== undefined ? String(d.who) : ""
            if (pk.length > 12)
                return pk.substring(0, 12) + "\u2026"
            return pk.length > 0 ? pk : "a contact"
        }

        // one sentence per difference, in the order the backend reports them
        // (profile fields first, then the friend list).
        //
        // which side of the comparison a friend difference points at is decided
        // by the merge walk in tox_bridge_compare_saves():
        //   friend_added   -- in the save on disk, missing from the shared copy,
        //                     and detail is the alias from the save on disk
        //   friend_removed -- in the shared copy, missing from the save on disk,
        //                     and detail is the alias from the shared copy
        // so each of the three below names the side its own label came from.
        function diffLine(d) {
            switch (d.kind) {
            case "friend_added":
                return friendLabel(d) + " is on this device, not on your other devices"
            case "friend_removed":
                return friendLabel(d) + " is on your other devices, not on this device"
            case "friend_renamed":
                // detail is this device's alias, so quote it as ours rather
                // than letting the name read as the one your other devices use.
                return "named \"" + friendLabel(d) + "\" on this device, "
                       + "differently on your other devices"
            case "name_changed":
                // detail is this device's value. say whose it is, since only
                // one side is being quoted.
                return "this device's profile name is \"" + asText(d.detail) + "\""
            case "status_changed":
                return "this device's status message is \"" + asText(d.detail) + "\""
            case "nospam_changed":
                // the backend reports nospam as a decimal string while the
                // tox-id on screen is hex, so naming the number would invite a
                // wrong comparison. just say which side it differs on.
                return "the number at the end of your tox-id is different "
                       + "on this device"
            case "password_changed":
                return asText(d.detail) === "1"
                       ? "this device's save is password protected, "
                         + "your other devices' is not"
                       : "your other devices' save is password protected, "
                         + "this device's is not"
            }
            return "something differs"
        }

        // the bullet list is capped, so a big friend diff doesn't push the save
        // page around. the summary below carries the counts, so the tail lines
        // it stands in for are the ones that repeat the least.
        //
        // the repeaters bind straight to `differences` and drop the tail with
        // `visible: index < diffBulletCap` in the delegate. a sliced array
        // handed to a repeater's model would work too, but an invisible
        // delegate is cheaper to reason about and costs the ColumnLayout no
        // space either way.
        readonly property int diffBulletCap: 5
        readonly property int diffHidden:
            Math.max(0, differences.length - diffBulletCap)
        readonly property string diffOverflow:
            diffHidden > 0
            ? "• and " + diffHidden + " more difference"
              + (diffHidden === 1 ? "" : "s")
            : ""

        // tally the differences by kind. a plain counter rather than anything
        // cleverer, so it can't drift out of step with the bullets above.
        function diffCounts() {
            var c = { added: 0, removed: 0, renamed: 0, name: 0,
                      status: 0, nospam: 0, password: 0 }
            for (var i = 0; i < differences.length; ++i)
            {
                switch (differences[i].kind) {
                case "friend_added":     ++c.added;    break
                case "friend_removed":   ++c.removed;  break
                case "friend_renamed":   ++c.renamed;  break
                case "name_changed":     ++c.name;     break
                case "status_changed":   ++c.status;   break
                case "nospam_changed":   ++c.nospam;   break
                case "password_changed": ++c.password; break
                }
            }
            return c
        }

        function countPhrase(n, one, many) {
            return n + " " + (n === 1 ? one : many)
        }

        // one plain sentence saying how the two copies differ in size and kind,
        // above the per-item bullets. "2 contacts only on this device, 1 only
        // on your other devices" tells the user more at a glance than a wall of
        // bullets does, and costs nothing when they only wanted the count.
        //
        // keys off the counts, not off the state code. asking diffState for
        // permission meant the summary silently vanished in every state except
        // DIFFERENT, which is exactly the state where the headline already
        // says there IS a difference and the bullets below are all the detail
        // the user gets. counting the differences directly answers the same
        // question without depending on the backend labelling the state.
        function diffSummary() {
            var c = diffCounts()
            var bits = []
            if (c.added > 0)
                bits.push(countPhrase(c.added, "contact", "contacts")
                           + " only on this device")
            if (c.removed > 0)
                bits.push(countPhrase(c.removed, "contact", "contacts")
                           + " only on your other devices")
            if (c.renamed > 0)
                bits.push(countPhrase(c.renamed, "contact", "contacts")
                           + " named differently")
            if (c.name > 0)
                bits.push("different profile name")
            if (c.status > 0)
                bits.push("different status message")
            if (c.nospam > 0)
                bits.push("different tox-id number")
            if (c.password > 0)
                bits.push("different password protection")
            return bits.join(", ")
        }

        // headline above the list
        //
        // "your other devices" is the shared copy, and is used consistently
        // across all three functions. say "your devices" instead and it reads
        // as though it includes this one, which makes "this device and your
        // devices match" close to meaningless.
        function diffHeadline(s) {
            switch (s) {
            case diffSame:
                return "This device's Tox save matches the one on your other devices"
            case diffDifferent:
                return "Your Tox save is different on your other devices"
            case diffNotShared:
                return "Not shared with your other devices yet"
            // these two are unrelated causes, so they get their own headlines
            // rather than sharing one and leaving the detail to explain which
            // happened.
            case diffUnreadable:
                return "Can't compare — this Tox save is password protected"
            case diffDifferentId:
                return "Can't compare — the shared copy is a different tox-id"
            }
            return ""
        }

        // one sentence of consequence under the list. deliberately doesn't name
        // the copy buttons: this renders on both the tox page and the tox save
        // page, and only the latter has those buttons. the tox save page spells
        // out what each button does in copyDirectionNote() below.
        function diffDetail(s) {
            switch (s) {
            case diffSame:
                return "Friend list, name, status, tox-id and password "
                       + "protection all match."
            case diffDifferent:
                return "Nothing syncs by itself — you choose which copy wins."
            case diffNotShared:
                return "Only this device has a copy of this Tox save."
            case diffUnreadable:
                return "Sign in to compare it with the copy on your "
                       + "other devices."
            case diffDifferentId:
                return "The shared copy belongs to a different tox-id, so it "
                       + "can't be compared with the save on this device."
            }
            return ""
        }

        function diffColor(s) {
            switch (s) {
            case diffSame: return "#3a8"  // same
            case diffDifferent: return "#c80"  // real differences
            case diffNotShared: return "#999"  // not shared
            case diffUnreadable: return "#999"  // can't compare
            case diffDifferentId: return "#999"  // can't compare
            }
            return "transparent"
        }

        // both copy buttons write tox_save.tox, in opposite directions, and
        // neither label says so. this is the one place that spells it out.
        function copyDirectionNote() {
            return "\"Share with my devices\" copies this device's Tox save "
                   + "(tox_save.tox) out to your other devices. "
                   + "\"Use this tox-id\" copies a shared save in over tox_save.tox "
                   + "on this device, replacing whatever is there. "
                   + "Neither happens on its own."
        }

        function refresh() {
            present = core.tox_save_exists()
            encrypted = core.tox_save_is_encrypted()
            enabled = core.tox_enabled
            needsPassword = core.tox_needs_password()
            connected = core.tox_connected !== 0
            selfAddress = core.tox_self_address
            selfName = core.tox_get_name()
            diff = core.tox_compare_saves()

            if (!present)
                state = "empty"
            else if (enabled && !needsPassword)
                state = "signedin"
            // an encrypted save is only "locked" while a password is still
            // missing. an offline unlock (or a sign out with the password
            // still remembered) moves it to "signedout", where "Sign in"
            // starts tox without asking for the password again.
            else if (encrypted && needsPassword)
                state = "locked"
            else
                state = "signedout"

            if (state === "signedin") {
                displayIdCached = false
                var a = selfAddress.length >= 8 ? selfAddress
                        : core.tox_get_self_public_key()
                displayId = a.length >= 8 ? a.substring(0, 8) + "…" : "-"
                // remember the live name/address so they survive a sign
                // out. both pages read these, and the delete path clears
                // them, so the two can never show different values.
                if (selfName !== cachedName) {
                    cachedName = selfName
                    core.set_local_setting("cached_tox_name", cachedName)
                }
                if (selfAddress !== cachedAddress) {
                    cachedAddress = selfAddress
                    core.set_local_setting("cached_tox_address", cachedAddress)
                }
            } else if (state === "signedout" || state === "locked") {
                // signed out with a save loaded: there is no live address,
                // so show the last one this device used for it.
                displayIdCached = true
                displayId = cachedAddress.length >= 8
                        ? cachedAddress.substring(0, 8) + "…" : "-"
            } else {
                // no save at all, so there is no id to show, however old
                // a cached one may be.
                displayIdCached = false
                displayId = "-"
            }
        }

        // the save is gone, so the remembered name/address are stale.
        function forgetCachedIdentity() {
            cachedName = ""
            cachedAddress = ""
            core.set_local_setting("cached_tox_name", "")
            core.set_local_setting("cached_tox_address", "")
            refresh()
        }
    }

    Connections {
        target: core
        // union of everything either tox panel cares about. core's
        // save-related values have no notify, so this list is maintained
        // by hand; any operation that changes them without emitting one
        // of these must call tox_state.refresh() explicitly.
        // note these also drive the sync state sampled in tox_state.refresh():
        // tox_saves_changed covers publish, adopt, unshare and inbound tag
        // churn, and the rest cover signing in and out. both tox pages already
        // hang their own list refreshes off these same signals.
        function onTox_enabledChanged() { tox_state.refresh() }
        function onTox_connectedChanged() { tox_state.refresh() }
        function onTox_connection_status_changed(connected) { tox_state.refresh() }
        function onTox_self_addressChanged() { tox_state.refresh() }
        function onTox_self_nameChanged() { tox_state.refresh() }
        function onTox_user_status_changed(status) { tox_state.refresh() }
        function onTox_import_finished() { tox_state.refresh() }
        function onTox_saves_changed() { tox_state.refresh() }
        function onTox_disabled_by_remote(holder) { tox_state.refresh() }
    }

    Material.theme: Material.Light
    Material.accent: accent
    Material.primary: primary

    property int profile_bootstrapped : 0
    property bool server_account_created: false
    // 1 = profile picture, 2 = chat picture, 3 = chat arbitrary file
    property int android_img_pick_hack: 0

    // this is set to true if the distributor requires user-generated content
    // to be censored (Google and Apple). When this is false, the display of
    // various content is controlled by the user "show_unreviewed" item.
    property bool corporate_censorship: is_mobile
    property bool dwy_invis: false
    property bool dwy_quiet: false
    property bool show_unreviewed: false
    property bool expire_immediate: false
    property bool show_hidden: true
    property bool show_archived_users: false
    property bool init_called: false

    property bool censor
    censor:  corporate_censorship || !show_unreviewed

    property bool up_and_running : {pwdialog.allow_access === 1 && profile_bootstrapped === 1 && server_account_created && core.is_database_online === 1}
    property int qt_application_state: 0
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

    is_mobile: {Qt.platform.os === "android" || Qt.platform.os === "ios"}
    // let's be serious, ca 2024 there is no practical choice regarding distribution
    // of mobile apps
    property string corporate_overlord
    corporate_overlord: {
        if(Qt.platform.os === "android")
            return "Google, Inc."
        if(Qt.platform.os === "ios")
            return "Apple, Inc."
        return ""
    }

    function beep() {
        if(dwy_quiet)
            return
        if(Qt.platform.os == "android") {
            notificationClient.beep()
        } else {
            sound_recv.play()
        }
    }

    property int last_msg_ts: 0
    property int beep_seconds: 180

    function receivedMsgBeep() {
        var now = datesec()
        var quiet_gap = now - last_msg_ts
        last_msg_ts = now
        if(dwy_quiet)
            return
        var not_viewing = Qt.platform.os === "android"
                          ? (qt_application_state !== 0)
                          : !applicationWindow1.active
        if(not_viewing || quiet_gap >= beep_seconds)
            beep()
    }

    onActiveChanged: {
        console.log("window active ", applicationWindow1.active)
    }

    property bool group_active
    group_active: core.active_group_name.length > 0 && core.group_status === 0 && core.group_private_key_valid === 1

    function pin_expire() {
        var expire
        var duration
        duration = core.get_local_setting("pin_duration")
        if(duration === "") {
            core.set_local_setting("pin_duration", "0")
            duration = "0"
        }
        if(expire_immediate)
            duration = "0"
        expire = datesec() + parseInt(duration, 10)
        return expire
    }

    function datesec() {
        return Math.round(Date.now() / 1000)
    }

    function censor_name(namestr) {
        var first = namestr.substr(0, 3)
        return first.concat("***")

    }
    function regular_profile(reviewed, regular) {
        return reviewed == 1 && regular == 1
    }

    id: applicationWindow1
    visible: true
    // android will override this and go full screen, which is
    // what we want. for desktop versions, not sure what might be
    // best.
    width: 800
    // on desktop give the window enough default height to show the
    // settings and tox pages without clipping their controls. mobile
    // goes fullscreen anyway, so leave it at 600.
    height: is_mobile ? 600 : 850
    // this might be helpful for windows users, as they
    // seem to get confused with multiple windows running around
    // at the same time.
    //width: Screen.width
    //height: Screen.height
    // on mobile the window content extends edge-to-edge under the transparent
    // system bars. the default Material window background is white, which shows
    // through as a white strip behind the status/nav bars (and white icons on
    // white). paint the window itself in the brand color so the strip above the
    // status bar and below the nav bar matches the app and the (white) icons
    // contrast properly.
    color: is_mobile ? primary_dark : Material.backgroundColor
    title: {
        qsTr("Dwyco ") + core.this_handle + (core.group_private_key_valid === 1 ?
                                                  " (" + core.active_group_name + " " + core.percent_synced + "%)" :
                                                  (core.group_status === 1 ?
                                                       "(Requesting " + core.active_group_name + ")" : "")) +
                                              (core.tox_available && core.tox_enabled && core.tox_self_name.length > 0 ?
                                                   " | Tox: " + core.tox_self_name : "") +
                                              (core.sync_schema_mismatch_count > 0 ?
                                                   "  [WARNING: group sync member needs upgrading]" : "")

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
            if(pwdialog.allow_access === 0)
                expire_immediate = true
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
        // prime the shared tox state so both tox panels start out
        // agreeing, before either page is ever shown.
        tox_state.refresh()

        if(camera_permission.status !== Qt.PermissionStatus.Granted) {
            console.log("CAMERA DENIED")
            camera_permission.request()
        } else {
            console.log("CAMERA ALLOWED")
        }
        if(microphone_permission.status !== Qt.PermissionStatus.Granted) {
            console.log("MIC DENIED")
            microphone_permission.request()
        } else {
            console.log("MIC ALLOWED")
        }

        //AndroidPerms.request_sync("android.permission.CAMERA")
        //AndroidPerms.request_sync("android.permission.POST_NOTIFICATIONS")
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

    MicrophonePermission {
        id: microphone_permission
        onStatusChanged: {
            if(status == Qt.PermissionStatus.Granted) {
                console.log("Mic now granted")
            } else {
                console.log("Mic denied again")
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
        interactive: {stack.depth === 1 && pwdialog.allow_access === 1 && profile_bootstrapped === 1 && server_account_created}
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

            Connections {
                target: core
                function onProfile_update(success) {
                    drawer_contents.circularImage.source = core.uid_to_profile_preview(core.get_my_uid())
                    drawer_contents.text1.text = core.uid_to_name(core.get_my_uid())
                }
            }

            onVisibleChanged: {
                if(visible) {
                    drawer_contents.circularImage.source = core.uid_to_profile_preview(core.get_my_uid())
                    drawer_contents.text1.text = core.uid_to_name(core.get_my_uid())
                }

            }
        }
    }


    footer: RowLayout {
        visible: dwyco_debug
            Label {
                id: ind_invis
                text: "Invis"
                visible: core.invisible
                color: "red"

            }
            Label {
                text: "Archived " + (core.total_users - ConvListModel.count).toString()
                visible: core.total_users > ConvListModel.count
                color: "red"
            }

            Item {
                Layout.fillWidth: true
            }


            Label {
                id: conns
                text: "conns " + SyncDescModel.connection_count.toString()
            }

            Label {
                id: hwtext

            }
            Label {
                id: db_status
                text: core.is_database_online === 0 ? "db off" : "db on"
            }
            Label {
                id: chat_status
                text: core.is_chat_online === 0 ? "chat off" : "chat on"
            }
    }
    
    Menu {
        id: moremenu
        x: parent.width - width
        transformOrigin: Menu.TopRight
        MenuItem {
            text: "Block user"
            onTriggered: {
                core.set_ignore(chatbox.to_uid, 1)
                stack.pop()
            }
        }
        MenuItem {
            text: "Block and Delete user"
            onTriggered: {
                // a tox friend is handled by the tox block dialog, which
                // offers the message removal itself. asking here first would
                // put two confirms in a row.
                if(!core.is_tox_friend(chatbox.to_uid)) {
                    confirm_block_delete.text = "Delete ALL messages from " + core.uid_to_name(chatbox.to_uid) + " and BLOCK them?"
                    confirm_block_delete.visible = true
                }
                else {
                    core.set_ignore(chatbox.to_uid, 1)
                    stack.pop()
                }
            }
            MessageYN {
                id: confirm_block_delete
                title: "Block and delete?"
                //icon: StandardIcon.Question
                text: "Delete ALL messages from user and BLOCK them?"
                informativeText: "This removes FAVORITE and HIDDEN messages too. (NO UNDO)"
                onYesClicked: {
                    core.set_ignore_now(chatbox.to_uid, 1)
                    core.delete_user(chatbox.to_uid)
                    themsglist.reload_model()
                    stack.pop()

                }
                onNoClicked: {
                    stack.pop()
                }
            }
        }

    }


    Item {
        id: top_dispatch
        signal uid_selected(string uid, string action)
        signal profile_updated(int success)
        signal video_display(int ui_id, int frame_number, string img_path)
        signal camera_snapshot(string filename)
        signal uid_resolved(string uid)
        //signal image_picked(string fn)

        property string last_uid_selected
        visible: false
        enabled: false

        onUid_selected: (uid, action) => {
            console.log("UID SELECTED", uid)
            last_uid_selected = uid

            if(action === "clicked") {
                stack.push(chatbox)
            }
            else if(action == "hold")
            {
                //stack.push(theprofileview)
               //stack.push(user_action_popup)
                user_action_popup.popup()
                //user_action_popup.visible = true

            }
        }
    }

    Loader {
        id: cam

        property string next_state
        property string ok_text: "Send"
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.bottomMargin: safeBottom
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
        visible: false
        active: visible

        onLoaded: {
            item.state_on_close = cam.next_state
            item.ok_pv_text = cam.ok_text
        }

        onVisibleChanged: {
            if(visible) {
                source = "qrc:/DeclarativeCamera.qml"
                //vid_cam_preview.active = false
            }
        }

    }

//    Loader {
//        id: settings_dialog
//        visible: false
//
//        onVisibleChanged: {
//            if(visible) {
//                source = "qrc:/DSettings.qml"
//            }
//        }
//    }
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

    DevGroup {
        id: device_group
        visible: false
        // onQuitnowChanged: {
        //     if(quitnow === true)
        //     {
        //         stack.push(device_group)
        //     }
        // }
    }

    ToxPage {
        id: tox_page
        visible: false
    }

    ToxAcct {
        id: tox_acct
        visible: false
    }

    ConvList {
        id: convlist
        visible: false
    }

    ChatList {
        id: chatlist
        visible: false
    }

    Item {
        id: chat_server

        property int connect_server: 0
        property bool auto_connect: false

        Connections {
            target: core
            function onQt_app_state_change(app_state) {
                if(app_state === 0) {
                    console.log("CHAT SERVER RESUME ")
                    if(chatlist.visible || public_chat.visible) {
                        if(core.chat_online() === 0) {
                             console.log("CHAT SERVER reconnect ")
                            core.switch_to_chat_server(chat_server.connect_server)
                            chat_server.auto_connect = true
                        }
                    }
                }
                if(app_state !== 0) {
                    console.log("CHAT SERVER PAUSE");

                    //core.disconnect_chat_server()
                }
            }

            function onServer_login(msg, what) {
                console.log("CHAT SERVER RESTART ", what, chat_server.auto_connect)
                if(what > 0) {
                    if(chat_server.auto_connect) {
                        core.switch_to_chat_server(chat_server.connect_server)
                    }
                }
            }
        }

    }


    Loader {
        id: cqres
        //anchors.fill: parent
        visible: false
        Component {
            id: wtf
            CQRes {}
        }
        onVisibleChanged: {
            if(visible)
                sourceComponent = wtf
        }

        //sourceComponent: wtf
    }

//    AdminBrowse {
//        id: adminfolder
//        folder: "file:///home/dwight/Downloads/tmp2"
//    }

    Loader {
        id: simpdir_rect

        visible: false
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/SimpDir.qml"
            }
        }
        onLoaded: {
            if(SimpleDirectoryList.count === 0)
                core.refresh_directory()
        }
    }


    FName {
        id: fname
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
        id: forward_dialog
        property string mid_to_forward
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible)
                source = "qrc:/ForwardToList.qml"
        }
    }

    Loader {
        id: send_multi_report
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible)
                source = "qrc:/SendMulti.qml"
        }

    }

    SimpleChatBox {
        id: chatbox
        //anchors.fill: parent
        model: themsglist
        to_uid: top_dispatch.last_uid_selected
        visible: false

        onVisibleChanged: {
            core.reset_unviewed_msgs(to_uid)
        }

    }

    SimpleMsgBrowse {
        id: simp_msg_browse
        model: themsglist
        to_uid: top_dispatch.last_uid_selected
        visible: false

    }

    SimpleTagMsgBrowse {
        id: simp_tag_browse
        model: themsglist
        visible: false
    }

    SimpleTrashBrowse {
        id: trash_browse
        model: themsglist
        visible: false
    }


    ProfileView {
        id: theprofileview
        uid: top_dispatch.last_uid_selected
        //anchors.fill: parent
        visible: false
    }

    Loader {
        id: profile_dialog
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/ProfileDialog.qml"
            }
        }
    }


    PINDialog {
        id: pwdialog
        property int allow_access
        property int password_expired
        property int pw_expire_time: 0
        property int resume_time: 0

        onPw_expire_timeChanged: {
            console.log("exp time chg", pw_expire_time)
        }
        onResume_timeChanged: {
            console.log("resume chg", resume_time)
        }
        onPassword_expiredChanged: {
            console.log("pw expired chg ", password_expired)
        }
        onPassword_okChanged: {
            console.log("pw_ok chg", password_ok)
        }
        onPwChanged: {
            console.log("pw chg ", pw)
        }
        password_expired: {
            if(resume_time > pw_expire_time) {
                pw = ""
                return 1
            }
            return 0

        }

        allow_access: {
            if(password_expired === 0)
                return 1
            return password_ok
        }
        onStateChanged: {
            console.log("change to ", state)
            console.log("exp ", pwdialog.pw_expire_time)
            console.log("resume time ", pwdialog.resume_time)
        }

        onAllow_accessChanged: {
            if(allow_access === 1) {
                Qt.inputMethod.hide()
                if(state === "start") {
                    core.init()
                    init_called = true
                    maybeAutoLoginTox()
                }
            }
        }
        visible: allow_access === 0

        states: [
            State {
                name: "start"
                StateChangeScript {
                    script: {
                        //load password expire from disk
                        var pexp = core.get_local_setting("pin_expire")
                        if(pexp === "")
                            pexp = 0
                        else
                            pexp = parseInt(pexp, 10)
                        pwdialog.pw_expire_time = pexp
                        pwdialog.resume_time = datesec()

                    }
                }
            },

            State {
                name: "pause"
                StateChangeScript {
                    script: {
                        var expire = pin_expire()
                        core.set_local_setting("pin_expire", expire.toString())
                        pwdialog.pw_expire_time = expire
                    }
                }
            },

            State {
                name: "resume"
                StateChangeScript {
                    script: {
                        pwdialog.resume_time = datesec()
                        if(pwdialog.password_expired === 1) {
                            pwdialog.pw = ""
                            //pwdialog.resume_time = 0
                        }
                    }
                }
            }

        ]

        z: 10
        exit_button.onClicked: {
            applicationWindow1.expire_immediate = true
            Qt.quit()
        }
        Component.onCompleted: {
            load_cpw()
        }

    }

    Loader {
        id: pwchange_dialog
        visible: false
        active: visible
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/PINChangeDialog.qml"
            }
        }

    }

    Dialog {
        id: toxAutoLoginDialog
        title: "Sign In to Tox"
        modal: true
        closePolicy: Dialog.NoAutoClose
        anchors.centerIn: Overlay.overlay
        standardButtons: Dialog.NoButton
        width: Math.min(Math.max(implicitWidth, mm(70)), Overlay.overlay.width - mm(4))

        ColumnLayout {
            spacing: mm(1)
            width: parent.width

            Label {
                text: "This Tox save is password protected.\nEnter its password to sign in."
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            TextField {
                id: toxAutoLoginInput
                echoMode: TextInput.Password
                placeholderText: "Password"
                Layout.fillWidth: true
                onAccepted: toxAutoLoginOkButton.clicked()
            }

            Label {
                id: toxAutoLoginError
                text: ""
                color: "red"
                visible: text.length > 0
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            RowLayout {
                Layout.fillWidth: true

                Item { Layout.fillWidth: true }

                Button {
                    text: "Cancel"
                    // note: this used to call core.disable_tox() when tox
                    // was pending a password. a cancel that silently changes
                    // state is confusing, and the pending state is fully
                    // recoverable from the tox page.
                    onClicked: toxAutoLoginDialog.close()
                }

                Button {
                    id: toxAutoLoginOkButton
                    text: "Sign In"
                    enabled: toxAutoLoginInput.text.length > 0
                    onClicked: {
                        toxAutoLoginError.text = ""
                        if (!core.tox_enabled)
                            core.enable_tox()
                        if (core.tox_needs_password()) {
                            if (core.tox_unlock(toxAutoLoginInput.text)) {
                                core.set_local_setting("tox_enabled", "1")
                                toxAutoLoginDialog.close()
                            } else {
                                toxAutoLoginError.text = "Wrong password."
                                toxAutoLoginInput.text = ""
                                toxAutoLoginInput.forceActiveFocus()
                            }
                        } else {
                            core.set_local_setting("tox_enabled", "1")
                            toxAutoLoginDialog.close()
                        }
                    }
                }
            }
        }
    }


    ProfileUpdateDialog {
        id: profile_update_dialog
        visible: false
    }

    // raised when the user blocks somebody who is a friend on the running
    // tox identity. a tox contact has to come off the tox friend list before
    // the block means anything -- while they're still a friend they keep
    // reaching us over tox -- so this is not optional. their messages stay
    // unless the user asks for them to go too.
    Dialog {
        id: toxBlockDialog
        property var pendingUids: []
        property string who: ""

        anchors.centerIn: Overlay.overlay
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Yes
        title: "Ignore Tox contact?"
        width: Math.min(Math.max(implicitWidth, mm(70)), Overlay.overlay.width - mm(4))

        ColumnLayout {
            spacing: mm(1)
            width: parent.width

            Label {
                text: toxBlockDialog.pendingUids.length === 1
                      ? "In order to ignore " + toxBlockDialog.who + ", they must be removed from your Tox friend list."
                      : "In order to ignore " + toxBlockDialog.pendingUids.length + " Tox contacts, they must be removed from your Tox friend list."
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            Label {
                text: "Their messages will be kept unless you choose to remove them too."
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
            }

            CheckBox {
                id: alsoDeleteMsgs
                text: "Also remove all messages"
                Layout.fillWidth: true
            }

            Label {
                text: "This removes FAVORITE and HIDDEN messages too. (NO UNDO)"
                color: "#a00"
                wrapMode: Text.WordWrap
                Layout.fillWidth: true
                visible: alsoDeleteMsgs.checked
            }
        }

        onAccepted: {
            for(var i = 0; i < pendingUids.length; i++) {
                var u = pendingUids[i]
                // set_ignore_now, not set_ignore: the prompt for this very
                // dialog has already happened, and going back through
                // set_ignore would raise it again.
                core.set_ignore_now(u, 1)
                core.tox_delete_friend_by_uid(u)
                if(alsoDeleteMsgs.checked) {
                    core.delete_user(u)
                    themsglist.reload_model()
                }
            }
            resetBlockDialog()
        }
        onRejected: resetBlockDialog()

        function resetBlockDialog() {
            alsoDeleteMsgs.checked = false
            pendingUids = []
            who = ""
        }

        function askFor(uids) {
            pendingUids = uids
            var n = uids.length === 1 ? core.uid_to_name(uids[0]) : ""
            if(n.length === 0 || n === uids[0])
                n = "this person"
            who = n
            open()
        }
    }

    // one connection covers every place a block can start: the chat menus,
    // the abuse report page, and the conv list's multi-select block.
    Connections {
        target: core
        function onTox_ignore_prompt(uids) {
            toxBlockDialog.askFor(uids)
        }
    }

    Loader {
        id: iglist_dialog
        visible: false

        onVisibleChanged: {
            if(visible) {
                source = "qrc:/IgnoreListDialog.qml"
            }
        }
    }

    PublicChat {
        id: public_chat
        //anchors.fill: parent
        visible: false
    }


    UserActionMenu {
        id: user_action_popup
        uid: top_dispatch.last_uid_selected
    }

//    VidCamPreview {
//        id: vid_cam_preview
//        visible: false
//    }

    Loader {
        id: vid_cam_preview
        active: false
        visible: false
        onVisibleChanged: {
            if(visible) {
                source = "qrc:/VidCamPreview.qml"
                active = true

            }
        }
    }

    DwycoVidRec {
        id: dwyco_vid_rec
        visible: false
    }
   
    // SoundEffect {
    //     id: sound_sent
    //     source: "qrc:/androidinst3/assets/space-zap.wav"
    // }
    SoundEffect {
        id: sound_recv
        source: "qrc:/androidinst3/assets/space-zap.wav"
        volume: {dwy_quiet ? 0.0 : 1.0}
        muted: dwy_quiet
    }
    SoundEffect {
        id: sound_plink
        source: "qrc:/androidinst3/assets/plink.wav"
        volume: {dwy_quiet ? 0.0 : 1.0}
        muted: dwy_quiet
    }
    // one (batched) plink when a pal tox contact comes online
    Connections {
        target: core
        function onPal_came_online() {
            if(dwy_quiet)
                return
            if(Qt.platform.os == "android")
                notificationClient.beep()
            else
                sound_plink.play()
        }
    }
    // SoundEffect {
    //     id: sound_alert
    //     source: "qrc:/androidinst3/assets/space-incoming.wav"
    //     volume: {dwy_quiet ? 0.0 : 1.0}
    //     muted: dwy_quiet
    // }
    
    StackView {
        id: stack
        //initialItem: userlist
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.bottomMargin: safeBottom
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
        visible: {pwdialog.allow_access === 1}
        onDepthChanged: {
            if(depth === 1)
                simp_tag_browse.to_tag = ""
        }

    }

    SendProgressOverlay {
        id: send_progress_overlay
        anchors.right: parent.right
        anchors.rightMargin: safeRight + mm(1)
        anchors.verticalCenter: parent.verticalCenter
        width: Math.min(360, parent.width * 0.38)
        z: 60
    }

//    Migrate {
//        id: migrate_page
//        visible: false
//    }

    Reindex {
        id: background_reindex
        visible: false
    }

    DwycoCore {
        id: core
        property int is_database_online: -1
        property int is_chat_online: -1

        objectName: "dwyco_singleton"
        client_name: {"phoo-" + Qt.platform.os + "-" + core.buildtime}
        Component.onCompleted: {
//            if(core.android_migrate === 1)
//            {
//                stack.push(migrate_page)
//                return
//            }
            var a
            a = get_local_setting("first-run")
            if(a === "") {
                //profile_dialog.visible = true
                // don't need a reindex_complete
                set_local_setting("reindex1", "1")
                stack.push(convlist)
                stack.push(blank_page)
                stack.push(profile_dialog)
            } else {
                a = get_local_setting("reindex1")
                if(a === "")
                {
                    stack.push(background_reindex)
                    return
                }
                stack.push(convlist)
                profile_bootstrapped = 1
                pwdialog.state = "start"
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


//            a = get_local_setting("invis")
//            if(a === "" || a === "false") {
//                dwy_invis = false
//            } else {
//                dwy_invis = true
//            }

            a = get_local_setting("show_unreviewed")
            if(a === "" || a === "0") {
                show_unreviewed = false
            } else {
                show_unreviewed = true
            }

            a = get_local_setting("user_test")
            if(a === "true") {
                corporate_censorship = false
            }

            if(pwdialog.allow_access === 1) {
                init()
                init_called = true
                maybeAutoLoginTox()
            }
        }


        Component.onDestruction: {
            console.log("die")
            if(Qt.platform.os == "android") {
                notificationClient.cancel()
                notificationClient.set_lastrun()
            }
            var expire = pin_expire()
            core.set_local_setting("pin_expire", expire.toString())
            exit()
        }

        onServer_login: (msg, what)=> {
           
            console.log(msg)
            console.log(what)
            if(what === 1) {
                set_local_setting("acct-created", "true")
                server_account_created = true
            }
            if(Qt.platform.os == "android") {
                notificationClient.set_msg_count_url(core.get_msg_count_url())
                notificationClient.log_event()
                notificationClient.set_lastrun()
            }
            if(simpdir_rect.visible && SimpleDirectoryList.count === 0)
                refresh_directory()
            //applicationWindow1.title = "Dwyco " + core.uid_to_name(core.get_my_uid())
        }

        onNew_msg: (from_uid, txt, mid)=> {
            console.log("new msglist ", themsglist.uid, ' ', from_uid, " ", mid)
            if(from_uid === themsglist.uid || core.map_to_representative(from_uid) === core.map_to_representative(themsglist.uid)) {
                themsglist.reload_model();
                // note: this could be annoying if the person is
                // browsing back, need to check to see if so and not
                // do this, or display a "go to bottom" icon
              //  if(chatbox.listview.atYEnd) {
              //      chatbox.listview.positionViewAtBeginning()
              //  }
                console.log("RELOAD nm")
                //themsglist.reload_model()
            }
            //notificationClient.notification = "New messages"

              receivedMsgBeep()

        }

        onSys_msg_idx_updated: (uid)=> {
            console.log("upd " + uid + " " + themsglist.uid + " tag " + themsglist.tag)
            if(themsglist.tag.length > 0 || uid === themsglist.uid || core.map_to_representative(uid) === core.map_to_representative(themsglist.uid)) {
                themsglist.reload_model()

                console.log("RELOAD msg_idx")
            }
        }

        onMsg_send_status: (status, recipient, pers_id)=> {
            console.log(pers_id, status, recipient)
            //hwtext.text = status
            if(status === DwycoCore.MSG_SEND_SUCCESS ||
               status === DwycoCore.MSG_SEND_CANCELED ||
               status === DwycoCore.MSG_SEND_FAIL) {
                //sound_sent.play()
                if(themsglist.uid === recipient || core.map_to_representative(themsglist.uid) === core.map_to_representative(recipient)) {
                    themsglist.reload_model()

                }
                if(status === DwycoCore.MSG_SEND_FAIL && core.is_tox_uid(recipient)) {
                    chatbox.showToast("Tox message could not be sent (likely it is too long.)")
                }
            }
        }

        onProfile_update: (success)=> {
            top_dispatch.profile_updated(success)
        }

        onQt_app_state_change: (app_state)=> {
            console.log("app state change ", app_state)
            if(app_state === 0) {
                // resuming
                themsglist.reload_model()
                pwdialog.state = "resume"
            } else {
                drawer.close()
                pwdialog.state = "pause"
            }
            if(Qt.platform.os == "android") {
                notificationClient.set_lastrun()
            }
            qt_application_state = app_state
        }

        onImage_picked: (fn) => {
            console.log("image ", fn, " pick_hack ", applicationWindow1.android_img_pick_hack)
            if(applicationWindow1.android_img_pick_hack === 1)
            {
                                console.log("profile hack")
                profile_update_dialog.android_img_filename = fn
                profile_update_dialog.android_hack = true
            }
            else if(applicationWindow1.android_img_pick_hack === 2)
            {
                                console.log("camera hack")
                chatbox.android_img_filename = fn
                chatbox.android_hack = true

            }
            else if(applicationWindow1.android_img_pick_hack === 3)
            {
                console.log("file hack")
                chatbox.android_file_filename = fn
                chatbox.android_file_hack = true
            }
        }

        onAny_unviewedChanged: (any_unviewed) => {
            if(any_unviewed)
                set_badge_number(1)
            else
                set_badge_number(0)
        }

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

    Rectangle {
        id: force_quit
        visible: device_group.quitnow
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.bottomMargin: safeBottom
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
        color: "orange"
        z: 10
        RowLayout {
            id: quit_page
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
                text: "Success! " + device_group.provisional_group + " active. Click QUIT"
                Layout.fillWidth: true
            }

        }
    }

    Rectangle {
        id: emergency_quit
        visible: core.emergency_exit !== 0
        anchors.fill: parent
        anchors.topMargin: safeTop
        anchors.bottomMargin: safeBottom
        anchors.leftMargin: safeLeft
        anchors.rightMargin: safeRight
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
    }

    Timer {
        id: sync_debug
        interval: 1000
        repeat: true
        running: group_active && server_account_created && qt_application_state === 0
        onTriggered: {
            SyncDescModel.load_model()
        }
    }

    Timer {
        id: service_timer
        interval: 30; running:true; repeat:true
        onTriggered: {
            if(pwdialog.allow_access === 0)
                return
            //time.text = Date().toString()
            if(core.database_online() !== core.is_database_online) {
                core.is_database_online = core.database_online()
            }
            if(core.chat_online() !== core.is_chat_online) {
                core.is_chat_online = core.chat_online()
            }

            // note: trying to schedule out another service channels call
            // this way doesn't work too well unless we can kick the
            // timer into action based on a dwyco* call (for example, we might
            // be in a situation where we are waiting 10 seconds for the next
            // network event, but the user clicks something that causes a
            // video to record, which we want to start servicing immediately.
            // have to think about this. also, the networking stuff really needs to be
            // integrated into qt event loop using qsocketnotifiers.
            // as a side note: it might be advantageous to "synchronize" multiple timers
            // for things like channel sockets, so they can be serviced in a batch with one
            // call to service channels. if you leave them unsynchronized, you get "next"
            // expirations that are more or less random based on when the timer was started,
            // which isn't really necessary.
            var sc_next = core.service_channels()
            //console.log("next ", sc_next)
            if(sc_next === 1 || sc_next < 0)
            {
                service_timer.interval = 1
            }
            else
            {
                service_timer.interval = (sc_next === 0 ? 100 : Math.min(100, sc_next))
            }
        }

    }


}