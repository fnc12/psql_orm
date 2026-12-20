#pragma once

#include <algorithm>  //  std::find
#include <string>  //  std::string
#include <system_error>  //  std::system_error
#include <vector>  //  std::vector

#include "../errors/orm_error_code.hpp"
#include "../executor/executor.hpp"
#include "../executor/parameters.hpp"
#include "../executor/result.hpp"
#include "../statement_serializer/sql_literal.hpp"
#include "../types/field_reader.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  A type of the database by the name of an enum of the storage: whether it exists, whether it is an enum,
         *  and its labels in their order.
         */
        struct enum_description {
            bool exists = false;
            bool is_enum = false;
            std::vector<std::string> labels;
        };

        /**
         *  The type `quotedName`, found by the search_path of the session as a cast would find it.
         */
        inline enum_description describe_enum(const executor &queries, const std::string &quotedName) {
            parameters values;
            values.add(quotedName);
            enum_description description;
            const result type =
                queries.execute("SELECT typtype::text FROM pg_type WHERE oid = to_regtype($1)", values, PGRES_TUPLES_OK);
            if (type.rows_count() == 0) {
                return description;
            }
            description.exists = true;
            description.is_enum = read_field<std::string>(type, 0, 0, "typtype") == "e";
            const result labels = queries.execute(
                "SELECT enumlabel::text FROM pg_enum WHERE enumtypid = to_regtype($1) ORDER BY enumsortorder",
                values,
                PGRES_TUPLES_OK);
            for (int row = 0; row < labels.rows_count(); ++row) {
                description.labels.push_back(read_field<std::string>(labels, row, 0, "enumlabel"));
            }
            return description;
        }

        /**
         *  What turns `existing` into the enum `quotedName` with the labels `declared`: CREATE TYPE if there is no
         *  such type, otherwise ALTER TYPE ... ADD VALUE for each missing label, placed after the label declared
         *  before it (before the first label of the type for the first one), so the order of the type follows the
         *  declaration. Labels only in the database stay, PostgreSQL cannot drop one. A type of that name that is not
         *  an enum throws type_mismatch.
         */
        inline std::vector<std::string> plan_enum(const std::string &quotedName,
                                                  const std::vector<std::string> &declared,
                                                  const enum_description &existing) {
            if (!existing.exists) {
                std::string labels;
                for (const std::string &label: declared) {
                    if (!labels.empty()) {
                        labels += ", ";
                    }
                    labels += string_literal(label);
                }
                return {"CREATE TYPE " + quotedName + " AS ENUM (" + labels + ")"};
            }
            if (!existing.is_enum) {
                throw std::system_error(make_error_code(orm_error_code::type_mismatch),
                                        "type " + quotedName + " exists and is not an enum");
            }
            const std::string addValue = "ALTER TYPE " + quotedName + " ADD VALUE ";
            std::vector<std::string> labels = existing.labels;
            std::vector<std::string> statements;
            for (std::size_t index = 0; index < declared.size(); ++index) {
                const std::string &label = declared[index];
                if (std::find(labels.begin(), labels.end(), label) != labels.end()) {
                    continue;
                }
                if (index > 0) {
                    const std::string &previous = declared[index - 1];
                    statements.push_back(addValue + string_literal(label) + " AFTER " + string_literal(previous));
                    labels.insert(std::find(labels.begin(), labels.end(), previous) + 1, label);
                } else if (!labels.empty()) {
                    statements.push_back(addValue + string_literal(label) + " BEFORE " + string_literal(labels.front()));
                    labels.insert(labels.begin(), label);
                } else {
                    statements.push_back(addValue + string_literal(label));
                    labels.push_back(label);
                }
            }
            return statements;
        }
    }
}
