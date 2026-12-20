#pragma once

#include <algorithm>  //  std::find, std::find_if, std::any_of, std::stable_partition
#include <string>  //  std::string
#include <vector>  //  std::vector

#include "../statement_serializer/quote_identifier.hpp"
#include "../statement_serializer/table_name.hpp"
#include "sync_schema_result.hpp"
#include "table_description.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  A foreign key of the code: what pg_constraint would say of it (type "f", no name, no expression) and
         *  `FOREIGN KEY (...) REFERENCES ...` to add it.
         */
        struct declared_foreign_key {
            constraint_description description;
            std::string sql;
        };

        /**
         *  What sync_schema needs of a declared table, without its C++ types.
         */
        struct declared_table {
            std::string name;
            
            //  empty for a table without .schema(...)
            std::string schema_name;

            //  every column, in the order of declaration, and its definition for ADD COLUMN: type, collation,
            //  NOT NULL, identity, default and generation, without constraints
            std::vector<std::string> columns;
            std::vector<std::string> column_definitions;

            //  the references of the columns and the foreign keys of the table
            std::vector<declared_foreign_key> foreign_keys;

            //  CREATE TABLE without the foreign keys
            std::string create_sql;
        };

        /**
         *  The statements that bring one table to its declaration, in three steps run for all the tables in turn:
         *  foreign keys are dropped first and added last, so that a table may reference any other table of the
         *  storage, declared before or after it.
         */
        struct table_plan {
            sync_schema_result result = sync_schema_result::already_in_sync;
            std::vector<std::string> drop_foreign_keys;
            std::vector<std::string> statements;
            std::vector<std::string> add_foreign_keys;

            //  the columns dropped and added again: the server drops the indexes on them with them
            std::vector<std::string> recreated_columns;
        };

        inline bool contains(const std::vector<std::string> &names, const std::string &name) {
            return std::find(names.begin(), names.end(), name) != names.end();
        }

        inline bool mentions_any(const constraint_description &constraint, const std::vector<std::string> &names) {
            return std::any_of(constraint.columns.begin(), constraint.columns.end(), [&names](const std::string &name) {
                return contains(names, name);
            });
        }

        inline std::string quoted_list(const std::vector<std::string> &names) {
            std::string result;
            for (const std::string &name : names) {
                if (!result.empty()) {
                    result += ", ";
                }
                result += quote_identifier(name);
            }
            return result;
        }

        /**
         *  Two constraints are the same if they constrain the same: names do not matter, checks are compared by
         *  the server's text of their expressions (D6).
         */
        inline bool same_constraint(const constraint_description &lhs, const constraint_description &rhs) {
            if (lhs.type != rhs.type) {
                return false;
            }
            if (lhs.type == "c") {
                return lhs.expression == rhs.expression;
            }
            return lhs.columns == rhs.columns && lhs.referenced_table == rhs.referenced_table &&
                   lhs.referenced_columns == rhs.referenced_columns && lhs.update_action == rhs.update_action &&
                   lhs.delete_action == rhs.delete_action;
        }

        /**
         *  A table that does not exist yet: CREATE TABLE, then its foreign keys.
         */
        inline table_plan plan_new_table(const declared_table &table) {
            table_plan plan;
            plan.result = sync_schema_result::new_table_created;
            plan.statements.push_back(table.create_sql);
            for (const declared_foreign_key &key : table.foreign_keys) {
                plan.add_foreign_keys.push_back("ALTER TABLE " + quote_table_name(table.schema_name, table.name) + " ADD " + key.sql);
            }
            return plan;
        }

        /**
         *  The changes that turn `existing`, the table in the database, into `declared`, the same table as the
         *  server describes its declaration (the temporary table of D6). Nothing is guessed: a column of another
         *  name is another column, a generated column whose definition changed is dropped and added again, a
         *  constraint that differs is dropped and the declared one is added.
         */
        inline table_plan plan_table_changes(const declared_table &table,
                                             const table_description &existing,
                                             const table_description &declared) {
            const std::string alterTable = "ALTER TABLE " + quote_table_name(table.schema_name, table.name) + " ";
            table_plan plan;
            std::vector<std::string> dropped;
            std::vector<std::string> added;
            std::vector<std::string> recreated;
            std::vector<const column_description *> changed;
            for (const column_description &column : existing.columns) {
                if (!contains(table.columns, column.name)) {
                    dropped.push_back(column.name);
                }
            }
            auto findExisting = [&existing](const column_description &column) {
                return std::find_if(existing.columns.begin(),
                                    existing.columns.end(),
                                    [&column](const column_description &existingColumn) {
                                        return existingColumn.name == column.name;
                                    });
            };
            
            //  ordinary columns whose type or collation changes: the server refuses ALTER COLUMN TYPE while a
            //  generated column reads them, so the generated columns that read them are dropped and added again
            std::vector<std::string> retyped;
            for (const column_description &column : declared.columns) {
                const auto found = findExisting(column);
                if (found != existing.columns.end() && found->generated.empty() && column.generated.empty() &&
                    (found->type != column.type || found->collation != column.collation)) {
                    retyped.push_back(column.name);
                }
            }
            for (const column_description &column : declared.columns) {
                const auto found = findExisting(column);
                if (found == existing.columns.end()) {
                    added.push_back(column.name);
                    continue;
                }
                const bool readsRetyped =
                    std::any_of(found->dependencies.begin(),
                                found->dependencies.end(),
                                [&retyped](const std::string &name) {
                                    return contains(retyped, name);
                                });
                const bool same = found->type == column.type && found->collation == column.collation &&
                                  found->not_null == column.not_null && found->identity == column.identity &&
                                  found->generated == column.generated && found->expression == column.expression &&
                                  !readsRetyped;
                if (same) {
                    continue;
                }
                if (!found->generated.empty() || !column.generated.empty()) {
                    recreated.push_back(column.name);
                } else {
                    changed.push_back(&*found);
                }
            }
            bool altered = !recreated.empty() || !changed.empty();
            
            //  constraints on dropped or recreated columns go with them; dropped first, and added again if declared.
            //  Generated columns of the database go before the others: one may read a column that goes too
            std::vector<std::string> gone = recreated;
            gone.insert(gone.end(), dropped.begin(), dropped.end());
            std::stable_partition(gone.begin(), gone.end(), [&existing](const std::string &name) {
                return std::any_of(existing.columns.begin(),
                                   existing.columns.end(),
                                   [&name](const column_description &column) {
                                       return column.name == name && !column.generated.empty();
                                   });
            });
            std::vector<const constraint_description *> kept;
            std::vector<std::string> dropConstraints;
            for (const constraint_description &constraint : existing.constraints) {
                if (!mentions_any(constraint, gone)) {
                    kept.push_back(&constraint);
                    continue;
                }
                altered = altered || !mentions_any(constraint, dropped);
                const std::string statement = alterTable + "DROP CONSTRAINT " + quote_identifier(constraint.name);
                (constraint.type == "f" ? plan.drop_foreign_keys : dropConstraints).push_back(statement);
            }
            auto takeKept = [&kept](const constraint_description &constraint) {
                const auto found = std::find_if(kept.begin(),
                                                kept.end(),
                                                [&constraint](const constraint_description *existingConstraint) {
                                                    return same_constraint(*existingConstraint, constraint);
                                                });
                if (found == kept.end()) {
                    return false;
                }
                kept.erase(found);
                return true;
            };
            std::vector<std::string> addConstraints;
            for (const constraint_description &constraint : declared.constraints) {
                if (takeKept(constraint)) {
                    continue;
                }
                altered = altered || !mentions_any(constraint, added);
                if (constraint.type == "p") {
                    addConstraints.push_back(alterTable + "ADD PRIMARY KEY (" + quoted_list(constraint.columns) + ")");
                } else if (constraint.type == "u") {
                    addConstraints.push_back(alterTable + "ADD UNIQUE (" + quoted_list(constraint.columns) + ")");
                } else {
                    //  the server's text of the declared expression, as pg_dump writes a check back
                    addConstraints.push_back(alterTable + "ADD CHECK (" + constraint.expression + ")");
                }
            }
            for (const declared_foreign_key &key : table.foreign_keys) {
                if (takeKept(key.description)) {
                    continue;
                }
                altered = altered || !mentions_any(key.description, added);
                plan.add_foreign_keys.push_back(alterTable + "ADD " + key.sql);
            }
            for (const constraint_description *constraint : kept) {
                altered = true;
                const std::string statement = alterTable + "DROP CONSTRAINT " + quote_identifier(constraint->name);
                (constraint->type == "f" ? plan.drop_foreign_keys : dropConstraints).push_back(statement);
            }
            
            plan.statements = dropConstraints;
            for (const std::string &name : gone) {
                plan.statements.push_back(alterTable + "DROP COLUMN " + quote_identifier(name));
            }
            for (const column_description *column : changed) {
                const column_description &target = *std::find_if(declared.columns.begin(),
                                                                  declared.columns.end(),
                                                                  [column](const column_description &declaredColumn) {
                                                                      return declaredColumn.name == column->name;
                                                                  });
                const std::string alterColumn = alterTable + "ALTER COLUMN " + quote_identifier(column->name) + " ";
                const bool defaultChanged = column->expression != target.expression;
                if (defaultChanged && !column->expression.empty()) {
                    plan.statements.push_back(alterColumn + "DROP DEFAULT");
                }
                if (!column->identity.empty() && target.identity.empty()) {
                    plan.statements.push_back(alterColumn + "DROP IDENTITY");
                }
                if (column->type != target.type || column->collation != target.collation) {
                    const std::string collate =
                        target.collation.empty() ? std::string() : " COLLATE " + quote_identifier(target.collation);
                    plan.statements.push_back(alterColumn + "TYPE " + target.type + collate + " USING " +
                                              quote_identifier(column->name) + "::" + target.type);
                }
                if (column->not_null != target.not_null) {
                    plan.statements.push_back(alterColumn + (target.not_null ? "SET NOT NULL" : "DROP NOT NULL"));
                }
                if (defaultChanged && !target.expression.empty()) {
                    plan.statements.push_back(alterColumn + "SET DEFAULT " + target.expression);
                }
                if (column->identity != target.identity && !target.identity.empty()) {
                    const std::string kind = target.identity == "a" ? "ALWAYS" : "BY DEFAULT";
                    plan.statements.push_back(alterColumn + (column->identity.empty()
                                                                 ? "ADD GENERATED " + kind + " AS IDENTITY"
                                                                 : "SET GENERATED " + kind));
                }
            }
            //  after the changes: a generated column added again may depend on a column whose type changed
            for (std::size_t index = 0; index < table.columns.size(); ++index) {
                if (contains(added, table.columns[index]) || contains(recreated, table.columns[index])) {
                    plan.statements.push_back(alterTable + "ADD COLUMN " + table.column_definitions[index]);
                }
            }
            plan.statements.insert(plan.statements.end(), addConstraints.begin(), addConstraints.end());
            plan.recreated_columns = recreated;
            
            if (altered) {
                plan.result = sync_schema_result::altered;
            } else if (!added.empty() && !dropped.empty()) {
                plan.result = sync_schema_result::new_columns_added_and_old_columns_removed;
            } else if (!added.empty()) {
                plan.result = sync_schema_result::new_columns_added;
            } else if (!dropped.empty()) {
                plan.result = sync_schema_result::old_columns_removed;
            }
            return plan;
        }
    }
}
