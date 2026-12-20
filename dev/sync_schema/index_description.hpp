#pragma once

#include <cstdint>  //  int32_t
#include <optional>  //  std::optional, std::nullopt
#include <string>  //  std::string
#include <vector>  //  std::vector

#include "../executor/executor.hpp"
#include "../executor/parameters.hpp"
#include "../executor/result.hpp"
#include "../types/field_reader.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  An index as pg_index has it. The columns and expressions are the server's own text (pg_get_indexdef of
         *  each column, pg_get_expr of the predicate), which names neither the index nor its table, so an index
         *  and the same index declared on the temporary table of sync_schema read alike (D6).
         */
        struct index_description {
            bool unique = false;

            //  amname: "btree", "gin", ...
            std::string method;

            //  the key, in its order, and the columns of INCLUDE
            std::vector<std::string> key;
            std::vector<std::string> included;

            //  the condition of a partial index; empty if none
            std::string predicate;

            //  whether the index is on the table sync_schema asked about, and not on another one of the same name
            bool on_table = false;
        };

        /**
         *  The index `quotedName` (found by the search_path of the session when not qualified), with on_table
         *  telling whether it is on `quotedTable`; std::nullopt if there is no such index.
         */
        inline std::optional<index_description> describe_index(const executor &queries,
                                                                const std::string &quotedName,
                                                                const std::string &quotedTable) {
            parameters values;
            values.add(quotedName);
            values.add(quotedTable);
            const result found = queries.execute(
                "SELECT i.indisunique, a.amname::text, i.indnkeyatts::integer, "
                "coalesce(pg_get_expr(i.indpred, i.indrelid), ''), coalesce(i.indrelid = to_regclass($2), false) "
                "FROM pg_index i JOIN pg_class c ON c.oid = i.indexrelid JOIN pg_am a ON a.oid = c.relam "
                "WHERE i.indexrelid = to_regclass($1)",
                values,
                PGRES_TUPLES_OK);
            if (0 == found.rows_count()) {
                return std::nullopt;
            }
            index_description description;
            description.unique = read_field<bool>(found, 0, 0, "indisunique");
            description.method = read_field<std::string>(found, 0, 1, "amname");
            const int keyCount = read_field<int32_t>(found, 0, 2, "indnkeyatts");
            description.predicate = read_field<std::string>(found, 0, 3, "indpred");
            description.on_table = read_field<bool>(found, 0, 4, "indrelid");

            parameters name;
            name.add(quotedName);
            const result columns = queries.execute(
                "SELECT pg_get_indexdef(i.indexrelid, k, true) FROM pg_index i "
                "CROSS JOIN generate_series(1, i.indnatts::integer) AS k WHERE i.indexrelid = to_regclass($1) "
                "ORDER BY k",
                name,
                PGRES_TUPLES_OK);
            for (int row = 0; row < columns.rows_count(); ++row) {
                std::string column = read_field<std::string>(columns, row, 0, "pg_get_indexdef");
                (row < keyCount ? description.key : description.included).push_back(std::move(column));
            }
            return description;
        }

        /**
         *  The columns of its table that the index `quotedName` reads, by name: those of its key, of INCLUDE, of
         *  its expressions and of its predicate, as pg_depend has them. Dropping one of them drops the index.
         */
        inline std::vector<std::string> index_columns(const executor &queries, const std::string &quotedName) {
            parameters name;
            name.add(quotedName);
            const result columns = queries.execute(
                "SELECT a.attname::text FROM pg_depend d JOIN pg_attribute a ON a.attrelid = d.refobjid AND "
                "a.attnum = d.refobjsubid WHERE d.classid = 'pg_class'::regclass AND d.objid = to_regclass($1) AND "
                "d.refclassid = 'pg_class'::regclass AND d.refobjsubid > 0 ORDER BY a.attnum",
                name,
                PGRES_TUPLES_OK);
            std::vector<std::string> result;
            for (int row = 0; row < columns.rows_count(); ++row) {
                result.push_back(read_field<std::string>(columns, row, 0, "attname"));
            }
            return result;
        }
    }
}
