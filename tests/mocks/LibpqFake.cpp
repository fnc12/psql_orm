#include "LibpqFake.hpp"

#include "LibpqProxy.hpp"

namespace {
    char connectionTag;
    char resultTag;
    
    PGresult *fakeResult() {
        return reinterpret_cast<PGresult *>(&resultTag);
    }
}

ConnStatusType LibpqFake::connectStatus = CONNECTION_OK;
ConnStatusType LibpqFake::resetStatus = CONNECTION_OK;
ConnStatusType LibpqFake::status = CONNECTION_OK;
std::string LibpqFake::errorMessage;
const char *LibpqFake::standardConformingStrings = "on";
int LibpqFake::serverVersion = 190001;
int LibpqFake::backendPID = 4242;
PGTransactionStatusType LibpqFake::transactionStatus = PQTRANS_IDLE;
std::deque<LibpqFake::Reply> LibpqFake::replies;
int LibpqFake::sendQueryResult = 1;
int LibpqFake::liveResults = 0;
LibpqFake::Reply LibpqFake::currentReply;

libpq_api LibpqFake::make() {
    libpq_api result;
    result.PQconnectdb = LibpqFake::PQconnectdb;
    result.PQconnectdbParams = LibpqFake::PQconnectdbParams;
    result.PQstatus = LibpqFake::PQstatus;
    result.PQerrorMessage = LibpqFake::PQerrorMessage;
    result.PQexec = LibpqFake::PQexec;
    result.PQexecParams = LibpqFake::PQexecParams;
    result.PQprepare = LibpqFake::PQprepare;
    result.PQexecPrepared = LibpqFake::PQexecPrepared;
    result.PQclosePrepared = LibpqFake::PQclosePrepared;
    result.PQsendQueryParams = LibpqFake::PQsendQueryParams;
    result.PQsetSingleRowMode = LibpqFake::PQsetSingleRowMode;
    result.PQsetChunkedRowsMode = LibpqFake::PQsetChunkedRowsMode;
    result.PQgetResult = LibpqFake::PQgetResult;
    result.PQresultStatus = LibpqFake::PQresultStatus;
    result.PQresultErrorField = LibpqFake::PQresultErrorField;
    result.PQclear = LibpqFake::PQclear;
    result.PQnfields = LibpqFake::PQnfields;
    result.PQntuples = LibpqFake::PQntuples;
    result.PQftype = LibpqFake::PQftype;
    result.PQgetisnull = LibpqFake::PQgetisnull;
    result.PQgetvalue = LibpqFake::PQgetvalue;
    result.PQgetlength = LibpqFake::PQgetlength;
    result.PQfinish = LibpqFake::PQfinish;
    result.PQparameterStatus = LibpqFake::PQparameterStatus;
    result.PQserverVersion = LibpqFake::PQserverVersion;
    result.PQbackendPID = LibpqFake::PQbackendPID;
    result.PQtransactionStatus = LibpqFake::PQtransactionStatus;
    result.PQreset = LibpqFake::PQreset;
    return result;
}

libpq_api LibpqFake::makeWithoutClosePrepared() {
    libpq_api result = make();
    result.PQclosePrepared = nullptr;
    return result;
}

libpq_api LibpqFake::makeWithoutChunkedRows() {
    libpq_api result = make();
    result.PQsetChunkedRowsMode = nullptr;
    return result;
}

void LibpqFake::reset() {
    connectStatus = CONNECTION_OK;
    resetStatus = CONNECTION_OK;
    status = CONNECTION_OK;
    errorMessage.clear();
    standardConformingStrings = "on";
    serverVersion = 190001;
    backendPID = 4242;
    transactionStatus = PQTRANS_IDLE;
    replies.clear();
    sendQueryResult = 1;
    liveResults = 0;
    currentReply = Reply{};
    LibpqProxy::calls.clear();
}

PGconn *LibpqFake::connection() {
    return reinterpret_cast<PGconn *>(&connectionTag);
}

PGconn* LibpqFake::PQconnectdb(const char *conninfo) {
    LibpqProxy::calls.push_back(LibpqProxy::PQconnectdbCall{conninfo});
    status = connectStatus;
    return connection();
}

PGconn* LibpqFake::PQconnectdbParams(const char *const *keywords, const char *const *values, int expand_dbname) {
    LibpqProxy::PQconnectdbParamsCall call;
    for (int index = 0; keywords[index]; ++index) {
        call.params.emplace_back(keywords[index], values[index]);
    }
    call.expand_dbname = expand_dbname;
    LibpqProxy::calls.push_back(std::move(call));
    status = connectStatus;
    return connection();
}

ConnStatusType LibpqFake::PQstatus(const PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQstatusCall{conn});
    return status;
}

char* LibpqFake::PQerrorMessage(const PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQerrorMessageCall{conn});
    return const_cast<char *>(errorMessage.c_str());
}

PGresult *LibpqFake::takeReply() {
    currentReply = replies.empty() ? Reply{} : replies.front();
    if (!replies.empty()) {
        replies.pop_front();
    }
    if (currentReply.losesConnection) {
        status = CONNECTION_BAD;
    }
    if (currentReply.transactionStatus) {
        transactionStatus = *currentReply.transactionStatus;
    }
    if (currentReply.noResult) {
        return nullptr;
    }
    ++liveResults;
    return fakeResult();
}

PGresult* LibpqFake::PQexec(PGconn *conn, const char *query) {
    LibpqProxy::calls.push_back(LibpqProxy::PQexecCall{conn, query});
    return takeReply();
}

PGresult* LibpqFake::PQexecParams(PGconn *conn,
                                  const char *command,
                                  int nParams,
                                  const Oid *paramTypes,
                                  const char *const *paramValues,
                                  const int *paramLengths,
                                  const int *paramFormats,
                                  int resultFormat) {
    LibpqProxy::PQexecParamsCall call;
    call.conn = conn;
    call.command = command;
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes[index]);
        call.paramFormats.push_back(paramFormats[index]);
        if (paramValues[index]) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::nullopt);
        }
    }
    call.resultFormat = resultFormat;
    LibpqProxy::calls.push_back(std::move(call));
    return takeReply();
}

PGresult* LibpqFake::PQprepare(PGconn *conn,
                               const char *stmtName,
                               const char *query,
                               int nParams,
                               const Oid *paramTypes) {
    LibpqProxy::PQprepareCall call;
    call.conn = conn;
    call.stmtName = stmtName;
    call.query = query;
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes[index]);
    }
    LibpqProxy::calls.push_back(std::move(call));
    return takeReply();
}

PGresult* LibpqFake::PQexecPrepared(PGconn *conn,
                                    const char *stmtName,
                                    int nParams,
                                    const char *const *paramValues,
                                    const int *paramLengths,
                                    const int *paramFormats,
                                    int resultFormat) {
    LibpqProxy::PQexecPreparedCall call;
    call.conn = conn;
    call.stmtName = stmtName;
    for (int index = 0; index < nParams; ++index) {
        call.paramFormats.push_back(paramFormats[index]);
        if (paramValues[index]) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::nullopt);
        }
    }
    call.resultFormat = resultFormat;
    LibpqProxy::calls.push_back(std::move(call));
    return takeReply();
}

PGresult* LibpqFake::PQclosePrepared(PGconn *conn, const char *stmtName) {
    LibpqProxy::calls.push_back(LibpqProxy::PQclosePreparedCall{conn, stmtName});
    return takeReply();
}

int LibpqFake::PQsendQueryParams(PGconn *conn,
                                 const char *command,
                                 int nParams,
                                 const Oid *paramTypes,
                                 const char *const *paramValues,
                                 const int *paramLengths,
                                 const int *paramFormats,
                                 int resultFormat) {
    LibpqProxy::PQsendQueryParamsCall call;
    call.conn = conn;
    call.command = command;
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes[index]);
        call.paramFormats.push_back(paramFormats[index]);
        if (paramValues[index]) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::nullopt);
        }
    }
    call.resultFormat = resultFormat;
    LibpqProxy::calls.push_back(std::move(call));
    return sendQueryResult;
}

int LibpqFake::PQsetSingleRowMode(PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQsetSingleRowModeCall{conn});
    return 1;
}

int LibpqFake::PQsetChunkedRowsMode(PGconn *conn, int chunkSize) {
    LibpqProxy::calls.push_back(LibpqProxy::PQsetChunkedRowsModeCall{conn, chunkSize});
    return 1;
}

PGresult* LibpqFake::PQgetResult(PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQgetResultCall{conn});
    if (replies.empty()) {
        return nullptr;
    }
    return takeReply();
}

ExecStatusType LibpqFake::PQresultStatus(const PGresult *res) {
    LibpqProxy::calls.push_back(LibpqProxy::PQresultStatusCall{res});
    return currentReply.status;
}

char* LibpqFake::PQresultErrorField(const PGresult *res, int fieldcode) {
    LibpqProxy::calls.push_back(LibpqProxy::PQresultErrorFieldCall{res, fieldcode});
    auto it = currentReply.errorFields.find(fieldcode);
    return it != currentReply.errorFields.end() ? const_cast<char *>(it->second.c_str()) : nullptr;
}

void LibpqFake::PQclear(PGresult *res) {
    LibpqProxy::calls.push_back(LibpqProxy::PQclearCall{res});
    --liveResults;
}

int LibpqFake::PQnfields(const PGresult *res) {
    LibpqProxy::calls.push_back(LibpqProxy::PQnfieldsCall{res});
    return int(currentReply.columnTypes.size());
}

int LibpqFake::PQntuples(const PGresult *res) {
    LibpqProxy::calls.push_back(LibpqProxy::PQntuplesCall{res});
    return int(currentReply.rows.size());
}

Oid LibpqFake::PQftype(const PGresult *res, int field_num) {
    LibpqProxy::calls.push_back(LibpqProxy::PQftypeCall{res, field_num});
    return currentReply.columnTypes.at(std::size_t(field_num));
}

int LibpqFake::PQgetisnull(const PGresult *res, int tup_num, int field_num) {
    LibpqProxy::calls.push_back(LibpqProxy::PQgetisnullCall{res, tup_num, field_num});
    return currentReply.rows.at(std::size_t(tup_num)).at(std::size_t(field_num)) ? 0 : 1;
}

char* LibpqFake::PQgetvalue(const PGresult *res, int tup_num, int field_num) {
    LibpqProxy::calls.push_back(LibpqProxy::PQgetvalueCall{res, tup_num, field_num});
    auto &value = currentReply.rows.at(std::size_t(tup_num)).at(std::size_t(field_num));
    return value ? const_cast<char *>(value->data()) : const_cast<char *>("");
}

int LibpqFake::PQgetlength(const PGresult *res, int tup_num, int field_num) {
    LibpqProxy::calls.push_back(LibpqProxy::PQgetlengthCall{res, tup_num, field_num});
    auto &value = currentReply.rows.at(std::size_t(tup_num)).at(std::size_t(field_num));
    return value ? int(value->size()) : 0;
}

void LibpqFake::PQfinish(PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQfinishCall{conn});
}

const char* LibpqFake::PQparameterStatus(const PGconn *conn, const char *paramName) {
    LibpqProxy::calls.push_back(LibpqProxy::PQparameterStatusCall{conn, paramName});
    return std::string(paramName) == "standard_conforming_strings" ? standardConformingStrings : nullptr;
}

int LibpqFake::PQserverVersion(const PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQserverVersionCall{conn});
    return serverVersion;
}

int LibpqFake::PQbackendPID(const PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQbackendPIDCall{conn});
    return backendPID;
}

PGTransactionStatusType LibpqFake::PQtransactionStatus(const PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQtransactionStatusCall{conn});
    return transactionStatus;
}

void LibpqFake::PQreset(PGconn *conn) {
    LibpqProxy::calls.push_back(LibpqProxy::PQresetCall{conn});
    status = resetStatus;
}
