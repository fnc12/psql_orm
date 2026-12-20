#pragma once

#include <string>
#include <vector>
#include <utility>  //  std::pair
#include <variant>  //  std::variant
#include <optional>  //  std::optional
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
    
    struct PQconnectdbParamsCall {
        std::vector<std::pair<std::string, std::string>> params;
        int expand_dbname = 0;
        
        bool operator==(const PQconnectdbParamsCall &other) const {
            return this->params == other.params && this->expand_dbname == other.expand_dbname;
        }
    };
    static PGconn* PQconnectdbParams(const char *const *keywords, const char *const *values, int expand_dbname);
    
    struct PQerrorMessageCall {
        Ignorable<const PGconn *> conn;
        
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
    
    struct PQexecParamsCall {
        Ignorable<PGconn *> conn;
        std::string command;
        std::vector<Oid> paramTypes;
        //  std::nullopt for NULL
        std::vector<std::optional<std::string>> paramValues;
        std::vector<int> paramFormats;
        int resultFormat = 0;
        
        bool operator==(const PQexecParamsCall &other) const {
            return this->conn == other.conn && this->command == other.command &&
                this->paramTypes == other.paramTypes && this->paramValues == other.paramValues &&
                this->paramFormats == other.paramFormats && this->resultFormat == other.resultFormat;
        }
    };
    static PGresult* PQexecParams(PGconn *conn,
                                  const char *command,
                                  int nParams,
                                  const Oid *paramTypes,
                                  const char *const *paramValues,
                                  const int *paramLengths,
                                  const int *paramFormats,
                                  int resultFormat);
    
    struct PQprepareCall {
        Ignorable<PGconn *> conn;
        std::string stmtName;
        std::string query;
        std::vector<Oid> paramTypes;
        
        bool operator==(const PQprepareCall &other) const {
            return this->conn == other.conn && this->stmtName == other.stmtName && this->query == other.query &&
                this->paramTypes == other.paramTypes;
        }
    };
    static PGresult* PQprepare(PGconn *conn,
                               const char *stmtName,
                               const char *query,
                               int nParams,
                               const Oid *paramTypes);
    
    struct PQexecPreparedCall {
        Ignorable<PGconn *> conn;
        std::string stmtName;
        //  std::nullopt for NULL
        std::vector<std::optional<std::string>> paramValues;
        std::vector<int> paramFormats;
        int resultFormat = 0;
        
        bool operator==(const PQexecPreparedCall &other) const {
            return this->conn == other.conn && this->stmtName == other.stmtName &&
                this->paramValues == other.paramValues && this->paramFormats == other.paramFormats &&
                this->resultFormat == other.resultFormat;
        }
    };
    static PGresult* PQexecPrepared(PGconn *conn,
                                    const char *stmtName,
                                    int nParams,
                                    const char *const *paramValues,
                                    const int *paramLengths,
                                    const int *paramFormats,
                                    int resultFormat);
    
    struct PQclosePreparedCall {
        Ignorable<PGconn *> conn;
        std::string stmtName;
        
        bool operator==(const PQclosePreparedCall &other) const {
            return this->conn == other.conn && this->stmtName == other.stmtName;
        }
    };
    static PGresult* PQclosePrepared(PGconn *conn, const char *stmtName);
    
    struct PQsendQueryParamsCall {
        Ignorable<PGconn *> conn;
        std::string command;
        std::vector<Oid> paramTypes;
        //  std::nullopt for NULL
        std::vector<std::optional<std::string>> paramValues;
        std::vector<int> paramFormats;
        int resultFormat = 0;
        
        bool operator==(const PQsendQueryParamsCall &other) const {
            return this->conn == other.conn && this->command == other.command &&
                this->paramTypes == other.paramTypes && this->paramValues == other.paramValues &&
                this->paramFormats == other.paramFormats && this->resultFormat == other.resultFormat;
        }
    };
    static int PQsendQueryParams(PGconn *conn,
                                 const char *command,
                                 int nParams,
                                 const Oid *paramTypes,
                                 const char *const *paramValues,
                                 const int *paramLengths,
                                 const int *paramFormats,
                                 int resultFormat);
    
    struct PQsetSingleRowModeCall {
        Ignorable<PGconn *> conn;
        
        bool operator==(const PQsetSingleRowModeCall &other) const {
            return this->conn == other.conn;
        }
    };
    static int PQsetSingleRowMode(PGconn *conn);
    
    struct PQsetChunkedRowsModeCall {
        Ignorable<PGconn *> conn;
        int chunkSize = 0;
        
        bool operator==(const PQsetChunkedRowsModeCall &other) const {
            return this->conn == other.conn && this->chunkSize == other.chunkSize;
        }
    };
    static int PQsetChunkedRowsMode(PGconn *conn, int chunkSize);
    
    struct PQgetResultCall {
        Ignorable<PGconn *> conn;
        
        bool operator==(const PQgetResultCall &other) const {
            return this->conn == other.conn;
        }
    };
    static PGresult* PQgetResult(PGconn *conn);
    
    struct PQresultStatusCall {
        Ignorable<const PGresult *> res;
        
        bool operator==(const PQresultStatusCall &other) const {
            return this->res == other.res;
        }
    };
    static ExecStatusType PQresultStatus(const PGresult *res);
    
    struct PQresultErrorFieldCall {
        Ignorable<const PGresult *> res;
        int fieldcode = 0;
        
        bool operator==(const PQresultErrorFieldCall &other) const {
            return this->res == other.res && this->fieldcode == other.fieldcode;
        }
    };
    static char* PQresultErrorField(const PGresult *res, int fieldcode);
    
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
    
    struct PQftypeCall {
        Ignorable<const PGresult*> res;
        int field_num = 0;
        
        bool operator==(const PQftypeCall &other) const {
            return this->res == other.res && this->field_num == other.field_num;
        }
    };
    static Oid PQftype(const PGresult *res, int field_num);
    
    struct PQgetisnullCall {
        Ignorable<const PGresult*> res;
        int tup_num = 0;
        int field_num = 0;
        
        bool operator==(const PQgetisnullCall &other) const {
            return this->res == other.res && this->tup_num == other.tup_num && this->field_num == other.field_num;
        }
    };
    static int PQgetisnull(const PGresult *res, int tup_num, int field_num);
    
    struct PQgetlengthCall {
        Ignorable<const PGresult*> res;
        int tup_num = 0;
        int field_num = 0;
        
        bool operator==(const PQgetlengthCall &other) const {
            return this->res == other.res && this->tup_num == other.tup_num && this->field_num == other.field_num;
        }
    };
    static int PQgetlength(const PGresult *res, int tup_num, int field_num);
    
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
    
    struct PQparameterStatusCall {
        Ignorable<const PGconn *> conn;
        std::string paramName;
        
        bool operator==(const PQparameterStatusCall &other) const {
            return this->conn == other.conn && this->paramName == other.paramName;
        }
    };
    static const char* PQparameterStatus(const PGconn *conn, const char *paramName);
    
    struct PQserverVersionCall {
        Ignorable<const PGconn *> conn;
        
        bool operator==(const PQserverVersionCall &other) const {
            return this->conn == other.conn;
        }
    };
    static int PQserverVersion(const PGconn *conn);
    
    struct PQbackendPIDCall {
        Ignorable<const PGconn *> conn;
        
        bool operator==(const PQbackendPIDCall &other) const {
            return this->conn == other.conn;
        }
    };
    static int PQbackendPID(const PGconn *conn);
    
    struct PQtransactionStatusCall {
        Ignorable<const PGconn *> conn;
        
        bool operator==(const PQtransactionStatusCall &other) const {
            return this->conn == other.conn;
        }
    };
    static PGTransactionStatusType PQtransactionStatus(const PGconn *conn);
    
    struct PQresetCall {
        Ignorable<PGconn *> conn;
        
        bool operator==(const PQresetCall &other) const {
            return this->conn == other.conn;
        }
    };
    static void PQreset(PGconn *conn);
    
    using Call = std::variant<
    PQconnectdbCall,
    PQconnectdbParamsCall,
    PQstatusCall,
    PQerrorMessageCall,
    PQexecCall,
    PQexecParamsCall,
    PQprepareCall,
    PQexecPreparedCall,
    PQclosePreparedCall,
    PQsendQueryParamsCall,
    PQsetSingleRowModeCall,
    PQsetChunkedRowsModeCall,
    PQgetResultCall,
    PQresultStatusCall,
    PQresultErrorFieldCall,
    PQclearCall,
    PQnfieldsCall,
    PQfnameCall,
    PQntuplesCall,
    PQgetvalueCall,
    PQftypeCall,
    PQgetisnullCall,
    PQgetlengthCall,
    PQfinishCall,
    PQresultErrorMessageCall,
    PQparameterStatusCall,
    PQserverVersionCall,
    PQbackendPIDCall,
    PQtransactionStatusCall,
    PQresetCall>;
    
    static std::vector<Call> calls;
    
    //  the calls that read one value of a result: PQgetisnull, then PQgetvalue and PQgetlength
    static std::vector<Call> readValueCalls(int tup_num, int field_num) {
        return {PQgetisnullCall{Ignored(), tup_num, field_num},
                PQgetvalueCall{Ignored(), tup_num, field_num},
                PQgetlengthCall{Ignored(), tup_num, field_num}};
    }
};

std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbCall &connectdbCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQconnectdbParamsCall &connectdbParamsCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQstatusCall &statusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQerrorMessageCall &errorMessageCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecCall &execCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecParamsCall &execParamsCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQprepareCall &prepareCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQexecPreparedCall &execPreparedCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQclosePreparedCall &closePreparedCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsendQueryParamsCall &sendQueryParamsCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsetSingleRowModeCall &setSingleRowModeCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQsetChunkedRowsModeCall &setChunkedRowsModeCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetResultCall &getResultCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultStatusCall &resultStatusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultErrorFieldCall &resultErrorFieldCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQclearCall &clearCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQnfieldsCall &nfieldsCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfnameCall &fnameCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQntuplesCall &ntuplesCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetvalueCall &getvalueCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQftypeCall &ftypeCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetisnullCall &getisnullCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQgetlengthCall &getlengthCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQfinishCall &finishCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresultErrorMessageCall &finishCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQparameterStatusCall &parameterStatusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQserverVersionCall &serverVersionCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQbackendPIDCall &backendPIDCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQtransactionStatusCall &transactionStatusCall);
std::ostream& operator<<(std::ostream &os, const LibpqProxy::PQresetCall &resetCall);
