#pragma once

#include <optional>  //  std::optional
#include <string>  //  std::string
#include <vector>  //  std::vector

#include "index_description.hpp"
#include "sync_schema_result.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  The statements that bring one index to its declaration: an index to drop goes before the tables are
         *  changed, the index is created after them, when its columns exist.
         */
        struct index_plan {
            sync_schema_result result = sync_schema_result::already_in_sync;
            std::vector<std::string> drop;
            std::vector<std::string> create;
        };

        /**
         *  Two indexes are the same if they index the same: the server's text of the key, the included columns
         *  and the predicate, the method and uniqueness, on the same table.
         */
        inline bool same_index(const index_description &existing, const index_description &declared) {
            return existing.on_table && existing.unique == declared.unique && existing.method == declared.method &&
                   existing.key == declared.key && existing.included == declared.included &&
                   existing.predicate == declared.predicate;
        }

        /**
         *  An index of a table that does not exist yet, or that the database does not have.
         */
        inline index_plan plan_new_index(const std::string &createSql) {
            index_plan plan;
            plan.result = sync_schema_result::new_table_created;
            plan.create.push_back(createSql);
            return plan;
        }

        /**
         *  The index `quotedName` as the database has it, `existing`, and as the server describes its declaration,
         *  `declared` (the temporary index of D6): nothing to do if they are the same, dropped and created again
         *  otherwise; created if the database has no such index. `readsRecreated`: the index reads a column that
         *  the plan of its table drops and adds again, which drops the index too, so it is dropped before the
         *  changes of the tables and created after them even if it is as declared.
         */
        inline index_plan plan_index(const std::string &quotedName,
                                     const std::string &createSql,
                                     const std::optional<index_description> &existing,
                                     const index_description &declared,
                                     bool readsRecreated = false) {
            if (!existing) {
                return plan_new_index(createSql);
            }
            index_plan plan;
            if (readsRecreated || !same_index(*existing, declared)) {
                plan.result = sync_schema_result::dropped_and_recreated;
                plan.drop.push_back("DROP INDEX " + quotedName);
                plan.create.push_back(createSql);
            }
            return plan;
        }
    }
}
