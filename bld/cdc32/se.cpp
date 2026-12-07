
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
#include "se.h"
#include "dlli.h"
#include "dwvec.h"
#include "dwstr.h"
#include "dwrtlog.h"
#include "vc.h"
#include "qauth.h"
#include "qmsg.h"
#include "qmsgsql.h"
#include "pgdll.h"

using namespace dwyco;

extern DwycoSystemEventCallback dwyco_system_event_callback;

namespace dwyco {
static DwVec<vc> Se_q;
// this table is a quick hack, it is indexed by the enum in se.h
// if you change that, you need to change this accordingly.
// need to get rid of this
static int Se_cmd_to_api[] =
{
    -1,
    DWYCO_SE_USER_STATUS_CHANGE,
    DWYCO_SE_USER_ADD,
    DWYCO_SE_USER_DEL,
//DWYCO_SE_SERVER_CONNECTING,
//DWYCO_SE_SERVER_CONNECTION_SUCCESSFUL,
//DWYCO_SE_SERVER_DISCONNECT,
//DWYCO_SE_SERVER_LOGIN,
//DWYCO_SE_SERVER_LOGIN_FAILED,
    DWYCO_SE_USER_MSG_RECEIVED,
    DWYCO_SE_USER_UID_RESOLVED,
    DWYCO_SE_USER_PROFILE_INVALIDATE,
    DWYCO_SE_USER_MSG_IDX_UPDATED,
    DWYCO_SE_MSG_SEND_START,
    DWYCO_SE_MSG_SEND_FAIL,
    DWYCO_SE_MSG_SEND_SUCCESS,
    DWYCO_SE_MSG_SEND_CANCELED,
    DWYCO_SE_MSG_SEND_DELIVERY_SUCCESS,
    DWYCO_SE_MSG_SEND_STATUS,

    DWYCO_SE_MSG_DOWNLOAD_START,
    DWYCO_SE_MSG_DOWNLOAD_FAILED,
    DWYCO_SE_MSG_DOWNLOAD_FETCHING_ATTACHMENT,
    DWYCO_SE_MSG_DOWNLOAD_ATTACHMENT_FETCH_FAILED,
    DWYCO_SE_MSG_DOWNLOAD_OK,
    DWYCO_SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED,
    DWYCO_SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED_DECRYPT_FAILED,

    DWYCO_SE_USER_MSG_IDX_UPDATED_PREPEND,

    DWYCO_SE_CHAT_SERVER_CONNECTING,
    DWYCO_SE_CHAT_SERVER_CONNECTION_SUCCESSFUL,
    DWYCO_SE_CHAT_SERVER_DISCONNECT,
    DWYCO_SE_CHAT_SERVER_LOGIN,
    DWYCO_SE_CHAT_SERVER_LOGIN_FAILED,
    DWYCO_SE_GRP_JOIN_OK,
    DWYCO_SE_GRP_JOIN_FAIL,

    DWYCO_SE_MSG_DOWNLOAD_PROGRESS,

    DWYCO_SE_MSG_PULL_OK,
    DWYCO_SE_MSG_TAG_CHANGE,
    DWYCO_SE_GRP_STATUS_CHANGE,

    DWYCO_SE_IGNORE_LIST_CHANGE,
    DWYCO_SE_IDENT_TO_UID,

    DWYCO_SE_SERVER_ATTR,

    DWYCO_SE_TOX_FRIEND_REQUEST,
    DWYCO_SE_TOX_MESSAGE,
    DWYCO_SE_TOX_READ_RECEIPT,
    DWYCO_SE_TOX_FRIEND_STATUS,
    DWYCO_SE_TOX_FRIEND_NAME,
    DWYCO_SE_TOX_FILE_REQUEST,
    DWYCO_SE_TOX_FILE_CHUNK,
    DWYCO_SE_TOX_SELF_CONNECTION_STATUS,
    DWYCO_SE_TOX_READY,
    DWYCO_SE_TOX_CRASHED,
    DWYCO_SE_TOX_TYPING,
    DWYCO_SE_TOX_FRIEND_USER_STATUS,
    DWYCO_SE_TOX_AVATAR,
    DWYCO_SE_TOX_DISABLED_BY_REMOTE,
    DWYCO_SE_SYNC_SCHEMA_MISMATCH,
    DWYCO_SE_MSG_ATTACHMENT_RECEIVE_START,
    DWYCO_SE_MSG_ATTACHMENT_RECEIVE_STATUS,
    DWYCO_SE_MSG_ATTACHMENT_RECEIVE_OK,
    DWYCO_SE_MSG_ATTACHMENT_RECEIVE_FAILED,
    DWYCO_SE_TOX_FRIEND_STATUS_MESSAGE,
    DWYCO_SE_UID_TAG_CHANGE,
    -1,
};

void
se_emit(dwyco_sys_event cmd, const vc& uid)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(uid);

    // this is a little dicey since we haven't really
    // thought about the exact issues related to having
    // multiple undelivered dups (like what if processing
    // a message multiple times in a row is what we want)
    // there are also issues with duplicate sequences of different
    // messages, especially if processing some message induces
    // more messages in this q.
    // for now, we just check for one duplicate message on the
    // end of the q, and ignore it. this stops situations where
    // a bulk operation is stacking a bunch of the same
    // notification up, most of which aren't useful.
    // but really, this needs to be addressed on a
    // message-by-message basis.

    int n = Se_q.num_elems() - 1;
    if(n >= 0)
    {
        if((int)Se_q[n][0] == cmd && Se_q[n][1] == uid)
            return;
    }

    Se_q.append(v);
    GRTLOG("se_emit ", 0, 0);
    GRTLOGVC(v);
}

void
se_emit(dwyco_sys_event cmd, const vc& a1, const vc& a2)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(a1);
    v[2] = a2;
    Se_q.append(v);
}

void
se_emit(dwyco_sys_event cmd, const vc& a1, const vc& a2, bool map_uid)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_uid ? map_to_representative_uid(a1) : a1;
    v[2] = a2;
    Se_q.append(v);
}

void
se_emit(dwyco_sys_event cmd, const vc& a1, const vc& a2, const vc& a3)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(a1);
    v[2] = a2;
    v[3] = a3;
    Se_q.append(v);
}

void
se_emit(dwyco_sys_event cmd, const vc& a1, const vc& a2, const vc& a3, const vc& a4)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(a1);
    v[2] = a2;
    v[3] = a3;
    v[4] = a4;
    Se_q.append(v);
}

void
se_emit_chat(dwyco_sys_event cmd, const vc& server_id)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = server_id;


    Se_q.append(v);
    GRTLOG("se_emit_chat ", 0, 0);
    GRTLOGVC(v);
}

void
se_emit_msg(dwyco_sys_event cmd, const DwString& qid, const vc& uid)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(uid);
    v[2] = vc(VC_BSTRING, qid.c_str(), qid.length());
    Se_q.append(v);
    GRTLOG("se_emit_msg ", 0, 0);
    GRTLOGVC(v);
}

void
se_emit_msg(dwyco_sys_event cmd, const vc& qid, const vc& uid)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = uid;
    v[2] = qid;
    Se_q.append(v);
    GRTLOG("se_emit_msg ", 0, 0);
    GRTLOGVC(v);
}

void
se_emit_msg_status(const DwString& qid, const vc& ruid, const DwString& msg, int percent)
{
    vc v(VC_VECTOR);
    v[0] = SE_MSG_SEND_STATUS;
    v[1] = ruid;
    v[2] = qid;
    v[3] = msg;
    v[4] = percent;
    Se_q.append(v);
    GRTLOG("se_emit_msg_status ", 0, 0);
    GRTLOGVC(v);

}

void
se_emit_msg_progress(const DwString& mid, const vc& ruid, const DwString& msg, int percent)
{
    vc v(VC_VECTOR);
    v[0] = SE_MSG_DOWNLOAD_PROGRESS;
    v[1] = ruid;
    v[2] = mid.c_str();
    v[3] = msg.c_str();
    v[4] = percent;
    Se_q.append(v);
    GRTLOG("se_emit_msg_progress ", 0, 0);
    GRTLOGVC(v);

}

static
void
se_emit_incoming_attachment(dwyco_sys_event cmd, const vc& uid, const vc& xfer_id,
                            const vc& display_name, int percent)
{
    vc v(VC_VECTOR);
    v[0] = cmd;
    v[1] = map_to_representative_uid(uid);
    v[2] = xfer_id;
    v[3] = display_name;
    v[4] = percent;
    Se_q.append(v);
    GRTLOG("se_emit_incoming_attachment ", 0, 0);
    GRTLOGVC(v);
}

void
se_emit_incoming_attachment_start(const vc& uid, const vc& xfer_id, const vc& display_name)
{
    se_emit_incoming_attachment(SE_MSG_ATTACHMENT_RECEIVE_START, uid, xfer_id, display_name, 0);
}

void
se_emit_incoming_attachment_status(const vc& uid, const vc& xfer_id, const vc& display_name, int percent)
{
    se_emit_incoming_attachment(SE_MSG_ATTACHMENT_RECEIVE_STATUS, uid, xfer_id, display_name, percent);
}

void
se_emit_incoming_attachment_ok(const vc& uid, const vc& xfer_id, const vc& display_name)
{
    se_emit_incoming_attachment(SE_MSG_ATTACHMENT_RECEIVE_OK, uid, xfer_id, display_name, 100);
}

void
se_emit_incoming_attachment_failed(const vc& uid, const vc& xfer_id, const vc& display_name)
{
    se_emit_incoming_attachment(SE_MSG_ATTACHMENT_RECEIVE_FAILED, uid, xfer_id, display_name, -1);
}

void
se_emit_msg_pull_ok(const vc& mid, const vc& uid)
{
    vc v(VC_VECTOR);
    v[0] = SE_MSG_PULL_OK;
    v[1] = map_to_representative_uid(uid);
    v[2] = mid;
    Se_q.append(v);
    GRTLOG("se_emit_msg_pull %s %s", (const char *)mid, (const char *)to_hex(uid));
    GRTLOGVC(v);
}

void
se_emit_msg_tag_change(const vc& mid, const vc& uid, const vc& tag, int added)
{
    vc v(VC_VECTOR);
    v[0] = SE_MSG_TAG_CHANGE;
    v[1] = uid.is_nil() ? vc("") : map_to_representative_uid(uid);
    v[2] = mid;
    v[3] = tag;
    v[4] = added;
    Se_q.append(v);
    GRTLOG("se_emit_msg_tag_change %s", (const char *)mid, 0);
    GRTLOGVC(v);
}

void
se_emit_uid_tag_change(const vc& uid, const vc& key, const vc& tag, int added)
{
    vc v(VC_VECTOR);
    v[0] = SE_UID_TAG_CHANGE;
    v[1] = uid.is_nil() ? vc("") : map_to_representative_uid(uid);
    v[2] = key;
    v[3] = tag;
    v[4] = added;
    Se_q.append(v);
    GRTLOG("se_emit_uid_tag_change %s", key.type() == VC_STRING ? (const char *)key : "", 0);
    GRTLOGVC(v);
}

void
se_emit_join(const vc& gname, int res)
{
    vc v(VC_VECTOR);

    v[0] = res ? SE_GRP_JOIN_OK : SE_GRP_JOIN_FAIL;
    v[1] = gname;
    Se_q.append(v);
    GRTLOGVC(v);
}

void
se_emit_group_status_change()
{
    vc v(VC_VECTOR);
    v[0] = SE_GRP_STATUS_CHANGE;
    Se_q.append(v);
    GRTLOGVC(v);
}

void
se_emit_uid_list_changed()
{
    Cur_ignore = get_local_ignore();
    Pals = get_local_pals();
    vc v(VC_VECTOR);
    v[0] = SE_IGNORE_LIST_CHANGE;
    Se_q.append(v);
    GRTLOGVC(v);
}

void
se_emit_server_attr(const vc& name, const vc& val)
{
    vc v(VC_VECTOR);
    v[0] = SE_SERVER_ATTR;
    v[1] = name;
    v[2] = val;
    Se_q.append(v);
    GRTLOGVC(v);
}

int
se_process()
{
    if(!dwyco_system_event_callback)
    {
        if(Se_q.num_elems() > 0)
        {
            GRTLOG("no se handler, dropped %d", Se_q.num_elems(), 0);
            Se_q.set_size(0);
        }
        return 0;
    }
    int n = Se_q.num_elems();
    bool ignore_list_emitted = false;
    for(int i = 0; i < n; ++i)
    {
        GRTLOG("se deliver", 0, 0);
        GRTLOGVC(Se_q[i]);
        int cmd = (int)Se_q[i][0];
        int api_cmd = Se_cmd_to_api[cmd];
        switch(cmd)
        {
        case SE_STATUS_CHANGE:
        case SE_USER_ADD:
        case SE_USER_REMOVE:
        case SE_USER_MSG_RECEIVED:
        case SE_USER_UID_RESOLVED:
        case SE_USER_PROFILE_INVALIDATE:
        case SE_USER_MSG_IDX_UPDATED:
        case SE_USER_MSG_IDX_UPDATED_PREPEND:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case     SE_CHAT_SERVER_CONNECTING:
        case     SE_CHAT_SERVER_CONNECTION_SUCCESSFUL:
        case     SE_CHAT_SERVER_DISCONNECT:
        case     SE_CHAT_SERVER_LOGIN:
        case     SE_CHAT_SERVER_LOGIN_FAILED:
        {
            vc v;
            if(Se_q[i][1].type() == VC_INT)
            {
                v = Se_q[i][1].peek_str();
            }
            else
                v = Se_q[i][1];
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           v, v.len(),
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
        }
            break;

        case SE_IDENT_TO_UID:
        case SE_MSG_SEND_START:
        case SE_MSG_SEND_FAIL:
        case SE_MSG_SEND_SUCCESS:
        case SE_MSG_SEND_CANCELED:
        case SE_MSG_SEND_DELIVERY_SUCCESS:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][2], Se_q[i][2].len(),
                                           0, 0
                                          );
            break;

        case SE_MSG_SEND_STATUS:
        case SE_MSG_DOWNLOAD_PROGRESS:
        case SE_MSG_ATTACHMENT_RECEIVE_START:
        case SE_MSG_ATTACHMENT_RECEIVE_STATUS:
        case SE_MSG_ATTACHMENT_RECEIVE_OK:
        case SE_MSG_ATTACHMENT_RECEIVE_FAILED:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][3], Se_q[i][3].len(),
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][2], Se_q[i][2].len(),
                                           0, Se_q[i][4]
                                          );
            break;

        case SE_MSG_DOWNLOAD_START:
        case SE_MSG_DOWNLOAD_FAILED:
        case SE_MSG_DOWNLOAD_ATTACHMENT_FETCH_START:
        case SE_MSG_DOWNLOAD_ATTACHMENT_FETCH_FAILED:
        case SE_MSG_DOWNLOAD_OK:
        case SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED:
        case SE_MSG_DOWNLOAD_FAILED_PERMANENT_DELETED_DECRYPT_FAILED:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][2], Se_q[i][2].len(),
                                           0, 0
                                          );
            break;

        case SE_MSG_PULL_OK:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][2], Se_q[i][2].len(),
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_MSG_TAG_CHANGE:
        case SE_UID_TAG_CHANGE:
        {
            const vc& uid = Se_q[i][1];
            const vc& key = Se_q[i][2];
            const vc& tag = Se_q[i][3];
            int added = (int)Se_q[i][4];
            int has_uid = (uid.type() == VC_STRING && uid.len() > 0);
            int has_key = (key.type() == VC_STRING && key.len() > 0);
            int has_tag = (tag.type() == VC_STRING && tag.len() > 0);
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           has_uid ? (const char *)uid : 0, has_uid ? uid.len() : 0,
                                           has_key ? (const char *)key : 0, has_key ? key.len() : 0,
                                           has_tag ? DWYCO_TYPE_STRING : 0,
                                           has_tag ? (const char *)tag : 0,
                                           has_tag ? tag.len() : 0,
                                           0, added
                                          );
        }
            break;

        case SE_GRP_JOIN_FAIL:
        case SE_GRP_JOIN_OK:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_GRP_STATUS_CHANGE:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_IGNORE_LIST_CHANGE:
            if(ignore_list_emitted)
                break;
            ignore_list_emitted = true;
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_SERVER_ATTR:
        {
            const char *val;
            int len_val;
            int tp = dllify(Se_q[i][2], val, len_val);

            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           tp, val, len_val,
                                           0, 0
                                          );
        }
            break;

        case SE_TOX_FRIEND_REQUEST:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][2], Se_q[i][2].len(),
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][3], Se_q[i][3].len(),
                                           0, 0
                                          );
            break;
        case SE_TOX_FRIEND_STATUS:
        case SE_TOX_FRIEND_NAME:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][2], Se_q[i][2].len(),
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_READ_RECEIPT:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_MESSAGE:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][2], Se_q[i][2].len(),
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][3], Se_q[i][3].len(),
                                           0, 0
                                          );
            break;

        case SE_TOX_FILE_REQUEST:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           Se_q[i][3], Se_q[i][3].len(),
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][3], Se_q[i][3].len(),
                                           0, 0
                                          );
            break;

        case SE_TOX_FILE_CHUNK:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_SELF_CONNECTION_STATUS:
        {
            const char *val;
            int len_val;
            int tp = dllify(Se_q[i][2], val, len_val);
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           tp, val, len_val,
                                           0, 0
                                          );
            break;
        }

        case SE_TOX_READY:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_CRASHED:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_TYPING:
            (*dwyco_system_event_callback)(api_cmd,
                                            0,
                                            Se_q[i][1], Se_q[i][1].len(),
                                            Se_q[i][2], Se_q[i][2].len(),
                                            0, 0, 0,
                                            0, 0
                                           );
            break;

        case SE_TOX_FRIEND_USER_STATUS:
            (*dwyco_system_event_callback)(api_cmd,
                                            0,
                                            Se_q[i][1], Se_q[i][1].len(),
                                            Se_q[i][2], Se_q[i][2].len(),
                                            0, 0, 0,
                                            0, 0
                                           );
            break;

        case SE_TOX_FRIEND_STATUS_MESSAGE:
            (*dwyco_system_event_callback)(api_cmd,
                                            0,
                                            Se_q[i][1], Se_q[i][1].len(),
                                            Se_q[i][2], Se_q[i][2].len(),
                                            0, 0, 0,
                                            0, 0
                                           );
            break;

        case SE_TOX_AVATAR:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_TOX_DISABLED_BY_REMOTE:
            // no arguments: the ui just needs to know tox got stood down.
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           0, 0,
                                           0, 0,
                                           0, 0, 0,
                                           0, 0
                                          );
            break;

        case SE_SYNC_SCHEMA_MISMATCH:
            (*dwyco_system_event_callback)(api_cmd,
                                           0,
                                           Se_q[i][1], Se_q[i][1].len(),
                                           0, 0,
                                           DWYCO_TYPE_STRING, (const char *)Se_q[i][2], Se_q[i][2].len(),
                                           0, 0
                                          );
            break;

        default:
            oopanic("bad se cmd");
        }
    }
    Se_q.set_size(0);
    if(n > 0)
        return 1;
    return 0;
}
}
