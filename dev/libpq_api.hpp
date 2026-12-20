#pragma once

#include <libpq-fe.h>

struct libpq_api {
    libpq_api();
    
    PGconn* (*PQconnectdb)(const char *conninfo);
    PGconn* (*PQconnectdbParams)(const char *const *keywords, const char *const *values, int expand_dbname);
    ConnStatusType (*PQstatus)(const PGconn *conn);
    char* (*PQerrorMessage)(const PGconn *conn);
    PGresult* (*PQexec)(PGconn *conn, const char *query);
    PGresult* (*PQexecParams)(PGconn *conn,
                              const char *command,
                              int nParams,
                              const Oid *paramTypes,
                              const char *const *paramValues,
                              const int *paramLengths,
                              const int *paramFormats,
                              int resultFormat);
    PGresult* (*PQprepare)(PGconn *conn,
                           const char *stmtName,
                           const char *query,
                           int nParams,
                           const Oid *paramTypes);
    PGresult* (*PQexecPrepared)(PGconn *conn,
                                const char *stmtName,
                                int nParams,
                                const char *const *paramValues,
                                const int *paramLengths,
                                const int *paramFormats,
                                int resultFormat);
    //  libpq 17 (LIBPQ_HAS_CLOSE_PREPARED, D3); nullptr with an older libpq, which closes with `DEALLOCATE`
    PGresult* (*PQclosePrepared)(PGconn *conn, const char *stmtName);
    int (*PQsendQueryParams)(PGconn *conn,
                             const char *command,
                             int nParams,
                             const Oid *paramTypes,
                             const char *const *paramValues,
                             const int *paramLengths,
                             const int *paramFormats,
                             int resultFormat);
    int (*PQsetSingleRowMode)(PGconn *conn);
    //  libpq 17 (LIBPQ_HAS_CHUNK_MODE, D3); nullptr with an older libpq, which iterates in single-row mode
    int (*PQsetChunkedRowsMode)(PGconn *conn, int chunkSize);
    PGresult* (*PQgetResult)(PGconn *conn);
    ExecStatusType (*PQresultStatus)(const PGresult *res);
    char* (*PQresultErrorField)(const PGresult *res, int fieldcode);
    void (*PQclear)(PGresult *res);
    int (*PQnfields)(const PGresult *res);
    char* (*PQfname)(const PGresult *res, int field_num);
    int (*PQntuples)(const PGresult *res);
    char* (*PQgetvalue)(const PGresult *res, int tup_num, int field_num);
    Oid (*PQftype)(const PGresult *res, int field_num);
    int (*PQgetisnull)(const PGresult *res, int tup_num, int field_num);
    int (*PQgetlength)(const PGresult *res, int tup_num, int field_num);
    void (*PQfinish)(PGconn *conn);
    char* (*PQresultErrorMessage)(const PGresult *res);
    const char* (*PQparameterStatus)(const PGconn *conn, const char *paramName);
    int (*PQserverVersion)(const PGconn *conn);
    int (*PQbackendPID)(const PGconn *conn);
    PGTransactionStatusType (*PQtransactionStatus)(const PGconn *conn);
    void (*PQreset)(PGconn *conn);
};

inline libpq_api::libpq_api():
PQconnectdb(::PQconnectdb),
PQconnectdbParams(::PQconnectdbParams),
PQstatus(::PQstatus),
PQerrorMessage(::PQerrorMessage),
PQexec(::PQexec),
PQexecParams(::PQexecParams),
PQprepare(::PQprepare),
PQexecPrepared(::PQexecPrepared),
#ifdef LIBPQ_HAS_CLOSE_PREPARED
PQclosePrepared(::PQclosePrepared),
#else
PQclosePrepared(nullptr),
#endif
PQsendQueryParams(::PQsendQueryParams),
PQsetSingleRowMode(::PQsetSingleRowMode),
#ifdef LIBPQ_HAS_CHUNK_MODE
PQsetChunkedRowsMode(::PQsetChunkedRowsMode),
#else
PQsetChunkedRowsMode(nullptr),
#endif
PQgetResult(::PQgetResult),
PQresultStatus(::PQresultStatus),
PQresultErrorField(::PQresultErrorField),
PQclear(::PQclear),
PQnfields(::PQnfields),
PQfname(::PQfname),
PQntuples(::PQntuples),
PQgetvalue(::PQgetvalue),
PQftype(::PQftype),
PQgetisnull(::PQgetisnull),
PQgetlength(::PQgetlength),
PQfinish(::PQfinish),
PQresultErrorMessage(::PQresultErrorMessage),
PQparameterStatus(::PQparameterStatus),
PQserverVersion(::PQserverVersion),
PQbackendPID(::PQbackendPID),
PQtransactionStatus(::PQtransactionStatus),
PQreset(::PQreset){}
