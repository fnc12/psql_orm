#pragma once

#include <string>
#include <string_view>
#include <cstddef>

/**
 *  Connection string of the integration test database: the value of the environment variable
 *  PSQL_ORM_TEST_CONNINFO, or an empty string, with which libpq takes everything from PGHOST, PGPORT,
 *  PGUSER, PGPASSWORD, PGDATABASE and their defaults.
 */
std::string testConnectionString();

void initTestDb(std::string_view connectionString);

/**
 *  Runs one statement on a connection of its own, for setup that psql_orm cannot do yet; returns the first value of
 *  the first row as text, or an empty string.
 */
std::string execTestSql(std::string_view connectionString, std::string_view sql);

/**
 *  The bytes of a string literal, NUL characters included: binary("\0\0\0\1") is the integer 1 in the binary
 *  format.
 */
template<std::size_t N>
std::string binary(const char (&bytes)[N]) {
    return std::string(bytes, N - 1);
}
