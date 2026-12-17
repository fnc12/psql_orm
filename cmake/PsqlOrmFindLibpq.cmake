# Provides the imported target PostgreSQL::PostgreSQL for libpq 14 or newer (docs/api-plan.md, D2 and D3):
# find_package(PostgreSQL) first, `pkg-config libpq` when that finds nothing.
macro(psql_orm_find_libpq)
    if(NOT TARGET PostgreSQL::PostgreSQL)
        find_package(PostgreSQL 14 QUIET)
        if(NOT PostgreSQL_FOUND)
            find_package(PkgConfig QUIET)
            if(PKG_CONFIG_FOUND)
                pkg_check_modules(PSQL_ORM_LIBPQ QUIET IMPORTED_TARGET GLOBAL libpq>=14)
            endif()
            if(PSQL_ORM_LIBPQ_FOUND)
                add_library(PostgreSQL::PostgreSQL ALIAS PkgConfig::PSQL_ORM_LIBPQ)
            else()
                message(FATAL_ERROR
                    "psql_orm needs libpq 14 or newer: neither find_package(PostgreSQL) nor `pkg-config libpq` "
                    "found it. Install libpq (libpq-dev, postgresql-devel, `brew install libpq`) or set "
                    "PostgreSQL_ROOT.")
            endif()
        endif()
    endif()
endmacro()
