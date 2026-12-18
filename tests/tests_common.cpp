#include "tests_common.hpp"

#include <catch2/catch_all.hpp>
#include <libpq-fe.h>
#include <iostream>
#include <cstdlib>  //  std::getenv

using std::cout;
using std::endl;

std::string testConnectionString() {
    const char *conninfo = std::getenv("PSQL_ORM_TEST_CONNINFO");
    return conninfo ? conninfo : "";
}

void initTestDb(std::string_view connectionString) {   //  drop and create table for test
    PGconn *conn = PQconnectdb(std::string(connectionString).c_str());
    if (PQstatus(conn) != CONNECTION_OK) {
        cout << "Connection to database failed: " << PQerrorMessage(conn) << endl;
        PQfinish(conn);
        REQUIRE(false);
    }
    
    PGresult *res = PQexec(conn, "DROP TABLE IF EXISTS t");
    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        cout << "Drop table failed: " << PQresultErrorMessage(res) << endl;
        PQclear(res);
        REQUIRE(false);
    }
    PQclear(res);
    
    res = PQexec(conn, "create table if not exists t(id int primary key, name text);");
    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        cout << "Create table failed: " << PQresultErrorMessage(res) << endl;
        PQclear(res);
        REQUIRE(false);
    }
    PQclear(res);
    
    PQfinish(conn);
}

std::string execTestSql(std::string_view connectionString, std::string_view sql) {
    PGconn *conn = PQconnectdb(std::string(connectionString).c_str());
    if (PQstatus(conn) != CONNECTION_OK) {
        cout << "Connection to database failed: " << PQerrorMessage(conn) << endl;
        PQfinish(conn);
        REQUIRE(false);
    }
    PGresult *res = PQexec(conn, std::string(sql).c_str());
    const ExecStatusType status = PQresultStatus(res);
    if (status != PGRES_COMMAND_OK && status != PGRES_TUPLES_OK) {
        cout << "'" << sql << "' failed: " << PQresultErrorMessage(res) << endl;
    }
    std::string value = status == PGRES_TUPLES_OK && PQntuples(res) > 0 ? PQgetvalue(res, 0, 0) : "";
    PQclear(res);
    PQfinish(conn);
    REQUIRE((status == PGRES_COMMAND_OK || status == PGRES_TUPLES_OK));
    return value;
}
