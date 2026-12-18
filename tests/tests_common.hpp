#pragma once

#include <string>
#include <string_view>

/**
 *  Connection string of the integration test database: the value of the environment variable
 *  PSQL_ORM_TEST_CONNINFO, or an empty string, with which libpq takes everything from PGHOST, PGPORT,
 *  PGUSER, PGPASSWORD, PGDATABASE and their defaults.
 */
std::string testConnectionString();

void initTestDb(std::string_view connectionString);
