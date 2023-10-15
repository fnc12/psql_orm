#include "libpq_api.hpp"

libpq_api::libpq_api():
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
