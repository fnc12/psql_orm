#pragma once

#include <string_view>  //  std::string_view
#include <tuple>  //  std::tuple
#include <type_traits>  //  std::false_type, std::true_type, std::conjunction
#include <utility>  //  std::move

#include "../expressions/expression.hpp"

namespace psql_orm {
    namespace internal {

        /**
         *  `query UNION query ...`, and UNION ALL, INTERSECT, EXCEPT: the rows of the queries, which select the
         *  same C++ types; a select or another compound in each place.
         */
        template<class ...Qs>
        struct compound_t : expression_tag {
            using queries_type = std::tuple<Qs...>;

            compound_t(std::string_view keyword, Qs ...queries) : keyword(keyword), queries(std::move(queries)...) {}

            std::string_view keyword;
            queries_type queries;
        };

        template<class ...Qs>
        struct is_subquery<compound_t<Qs...>> : std::true_type {};

        template<class T>
        struct is_compound : std::false_type {};

        template<class ...Qs>
        struct is_compound<compound_t<Qs...>> : std::true_type {};

        template<class ...Qs>
        compound_t<Qs...> make_compound(std::string_view keyword, Qs ...queries) {
            static_assert(sizeof...(Qs) >= 2, "a compound select takes two queries or more");
            static_assert(std::conjunction<is_subquery<Qs>...>::value,
                          "a compound select takes select(...), union_(...), union_all(...), intersect(...) or "
                          "except(...)");
            return compound_t<Qs...>(keyword, std::move(queries)...);
        }
    }

    /**
     *  `query UNION query ...`: the rows of all the queries without repeats. `storage.select(union_(select(...),
     *  select(...)))`; each query selects the same C++ types (cast<T>(...) where they differ), the rows are those
     *  of the first query.
     */
    template<class ...Qs>
    internal::compound_t<Qs...> union_(Qs ...queries) {
        return internal::make_compound("UNION", std::move(queries)...);
    }

    /**
     *  `query UNION ALL query ...`: the rows of all the queries, repeats kept.
     */
    template<class ...Qs>
    internal::compound_t<Qs...> union_all(Qs ...queries) {
        return internal::make_compound("UNION ALL", std::move(queries)...);
    }

    /**
     *  `query INTERSECT query ...`: the rows that every query gives.
     */
    template<class ...Qs>
    internal::compound_t<Qs...> intersect(Qs ...queries) {
        return internal::make_compound("INTERSECT", std::move(queries)...);
    }

    /**
     *  `query EXCEPT query ...`: the rows of the first query that the others do not give.
     */
    template<class ...Qs>
    internal::compound_t<Qs...> except(Qs ...queries) {
        return internal::make_compound("EXCEPT", std::move(queries)...);
    }
}
