/* ===
; Copyright (c) 1995-present, Dwyco, Inc.
; 
; This Source Code Form is subject to the terms of the Mozilla Public
; License, v. 2.0. If a copy of the MPL was not distributed with this file,
; You can obtain one at https://mozilla.org/MPL/2.0/.
*/
#include <signal.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include "dlli.h"
#include "dwyco_new_msg.h"
#include "simplesql.h"
#include <QCryptographicHash>
#include <QList>
#include <QByteArray>
#include <QMap>
#include <QSet>
#include <QFile>
#include <QDataStream>
#include <QDebug>
#include <QDir>
#include <QStringList>
#include <QVariant>
#define HANDLE_MSG(m) processed_msg(m)

using namespace dwyco;

static const char *Botfiles;
static SimpleSql *Iplog;
static int Throttle = 3;
static int Freebie_interval = 300;
static bool Simulate = false;

struct SimMsg
{
    QByteArray uid;
    QByteArray creator_uid;
    QByteArray mid;
    QByteArray txt;
    QByteArray fn;
    int has_att;
    int is_file;
};
static QList<SimMsg> SimQueue;

// note: instead of using qt database stuff, we'll just the
// internal database stuff in cdc32 since we are statically linking
// main reason for this is that it is a bit simpler. it also adds
// dependency on vc, but that is ok since this is a one-off hack
// NOTE: need to keep in mind that some uid's maybe joined-group wise and
// take that into account so messages don't get bounced back to user.

struct rando_sql : public SimpleSql
{
    rando_sql() : SimpleSql("rando.sql") {}

    vc sql_simple6(const char *sql, const vc& a0, const vc& a1, const vc& a2, const vc& a3, const vc& a4, const vc& a5) {
        VCArglist a;
        a.append(sql);
        a.append(a0);
        a.append(a1);
        a.append(a2);
        a.append(a3);
        a.append(a4);
        a.append(a5);
        return query(&a);
    }

    bool has_column(const char *table, const char *col) {
        DwString q("pragma table_info(%1)");
        q.arg(table);
        vc res = sql_simple(q.c_str());
        for(int i = 0; i < res.num_elems(); ++i)
        {
            if(res[i][1] == vc(col))
                return true;
        }
        return false;
    }

    void init_schema(const DwString& schema_name) {
        sql_simple("create table if not exists randos(from_uid text collate nocase, "
                   "mid text collate nocase,"
                   "filename text, time integer, hash text collate nocase, hash2 text collate nocase unique, loc_lat, loc_long)");
        sql_simple("create table if not exists sent_to(to_uid text collate nocase, "
                   "mid text collate nocase,"
                   "filename text, time integer, hash text collate nocase, hash2 text collate nocase, loc_lat, loc_long)");
        sql_simple("create table if not exists seeder(uid text collate nocase unique on conflict ignore)");
        sql_simple("create table if not exists reviewers(uid text collate nocase unique on conflict ignore)");
        sql_simple("insert into reviewers (uid) values ('5a098f3df49015331d74')");
        sql_simple("create table if not exists grace(uid text collate nocase unique on conflict ignore, time integer, sent integer default 0)");
        sql_simple("create table if not exists recv_loc(from_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase unique on conflict ignore, time integer, geo text)");
        sql_simple("create table if not exists recv_loc2(from_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase unique on conflict ignore, time integer, lat text, lon text)");
        sql_simple("create table if not exists sent_geo(to_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase, time integer, geo text)");
        sql_simple("create table if not exists sent_geo2(to_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase, time integer, lat text, lon text)");

        sql_simple("create table if not exists logins(uid text collate nocase unique on conflict replace, wants_freebies integer, time integer)");
        sql_simple("create table if not exists sent_freebie(to_uid text collate nocase, mid text collate nocase, filename text, time integer, hash text collate nocase, hash2 text collate nocase)");

        // migrate existing v1 databases: add hash2 and move UNIQUE constraints off legacy hash onto hash2
        try {
            start_transaction();
            if(!has_column("randos", "hash2"))
            {
                sql_simple("create table randos_new(from_uid text collate nocase, "
                           "mid text collate nocase,"
                           "filename text, time integer, hash text collate nocase, hash2 text collate nocase unique, loc_lat, loc_long)");
                sql_simple("insert into randos_new(from_uid, mid, filename, time, hash, hash2, loc_lat, loc_long) "
                           "select from_uid, mid, filename, time, hash, NULL, loc_lat, loc_long from randos");
                sql_simple("drop table randos");
                sql_simple("alter table randos_new rename to randos");
            }
            if(!has_column("sent_to", "hash2"))
            {
                sql_simple("alter table sent_to add column hash2 text collate nocase");
            }
            if(!has_column("sent_freebie", "hash2"))
            {
                sql_simple("alter table sent_freebie add column hash2 text collate nocase");
            }
            if(!has_column("recv_loc", "hash2"))
            {
                sql_simple("create table recv_loc_new(from_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase unique on conflict ignore, time integer, geo text)");
                sql_simple("insert into recv_loc_new(from_uid, mid, hash, hash2, time, geo) "
                           "select from_uid, mid, hash, NULL, time, geo from recv_loc");
                sql_simple("drop table recv_loc");
                sql_simple("alter table recv_loc_new rename to recv_loc");
            }
            if(!has_column("recv_loc2", "hash2"))
            {
                sql_simple("create table recv_loc2_new(from_uid text collate nocase, mid text collate nocase, hash text collate nocase, hash2 text collate nocase unique on conflict ignore, time integer, lat text, lon text)");
                sql_simple("insert into recv_loc2_new(from_uid, mid, hash, hash2, time, lat, lon) "
                           "select from_uid, mid, hash, NULL, time, lat, lon from recv_loc2");
                sql_simple("drop table recv_loc2");
                sql_simple("alter table recv_loc2_new rename to recv_loc2");
            }
            if(!has_column("sent_geo", "hash2"))
            {
                sql_simple("alter table sent_geo add column hash2 text collate nocase");
            }
            if(!has_column("sent_geo2", "hash2"))
            {
                sql_simple("alter table sent_geo2 add column hash2 text collate nocase");
            }
            commit_transaction();
        }
        catch(...)
        {
            rollback_transaction();
            throw;
        }

        sql_simple("create index if not exists uid_idx on randos(from_uid)");
        sql_simple("create index if not exists uid_idx2 on sent_to(to_uid)");
        sql_simple("create index if not exists sent_to_hash_idx on sent_to(hash)");
        sql_simple("create index if not exists sent_to_hash2_idx on sent_to(hash2)");
        sql_simple("create index if not exists sf_idx_hash on sent_freebie(hash)");
        sql_simple("create index if not exists sf_idx_hash2 on sent_freebie(hash2)");
        sql_simple("create index if not exists sf_idx_to_uid on sent_freebie(to_uid)");

        sql_simple("create table if not exists freebie_interval(lock integer not null default 0, secs integer not null, primary key(lock), check(lock = 0))");
        sql_simple("insert or replace into freebie_interval(lock, secs) values(0, ?1)", Freebie_interval);

        // these just allow us to avoid a lot of unneeded scanning
        sql_simple("create table if not exists state_change(flag integer not null default 0, lock integer not null default 0, primary key(lock), check(lock = 0))");
        sql_simple("insert or ignore into state_change(flag, lock) values (0, 0)");

#define table_trigger(table) \
        sql_simple("create trigger if not exists " #table "_trigger1 after insert on " #table \
                   " begin update state_change set flag = 1; end"); \
        sql_simple("create trigger if not exists " #table "_trigger2 after update on " #table \
                   " begin update state_change set flag = 1; end");

        table_trigger(logins)
                table_trigger(sent_freebie)
                table_trigger(recv_loc)
                table_trigger(recv_loc2)
                table_trigger(sent_geo)
                table_trigger(sent_geo2)
                table_trigger(randos)
                table_trigger(sent_to)
                table_trigger(grace)

#undef table_trigger
    }

};

static rando_sql *D;

static
void
DWYCOCALLCONV
dwyco_db_login_result(const char *str, int what)
{

    if(what != 0)
    {}//dwyco_switch_to_chat_server(0);
    else
        exit(1);
}

static
void
DWYCOCALLCONV
dwyco_emergency(int what, int must_exit, const char *msg)
{
    if(what == DWYCO_EMERGENCY_GENERAL_PANIC)
        ::abort();
    exit(0);

}

quint32 Sent_age;
QByteArray My_uid;
QStringList Ann_names;

QByteArray
random_fn()
{
    char *s;
    dwyco_random_string2(&s, 10);
    QByteArray ret(s, 10);
    ret = ret.toHex();
    dwyco_free_array(s);
    return ret;

}

void
forward_msg(const QByteArray& mid, const QByteArray& uid)
{
    int compid = dwyco_make_forward_zap_composition2(mid.constData(), 1);
    if(compid == 0)
        return;

    dwyco_zap_send4(compid, uid.constData(), uid.length(), "Here is a rando", 15, 0, 0, 0);
    //dwyco_delete_zap_composition(compid);

}

QByteArray
time_till()
{
    int time_till_next = (6 * 3600) - (time(0) - Sent_age);
    if(time_till_next < 0)
        time_till_next = 0;
    int hours_till = time_till_next / 3600;
    int min_till = time_till_next - (hours_till * 3600);
    min_till /= 60;
    QString timestr = QString("Next pic in %1 hours %2 minutes").arg(hours_till).arg(min_till);
    QByteArray ts = timestr.toLatin1();
    return ts;
}

int
send_reply_to(const QByteArray& uid, QString msg)
{
    if(Simulate)
    {
        QByteArray lm = msg.toLatin1();
        printf("SIM reply -> uid=%s: %s\n", uid.toHex().constData(), lm.constData());
        return 1;
    }
    int compid = dwyco_make_zap_composition(0);
    if(compid == 0)
        return 0;
    QByteArray lm = msg.toLatin1();
    if(!dwyco_zap_send5(compid, uid.constData(), uid.length(),
                    lm.constData(), lm.length(), 0, 0, 0, 0))
        return 0;
    return 1;

}

void
send_file_to(const QByteArray& uid, const char *msg, QByteArray fn)
{
    int compid = dwyco_make_file_zap_composition(fn.constData(), fn.length());
    if(compid == 0)
        return;
    dwyco_zap_send5(compid, uid.constData(), uid.length(),
                    msg, strlen(msg), 0, 0, 0, 0);

}


template<class T>
void
save_it(const T& d, const char *filename)
{
    QFile f(filename);
    f.open(QIODevice::WriteOnly);
    QDataStream out(&f);
    out << d;
    f.close();
}

template<class T>
int
load_it(T& out, const char *filename)
{
    QFile f(filename);
    if(!f.exists())
        return 0;
    f.open(QIODevice::ReadOnly);
    QDataStream in(&f);
    in >> out;
    f.close();
    if(in.status() == QDataStream::Ok)
    {
        return 1;
    }
    f.remove();
    return 0;
}

static
int
send_pic(QByteArray buid)
{
    // select random file
    int n = Ann_names.count();
    int i = rand() % n;
    QString fn = Ann_names[i];
    QByteArray ts = time_till();

    send_file_to(buid, QByteArray("pic of the day, ") + ts, fn.toLatin1());
    return 1;
}

void
DWYCOCALLCONV
dwyco_chat_ctx_callback(int cmd, int id,
    const char *uid, int len_uid,
    const char *name, int len_name,
    int type, const char *val, int len_val,
    int qid,
    int extra_arg)
{
    QByteArray dname;
    if(name)
        dname = QByteArray(name, len_name);

    QByteArray buid;
    if(uid)
    {
        buid = QByteArray(uid, len_uid);
    }
    if(buid == My_uid)
        return;

    switch(cmd)
    {
    case DWYCO_CHAT_CTX_ADD_USER:


        break;
    }
}

vc
uid_due_randos()
{
    // TODO: put some prioritization in here so that users that haven't received anything
    // lately are put on the top of the q
    vc res;
    try
    {
    D->start_transaction();
    // c1 is count of received randos from each non-seeder uid
    D->sql_simple("create temp table c1 as select count(*) as cr, from_uid from randos where from_uid not in (select uid from seeder) group by from_uid");

    // delete from c1 if a uid has been sent 3 or more randos in the last hour
    // NOTE: comment out following line for testing, otherwise you'll get throttled
    D->sql_simple("delete from c1 where from_uid in (select to_uid from sent_to where strftime('%s', 'now') - time < 3600 group by to_uid having(count(*) >= ?1));", Throttle);

    // c2 is the count of messages sent to uid
    D->sql_simple("create temp table c2 as select count(*) as cs, to_uid from sent_to group by to_uid");

    D->sql_simple("create temp table res(uid text collate nocase unique on conflict ignore, count integer)");
    // list of all uids that have sent in more than they have received
    D->sql_simple("insert into res select from_uid,c1.cr - c2.cs from c1,c2 where c1.from_uid = c2.to_uid and c1.cr > c2.cs");

    // list of all uids that have sent something in, but never received anything
    D->sql_simple("insert into res select from_uid,c1.cr from c1 where from_uid not in (select to_uid from c2);");
    //D->sql_simple("drop table c1");
    //D->sql_simple("drop table c2");

    // users getting a grace-period
    // we aren't too worried if something happens later that causes the message
    // to fail... so just terminate the grace-period here.
    D->sql_simple("insert into res select uid, 0 from grace where sent = 0");
    D->sql_simple("update grace set sent = 1 where sent = 0");
    res = D->sql_simple("select * from res");
    //D->sql_simple("drop table res");
    D->rollback_transaction();
    }
    catch(...)
    {
        D->rollback_transaction();
        res = vc(VC_VECTOR);

    }
    return res;
}

int
do_rando(vc huid)
{
    vc res;
    try
    {
        D->start_transaction();
        // this selects a pic that has never been sent to anyone, namely, the freshest
        // stuff we have on hand.
        res = D->sql_simple("select filename, hash, hash2, mid, from_uid from randos where from_uid != ?1 and hash2 is not null and "
                            "not exists(select 1 from sent_to where randos.hash2 = hash2 union select 1 from sent_freebie where randos.hash2 = hash2) order by time desc limit 1",
                            huid);
        vc fn;
        vc hash;
        vc hash2;
        vc mid;
        vc hcreator_uid;
        if(res.num_elems() == 0)
        {
            // no brand new content, so double-up on some old randos.
            // candidate is the newest rando that has been resent
            // the least number of times.

            // previous way of doing this was clever, but hard to understand
            D->sql_simple("create temp table foo as select sent_to.filename as fn, randos.hash as hash, sent_to.hash2 as hash2, randos.mid as mid, randos.from_uid as from_uid, randos.time as time "
                          "from sent_to,randos where sent_to.hash2 = randos.hash2 and from_uid != ?1 ", huid);
            D->sql_simple("insert into foo select sent_freebie.filename, randos.hash, sent_freebie.hash2, randos.mid, randos.from_uid,randos.time "
                          "from sent_freebie,randos where sent_freebie.hash2 = randos.hash2 and from_uid != ?1", huid);
            D->sql_simple("delete from foo where hash2 in (select hash2 from sent_to where to_uid = ?1 and hash2 is not null)", huid);
            D->sql_simple("delete from foo where hash2 in (select hash2 from sent_freebie where to_uid = ?1 and hash2 is not null)", huid);


            res = D->sql_simple("select * from foo group by hash2 order by count(*) asc, time desc limit 10");
            D->sql_simple("drop table foo");
            // pick a random one from the first 10
            if(res.num_elems() > 0)
            {
                int i = rand() % res.num_elems();
                fn = res[i][0];
                hash = res[i][1];
                hash2 = res[i][2];
                mid = res[i][3];
                hcreator_uid = res[i][4];
            }
        }
        else
        {
            fn = res[0][0];
            hash = res[0][1];
            hash2 = res[0][2];
            mid = res[0][3];
            hcreator_uid = res[0][4];
        }
        if(!fn.is_nil())
        {
            QByteArray bf(Botfiles);
            bf += "/";
            bf += (const char *)fn;
            // see if there is an extension we can add to get a file type
            const char *poss_ext = 0;
            char a[500];
            memset(a, 0, sizeof(a));
            if(!Simulate)
            {
                DwString cmd("grep `file -b --mime-type %1` mime2extension.csv | sed 's/.*,//' >mumble");
                cmd.arg(bf.constData());
                if(system(cmd.c_str()) == 0)
                {
                    FILE *f = fopen("mumble", "rb");
                    if(f)
                    {
                        if(fgets(a, sizeof(a), f) != 0)
                        {
                            int len = strlen(a);
                            if(a[len - 1] == '\n')
                                a[len - 1] = 0;
                            if(a[0] != '.')
                            {
                                DwString foo(a);
                                foo.insert(0, ".");
                                strcpy(a, foo.c_str());
                            }
                            poss_ext = a;
                        }
                        fclose(f);
                    }
                }
            }

            int compid = 0;
            if(!Simulate)
                compid = dwyco_make_zap_composition_raw(bf.constData(), poss_ext);
            if(!Simulate && compid == 0)
            {
                D->sql_simple("delete from randos where filename = ?1",
                              fn);
                D->commit_transaction();
                // don't handle the message, we might be able to
                // answer it next time, as the most likely cause
                // for the problem is the file went missing we
                // are trying to send
                return 0;
            }
            QByteArray uid = QByteArray::fromHex((const char *)huid);
            QByteArray str_to_send("Here is a rando");
            if(Simulate)
            {
                printf("SIM rando -> huid=%s file=%s hash=%s hash2=%s from=%s\n",
                       huid.is_nil() ? "" : (const char *)huid,
                       fn.is_nil() ? "" : (const char *)fn,
                       hash.is_nil() ? "" : (const char *)hash,
                       hash2.is_nil() ? "" : (const char *)hash2,
                       hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid);
            }
            if(Simulate && !Iplog)
                printf("SIM tag -> creator=%s {\"hash\":\"%s\",\"hash2\":\"%s\"}\n",
                       hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid,
                       hash.is_nil() ? "" : (const char *)hash,
                       hash2.is_nil() ? "" : (const char *)hash2);
            if(Iplog)
            {
                vc res;
                try {
                    // try to get a location estimate for the recipient and send that back to the
                    // to the creator of the msg. note: this gets an estimated location based on recipients
                    // latest login, not on their location when they generated their content.

                    res = Iplog->sql_simple("select geo, max(time) from iplog where id = ?1", huid);
                    QByteArray tagstr("{\"hash\" : \"");
                    tagstr += (const char *)hash;
                    tagstr += "\"";
                    if(!hash2.is_nil() && hash2.type() == VC_STRING && hash2.len() > 0)
                    {
                        tagstr += ", \"hash2\" : \"";
                        tagstr += (const char *)hash2;
                        tagstr += "\"";
                    }
                    if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                    {
                        tagstr += ", \"loc\" : \"";
                        tagstr += (const char *)res[0][0];
                        tagstr += "\"";
                    }

                    // send lat and lon as well to facilitate creating a map image
                    res = Iplog->sql_simple("select lat, lon, max(time) from iplog2 where id = ?1", huid);
                    if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                    {
                        tagstr += ", \"lat\" : \"";
                        tagstr += (const char *)res[0][0];
                        tagstr += "\"";
                        tagstr += ", \"lon\" : \"";
                        tagstr += (const char *)res[0][1];
                        tagstr += "\"";
                    }
                    tagstr += "}";
                    if(Simulate)
                        printf("SIM tag -> creator=%s %s\n", hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid, tagstr.constData());
                    if(!Simulate)
                    {
                        int ccid = dwyco_make_zap_composition(0);
                        if(ccid != 0)
                        {
                            QByteArray creator_uid = QByteArray::fromHex((const char *)hcreator_uid);
                            if(!dwyco_zap_send6(ccid, creator_uid.constData(), creator_uid.length(), tagstr.constData(), tagstr.length(), 1, 1, 0, 0, 0))
                            {
                                dwyco_delete_zap_composition(ccid);
                            }
                        }
                    }
                } catch (...) {
                }
            }
            // see if we can get some location estimate for the message we received
            {
                str_to_send = "{";
                vc res = D->sql_simple("select geo from recv_loc where hash2 = ?1 limit 1", hash2);
                if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                {
                    // note: mid not included because the mid is being generated in the new message
                    // being sent to recipient
                    str_to_send += "\"loc\":\"";
                    str_to_send += (const char *)res[0][0];
                    str_to_send += "\"";

                    D->sql_simple("insert into sent_geo(to_uid, mid, hash, hash2, time, geo) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5)",
                                  huid,
                                  mid,
                                  hash,
                                  hash2,
                                  res[0][0]);
                    if(Simulate)
                        printf("SIM db insert sent_geo to_uid=%s hash2=%s geo=%s\n", (const char *)huid, (const char *)hash2, (const char *)res[0][0]);
                }
                res = D->sql_simple("select lat, lon from recv_loc2 where hash2 = ?1 limit 1", hash2);
                if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                {
                    // note: mid not included because the mid is being generated in the new message
                    // being sent to recipient
                    str_to_send += ",\"lat\":\"";
                    str_to_send += (const char *)res[0][0];
                    str_to_send += "\"";

                    str_to_send += ",\"lon\":\"";
                    str_to_send += (const char *)res[0][1];
                    str_to_send += "\"";

                    D->sql_simple6("insert into sent_geo2(to_uid, mid, hash, hash2, time, lat, lon) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5, ?6)",
                                   huid,
                                   mid,
                                   hash,
                                   hash2,
                                   res[0][0],
                                   res[0][1]);
                    if(Simulate)
                        printf("SIM db insert sent_geo2 to_uid=%s hash2=%s lat=%s lon=%s\n", (const char *)huid, (const char *)hash2, (const char *)res[0][0], (const char *)res[0][1]);
                }
                str_to_send += "}";

            }

            if(Simulate)
                printf("SIM send rando -> uid=%s text=%s\n", huid.is_nil() ? "" : (const char *)huid, str_to_send.constData());
            else if(!dwyco_zap_send5(compid, uid.constData(), uid.length(), str_to_send.constData(), str_to_send.length(), 0, 1, 0, 0))
            {
                dwyco_delete_zap_composition(compid);
                throw -1;
            }
            D->sql_simple("insert into sent_to (to_uid, filename, mid, hash, hash2, time) select ?1, filename, mid, hash, hash2, strftime('%s', 'now') from randos where hash2 = ?2",
                          huid, hash2);
            if(Simulate)
                printf("SIM db insert sent_to to_uid=%s hash2=%s\n", (const char *)huid, (const char *)hash2);
        }
        D->commit_transaction();
    }
    catch(...)
    {
        D->rollback_transaction();
        return 0;
    }
    return 1;
}


// figure out which uid's need a freebie pic
vc
uid_due_freebie()
{
    vc res;
    try {
        D->start_transaction();
        vc now(time(0));
        // someone who never received one is eligible
        D->sql_simple("create temp table foo as select uid from logins where wants_freebies = 1 and not exists(select 1 from sent_freebie where logins.uid = to_uid)");
        // time of last sent freebie for each uid
        D->sql_simple("create temp table bar as select to_uid, max(time) as time from sent_freebie group by to_uid");
        D->sql_simple("insert into foo select uid from logins,bar where wants_freebies = 1 and logins.uid = to_uid and ?1 - logins.time <= 2 * (select secs from freebie_interval)"
                      " and ?1 - bar.time > (select secs from freebie_interval)", now);
        res = D->sql_simple("select distinct(uid) from foo");
        D->rollback_transaction();
    } catch (...) {
        D->rollback_transaction();
        res = vc(VC_VECTOR);
    }
    return res;
}
// send a freebie pic to huid
// note: this is a different "channel" from the rando thing, so they
// don't interact as far as throttling and other counts.
int
do_freebie(vc huid)
{
    vc res;
    try
    {
        D->start_transaction();
        // note: this could limit the number of freebies sent to a particular user
        // if no new content is being put into the system. but since we are probably
        // going to 1 or 2 freebies a day, it should 6-12 months if that happens. we'll
        // figure it out later...
        D->sql_simple("create temp table bar as select filename, hash, hash2, mid, from_uid from randos where from_uid != ?1 and hash2 is not null order by time desc limit 300", huid);
        D->sql_simple("delete from bar where hash2 in (select hash2 from sent_to where to_uid = ?1 and hash2 is not null)", huid);
        D->sql_simple("delete from bar where hash2 in (select hash2 from sent_freebie where to_uid = ?1 and hash2 is not null)", huid);
        res = D->sql_simple("select * from bar");
        D->sql_simple("drop table bar");
        vc fn;
        vc hash;
        vc hash2;
        vc mid;
        vc hcreator_uid;

        if(res.num_elems() > 0)
        {
            int i = rand() % res.num_elems();
            fn = res[i][0];
            hash = res[i][1];
            hash2 = res[i][2];
            mid = res[i][3];
            hcreator_uid = res[i][4];
        }
        else
        {
            // no results, nothing to send them, maybe we could resend a random one?
            // note: the timing thing in uid_due_freebie is assuming we manage to
            // send something and update the sent_freebie table. if we don't do that,
            // due_freebies will show that uid needing a freebie for a long time
            // before it times out. this will soak some cpu, but is otherwise
            // harmless. sometime, we may want to consider just putting in a dummy
            // record so it doesn't keep coming in here until there is some
            // material to send.
            D->commit_transaction();
            return 0;
        }
        if(!fn.is_nil())
        {
            QByteArray bf(Botfiles);
            bf += "/";
            bf += (const char *)fn;
            // see if there is an extension we can add to get a file type
            const char *poss_ext = 0;
            char a[500];
            memset(a, 0, sizeof(a));
            if(!Simulate)
            {
                DwString cmd("grep `file -b --mime-type %1` mime2extension.csv | sed 's/.*,//' >mumble");
                cmd.arg(bf.constData());
                if(system(cmd.c_str()) == 0)
                {
                    FILE *f = fopen("mumble", "rb");
                    if(f)
                    {
                        if(fgets(a, sizeof(a), f) != 0)
                        {
                            int len = strlen(a);
                            if(a[len - 1] == '\n')
                                a[len - 1] = 0;
                            if(a[0] != '.')
                            {
                                DwString foo(a);
                                foo.insert(0, ".");
                                strcpy(a, foo.c_str());
                            }
                            poss_ext = a;
                        }
                        fclose(f);
                    }
                }
            }

            int compid = 0;
            if(!Simulate)
                compid = dwyco_make_zap_composition_raw(bf.constData(), poss_ext);
            if(!Simulate && compid == 0)
            {
                D->sql_simple("delete from randos where filename = ?1",
                              fn);
                D->commit_transaction();
                // don't handle the message, we might be able to
                // answer it next time, as the most likely cause
                // for the problem is the file went missing we
                // are trying to send
                return 0;
            }
            QByteArray uid = QByteArray::fromHex((const char *)huid);
            QByteArray str_to_send("Here is a freebie");
            if(Simulate)
            {
                printf("SIM freebie -> huid=%s file=%s hash=%s hash2=%s from=%s\n",
                       huid.is_nil() ? "" : (const char *)huid,
                       fn.is_nil() ? "" : (const char *)fn,
                       hash.is_nil() ? "" : (const char *)hash,
                       hash2.is_nil() ? "" : (const char *)hash2,
                       hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid);
            }
            if(Simulate && !Iplog)
                printf("SIM tag -> creator=%s {\"hash\":\"%s\",\"hash2\":\"%s\"}\n",
                       hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid,
                       hash.is_nil() ? "" : (const char *)hash,
                       hash2.is_nil() ? "" : (const char *)hash2);
            if(Iplog)
            {
                vc res;
                try {
                    // try to get a location estimate for the recipient and send that back to the
                    // to the creator of the msg. note: this gets an estimated location based on recipients
                    // latest login, not on their location when they generated their content.

                    res = Iplog->sql_simple("select geo, max(time) from iplog where id = ?1", huid);
                    QByteArray tagstr("{\"hash\" : \"");
                    tagstr += (const char *)hash;
                    tagstr += "\"";
                    if(!hash2.is_nil() && hash2.type() == VC_STRING && hash2.len() > 0)
                    {
                        tagstr += ", \"hash2\" : \"";
                        tagstr += (const char *)hash2;
                        tagstr += "\"";
                    }
                    if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                    {
                        tagstr += ", \"loc\" : \"";
                        tagstr += (const char *)res[0][0];
                        tagstr += "\"";
                    }

                    // send lat and lon as well to facilitate creating a map image
                    res = Iplog->sql_simple("select lat, lon, max(time) from iplog2 where id = ?1", huid);
                    if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                    {
                        tagstr += ", \"lat\" : \"";
                        tagstr += (const char *)res[0][0];
                        tagstr += "\"";
                        tagstr += ", \"lon\" : \"";
                        tagstr += (const char *)res[0][1];
                        tagstr += "\"";
                    }
                    tagstr += "}";
                    if(Simulate)
                        printf("SIM tag -> creator=%s %s\n", hcreator_uid.is_nil() ? "" : (const char *)hcreator_uid, tagstr.constData());
                    if(!Simulate)
                    {
                        int ccid = dwyco_make_zap_composition(0);
                        if(ccid != 0)
                        {
                            QByteArray creator_uid = QByteArray::fromHex((const char *)hcreator_uid);
                            if(!dwyco_zap_send6(ccid, creator_uid.constData(), creator_uid.length(), tagstr.constData(), tagstr.length(), 1, 1, 0, 0, 0))
                            {
                                dwyco_delete_zap_composition(ccid);
                            }
                        }
                    }
                } catch (...) {
                }
            }
            // see if we can get some location estimate for the message we received
            {
                str_to_send = "{";
                vc res = D->sql_simple("select geo from recv_loc where hash2 = ?1 limit 1", hash2);
                if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                {
                    // note: mid not included because the mid is being generated in the new message
                    // being sent to recipient
                    str_to_send += "\"loc\":\"";
                    str_to_send += (const char *)res[0][0];
                    str_to_send += "\"";

                    D->sql_simple("insert into sent_geo(to_uid, mid, hash, hash2, time, geo) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5)",
                                  huid,
                                  mid,
                                  hash,
                                  hash2,
                                  res[0][0]);
                    if(Simulate)
                        printf("SIM db insert sent_geo to_uid=%s hash2=%s geo=%s\n", (const char *)huid, (const char *)hash2, (const char *)res[0][0]);
                }
                res = D->sql_simple("select lat, lon from recv_loc2 where hash2 = ?1 limit 1", hash2);
                if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
                {
                    // note: mid not included because the mid is being generated in the new message
                    // being sent to recipient
                    str_to_send += ",\"lat\":\"";
                    str_to_send += (const char *)res[0][0];
                    str_to_send += "\"";

                    str_to_send += ",\"lon\":\"";
                    str_to_send += (const char *)res[0][1];
                    str_to_send += "\"";

                    D->sql_simple6("insert into sent_geo2(to_uid, mid, hash, hash2, time, lat, lon) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5, ?6)",
                                   huid,
                                   mid,
                                   hash,
                                   hash2,
                                   res[0][0],
                                   res[0][1]);
                    if(Simulate)
                        printf("SIM db insert sent_geo2 to_uid=%s hash2=%s lat=%s lon=%s\n", (const char *)huid, (const char *)hash2, (const char *)res[0][0], (const char *)res[0][1]);
                }
                str_to_send += "}";

            }

            if(Simulate)
                printf("SIM send freebie -> uid=%s text=%s\n", huid.is_nil() ? "" : (const char *)huid, str_to_send.constData());
            else if(!dwyco_zap_send5(compid, uid.constData(), uid.length(), str_to_send.constData(), str_to_send.length(), 0, 1, 0, 0))
            {
                dwyco_delete_zap_composition(compid);
                throw -1;
            }
            D->sql_simple("insert into sent_freebie (to_uid, filename, mid, hash, hash2, time) select ?1, filename, mid, hash, hash2, strftime('%s', 'now') from randos where hash2 = ?2",
                          huid, hash2);
            if(Simulate)
                printf("SIM db insert sent_freebie to_uid=%s hash2=%s\n", (const char *)huid, (const char *)hash2);
        }
        D->commit_transaction();
    }
    catch(...)
    {
        D->rollback_transaction();
        return 0;
    }
    return 1;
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
    h.addData(le, 8);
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

QByteArray
fnhash(const char *fn)
{
    QByteArray afn(Botfiles);
    afn += "/";
    afn += fn;


    int fd = open(afn.constData(), O_RDONLY);
    if(fd == -1)
        return "";
    char buf[4096];
    int n = read(fd, buf, sizeof(buf));
    if(n == -1)
    {
        close(fd);
        return "";
    }
    close(fd);

    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(buf, n);
    return h.result().toHex();
}

// v2 attachment hash (Option 1: 8-byte little-endian file size + strided
// sample windows, SHA-256). Must match the client implementation byte-for-byte.
QByteArray
fnhash2(const char *fn)
{
    QByteArray afn(Botfiles);
    afn += "/";
    afn += fn;

    int fd = open(afn.constData(), O_RDONLY);
    if(fd == -1)
        return "";
    struct stat st;
    if(fstat(fd, &st) == -1 || st.st_size < 0)
    {
        close(fd);
        return "";
    }
    qint64 sz = (qint64)st.st_size;
    QCryptographicHash h(QCryptographicHash::Sha256);
    hash2_add_size(h, sz);

    auto read_exact = [fd](qint64 off, char *buf, int len) -> bool {
        if(lseek(fd, (off_t)off, SEEK_SET) == (off_t)-1)
            return false;
        int total = 0;
        while(total < len)
        {
            ssize_t n = read(fd, buf + total, len - total);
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
            {
                close(fd);
                return "";
            }
            h.addData(buf, (int)sz);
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
            {
                close(fd);
                return "";
            }
            h.addData(buf, HASH2_WINDOW_SIZE);
        }
    }
    close(fd);
    return h.result().toHex();
}

QByteArray
midhash1(const QByteArray& mid)
{
    const char *buf = 0;
    int len_buf = 0;
    if(!dwyco_copy_out_file_zap_buf2(mid.constData(), &buf, &len_buf, 4096))
        return "";
    QCryptographicHash h(QCryptographicHash::Sha1);
    h.addData(buf, len_buf);
    dwyco_free_array((char *)buf);
    return h.result().toHex();
}

QByteArray
midhash2(const QByteArray& mid)
{
    long fsz = 0;
    if(!dwyco_file_zap_size(mid.constData(), &fsz) || fsz < 0)
        return "";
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
                return "";
            bool ok = (len == (int)sz);
            if(ok)
                h.addData(buf, len);
            dwyco_free_array((char *)buf);
            if(!ok)
                return "";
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
                return "";
            bool ok = (len == HASH2_WINDOW_SIZE);
            if(ok)
                h.addData(buf, len);
            dwyco_free_array((char *)buf);
            if(!ok)
                return "";
        }
    }
    return h.result().toHex();
}

void
backfill_hash2()
{
    try {
        D->start_transaction();

        vc res = D->sql_simple("select filename, hash from randos where hash2 is null");
        for(int i = 0; i < res.num_elems(); ++i)
        {
            vc fn = res[i][0];
            vc hash = res[i][1];

            QByteArray h2 = fnhash2(fn);
            if(h2.length() == 0)
                continue;
            vc exists = D->sql_simple("select 1 from randos where hash2 = ?1", h2.constData());
            if(exists.num_elems() != 0)
                continue;
            D->sql_simple("update randos set hash2 = ?2 where filename = ?1", fn, h2.constData());
            D->sql_simple("update sent_to set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
            D->sql_simple("update sent_freebie set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
            D->sql_simple("update recv_loc set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
            D->sql_simple("update recv_loc2 set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
            D->sql_simple("update sent_geo set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
            D->sql_simple("update sent_geo2 set hash2 = ?2 where hash = ?1 and hash2 is null", hash, h2.constData());
        }

        D->commit_transaction();
    }
    catch(...)
    {
        D->rollback_transaction();
    }
}

void
update_hashes()
{
    try {
        D->start_transaction();

        vc res = D->sql_simple("select filename, hash, hash2 from randos");
        for(int i = 0; i < res.num_elems(); ++i)
        {
            vc fn = res[i][0];
            vc hash = res[i][1];
            vc hash2 = res[i][2];

            QByteArray h = fnhash(fn);
            if(h.length() == 0)
                continue;
            if(h != (const char *)hash)
            {
                D->sql_simple("update randos set hash = ?2 where filename = ?1", fn, h.constData());
                if(!hash2.is_nil())
                {
                    D->sql_simple("update sent_to set hash = ?2 where hash2 = ?1", hash2, h.constData());
                    D->sql_simple("update sent_freebie set hash = ?2 where hash2 = ?1", hash2, h.constData());
                    D->sql_simple("update recv_loc set hash = ?2 where hash2 = ?1", hash2, h.constData());
                    D->sql_simple("update recv_loc2 set hash = ?2 where hash2 = ?1", hash2, h.constData());
                    D->sql_simple("update sent_geo set hash = ?2 where hash2 = ?1", hash2, h.constData());
                    D->sql_simple("update sent_geo2 set hash = ?2 where hash2 = ?1", hash2, h.constData());
                }
            }
        }

        D->commit_transaction();
    }
    catch(...)
    {
        D->rollback_transaction();
    }

}

int
next_inbound_msg(QByteArray& uid_out, QByteArray& txt, int& zap_viewer, QByteArray& mid, int& has_att, int& is_file, QByteArray& creator_uid, QByteArray& sim_fn)
{
    if(Simulate)
    {
        if(SimQueue.isEmpty())
            return 0;
        SimMsg m = SimQueue.takeFirst();
        uid_out = m.uid;
        txt = m.txt;
        zap_viewer = 0;
        mid = m.mid;
        has_att = m.has_att;
        is_file = m.is_file;
        creator_uid = m.creator_uid;
        sim_fn = m.fn;
        return 1;
    }
    sim_fn.clear();
    return dwyco_new_msg2(uid_out, txt, zap_viewer, mid, has_att, is_file, creator_uid);
}

void
process_inbound_msg(const QByteArray& uid, const QByteArray& txt_in, const QByteArray& mid, int has_att, int is_file, const QByteArray& creator_uid, const QByteArray& sim_fn, int reviewer_only)
{
    QByteArray txt = txt_in.toLower();
    QByteArray huid = uid.toHex();
    auto handle = [](const QByteArray& m) { if(!Simulate) { QByteArray tmp(m); processed_msg(tmp); } };

    if(reviewer_only)
    {
        vc res = D->sql_simple("select 1 from reviewers where uid = ?1", huid.constData());
        if(res.num_elems() == 0)
        {
            if(!has_att && txt.contains("first"))
            {
                D->sql_simple("insert into grace(uid, time) values(?1, strftime('%s', 'now'))", huid.constData());
                printf("SIM db insert grace uid=%s\n", huid.constData());
                handle(mid);
                return;
            }
            handle(mid);
            if(!Simulate)
                dwyco_delete_saved_message(uid.constData(), uid.length(), mid.constData());
            return;
        }
    }
    if(!has_att && txt.contains("yes"))
    {
        send_reply_to(uid, "Send me a zap with a pic... I'll send you a random pic in return. "
                           "NOTE! I will forward the pic you send me anonymously to another "
                           "random Dwyconian.");
        handle(mid);
        return;
    }
    if(!has_att && txt.contains("noseeder"))
    {
        send_reply_to(uid, "Ok, stop seeding.");
        D->sql_simple("delete from seeder where uid = ?1", huid.constData());
        handle(mid);
        return;
    }
    if(!has_att && txt.contains("seeder"))
    {
        send_reply_to(uid, "Ok, I won't send you any messages.");
        D->sql_simple("insert into seeder(uid) values(?1)", huid.constData());
        handle(mid);
        return;
    }
    if(!has_att)
    {
        send_reply_to(uid, "Your message needs more than just text... send a pic or video!"
                           "NOTE! I will forward the pic you send me anonymously to another "
                           "random Dwyconian.");
        handle(mid);
        return;
    }
    if(!Simulate)
    {
        int compid = dwyco_make_forward_zap_composition2(mid.constData(), 1);
        int tmp = dwyco_flim(compid);
        dwyco_delete_zap_composition(compid);
        if(tmp)
        {
            send_reply_to(uid, "You sent me a message that is flagged as \"no forward\". The message was deleted, try again.");
            handle(mid);
            return;
        }
    }
    QByteArray b;
    QByteArray actual_b;
    if(Simulate && !sim_fn.isEmpty())
    {
        b = sim_fn;
    }
    else
    {
        b = random_fn();
        if(is_file)
            b += ".fle";
        else
            b += ".dyc";
        actual_b = Botfiles;
        actual_b += "/";
        actual_b += b;
        dwyco_copy_out_file_zap2(mid.constData(), actual_b.constData());
    }
    QByteArray hash = Simulate ? QByteArray() : midhash1(mid);
    if(hash.isEmpty())
        hash = fnhash(b.constData());
    QByteArray hash2 = Simulate ? QByteArray() : midhash2(mid);
    if(hash2.isEmpty())
        hash2 = fnhash2(b.constData());
    if(hash2.isEmpty())
    {
        if(!Simulate && !actual_b.isEmpty())
            unlink(actual_b.constData());
        handle(mid);
        return;
    }
    vc res = D->sql_simple("select 1 from randos where hash2 = ?1", vc(hash2.constData()));
    if(res.num_elems() != 0)
    {
        if(!Simulate && !actual_b.isEmpty())
            unlink(actual_b.constData());
        send_reply_to(uid, "Sorry, already seen that one, please send some new content for me to use.");
        printf("SIM duplicate ingest -> mid=%s hash2=%s (reply: already seen)\n", mid.constData(), hash2.constData());
        handle(mid);
        return;
    }
    QByteArray chuid = creator_uid.toHex();
    QByteArray effective_uid = huid;
    if(reviewer_only)
        effective_uid = chuid;
    D->start_transaction();
    D->sql_simple("insert into randos (from_uid, filename, time, hash, hash2, mid) values(?1, ?2, strftime('%s', 'now'), ?3, ?4, ?5)",
                  effective_uid.constData(),
                  b.constData(),
                  hash.constData(),
                  hash2.constData(),
                  mid.constData());
    printf("SIM ingest -> mid=%s file=%s from=%s hash=%s hash2=%s\n",
           mid.constData(), b.constData(), effective_uid.constData(), hash.constData(), hash2.constData());
    if(Iplog)
    {
        vc res;
        try {
            res = Iplog->sql_simple("select geo, max(time) from iplog where id = ?1", effective_uid.constData());
            if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
            {
                D->sql_simple("insert into recv_loc(from_uid, mid, hash, hash2, time, geo) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5)",
                              effective_uid.constData(),
                              mid.constData(),
                              hash.constData(),
                              hash2.constData(),
                              res[0][0]);
                printf("SIM db insert recv_loc from_uid=%s hash2=%s geo=%s\n", effective_uid.constData(), hash2.constData(), (const char *)res[0][0]);
            }
            res = Iplog->sql_simple("select lat, lon, max(time) from iplog2 where id = ?1", effective_uid.constData());
            if(res.num_elems() == 1 && res[0][0].type() == VC_STRING && res[0][0].len() > 0)
            {
                D->sql_simple6("insert into recv_loc2(from_uid, mid, hash, hash2, time, lat, lon) values(?1, ?2, ?3, ?4, strftime('%s', 'now'), ?5, ?6)",
                               effective_uid.constData(),
                               mid.constData(),
                               hash.constData(),
                               hash2.constData(),
                               res[0][0],
                               res[0][1]);
                printf("SIM db insert recv_loc2 from_uid=%s hash2=%s lat=%s lon=%s\n", effective_uid.constData(), hash2.constData(), (const char *)res[0][0], (const char *)res[0][1]);
            }
        } catch (...) {
            res = vcnil;
        }
    }
    res = D->sql_simple("select 1 from seeder,reviewers where seeder.uid = ?1 or reviewers.uid = ?1", huid.constData());
    if(res.num_elems() > 0)
    {
        send_reply_to(uid, "Seeded msg");
        D->sql_simple("insert into sent_to (to_uid, filename, mid, hash, hash2) select ?1, filename, mid, hash, hash2 from randos where hash2 = ?2",
                      huid.constData(), hash2.constData());
        printf("SIM db insert sent_to (seed) to_uid=%s hash2=%s\n", huid.constData(), hash2.constData());
    }
    else
        send_reply_to(uid, "Thanks, got your message, I'll send you a random message soon!");
    D->commit_transaction();
    handle(mid);
}

void
run_simulation()
{
    printf("=== SIM start (all DB changes will be rolled back) ===\n");
    D->start_transaction();
    static const char *sim_ips[] = {"203.0.113.11", "198.51.100.12", "192.0.2.13", "203.0.113.14"};
    static const char *sim_geos[] = {"Denver,Colorado,USA", "Paris,Ile-de-France,France", "Tokyo,Tokyo,Japan", "Sydney,New South Wales,Australia"};
    static const char *sim_lats[] = {"39.739200", "48.856600", "35.689500", "-33.868800"};
    static const char *sim_lons[] = {"-104.990300", "2.352200", "139.691700", "151.209300"};
    if(Iplog)
        Iplog->start_transaction();
    QSet<QByteArray> sim_hex;
    QList<QByteArray> sim_uids;
    for(int i = 0; i < 4; ++i)
    {
        QByteArray raw;
        for(int j = 0; j < 10; ++j)
            raw.append((char)(rand() & 0xff));
        QByteArray hex = raw.toHex();
        sim_uids.append(raw);
        sim_hex.insert(hex);
        D->sql_simple("insert or replace into logins(uid,wants_freebies,time) values(?1,?2,strftime('%s','now'))",
                      hex.constData(), i % 2);
        printf("SIM login uid=%s wants_freebies=%d\n", hex.constData(), i % 2);
        if(Iplog)
        {
            Iplog->sql_simple("insert into iplog(ip,id,time,geo) values(?1,?2,strftime('%s','now'),?3)",
                              sim_ips[i], hex.constData(), sim_geos[i]);
            Iplog->sql_simple("insert into iplog2(ip,id,time,lat,lon) values(?1,?2,strftime('%s','now'),?3,?4)",
                              sim_ips[i], hex.constData(), sim_lats[i], sim_lons[i]);
            printf("SIM iplog uid=%s ip=%s geo=%s lat=%s lon=%s\n",
                   hex.constData(), sim_ips[i], sim_geos[i], sim_lats[i], sim_lons[i]);
        }
    }
    vc rev = D->sql_simple("select uid from reviewers limit 1");
    QByteArray reviewer = rev.num_elems() > 0 ? QByteArray::fromHex((const char *)rev[0][0]) : QByteArray::fromHex("5a098f3df49015331d74");
    QStringList all = QDir(Botfiles).entryList(QStringList("*.fle"), QDir::Files);
    QList<QByteArray> fresh;
    for(int i = 0; i < all.count() && fresh.count() < 4; ++i)
    {
        QByteArray fn = all.at(i).toLatin1();
        QByteArray h2 = fnhash2(fn.constData());
        if(h2.isEmpty())
            continue;
        vc ex = D->sql_simple("select 1 from randos where hash2 = ?1", h2.constData());
        if(ex.num_elems() != 0)
            continue;
        fresh.append(fn);
    }
    int n = 0;
    for(int i = 0; i < fresh.count(); ++i)
    {
        QByteArray fn = fresh.at(i);
        QByteArray h1 = fnhash(fn.constData());
        QByteArray h2 = fnhash2(fn.constData());
        SimMsg m;
        m.uid = reviewer;
        m.creator_uid = sim_uids.at(i % sim_uids.count());
        m.mid = QByteArray("sim-fresh-") + QByteArray::number(++n);
        m.txt = QByteArray("{\"hash\":\"") + h1 + "\",\"hash2\":\"" + h2 + "\",\"review\":\"nope\"}";
        m.fn = fn;
        m.has_att = 1;
        m.is_file = 1;
        SimQueue.append(m);
        printf("SIM queued fresh reviewer pic mid=%s file=%s\n", m.mid.constData(), fn.constData());
    }
    vc dups = D->sql_simple("select filename from randos where filename is not null order by random()");
    for(int i = 0; i < dups.num_elems(); ++i)
    {
        QByteArray fn((const char *)dups[i][0]);
        if(!QFile::exists(QByteArray(Botfiles) + "/" + fn))
            continue;
        SimMsg m;
        m.uid = reviewer;
        m.creator_uid = sim_uids.at(0);
        m.mid = QByteArray("sim-dup-") + QByteArray::number(++n);
        m.txt = "{\"hash\":\"\",\"hash2\":\"\",\"review\":\"nope\"}";
        m.fn = fn;
        m.has_att = 1;
        m.is_file = 1;
        SimQueue.append(m);
        printf("SIM queued duplicate reviewer pic mid=%s file=%s\n", m.mid.constData(), fn.constData());
        break;
    }
    const char *texts[] = {"yes", "seeder", "noseeder"};
    for(int i = 0; i < 3; ++i)
    {
        SimMsg m;
        m.uid = reviewer;
        m.creator_uid = sim_uids.at(0);
        m.mid = QByteArray("sim-text-") + QByteArray::number(++n);
        m.txt = texts[i];
        m.has_att = 0;
        m.is_file = 0;
        SimQueue.append(m);
    }
    QByteArray other;
    for(int j = 0; j < 10; ++j)
        other.append((char)(rand() & 0xff));
    SimMsg m;
    m.uid = other;
    m.creator_uid = other;
    m.mid = QByteArray("sim-text-") + QByteArray::number(++n);
    m.txt = "first";
    m.has_att = 0;
    m.is_file = 0;
    SimQueue.append(m);

    QByteArray uid, txt, mid, creator_uid, sim_fn;
    int dummy = 0, has_att = 0, is_file = 0;
    while(next_inbound_msg(uid, txt, dummy, mid, has_att, is_file, creator_uid, sim_fn))
    {
        printf("SIM inbound mid=%s from=%s has_att=%d txt=%s\n",
               mid.constData(), uid.toHex().constData(), has_att, txt.constData());
        process_inbound_msg(uid, txt, mid, has_att, is_file, creator_uid, sim_fn, 1);
    }
    vc due1 = uid_due_randos();
    printf("SIM due randos total=%d\n", due1.num_elems());
    int sent = 0;
    for(int i = 0; i < due1.num_elems() && sent < 3; ++i)
    {
        QByteArray hex((const char *)due1[i][0]);
        if(!sim_hex.contains(hex))
            continue;
        printf("SIM do_rando for uid=%s (action below)\n", hex.constData());
        do_rando(due1[i][0]);
        ++sent;
    }
    vc due2 = uid_due_freebie();
    printf("SIM due freebies total=%d\n", due2.num_elems());
    sent = 0;
    for(int i = 0; i < due2.num_elems() && sent < 3; ++i)
    {
        QByteArray hex((const char *)due2[i][0]);
        if(!sim_hex.contains(hex))
            continue;
        printf("SIM do_freebie for uid=%s (action below)\n", hex.constData());
        do_freebie(due2[i][0]);
        ++sent;
    }
    if(Iplog)
        Iplog->rollback_transaction();
    D->rollback_transaction();
    printf("=== SIM done; DB changes rolled back ===\n");
}

// invoke with
// randobot <name> <desc> <dir-to-save-pics> <ip-log-db> <pics-per-hour-throttle> <free-pic-interval-secs>
int
main(int argc, char *argv[])
{
    char *owd = getenv("OWD");
    if(owd)
    {
        printf("OWD %s\n", owd);
        if(chdir(owd) == -1)
            exit(1);
    }
    if(access("stop", F_OK) == 0)
        exit(0);
    if(argc < 4)
        exit(1);
    signal(SIGPIPE, SIG_IGN);
	alarm(3600);
    int fd = open("/dev/urandom", O_RDONLY);
    unsigned int foo;
    read(fd, (void *)&foo, sizeof(foo));
    close(fd);

    srand(foo);

    const char *name = argv[1];
    const char *desc = argv[2];
    Botfiles = argv[3];
    int Reviewer_only = 0;
    if(argc >= 5)
    {
        Reviewer_only = 1;
        const char *iplog = "/home/dwight/local/db/iplog.sqlite3";
        if(strcmp(argv[4], "-") != 0)
            iplog = argv[4];
        Iplog = new SimpleSql(iplog);
        if(!Iplog->init())
        {
            delete Iplog;
            Iplog = 0;
        }
    }

    if(argc >= 6)
    {
        Throttle = atoi(argv[5]);
    }

    if(argc >= 7)
    {
        Freebie_interval = atoi(argv[6]);
    }
    if(argc >= 8 && strcmp(argv[7], "sim") == 0)
        Simulate = true;


    dwyco_set_login_result_callback(dwyco_db_login_result);
    dwyco_set_chat_ctx_callback(dwyco_chat_ctx_callback);
    dwyco_set_initial_invis(0);
    dwyco_set_emergency_callback(dwyco_emergency);
    dwyco_init();

    dwyco_set_setting("net/listen", "0");
    //dwyco_inhibit_sac(1);

    if(dwyco_get_create_new_account())
    {
        dwyco_create_bootstrap_profile(name, strlen(name), desc, strlen(desc), "", 0, "", 0);

    }


    dwyco_set_local_auth(1);
    dwyco_finish_startup();
	int i = 0;
	int r = 20 * 60 + (rand() % 30) * 60;
    time_t start = time(0);

    const char *my_uid;
    int len_uid;
    dwyco_get_my_uid(&my_uid, &len_uid);
    My_uid = QByteArray(my_uid, len_uid);

    int was_online = 0;
    unlink("stopped");

    D = new rando_sql;
    if(!D->init())
        exit(1);
    D->set_cache_size(10000);
    backfill_hash2();
    if(Reviewer_only)
    {
        update_hashes();
    }
    if(Simulate)
    {
        run_simulation();
        dwyco_power_clean_safe();
        dwyco_empty_trash();
        dwyco_exit();
        exit(0);
    }
    time_t last_db_check = time(0);

    while(1)
    {
        int spin = 0;
        dwyco_service_channels(&spin);
        if(spin)
            usleep(10 * 1000);
        else
            usleep(100 * 1000);
        ++i;
        if(time(0) - start >= r || access("stop", F_OK) == 0)
        {
            dwyco_power_clean_safe();
            dwyco_empty_trash();
            dwyco_exit();
            creat("stopped", 0666);
            exit(0);
        }
//        if(dwyco_chat_online() == 0)
//        {
//            if(was_online)
//                exit(0);
//            else
//                continue;
//        }

//        was_online = 1;

        if(dwyco_get_rescan_messages())
        {
            dwyco_set_rescan_messages(0);
            process_remote_msgs();
        }

        QByteArray uid;
        QByteArray txt;
        int dummy;
        QByteArray mid;
        int has_att;
        int is_file = 0;
        QByteArray creator_uid;
        QByteArray sim_fn;

        if(next_inbound_msg(uid, txt, dummy, mid, has_att, is_file, creator_uid, sim_fn))
            process_inbound_msg(uid, txt, mid, has_att, is_file, creator_uid, sim_fn, Reviewer_only);
        {
        vc res = D->sql_simple("select flag from state_change");
        if((int)res[0][0] == 0 && time(0) - last_db_check < 60)
            continue;
        }
        last_db_check = time(0);
        vc due1 = uid_due_randos();
        for(int i = 0; i < due1.num_elems(); ++i)
        {
            do_rando(due1[i][0]);
        }

        vc due2 = uid_due_freebie();
        for(int i = 0; i < due2.num_elems(); ++i)
        {
            do_freebie(due2[i][0]);
        }

        if(due1.num_elems() == 0 && due2.num_elems() == 0)
        {
            D->sql_simple("update state_change set flag = 0");
        }


    }

}
