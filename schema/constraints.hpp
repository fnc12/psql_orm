#pragma once

namespace psql_orm {
    namespace internal {
        struct primary_key_t {};
    }

    inline internal::primary_key_t primary_key() {
        return {};
    }
}
