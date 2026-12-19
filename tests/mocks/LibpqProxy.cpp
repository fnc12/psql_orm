#include "LibpqProxy.hpp"

static std::string StirngFromCString(const char *cString) {
    return cString ? std::string(cString) : std::string();
}

//  binary values of parameters with their non-printable bytes as \xNN, NULL as NULL
static std::string PrintableValue(const std::optional<std::string> &value) {
    if (!value) {
        return "NULL";
    }
    static const char digits[] = "0123456789abcdef";
    std::string result = "'";
    for (const char character : *value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte >= 0x7f || character == '\\') {
            result += "\\x";
            result.push_back(digits[byte >> 4]);
            result.push_back(digits[byte & 0xf]);
        } else {
            result.push_back(character);
        }
    }
    return result + "'";
}

libpq_api LibpqProxy::make() {
    libpq_api result;
    result.PQconnectdb = LibpqProxy::PQconnectdb;
    result.PQconnectdbParams = LibpqProxy::PQconnectdbParams;
    result.PQstatus = LibpqProxy::PQstatus;
    result.PQerrorMessage = LibpqProxy::PQerrorMessage;
    result.PQexec = LibpqProxy::PQexec;
    result.PQexecParams = LibpqProxy::PQexecParams;
    result.PQprepare = LibpqProxy::PQprepare;
    result.PQexecPrepared = LibpqProxy::PQexecPrepared;
#ifdef LIBPQ_HAS_CLOSE_PREPARED
    result.PQclosePrepared = LibpqProxy::PQclosePrepared;
#endif
    result.PQsendQueryParams = LibpqProxy::PQsendQueryParams;
    result.PQsetSingleRowMode = LibpqProxy::PQsetSingleRowMode;
#ifdef LIBPQ_HAS_CHUNK_MODE
    result.PQsetChunkedRowsMode = LibpqProxy::PQsetChunkedRowsMode;
#endif
    result.PQgetResult = LibpqProxy::PQgetResult;
    result.PQresultStatus = LibpqProxy::PQresultStatus;
    result.PQresultErrorField = LibpqProxy::PQresultErrorField;
    result.PQclear = LibpqProxy::PQclear;
    result.PQnfields = LibpqProxy::PQnfields;
    result.PQfname = LibpqProxy::PQfname;
    result.PQntuples = LibpqProxy::PQntuples;
    result.PQgetvalue = LibpqProxy::PQgetvalue;
    result.PQftype = LibpqProxy::PQftype;
    result.PQgetisnull = LibpqProxy::PQgetisnull;
    result.PQgetlength = LibpqProxy::PQgetlength;
    result.PQfinish = LibpqProxy::PQfinish;
    result.PQresultErrorMessage = LibpqProxy::PQresultErrorMessage;
    result.PQparameterStatus = LibpqProxy::PQparameterStatus;
    result.PQserverVersion = LibpqProxy::PQserverVersion;
    result.PQbackendPID = LibpqProxy::PQbackendPID;
    result.PQtransactionStatus = LibpqProxy::PQtransactionStatus;
    result.PQreset = LibpqProxy::PQreset;
    return result;
}

PGconn* LibpqProxy::PQconnectdb(const char *conninfo) {
    calls.push_back(PQconnectdbCall{StirngFromCString(conninfo)});
    return ::PQconnectdb(conninfo);
}

PGconn* LibpqProxy::PQconnectdbParams(const char *const *keywords, const char *const *values, int expand_dbname) {
    PQconnectdbParamsCall call;
    for (int index = 0; keywords[index]; ++index) {
        call.params.emplace_back(keywords[index], StirngFromCString(values[index]));
    }
    call.expand_dbname = expand_dbname;
    calls.push_back(std::move(call));
    return ::PQconnectdbParams(keywords, values, expand_dbname);
}

ConnStatusType LibpqProxy::PQstatus(const PGconn *conn) {
    calls.push_back(PQstatusCall{conn});
    return ::PQstatus(conn);
}

char* LibpqProxy::PQerrorMessage(const PGconn *conn) {
    calls.push_back(PQerrorMessageCall{conn});
    return ::PQerrorMessage(conn);
}

PGresult* LibpqProxy::PQexec(PGconn *conn, const char *query) {
    calls.push_back(PQexecCall{conn, StirngFromCString(query)});
    return ::PQexec(conn, query);
}

PGresult* LibpqProxy::PQexecParams(PGconn *conn,
                                   const char *command,
                                   int nParams,
                                   const Oid *paramTypes,
                                   const char *const *paramValues,
                                   const int *paramLengths,
                                   const int *paramFormats,
                                   int resultFormat) {
    PQexecParamsCall call;
    call.conn = conn;
    call.command = StirngFromCString(command);
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes ? paramTypes[index] : 0);
        const int format = paramFormats ? paramFormats[index] : 0;
        call.paramFormats.push_back(format);
        if (!paramValues[index]) {
            call.paramValues.emplace_back(std::nullopt);
        } else if (format == 1) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::string(paramValues[index]));
        }
    }
    call.resultFormat = resultFormat;
    calls.push_back(std::move(call));
    return ::PQexecParams(conn, command, nParams, paramTypes, paramValues, paramLengths, paramFormats, resultFormat);
}

PGresult* LibpqProxy::PQprepare(PGconn *conn,
                                const char *stmtName,
                                const char *query,
                                int nParams,
                                const Oid *paramTypes) {
    PQprepareCall call;
    call.conn = conn;
    call.stmtName = StirngFromCString(stmtName);
    call.query = StirngFromCString(query);
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes ? paramTypes[index] : 0);
    }
    calls.push_back(std::move(call));
    return ::PQprepare(conn, stmtName, query, nParams, paramTypes);
}

PGresult* LibpqProxy::PQexecPrepared(PGconn *conn,
                                     const char *stmtName,
                                     int nParams,
                                     const char *const *paramValues,
                                     const int *paramLengths,
                                     const int *paramFormats,
                                     int resultFormat) {
    PQexecPreparedCall call;
    call.conn = conn;
    call.stmtName = StirngFromCString(stmtName);
    for (int index = 0; index < nParams; ++index) {
        const int format = paramFormats ? paramFormats[index] : 0;
        call.paramFormats.push_back(format);
        if (!paramValues[index]) {
            call.paramValues.emplace_back(std::nullopt);
        } else if (format == 1) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::string(paramValues[index]));
        }
    }
    call.resultFormat = resultFormat;
    calls.push_back(std::move(call));
    return ::PQexecPrepared(conn, stmtName, nParams, paramValues, paramLengths, paramFormats, resultFormat);
}

PGresult* LibpqProxy::PQclosePrepared(PGconn *conn, const char *stmtName) {
    calls.push_back(PQclosePreparedCall{conn, StirngFromCString(stmtName)});
#ifdef LIBPQ_HAS_CLOSE_PREPARED
    return ::PQclosePrepared(conn, stmtName);
#else
    return nullptr;
#endif
}

int LibpqProxy::PQsendQueryParams(PGconn *conn,
                                  const char *command,
                                  int nParams,
                                  const Oid *paramTypes,
                                  const char *const *paramValues,
                                  const int *paramLengths,
                                  const int *paramFormats,
                                  int resultFormat) {
    PQsendQueryParamsCall call;
    call.conn = conn;
    call.command = StirngFromCString(command);
    for (int index = 0; index < nParams; ++index) {
        call.paramTypes.push_back(paramTypes ? paramTypes[index] : 0);
        const int format = paramFormats ? paramFormats[index] : 0;
        call.paramFormats.push_back(format);
        if (!paramValues[index]) {
            call.paramValues.emplace_back(std::nullopt);
        } else if (format == 1) {
            call.paramValues.emplace_back(std::string(paramValues[index], std::size_t(paramLengths[index])));
        } else {
            call.paramValues.emplace_back(std::string(paramValues[index]));
        }
    }
    call.resultFormat = resultFormat;
    calls.push_back(std::move(call));
    return ::PQsendQueryParams(conn, command, nParams, paramTypes, paramValues, paramLengths, paramFormats,
                               resultFormat);
}

int LibpqProxy::PQsetSingleRowMode(PGconn *conn) {
    calls.push_back(PQsetSingleRowModeCall{conn});
    return ::PQsetSingleRowMode(conn);
}

int LibpqProxy::PQsetChunkedRowsMode(PGconn *conn, int chunkSize) {
    calls.push_back(PQsetChunkedRowsModeCall{conn, chunkSize});
#ifdef LIBPQ_HAS_CHUNK_MODE
    return ::PQsetChunkedRowsMode(conn, chunkSize);
#else
    return 0;
#endif
}

PGresult* LibpqProxy::PQgetResult(PGconn *conn) {
    calls.push_back(PQgetResultCall{conn});
    return ::PQgetResult(conn);
}

ExecStatusType LibpqProxy::PQresultStatus(const PGresult *res) {
    calls.push_back(PQresultStatusCall{res});
    return ::PQresultStatus(res);
}

char* LibpqProxy::PQresultErrorField(const PGresult *res, int fieldcode) {
    calls.push_back(PQresultErrorFieldCall{res, fieldcode});
    return ::PQresultErrorField(res, fieldcode);
}

void LibpqProxy::PQclear(PGresult *res) {
    calls.push_back(PQclearCall{res});
    ::PQclear(res);
}

int LibpqProxy::PQnfields(const PGresult *res) {
    calls.push_back(PQnfieldsCall{res});
    return ::PQnfields(res);
}

char* LibpqProxy::PQfname(const PGresult *res, int field_num) {
    calls.push_back(PQfnameCall{res, field_num});
    return ::PQfname(res, field_num);
}

int LibpqProxy::PQntuples(const PGresult *res) {
    calls.push_back(PQntuplesCall{res});
    return ::PQntuples(res);
}

char* LibpqProxy::PQgetvalue(const PGresult *res, int tup_num, int field_num) {
    calls.push_back(PQgetvalueCall{res, tup_num, field_num});
    return ::PQgetvalue(res, tup_num, field_num);
}

Oid LibpqProxy::PQftype(const PGresult *res, int field_num) {
    calls.push_back(PQftypeCall{res, field_num});
    return ::PQftype(res, field_num);
}

int LibpqProxy::PQgetisnull(const PGresult *res, int tup_num, int field_num) {
    calls.push_back(PQgetisnullCall{res, tup_num, field_num});
    return ::PQgetisnull(res, tup_num, field_num);
}

int LibpqProxy::PQgetlength(const PGresult *res, int tup_num, int field_num) {
    calls.push_back(PQgetlengthCall{res, tup_num, field_num});
    return ::PQgetlength(res, tup_num, field_num);
}

void LibpqProxy::PQfinish(PGconn *conn) {
    calls.push_back(PQfinishCall{conn});
    ::PQfinish(conn);
}

char *LibpqProxy::PQresultErrorMessage(const PGresult *res) {
    calls.push_back(PQresultErrorMessageCall{res});
    return ::PQresultErrorMessage(res);
}

const char* LibpqProxy::PQparameterStatus(const PGconn *conn, const char *paramName) {
    calls.push_back(PQparameterStatusCall{conn, StirngFromCString(paramName)});
    return ::PQparameterStatus(conn, paramName);
}

int LibpqProxy::PQserverVersion(const PGconn *conn) {
    calls.push_back(PQserverVersionCall{conn});
    return ::PQserverVersion(conn);
}

int LibpqProxy::PQbackendPID(const PGconn *conn) {
    calls.push_back(PQbackendPIDCall{conn});
    return ::PQbackendPID(conn);
}

PGTransactionStatusType LibpqProxy::PQtransactionStatus(const PGconn *conn) {
    calls.push_back(PQtransactionStatusCall{conn});
    return ::PQtransactionStatus(conn);
}

void LibpqProxy::PQreset(PGconn *conn) {
    calls.push_back(PQresetCall{conn});
    ::PQreset(conn);
}

std::vector<LibpqProxy::Call> LibpqProxy::calls;

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbCall &connectdbCall) {
    os << "PQconnectdbCall(" << connectdbCall.conninfo << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbParamsCall &connectdbParamsCall) {
    os << "PQconnectdbParamsCall(";
    for (auto &param : connectdbParamsCall.params) {
        os << param.first << "=" << param.second << " ";
    }
    os << connectdbParamsCall.expand_dbname << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQstatusCall &statusCall) {
    os << "PQstatusCall(" << statusCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQerrorMessageCall &errorMessageCall) {
    os << "PQerrorMessageCall(" << errorMessageCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecCall &execCall) {
    os << "PQexecCall(" << execCall.conn << ", " << execCall.query << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecParamsCall &execParamsCall) {
    os << "PQexecParamsCall(" << execParamsCall.conn << ", " << execParamsCall.command;
    for (std::size_t index = 0; index < execParamsCall.paramValues.size(); ++index) {
        os << ", [" << execParamsCall.paramTypes[index] << " " << execParamsCall.paramFormats[index] << " "
           << PrintableValue(execParamsCall.paramValues[index]) << "]";
    }
    os << ", " << execParamsCall.resultFormat << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQprepareCall &prepareCall) {
    os << "PQprepareCall(" << prepareCall.conn << ", " << prepareCall.stmtName << ", " << prepareCall.query;
    for (const Oid type : prepareCall.paramTypes) {
        os << ", " << type;
    }
    os << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecPreparedCall &execPreparedCall) {
    os << "PQexecPreparedCall(" << execPreparedCall.conn << ", " << execPreparedCall.stmtName;
    for (std::size_t index = 0; index < execPreparedCall.paramValues.size(); ++index) {
        os << ", [" << execPreparedCall.paramFormats[index] << " "
           << PrintableValue(execPreparedCall.paramValues[index]) << "]";
    }
    os << ", " << execPreparedCall.resultFormat << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQclosePreparedCall &closePreparedCall) {
    os << "PQclosePreparedCall(" << closePreparedCall.conn << ", " << closePreparedCall.stmtName << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsendQueryParamsCall &sendQueryParamsCall) {
    os << "PQsendQueryParamsCall(" << sendQueryParamsCall.conn << ", " << sendQueryParamsCall.command;
    for (std::size_t index = 0; index < sendQueryParamsCall.paramValues.size(); ++index) {
        os << ", [" << sendQueryParamsCall.paramTypes[index] << " " << sendQueryParamsCall.paramFormats[index] << " "
           << PrintableValue(sendQueryParamsCall.paramValues[index]) << "]";
    }
    os << ", " << sendQueryParamsCall.resultFormat << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsetSingleRowModeCall &setSingleRowModeCall) {
    os << "PQsetSingleRowModeCall(" << setSingleRowModeCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsetChunkedRowsModeCall &setChunkedRowsModeCall) {
    os << "PQsetChunkedRowsModeCall(" << setChunkedRowsModeCall.conn << ", " << setChunkedRowsModeCall.chunkSize
       << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetResultCall &getResultCall) {
    os << "PQgetResultCall(" << getResultCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultStatusCall &resultStatusCall) {
    os << "PQresultStatusCall(" << resultStatusCall.res << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultErrorFieldCall &resultErrorFieldCall) {
    os << "PQresultErrorFieldCall(" << resultErrorFieldCall.res << ", " << resultErrorFieldCall.fieldcode << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQclearCall &clearCall) {
    os << "PQclearCall(" << clearCall.res << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQnfieldsCall &nfieldsCall) {
    os << "PQnfieldsCall(" << nfieldsCall.res << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfnameCall &fnameCall) {
    os << "PQfnameCall(" << fnameCall.res << ", " << fnameCall.field_num << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQntuplesCall &ntuplesCall) {
    os << "PQntuplesCall(" << ntuplesCall.res << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetvalueCall &getvalueCall) {
    os << "PQgetvalueCall(" << getvalueCall.res << ", " << getvalueCall.tup_num << ", " << getvalueCall.field_num
       << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQftypeCall &ftypeCall) {
    os << "PQftypeCall(" << ftypeCall.res << ", " << ftypeCall.field_num << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetisnullCall &getisnullCall) {
    os << "PQgetisnullCall(" << getisnullCall.res << ", " << getisnullCall.tup_num << ", " << getisnullCall.field_num
       << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetlengthCall &getlengthCall) {
    os << "PQgetlengthCall(" << getlengthCall.res << ", " << getlengthCall.tup_num << ", " << getlengthCall.field_num
       << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfinishCall &finishCall) {
    os << "PQfinishCall(" << finishCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultErrorMessageCall &finishCall) {
    os << "PQresultErrorMessageCall(" << finishCall.res << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQparameterStatusCall &parameterStatusCall) {
    os << "PQparameterStatusCall(" << parameterStatusCall.conn << ", " << parameterStatusCall.paramName << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQserverVersionCall &serverVersionCall) {
    os << "PQserverVersionCall(" << serverVersionCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQbackendPIDCall &backendPIDCall) {
    os << "PQbackendPIDCall(" << backendPIDCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQtransactionStatusCall &transactionStatusCall) {
    os << "PQtransactionStatusCall(" << transactionStatusCall.conn << ")";
    return os;
}

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresetCall &resetCall) {
    os << "PQresetCall(" << resetCall.conn << ")";
    return os;
}
