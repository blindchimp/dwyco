#include "aux.h"
#include "simplesql.h"
#include "dwlog.h"

namespace dwyco {

class AuxSql : public SimpleSql
{
public:
    AuxSql() : SimpleSql("aux.sql") {}
    void init_schema(const DwString&) override
    {
        sql_simple("create table if not exists xfer_fail(att text primary key, n integer not null default 0, last integer)");
    }
};

static AuxSql *sDb = 0;

vc
aux_sql_simple(const char *sql, const vc& a0, const vc& a1, const vc& a2,
               const vc& a3, const vc& a4)
{
    if(!sDb)
        return vcnil;
    return sDb->sql_simple(sql, a0, a1, a2, a3, a4);
}

void
init_aux_db()
{
    if(sDb)
        return;
    sDb = new AuxSql;
    if(!sDb->init())
    {
        Log_make_entry("can't open aux db");
        delete sDb;
        sDb = 0;
        return;
    }
    sDb->sync_off();
}

void
exit_aux_db()
{
    if(!sDb)
        return;
    sDb->exit();
    delete sDb;
    sDb = 0;
}

}
