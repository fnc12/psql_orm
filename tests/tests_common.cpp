#include "tests_common.hpp"

#include <catch2/catch_all.hpp>
#include <libpq-fe.h>
#include <iostream>

using std::cout;
using std::endl;

void initTestDb(std::string_view connectionString) {   //  drop and create table for test
    PGconn *conn = PQconnectdb(connectionString.data());
    if (PQstatus(conn) != CONNECTION_OK) {
        cout << "Connection to database failed: " << PQerrorMessage(conn) << endl;
        PQfinish(conn);
        REQUIRE(false);
    }
    
    PGresult *res = PQexec(conn, "DROP TABLE IF EXISTS t");
    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        cout << "Create table failed: " << PQresultErrorMessage(res) << endl;
        PQclear(res);
        REQUIRE(false);
    }
    
    res = PQexec(conn, "create table if not exists t(id int primary key, name text);");
    if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        cout << "Create table failed: " << PQresultErrorMessage(res) << endl;
        PQclear(res);
        REQUIRE(false);
    }
    
    PQfinish(conn);
}
