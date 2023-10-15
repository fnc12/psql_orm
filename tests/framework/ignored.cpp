#include "ignored.hpp"

std::ostream& operator<<(std::ostream &os, const Ignored &) {
    os << "ignored";
    return os;
}
