#pragma once

#include <ostream>  //  std::ostream

namespace psql_orm {

    /**
     *  What sync_schema did to a table, or what sync_schema_simulate says it would do. The names are those of
     *  sqlite_orm where the meaning is the same. sqlite_orm's dropped_and_recreated has no counterpart: PostgreSQL
     *  alters a table in place and psql_orm never drops one; a change it cannot make fails and rolls back (D6).
     */
    enum class sync_schema_result {

        /**
         *  The table did not exist and was created.
         */
        new_table_created,

        /**
         *  The table is as declared; nothing was done.
         */
        already_in_sync,

        /**
         *  Columns that exist only in the database were dropped, nothing else changed.
         */
        old_columns_removed,

        /**
         *  Declared columns that the table did not have were added, with their constraints; nothing else changed.
         */
        new_columns_added,

        /**
         *  Both old_columns_removed and new_columns_added.
         */
        new_columns_added_and_old_columns_removed,

        /**
         *  Existing columns or constraints were changed in place: type, collation, NOT NULL, default, identity,
         *  checks, keys, references; a generated column whose expression changed was dropped and added again.
         *  Columns may have been added or dropped as well.
         */
        altered,
    };

    inline std::ostream &operator<<(std::ostream &os, sync_schema_result value) {
        switch (value) {
            case sync_schema_result::new_table_created:
                return os << "new table created";
            case sync_schema_result::already_in_sync:
                return os << "table and storage is already in sync.";
            case sync_schema_result::old_columns_removed:
                return os << "old excess columns removed";
            case sync_schema_result::new_columns_added:
                return os << "new columns added";
            case sync_schema_result::new_columns_added_and_old_columns_removed:
                return os << "old excess columns removed and new columns added";
            case sync_schema_result::altered:
                return os << "table altered";
        }
        return os;
    }
}
