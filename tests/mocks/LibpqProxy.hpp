#pragma once

#include <string>
#include <vector>
#include <ostream>  //  std::ostream

#include "libpq_api.hpp"
#include "../framework/ignorable.hpp"

struct LibpqProxy {
    static libpq_api make();
    
    struct PQconnectdbCall {
        std::string conninfo;
        
        bool operator==(const PQconnectdbCall &other) const {
            return this->conninfo == other.conninfo;
        }
    };
    static PGconn* PQconnectdb(const char *conninfo);
    
    struct PQstatusCall {
        Ignorable<const PGconn *> conn;
        
        bool operator==(const PQstatusCall &other) const {
            return this->conn == other.conn;
        }
    };
    static ConnStatusType PQstatus(const PGconn *conn);
    
    struct PQerrorMessageCall {
        const PGconn *conn = nullptr;
        
        bool operator==(const PQerrorMessageCall &other) const {
            return this->conn == other.conn;
        }
    };
    static char* PQerrorMessage(const PGconn *conn);
    
    struct PQexecCall {
        Ignorable<PGconn *> conn;
        std::string query;
        
        bool operator==(const PQexecCall &other) const {
            return this->conn == other.conn && this->query == other.query;
        }
    };
    static PGresult* PQexec(PGconn *conn, const char *query);
    
    struct PQresultStatusCall {
        Ignorable<const PGresult *> res;
        
        bool operator==(const PQresultStatusCall &other) const {
            return this->res == other.res;
        }
    };
    static ExecStatusType PQresultStatus(const PGresult *res);
    
    struct PQclearCall {
        Ignorable<PGresult *> res;
        
        bool operator==(const PQclearCall &other) const {
            return this->res == other.res;
        }
    };
    static void PQclear(PGresult *res);
    
    struct PQnfieldsCall {
        Ignorable<const PGresult*> res;
        
        bool operator==(const PQnfieldsCall &other) const {
            return this->res == other.res;
        }
    };
    static int PQnfields(const PGresult *res);
    
    struct PQfnameCall {
        const PGresult *res = nullptr;
        int field_num = 0;
        
        bool operator==(const PQfnameCall &other) const {
            return this->res == other.res && this->field_num == other.field_num;
        }
    };
    static char* PQfname(const PGresult *res, int field_num);
    
    struct PQntuplesCall {
        Ignorable<const PGresult*> res;
        
        bool operator==(const PQntuplesCall &other) const {
            return this->res == other.res;
        }
    };
    static int PQntuples(const PGresult *res);
    
    struct PQgetvalueCall {
        Ignorable<const PGresult*> res;
        int tup_num = 0;
        int field_num = 0;
        
        bool operator==(const PQgetvalueCall &other) const {
            return this->res == other.res && this->tup_num == other.tup_num && this->field_num == other.field_num;
        }
    };
    static char* PQgetvalue(const PGresult *res, int tup_num, int field_num);
    
    struct PQfinishCall {
        Ignorable<PGconn *> conn;
        
        bool operator==(const PQfinishCall &other) const {
            return this->conn == other.conn;
        }
    };
    static void PQfinish(PGconn *conn);
    
    struct PQresultErrorMessageCall {
        const PGresult *res = nullptr;
        
        bool operator==(const PQresultErrorMessageCall &other) const {
            return this->res == other.res;
        }
    };
    static char *PQresultErrorMessage(const PGresult *res);
    
    using Call = std::variant<
    PQconnectdbCall,
    PQstatusCall,
    PQerrorMessageCall,
    PQexecCall,
    PQresultStatusCall,
    PQclearCall,
    PQnfieldsCall,
    PQfnameCall,
    PQntuplesCall,
    PQgetvalueCall,
    PQfinishCall,
    PQresultErrorMessageCall>;
    
    static std::vector<Call> calls;
};

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbCall &connectdbCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQstatusCall &statusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQerrorMessageCall &errorMessageCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecCall &execCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultStatusCall &resultStatusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQclearCall &clearCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQnfieldsCall &nfieldsCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfnameCall &fnameCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQntuplesCall &ntuplesCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetvalueCall &getvalueCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfinishCall &finishCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultErrorMessageCall &finishCall);
