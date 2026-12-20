#pragma once

#include <deque>
#include <map>
#include <optional>
#include <vector>
#include <string>

#include "libpq_api.hpp"

/**
 *  libpq without a server, for the paths a real server cannot easily produce: a failed connect, a lost connection,
 *  error fields, settings. Every call is recorded into LibpqProxy::calls with the call types of LibpqProxy, so a test
 *  asserts the exact sequence the same way.
 */
struct LibpqFake {
    struct Reply {
        ExecStatusType status = PGRES_COMMAND_OK;
        std::map<int, std::string> errorFields;
        
        //  the connection is BAD after this reply
        bool losesConnection = false;
        
        //  PQexec, PQexecParams, PQprepare, PQexecPrepared, PQclosePrepared or PQgetResult returns nullptr
        bool noResult = false;
        
        //  PQtransactionStatus after this reply, as the server reports it: PQTRANS_INTRANS after BEGIN
        std::optional<PGTransactionStatusType> transactionStatus;
        
        //  a result with rows: the OID of every column and the binary values, std::nullopt for NULL
        std::vector<Oid> columnTypes;
        std::vector<std::vector<std::optional<std::string>>> rows;
    };
    
    //  libpq 17: closes prepared statements with PQclosePrepared
    static libpq_api make();
    
    //  a libpq older than 17, without PQclosePrepared: prepared statements are closed with DEALLOCATE
    static libpq_api makeWithoutClosePrepared();
    
    //  a libpq older than 17, without PQsetChunkedRowsMode: iterate reads in single-row mode
    static libpq_api makeWithoutChunkedRows();
    
    //  back to a server that accepts the connection and answers PGRES_COMMAND_OK
    static void reset();
    
    static ConnStatusType connectStatus;
    static ConnStatusType resetStatus;
    static ConnStatusType status;
    static std::string errorMessage;
    static const char *standardConformingStrings;
    static int serverVersion;
    static int backendPID;
    static PGTransactionStatusType transactionStatus;
    //  the replies of PQexec, PQexecParams, PQprepare, PQexecPrepared, PQclosePrepared and PQgetResult, in order;
    //  PQgetResult returns nullptr, the end of the results of a query, when there are none left
    static std::deque<Reply> replies;
    
    //  what PQsendQueryParams returns: 0 when libpq cannot send the query
    static int sendQueryResult;
    
    //  PGresults given out and not yet cleared
    static int liveResults;
    
    static PGconn *connection();
    
    static PGconn* PQconnectdb(const char *conninfo);
    static PGconn* PQconnectdbParams(const char *const *keywords, const char *const *values, int expand_dbname);
    static ConnStatusType PQstatus(const PGconn *conn);
    static char* PQerrorMessage(const PGconn *conn);
    static PGresult* PQexec(PGconn *conn, const char *query);
    static PGresult* PQexecParams(PGconn *conn,
                                  const char *command,
                                  int nParams,
                                  const Oid *paramTypes,
                                  const char *const *paramValues,
                                  const int *paramLengths,
                                  const int *paramFormats,
                                  int resultFormat);
    static PGresult* PQprepare(PGconn *conn,
                               const char *stmtName,
                               const char *query,
                               int nParams,
                               const Oid *paramTypes);
    static PGresult* PQexecPrepared(PGconn *conn,
                                    const char *stmtName,
                                    int nParams,
                                    const char *const *paramValues,
                                    const int *paramLengths,
                                    const int *paramFormats,
                                    int resultFormat);
    static PGresult* PQclosePrepared(PGconn *conn, const char *stmtName);
    static int PQsendQueryParams(PGconn *conn,
                                 const char *command,
                                 int nParams,
                                 const Oid *paramTypes,
                                 const char *const *paramValues,
                                 const int *paramLengths,
                                 const int *paramFormats,
                                 int resultFormat);
    static int PQsetSingleRowMode(PGconn *conn);
    static int PQsetChunkedRowsMode(PGconn *conn, int chunkSize);
    static PGresult* PQgetResult(PGconn *conn);
    static ExecStatusType PQresultStatus(const PGresult *res);
    static char* PQresultErrorField(const PGresult *res, int fieldcode);
    static void PQclear(PGresult *res);
    static int PQnfields(const PGresult *res);
    static int PQntuples(const PGresult *res);
    static Oid PQftype(const PGresult *res, int field_num);
    static int PQgetisnull(const PGresult *res, int tup_num, int field_num);
    static char* PQgetvalue(const PGresult *res, int tup_num, int field_num);
    static int PQgetlength(const PGresult *res, int tup_num, int field_num);
    static void PQfinish(PGconn *conn);
    static const char* PQparameterStatus(const PGconn *conn, const char *paramName);
    static int PQserverVersion(const PGconn *conn);
    static int PQbackendPID(const PGconn *conn);
    static PGTransactionStatusType PQtransactionStatus(const PGconn *conn);
    static void PQreset(PGconn *conn);
    
private:
    static PGresult *takeReply();
    
    static Reply currentReply;
};
