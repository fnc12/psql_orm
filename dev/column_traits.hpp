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

        /**
         *  `O` of a member pointer `F O::*`: the class whose table the column belongs to.
         */
        template<class T>
        struct member_object_type {};

        template<class F, class O>
        struct member_object_type<F O::*> {
            using type = O;
        };

        template<class T>
        using member_object_type_t = typename member_object_type<T>::type;
    }
}
