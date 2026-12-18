#pragma once

#include <tuple>    //  std::tuple, std::make_tuple
#include <sstream>  //  std::stringstream
#include <type_traits>  //  std::decay
#include <vector>   //  std::vector
#include <string>   //  std::string, std::to_string
#include <string_view>  //  std::string_view
#include <stdexcept>  //  std::runtime_error

#include "storage_base.hpp"
#include "table_traits.hpp"
#include "tuple_helper.hpp"
#include "statement_serializer/statement_serializer.hpp"
#include "row_extractor.hpp"

namespace psql_orm {
    namespace internal {
        
        template<class ...Ts>
        struct storage_t : storage_base {
            using tables_type = std::tuple<Ts...>;
            
            tables_type tables;
            
            storage_t(std::string_view connectionString, libpq_api libpqApi, tables_type tables) :
            storage_base(connectionString, std::move(libpqApi)), tables(std::move(tables)) {}
            
            template<class O>
            void remove_all() {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                
                std::stringstream ss;
                ss << "DELETE FROM \"" << table.name << "\"";
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_COMMAND_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                this->libpqApi.PQclear(result);
            }
            
            template<class O>
            std::vector<O> get_all() {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                
                std::stringstream ss;
                ss << "SELECT ";
                
                const int allColumnNamesCount = table.columns_count;
                int columnIndex = 0;
                table.for_each_column([&ss, &columnIndex, allColumnNamesCount] (auto &column) {
                    ss << column.name;
                    if (columnIndex < allColumnNamesCount - 1) {
                        ss << ", ";
                    }
                    ++columnIndex;
                });
                ss << " FROM \"" << table.name << "\"";
                
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_TUPLES_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                const int resultFieldsCount = this->libpqApi.PQnfields(result);
                if (resultFieldsCount != allColumnNamesCount) {
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error("incorrect number of fields (" + std::to_string(resultFieldsCount) + " received, " + std::to_string(allColumnNamesCount) + " expected");
                }
                const int resultTuplesCount = this->libpqApi.PQntuples(result);
                std::vector<O> objects;
                for (int tupleIndex = 0; tupleIndex < resultTuplesCount; ++tupleIndex) {
                    columnIndex = 0;
                    O object;
                    table.for_each_column([&columnIndex, this, result, &object, tupleIndex] (auto &column) {
                        using Column = typename std::decay<decltype(column)>::type;
                        using FieldType = typename Column::field_type;
                        
                        const char* fieldString = this->libpqApi.PQgetvalue(result, tupleIndex, columnIndex);
                        row_extractor<FieldType> extractor;
                        auto memberPointer = column.member_pointer;
                        object.*memberPointer = extractor.extract(fieldString);
                        ++columnIndex;
                    });
                    objects.push_back(std::move(object));
                }
                this->libpqApi.PQclear(result);
                return objects;
            }
            
            template<class O, class Id>
            void remove(Id id) {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                using Table = typename std::decay<decltype(table)>::type;
                static_assert(Table::primary_key_columns_count > 0, "can't DELETE object with no primary key");
                
                std::stringstream ss;
                ss << "DELETE FROM \"" << table.name << "\" WHERE ";
                table.for_each_column([&ss, &id] (auto &column) {
                    using Column = typename std::decay_t<decltype(column)>;
                    if (Column::has_primary_key) {
                        ss << column.name << " = " << serialize(id);
                    }
                });
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_COMMAND_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                this->libpqApi.PQclear(result);
            }
            
            template<class O, class Id>
            O get(Id id) {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                
                using Table = typename std::decay<decltype(table)>::type;
                static_assert(Table::primary_key_columns_count > 0, "can't get object with no primary key");
                
                std::stringstream ss;
                ss << "SELECT ";
                
                const int allColumnNamesCount = table.columns_count;
                int columnIndex = 0;
                table.for_each_column([&ss, &columnIndex, allColumnNamesCount] (auto &column) {
                    ss << column.name;
                    if (columnIndex < allColumnNamesCount - 1) {
                        ss << ", ";
                    }
                    ++columnIndex;
                });
                ss << " FROM \"" << table.name << "\"";
                ss << " WHERE ";
                table.for_each_column([&ss, &columnIndex, &id, allColumnNamesCount] (auto &column) {
                    using Column = typename std::decay_t<decltype(column)>;
                    if (Column::has_primary_key) {
                        ss << column.name << " = " << serialize(id);
                    }
                });
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_TUPLES_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                const int resultTuplesCount = this->libpqApi.PQntuples(result);
                if (0 == resultTuplesCount) {
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error("not found");
                }
                const int resultFieldsCount = this->libpqApi.PQnfields(result);
                if (resultFieldsCount != allColumnNamesCount) {
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error("incorrect number of fields (" + std::to_string(resultFieldsCount) + " received, " + std::to_string(allColumnNamesCount) + " expected");
                }
                O object;
                columnIndex = 0;
                table.for_each_column([&columnIndex, this, result, &object] (auto &column) {
                    using Column = typename std::decay<decltype(column)>::type;
                    using FieldType = typename Column::field_type;
                    
                    const char* fieldString = this->libpqApi.PQgetvalue(result, 0, columnIndex);
                    row_extractor<FieldType> extractor;
                    auto memberPointer = column.member_pointer;
                    object.*memberPointer = extractor.extract(fieldString);
                    ++columnIndex;
                });
                this->libpqApi.PQclear(result);
                return object;
            }
            
            template<class O>
            void update(const O &object) {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                
                using Table = typename std::decay<decltype(table)>::type;
                static_assert(Table::primary_key_columns_count == 1, "UPDATE works only with 1 primary key");
                static_assert(Table::columns_count > 1, "too few columns for UPDATE");
                
                auto &tableName = table.name;
                std::stringstream ss;
                ss << "UPDATE \"" << tableName << "\" SET ";
                
                std::vector<std::string> nonPrimaryKeyAssigns;
                nonPrimaryKeyAssigns.reserve(Table::columns_count - Table::primary_key_columns_count);
                
                std::vector<std::string> primaryKeyComparisons;
                primaryKeyComparisons.reserve(Table::primary_key_columns_count);
                
                table.for_each_column([&nonPrimaryKeyAssigns, &primaryKeyComparisons, &object] (auto &column) {
                    using Column = typename std::decay<decltype(column)>::type;
                    auto memberPointer = column.member_pointer;
                    auto &fieldValue = object.*memberPointer;
                    std::stringstream ss;
                    ss << column.name << " = " << serialize(fieldValue);
                    if (Column::has_primary_key) {
                        primaryKeyComparisons.push_back(ss.str());
                    } else {
                        nonPrimaryKeyAssigns.push_back(ss.str());
                    }
                });
                const int nonPrimaryKeyAssignsCount = int(nonPrimaryKeyAssigns.size());
                for (int stringIndex = 0; stringIndex < nonPrimaryKeyAssignsCount; ++stringIndex) {
                    ss << nonPrimaryKeyAssigns.at(stringIndex);
                    if (stringIndex < nonPrimaryKeyAssignsCount - 1) {
                        ss << ", ";
                    }
                }
                ss << " WHERE ";
                const int primaryKeyComparisonsCount = int(primaryKeyComparisons.size());
                for (int stringIndex = 0; stringIndex < primaryKeyComparisonsCount; ++stringIndex) {
                    ss << primaryKeyComparisons.at(stringIndex);
                    if (stringIndex < primaryKeyComparisonsCount - 1) {
                        ss << ", ";
                    }
                }
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_COMMAND_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                this->libpqApi.PQclear(result);
            }
            
            template<class O>
            void insert(const O &object) {
                this->throwIfNotConnected();
                auto &table = find_table_by_object<O>(this->tables);
                auto &tableName = table.name;
                std::stringstream ss;
                ss << "INSERT INTO \"" << tableName << "\"(";
                const int columnsCount = table.columns_count;
                {
                    int columnIndex = 0;
                    iterate_tuple(table.columns, [&ss, &columnIndex, columnsCount] (auto &column) {
                        ss << column.name;
                        if (columnIndex < columnsCount - 1) {
                            ss << ", ";
                        }
                        ++columnIndex;
                    });
                }
                ss << ") VALUES (";
                {
                    int columnIndex = 0;
                    iterate_tuple(table.columns, [&ss, &columnIndex, columnsCount, &object] (auto &column) {
                        auto memberPointer = column.member_pointer;
                        ss << serialize(object.*memberPointer);
                        if (columnIndex < columnsCount - 1) {
                            ss << ", ";
                        }
                        ++columnIndex;
                    });
                }
                ss << ")";
                const auto sql = ss.str();
                PGresult* result = this->libpqApi.PQexec(this->conn, sql.c_str());
                if (this->libpqApi.PQresultStatus(result) != PGRES_COMMAND_OK) {
                    const char *errorText = this->libpqApi.PQresultErrorMessage(result);
                    std::string errorString = errorText ? errorText : "";
                    this->libpqApi.PQclear(result);
                    throw std::runtime_error(errorString);
                }
                this->libpqApi.PQclear(result);
            }
        };
    }
    
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(std::string_view connectionString, Ts ...tables) {
        return {std::string(connectionString), libpq_api(), std::make_tuple(std::forward<Ts>(tables)...)};
    }
    template<class ...Ts>
    inline internal::storage_t<Ts...> make_storage(std::string_view connectionString, libpq_api libpqApi, Ts ...tables) {
        return {std::string(connectionString), std::move(libpqApi), std::make_tuple(std::forward<Ts>(tables)...)};
    }
}
