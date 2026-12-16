#ifndef AUX_H
#define AUX_H

#include "vc.h"
#include "dwstr.h"

namespace dwyco {

vc aux_sql_simple(const char *sql, const vc& = vcnil, const vc& = vcnil,
                  const vc& = vcnil, const vc& = vcnil, const vc& = vcnil);
void init_aux_db();
void exit_aux_db();

}

#endif
