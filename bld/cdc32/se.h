
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
#ifndef SE_H
#define SE_H
// note: in order to keep our promise that callbacks
// are not invoked except via service channels, we q up the
// emitted commands and then send them out on the next
// service_channels calls. note that i'm *pretty sure*
// in most cases we promise callbacks aren't called directly
// when you issue a command to the dll (there might be one
// case where this isn't true, the status callback for zap_send2.)
// note that we do this to avoid
// cases where in a UI in some button event, you call a command
// that immediately changes the status of a UID, which results
// in another callback that wants to change the same object...
#include "vc.h"
#include "dwstr.h"

namespace dwyco {
// WARNING: if you change this enum, you have to update the table in se.cpp!
enum dwyco_sys_event {
    SE_NOTHING = 0,
    SE_STATUS_CHANGE = 1,
    SE_USER_ADD,
    SE_USER_REMOVE,
    SE_USER_MSG_RECEIVED,
    SE_USER_UID_RESOLVED,
    SE_USER_PROFILE_INVALIDATE,
    SE_USER_MSG_IDX_UPDATED,

// message send events
// NOTE: really need to distinguish between "transient fail" and
// "permanent fail", perma fail being because msg is corrupted or something
// so it can never be delivered.
    SE_MSG_SEND_START,
    SE_MSG_SEND_FAIL,
    SE_MSG_SEND_SUCCESS,
    SE_MSG_SEND_CANCELED,

// for delivery success, the persistent id is the mid of the message
// as it is stored on the sender, rather than the persistent id
// used during the q processing.
    SE_MSG_SEND_DELIVERY_SUCCESS,

    SE_MSG_SEND_STATUS,

    SE_MSG_DOWNLOAD_START,
    SE_MSG_DOWNLOAD_FAILED,
    SE_MSG_DOWNLOAD_ATTACHMENT_FETCH_START,
    SE_MSG_DOWNLOAD_ATTACHMENT_FETCH_FAILED,
    SE_MSG_DOWNLOAD_OK,
    SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED,
    SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED_DECRYPT_FAILED,


// special, but common case, where msg is just prepended to
// top of msg index, no need to completely reset models in this case
    SE_USER_MSG_IDX_UPDATED_PREPEND,

    SE_CHAT_SERVER_CONNECTING,
    SE_CHAT_SERVER_CONNECTION_SUCCESSFUL,
    SE_CHAT_SERVER_DISCONNECT,
    SE_CHAT_SERVER_LOGIN,
    SE_CHAT_SERVER_LOGIN_FAILED,
    SE_GRP_JOIN_OK,
    SE_GRP_JOIN_FAIL,

    SE_MSG_DOWNLOAD_PROGRESS,

    // this is what you get when you pull a msg from another client
    SE_MSG_PULL_OK,
    SE_MSG_TAG_CHANGE,

    SE_GRP_STATUS_CHANGE,

    SE_IGNORE_LIST_CHANGE,
    SE_IDENT_TO_UID,

    SE_SERVER_ATTR,

    SE_TOX_FRIEND_REQUEST,
    SE_TOX_MESSAGE,
    SE_TOX_READ_RECEIPT,
    SE_TOX_FRIEND_STATUS,
    SE_TOX_FRIEND_NAME,
    SE_TOX_FILE_REQUEST,
    SE_TOX_FILE_CHUNK,
    SE_TOX_SELF_CONNECTION_STATUS,
    SE_TOX_READY,
    SE_TOX_CRASHED,
    SE_TOX_TYPING,
    SE_TOX_FRIEND_USER_STATUS,
    SE_TOX_AVATAR,
    // another device in the group signed in with the tox identity this
    // device was running, so this device stood down. carries no arguments.
    SE_TOX_DISABLED_BY_REMOTE,
    // a sync connection was rejected because the remote device's group
    // hash or schema version did not match ours. carries the offending
    // remote uid and a detail string.
    SE_SYNC_SCHEMA_MISMATCH,

    // incoming direct attachment transfer (not a server download)
    SE_MSG_ATTACHMENT_RECEIVE_START,
    SE_MSG_ATTACHMENT_RECEIVE_STATUS,
    SE_MSG_ATTACHMENT_RECEIVE_OK,
    SE_MSG_ATTACHMENT_RECEIVE_FAILED,

    // a tox friend changed their status message
    SE_TOX_FRIEND_STATUS_MESSAGE,
};

// at this point, the id can be a uid or a mid
void se_emit(enum dwyco_sys_event cmd, const vc &uid);
void se_emit(enum dwyco_sys_event cmd, const vc &a1, const vc &a2);
// map_uid controls whether a1 (typically a uid) is mapped to its group
// representative. pass false to preserve the actual device uid.
void se_emit(enum dwyco_sys_event cmd, const vc &a1, const vc &a2, bool map_uid);
void se_emit(enum dwyco_sys_event cmd, const vc &a1, const vc &a2, const vc &a3);
void se_emit(enum dwyco_sys_event cmd, const vc &a1, const vc &a2, const vc &a3, const vc &a4);
void se_emit_msg(enum dwyco_sys_event cmd, const DwString &qid, const vc &uid);
void se_emit_msg(enum dwyco_sys_event cmd, const vc &qid, const vc &uid);
void se_emit_msg_status(const DwString &qid, const vc &ruid, const DwString &msg, int percent);
void se_emit_msg_progress(const DwString &mid, const vc &ruid, const DwString &msg, int percent);
void se_emit_incoming_attachment_start(const vc &uid, const vc &xfer_id, const vc &display_name);
void se_emit_incoming_attachment_status(const vc &uid, const vc &xfer_id, const vc &display_name, int percent);
void se_emit_incoming_attachment_ok(const vc &uid, const vc &xfer_id, const vc &display_name);
void se_emit_incoming_attachment_failed(const vc &uid, const vc &xfer_id, const vc &display_name);
void se_emit_msg_pull_ok(const vc &mid, const vc &uid);
void se_emit_msg_tag_change(const vc &mid, const vc &uid);
void se_emit_join(const vc &gname, int res);
void se_emit_group_status_change();
// refresh the in-memory ignore/pal caches from the database. callers that
// know which caches a change can affect should use this instead of reloading
// both unconditionally.
void se_refresh_uid_caches(int ignore, int pals);
// queue only the uid-list-changed notification, without touching the caches.
void se_emit_uid_list_changed_event();
void se_emit_uid_list_changed();
void se_emit_chat(dwyco_sys_event cmd, const vc &server_id);
void se_emit_server_attr(const vc &name, const vc &val);
int se_process();
}

#endif
