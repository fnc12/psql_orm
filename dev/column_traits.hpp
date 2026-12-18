#pragma once

namespace psql_orm {
    namespace internal {
    
        template<class T>
        struct member_field_type {};

        template<class F, class O>
        struct member_field_type<F O::*> {
            using type = F;
        };

        template<class T>
        using member_field_type_t = typename member_field_type<T>::type;
    }
}
