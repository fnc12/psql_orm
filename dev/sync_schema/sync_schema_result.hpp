#pragma once

#include <ostream>  //  std::ostream

namespace psql_orm {

    /**
     *  What sync_schema did to a table or an index, or what sync_schema_simulate says it would do. The names are
     *  those of sqlite_orm where the meaning is the same. A table is never dropped: PostgreSQL alters it in place,
     *  and a change psql_orm cannot make fails and rolls back (D6); dropped_and_recreated is for indexes only.
     */
    enum class sync_schema_result {

        /**
         *  The table (or the index) did not exist and was created.
         */
        new_table_created,

        /**
         *  The table (or the index) is as declared; nothing was done.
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
         *  An index that differs from its declaration (columns, expressions, INCLUDE, predicate, method,
         *  uniqueness, or another table) was dropped and created again. Never a table.
         */
        dropped_and_recreated,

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
            case sync_schema_result::dropped_and_recreated:
                return os << "old table dropped and recreated";
            case sync_schema_result::altered:
                return os << "table altered";
        }
        return os;
    }
}
