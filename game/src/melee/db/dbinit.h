#ifndef MELEE_DB_DBINIT_H
#define MELEE_DB_DBINIT_H

#include <dat_macros.h>

/// A NUL-terminated name.
typedef char* db_Name DAT_TERMINATED(0);

struct db_Setup_commonData {
    db_Name* bonus_names DAT_EXTENT;
    db_Name* motionstate_names DAT_EXTENT;
    db_Name* submotion_names DAT_EXTENT;
};

#endif
