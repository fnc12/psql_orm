#include "LibpqProxy.hpp"

static std::string StirngFromCString(const char *cString) {
    return cString ? std::string(cString) : std::string();
}

libpq_api LibpqProxy::make() {
    libpq_api result;
    result.PQconnectdb = LibpqProxy::PQconnectdb;
    result.PQstatus = LibpqProxy::PQstatus;
    result.PQerrorMessage = LibpqProxy::PQerrorMessage;
    result.PQexec = LibpqProxy::PQexec;
    result.PQresultStatus = LibpqProxy::PQresultStatus;
    result.PQclear = LibpqProxy::PQclear;
    result.PQnfields = LibpqProxy::PQnfields;
    result.PQfname = LibpqProxy::PQfname;
    result.PQntuples = LibpqProxy::PQntuples;
    result.PQgetvalue = LibpqProxy::PQgetvalue;
    result.PQfinish = LibpqProxy::PQfinish;
    result.PQresultErrorMessage = LibpqProxy::PQresultErrorMessage;
    return result;
}

PGconn* LibpqProxy::PQconnectdb(const char *conninfo) {
    calls.push_back(PQconnectdbCall{StirngFromCString(conninfo)});
    return ::PQconnectdb(conninfo);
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

ExecStatusType LibpqProxy::PQresultStatus(const PGresult *res) {
    calls.push_back(PQresultStatusCall{res});
    return ::PQresultStatus(res);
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

void LibpqProxy::PQfinish(PGconn *conn) {
    calls.push_back(PQfinishCall{conn});
    ::PQfinish(conn);
}

char *LibpqProxy::PQresultErrorMessage(const PGresult *res) {
    calls.push_back(PQresultErrorMessageCall{res});
    return ::PQresultErrorMessage(res);
}

std::vector<LibpqProxy::Call> LibpqProxy::calls;

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbCall &connectdbCall) {
    os << "PQconnectdbCall(" << connectdbCall.conninfo << ")";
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

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultStatusCall &resultStatusCall) {
    os << "PQresultStatusCall(" << resultStatusCall.res << ")";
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
    os << "PQgetvalueCall(" << getvalueCall.res << ", " << getvalueCall.tup_num << ", " << getvalueCall.field_num << ")";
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
