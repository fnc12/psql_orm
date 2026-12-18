#pragma once

#include <libpq-fe.h>

struct libpq_api {
    libpq_api();
    
    PGconn* (*PQconnectdb)(const char *conninfo);
    ConnStatusType (*PQstatus)(const PGconn *conn);
    char* (*PQerrorMessage)(const PGconn *conn);
    PGresult* (*PQexec)(PGconn *conn, const char *query);
    ExecStatusType (*PQresultStatus)(const PGresult *res);
    void (*PQclear)(PGresult *res);
    int (*PQnfields)(const PGresult *res);
    char* (*PQfname)(const PGresult *res, int field_num);
    int (*PQntuples)(const PGresult *res);
    char* (*PQgetvalue)(const PGresult *res, int tup_num, int field_num);
    void (*PQfinish)(PGconn *conn);
    char* (*PQresultErrorMessage)(const PGresult *res);
};

inline libpq_api::libpq_api():
PQconnectdb(::PQconnectdb),
PQstatus(::PQstatus),
PQerrorMessage(::PQerrorMessage),
PQexec(::PQexec),
PQresultStatus(::PQresultStatus),
PQclear(::PQclear),
PQnfields(::PQnfields),
PQfname(::PQfname),
PQntuples(::PQntuples),
PQgetvalue(::PQgetvalue),
PQfinish(::PQfinish),
PQresultErrorMessage(::PQresultErrorMessage){}
