#pragma once

#include <string>  //  std::string
#include <string_view>  //  std::string_view
#include <system_error>  //  std::system_error
#include <vector>  //  std::vector

#include "../errors/orm_error_code.hpp"
#include "../executor/executor.hpp"
#include "../executor/parameters.hpp"
#include "../executor/result.hpp"
#include "../types/field_reader.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  A column as pg_catalog has it. Types, collations and expressions are the server's own text
         *  (format_type, pg_get_expr), so two columns declared alike read alike, however they were written (D6).
         */
        struct column_description {
            std::string name;
            std::string type;

            //  empty for a type without collation
            std::string collation;
            bool not_null = false;

            //  attidentity: "a" for ALWAYS, "d" for BY DEFAULT, empty otherwise
            std::string identity;

            //  attgenerated: "s" for a stored generated column, empty otherwise
            std::string generated;

            //  the default, or the generation expression of a generated column; empty if none
            std::string expression;

            //  the columns a generated column reads, as pg_depend has them, in the order of the table: the server
            //  refuses to change their type while the generated column is there
            std::vector<std::string> dependencies;
        };

        /**
         *  A constraint as pg_constraint has it: PRIMARY KEY ("p"), UNIQUE ("u"), CHECK ("c") or FOREIGN KEY ("f").
         */
        struct constraint_description {
            std::string type;
            std::string name;

            //  the key, in its order; for a check, the columns it mentions
            std::vector<std::string> columns;

            //  the expression of a check
            std::string expression;

            //  of a foreign key: the referenced table and columns, and the actions as confupdtype and confdeltype
            //  have them ("a" NO ACTION, "r" RESTRICT, "c" CASCADE, "n" SET NULL, "d" SET DEFAULT)
            std::string referenced_table;
            std::vector<std::string> referenced_columns;
            std::string update_action;
            std::string delete_action;
        };

        struct table_description {
            std::vector<column_description> columns;
            std::vector<constraint_description> constraints;
        };

        /**
         *  The names of `"a", "b"`, as quote_identifier writes them: `["a", "b"]`.
         */
        inline std::vector<std::string> parse_identifier_list(std::string_view list) {
            std::vector<std::string> result;
            std::size_t position = 0;
            while (position < list.size()) {
                if (list[position] != '"') {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            "a list of quoted identifiers expected: " + std::string(list));
                }
                std::string name;
                ++position;
                while (position < list.size()) {
                    if (list[position] == '"') {
                        if (position + 1 < list.size() && list[position + 1] == '"') {
                            name.push_back('"');
                            position += 2;
                            continue;
                        }
                        break;
                    }
                    name.push_back(list[position++]);
                }
                if (position == list.size()) {
                    throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                            "an unterminated identifier: " + std::string(list));
                }
                result.push_back(std::move(name));
                ++position;
                if (list.substr(position, 2) == ", ") {
                    position += 2;
                }
            }
            return result;
        }

        /**
         *  `"a", "b"`: the names of the attributes `numbers` of `relation`, in the order of `numbers`, quoted as
         *  quote_identifier quotes them.
         */
        inline std::string attribute_list_sql(std::string_view numbers, std::string_view relation) {
            return "(SELECT string_agg('\"' || replace(a.attname, '\"', '\"\"') || '\"', ', ' ORDER BY k.n) "
                   "FROM unnest(" + std::string(numbers) + ") WITH ORDINALITY AS k(attnum, n) "
                   "JOIN pg_attribute a ON a.attrelid = " + std::string(relation) + " AND a.attnum = k.attnum)";
        }

        /**
         *  `"a", "b"`: the other columns of its table the pg_attrdef row `attrdef` reads, quoted as
         *  quote_identifier quotes them. pg_depend also ties a generation expression to its own column; that one
         *  is left out.
         */
        inline std::string default_dependencies_sql(std::string_view attrdef) {
            const std::string row(attrdef);
            return attribute_list_sql("ARRAY(SELECT p.refobjsubid FROM pg_depend p WHERE p.classid = "
                                      "'pg_attrdef'::regclass AND p.objid = " + row + ".oid AND p.refclassid = "
                                      "'pg_class'::regclass AND p.refobjid = " + row + ".adrelid AND p.refobjsubid "
                                      "> 0 AND p.refobjsubid <> " + row + ".adnum ORDER BY p.refobjsubid)",
                                      row + ".adrelid");
        }

        /**
         *  Whether `quotedName` is an ordinary or a partitioned table, found by the search_path of the session.
         */
        inline bool table_exists(const executor &queries, const std::string &quotedName) {
            parameters values;
            values.add(quotedName);
            const result found = queries.execute("SELECT EXISTS (SELECT FROM pg_class WHERE oid = to_regclass($1) "
                                                 "AND relkind IN ('r', 'p'))",
                                                 values,
                                                 PGRES_TUPLES_OK);
            check_column_type<bool>(found, 0, "exists");
            return read_field<bool>(found, 0, 0, "exists");
        }

        /**
         *  Whether the database has the schema `name`.
         */
        inline bool schema_exists(const executor &queries, const std::string &name) {
            parameters values;
            values.add(name);
            const result found = queries.execute("SELECT EXISTS (SELECT FROM pg_namespace WHERE nspname = $1)",
                                                 values,
                                                 PGRES_TUPLES_OK);
            check_column_type<bool>(found, 0, "exists");
            return read_field<bool>(found, 0, 0, "exists");
        }
        
        /**
         *  The columns and constraints of the table `quotedName` (D6). Not null constraints, which PostgreSQL 18
         *  keeps in pg_constraint too, are columns' not_null.
         */
        inline table_description describe_table(const executor &queries, const std::string &quotedName) {
            parameters values;
            values.add(quotedName);
            table_description description;
            const result columns = queries.execute(
                "SELECT a.attname::text, format_type(a.atttypid, a.atttypmod), coalesce(c.collname::text, ''), "
                "a.attnotnull, a.attidentity::text, a.attgenerated::text, coalesce(pg_get_expr(d.adbin, d.adrelid), "
                "''), coalesce(" + default_dependencies_sql("d") +
                    ", '') FROM pg_attribute a LEFT JOIN pg_collation c ON c.oid = a.attcollation "
                    "LEFT JOIN pg_attrdef d ON d.adrelid = a.attrelid AND d.adnum = a.attnum "
                    "WHERE a.attrelid = to_regclass($1) AND a.attnum > 0 AND NOT a.attisdropped ORDER BY a.attnum",
                values,
                PGRES_TUPLES_OK);
            for (int row = 0; row < columns.rows_count(); ++row) {
                column_description column;
                column.name = read_field<std::string>(columns, row, 0, "attname");
                column.type = read_field<std::string>(columns, row, 1, "format_type");
                column.collation = read_field<std::string>(columns, row, 2, "collname");
                column.not_null = read_field<bool>(columns, row, 3, "attnotnull");
                column.identity = read_field<std::string>(columns, row, 4, "attidentity");
                column.generated = read_field<std::string>(columns, row, 5, "attgenerated");
                column.expression = read_field<std::string>(columns, row, 6, "pg_get_expr");
                column.dependencies = parse_identifier_list(read_field<std::string>(columns, row, 7, "pg_depend"));
                description.columns.push_back(std::move(column));
            }
            const result constraints = queries.execute(
                "SELECT c.contype::text, c.conname::text, coalesce(" + attribute_list_sql("c.conkey", "c.conrelid") +
                    ", ''), coalesce(pg_get_expr(c.conbin, c.conrelid), ''), coalesce(r.relname::text, ''), "
                    "coalesce(" + attribute_list_sql("c.confkey", "c.confrelid") +
                    ", ''), c.confupdtype::text, c.confdeltype::text FROM pg_constraint c "
                    "LEFT JOIN pg_class r ON r.oid = c.confrelid "
                    "WHERE c.conrelid = to_regclass($1) AND c.contype IN ('p', 'u', 'c', 'f') ORDER BY c.conname",
                values,
                PGRES_TUPLES_OK);
            for (int row = 0; row < constraints.rows_count(); ++row) {
                constraint_description constraint;
                constraint.type = read_field<std::string>(constraints, row, 0, "contype");
                constraint.name = read_field<std::string>(constraints, row, 1, "conname");
                constraint.columns = parse_identifier_list(read_field<std::string>(constraints, row, 2, "conkey"));
                constraint.expression = read_field<std::string>(constraints, row, 3, "pg_get_expr");
                constraint.referenced_table = read_field<std::string>(constraints, row, 4, "relname");
                constraint.referenced_columns =
                    parse_identifier_list(read_field<std::string>(constraints, row, 5, "confkey"));
                if (constraint.type == "f") {
                    constraint.update_action = read_field<std::string>(constraints, row, 6, "confupdtype");
                    constraint.delete_action = read_field<std::string>(constraints, row, 7, "confdeltype");
                }
                description.constraints.push_back(std::move(constraint));
            }
            return description;
        }
    }
}
