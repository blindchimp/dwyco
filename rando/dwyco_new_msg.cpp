
/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
;
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/

#include <QSet>
#include <QFile>
#include <QMap>
#include <QDataStream>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextDocument>
#include <QCryptographicHash>
#include "dwyco_new_msg.h"
#include "dlli.h"
#include "dwycolist2.h"
#include "qloc.h"

static QSet<QByteArray> Got_msg_from_this_session;
static QSet<QByteArray> Already_processed;
extern QMultiMap<QByteArray,QLoc> Hash_to_loc;
extern QMap<QByteArray,QByteArray> Hash_to_review;
extern QMap<QByteArray, long> Hash_to_max_lc;
void cdcxpanic(const char *);

static
int
uid_has_unfetched(const QByteArray& uid)
{
    DWYCO_UNFETCHED_MSG_LIST uml;
    if(!dwyco_get_unfetched_messages(&uml, uid.constData(), uid.length()))
        return 0;
    simple_scoped quml(uml);
    return quml.rows();
}

void
add_unviewed(const QByteArray& uid, const QByteArray& mid)
{
    dwyco_set_msg_tag(mid.constData(), "unviewed");
    Got_msg_from_this_session.insert(uid);
}

// fix: the reviewer app has a bug where it sends the verdict text as
// it is displayed in the rich text viewer (an HTML document) instead of
// sending the original unadorned JSON text of the message. recover the
// JSON from the HTML wrapper before parsing, so verdicts and geo info
// that arrive like this are still processed.
QByteArray
json_txt_from_msg_text(const QByteArray& txt)
{
    if(!QJsonDocument::fromJson(txt).isNull() || !txt.contains('<'))
        return txt;
    QTextDocument td;
    td.setHtml(QString::fromUtf8(txt));
    QByteArray plain = td.toPlainText().toUtf8();
    int b = plain.indexOf('{');
    int e = plain.lastIndexOf('}');
    if(b >= 0 && e > b)
        return plain.mid(b, e - b + 1);
    return txt;
}

static const qint64 HASH2_SMALL_THRESHOLD = 8192;
static const int HASH2_WINDOW_SIZE = 1024;

static void
hash2_add_size(QCryptographicHash& h, qint64 sz)
{
    quint64 usz = (quint64)sz;
    char le[8];
    for(int i = 0; i < 8; ++i)
    {
        le[i] = (char)((usz >> (8 * i)) & 0xff);
    }
    h.addData(QByteArrayView(le, 8));
}

static void
hash2_sample_offsets(qint64 sz, qint64 offsets[5])
{
    offsets[0] = 0;
    offsets[1] = sz / 4;
    offsets[2] = sz / 2;
    offsets[3] = (sz * 3) / 4;
    offsets[4] = sz - HASH2_WINDOW_SIZE;
}

// v2 attachment hash (Option 1: 8-byte little-endian file size + strided
// sample windows, SHA-256). Must match randobot byte-for-byte.
bool
file_hash_v2(const QByteArray& filename, QByteArray& hash_out)
{
    QFile f(filename);
    if(!f.open(QFile::ReadOnly))
        return false;
    qint64 sz = f.size();
    if(sz < 0)
        return false;

    QCryptographicHash h(QCryptographicHash::Sha256);
    hash2_add_size(h, sz);

    auto read_exact = [&f](qint64 off, char *buf, int len) -> bool {
        if(!f.seek(off))
            return false;
        int total = 0;
        while(total < len)
        {
            qint64 n = f.read(buf + total, len - total);
            if(n <= 0)
                return false;
            total += (int)n;
        }
        return true;
    };

    if(sz <= HASH2_SMALL_THRESHOLD)
    {
        if(sz > 0)
        {
            char buf[HASH2_SMALL_THRESHOLD];
            if(!read_exact(0, buf, (int)sz))
                return false;
            h.addData(QByteArrayView(buf, (int)sz));
        }
    }
    else
    {
        qint64 offsets[5];
        hash2_sample_offsets(sz, offsets);
        char buf[HASH2_WINDOW_SIZE];
        for(int i = 0; i < 5; ++i)
        {
            if(!read_exact(offsets[i], buf, HASH2_WINDOW_SIZE))
                return false;
            h.addData(QByteArrayView(buf, HASH2_WINDOW_SIZE));
        }
    }
    hash_out = h.result();
    return true;
}

bool
mid_hash_v2(const QByteArray& mid, QByteArray& hash_out)
{
    long fsz = 0;
    if(!dwyco_file_zap_size(mid.constData(), &fsz) || fsz < 0)
        return false;
    qint64 sz = (qint64)fsz;
    QCryptographicHash h(QCryptographicHash::Sha256);
    hash2_add_size(h, sz);

    if(sz <= HASH2_SMALL_THRESHOLD)
    {
        if(sz > 0)
        {
            const char *buf = 0;
            int len = 0;
            if(!dwyco_copy_out_file_zap_buf_at(mid.constData(), 0, &buf, &len, (int)sz))
                return false;
            bool ok = (len == (int)sz);
            if(ok)
                h.addData(QByteArrayView(buf, len));
            dwyco_free_array((char *)buf);
            if(!ok)
                return false;
        }
    }
    else
    {
        qint64 offsets[5];
        hash2_sample_offsets(sz, offsets);
        for(int i = 0; i < 5; ++i)
        {
            const char *buf = 0;
            int len = 0;
            if(!dwyco_copy_out_file_zap_buf_at(mid.constData(), (long)offsets[i], &buf, &len, HASH2_WINDOW_SIZE))
                return false;
            bool ok = (len == HASH2_WINDOW_SIZE);
            if(ok)
                h.addData(QByteArrayView(buf, len));
            dwyco_free_array((char *)buf);
            if(!ok)
                return false;
        }
    }
    hash_out = h.result();
    return true;
}

void
load_to_hash(const QByteArray& uid, const QByteArray& mid)
{
    DWYCO_SAVED_MSG_LIST sml;
    if(dwyco_get_saved_message(&sml, uid.constData(), uid.length(), mid.constData()))
    {
        simple_scoped qsml(sml);
        // fix: recover json from html-wrapped verdicts sent by reviewer
        QByteArray txt = json_txt_from_msg_text(qsml.get<QByteArray>(DWYCO_QM_BODY_NEW_TEXT2));
        QJsonDocument qjd = QJsonDocument::fromJson(txt);
        if(!qjd.isNull())
        {
            QJsonObject qjo = qjd.object();
            if(!qjo.isEmpty())
            {
                long lc = qsml.get_long(DWYCO_QM_BODY_LOGICAL_CLOCK);
                QJsonValue h1 = qjo.value("hash");
                QJsonValue h2 = qjo.value("hash2");
                bool has_h2 = (!h2.isUndefined() && !h2.toString().isEmpty());
                QJsonValue h = has_h2 ? h2 : h1;
                QJsonValue loc = qjo.value("loc");
                QJsonValue rev = qjo.value("review");
                QJsonValue lat = qjo.value("lat");
                QJsonValue lon = qjo.value("lon");

                if(!h.isUndefined() && !h.toString().isEmpty())
                {
                    QByteArray hhex = h.toString().toLatin1();
                    QByteArray hh = QByteArray::fromHex(hhex);
                    QLoc loca;
                    loca.hash = hh;
                    loca.mid = mid;
                    if(!loc.isUndefined())
                        loca.loc = loc.toString().toLatin1();
                    if(!rev.isUndefined())
                        Hash_to_review.insert(hh, rev.toString().toLatin1());
                    if(!lat.isUndefined())
                        loca.lat = lat.toString().toLatin1();
                    if(!lon.isUndefined())
                        loca.lon = lon.toString().toLatin1();
                    QList<QLoc> ql = Hash_to_loc.values(hh);
                    if(!ql.contains(loca))
                    {
                        Hash_to_loc.insert(hh, loca);
                    }
                    long v = Hash_to_max_lc.value(hh, 0);
                    if(lc > v)
                        Hash_to_max_lc.insert(hh, lc);

                    dwyco_set_msg_tag(mid.constData(), hhex.constData());
                    if(has_h2 && !h1.isUndefined() && !h1.toString().isEmpty())
                    {
                        QByteArray h1hex = h1.toString().toLatin1();
                        if(h1hex != hhex)
                            dwyco_unset_msg_tag(mid.constData(), h1hex.constData());
                    }
                }


                // note: this is a hack. we favorite the message so it doesn't
                // get removed during "clear-non favorites". this keeps us
                // from having to check hashes while we are deleting pictures.
                // down side is that some of the geo-info stays around across clears.
                // we'll fix this eventually.
                if(qsml.is_nil(DWYCO_QM_BODY_ATTACHMENT))
                {
                    dwyco_set_fav_msg(mid.constData(), 1);
                    dwyco_set_msg_tag(mid.constData(), "_json");
                }
            }
        }
    }
}

void
load_inbox_tags_to_unviewed(QSet<QByteArray>& uids_out)
{
    // use this after resume to make sure new messages
    // that were received are flagged properly
    DWYCO_LIST tm;
    if(!dwyco_get_tagged_mids(&tm, "_inbox"))
        return;
    simple_scoped qtm(tm);
    for(int i = 0; i < qtm.rows(); ++i)
    {
        QByteArray uid = QByteArray::fromHex(qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_HEX_UID));
        QByteArray mid = qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_MID);
        add_unviewed(uid, mid);
        uids_out.insert(uid);
        load_to_hash(uid, mid);
    }

    dwyco_unset_all_msg_tag("_inbox");
}

void
load_unviewed()
{
    QSet<QByteArray> dum;
    load_inbox_tags_to_unviewed(dum);
}

bool
got_msg_this_session(const QByteArray &uid)
{
    return Got_msg_from_this_session.contains(uid);
}

void
del_unviewed_uid(const QByteArray& uid)
{
    DWYCO_LIST tm;
    if(!dwyco_get_tagged_mids(&tm, "unviewed"))
        return;
    simple_scoped qtm(tm);
    for(int i = 0; i < qtm.rows(); ++i)
    {
        QByteArray ruid = QByteArray::fromHex(qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_HEX_UID));
        QByteArray mid = qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_MID);
        if(ruid == uid)
            dwyco_unset_msg_tag(mid.constData(), "unviewed");
    }
}

void
clear_unviewed_except_for_uid(const QByteArray& uid)
{
    DWYCO_LIST tm;
    if(!dwyco_get_tagged_mids(&tm, "unviewed"))
        return;
    simple_scoped qtm(tm);
    for(int i = 0; i < qtm.rows(); ++i)
    {
        QByteArray ruid = QByteArray::fromHex(qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_HEX_UID));
        if(ruid == uid)
            continue;
        QByteArray mid = qtm.get<QByteArray>(i, DWYCO_TAGGED_MIDS_MID);
        dwyco_unset_msg_tag(mid.constData(), "unviewed");
    }
}

void
del_unviewed_mid(const QByteArray& mid)
{
    dwyco_unset_msg_tag(mid.constData(), "unviewed");
}

bool
uid_has_unviewed_msgs(const QByteArray &uid)
{
    return uid_has_unfetched(uid) > 0 || dwyco_uid_has_tag(uid.constData(), uid.length(), "unviewed")
            || dwyco_uid_has_tag(uid.constData(), uid.length(), "_inbox");
}

int
uid_unviewed_msgs_count(const QByteArray &uid)
{
    return uid_has_unfetched(uid) + dwyco_uid_count_tag(uid.constData(), uid.length(), "unviewed") +
            dwyco_uid_count_tag(uid.constData(), uid.length(), "_inbox");
}

int
total_unviewed_msgs_count()
{
    return dwyco_count_tag("unviewed");
}

void
clear_unviewed_msgs()
{
    dwyco_unset_all_msg_tag("unviewed");
}


int
dwyco_process_unfetched_list(DWYCO_UNFETCHED_MSG_LIST ml, QSet<QByteArray>& uids)
{
    int n;
    dwyco_list qml(ml);
    n = qml.rows();
    if(n == 0)
        return 0;
    QByteArray uid_out;
    QByteArray mid;
    for(int i = 0; i < n; ++i)
    {
        uid_out = qml.get<QByteArray>(i, DWYCO_QMS_FROM);
        if(uid_out == QByteArray::fromHex("f6006af180260669eafc"))
            continue;
        mid = qml.get<QByteArray>(i, DWYCO_QMS_ID);
        if(Already_processed.contains(mid))
            continue;
        if(!qml.is_nil(i, DWYCO_QMS_IS_DIRECT))
        {
            cdcxpanic("direct msgs api is different now");
        }
        // ok, at least it is likely the person will see it now
        // if there are any errors above, people may not be able to see a message
        // but the user would appear towards the top of the user list, which is weird.
        // this happens sometimes when attachments are not fetchable for whatever reason.
        Got_msg_from_this_session.insert(uid_out);
        Already_processed.insert(mid);
        add_unviewed(uid_out, mid);
        uids.insert(uid_out);
    }

    return 0;
}

