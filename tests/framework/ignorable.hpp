#pragma once

#include <ostream>  //  std::ostream
#include <variant>  //  std::variant, std::get
#include <utility>  //  std::move

#include "ignored.hpp"

template<class T>
struct Ignorable {
    using Data = std::variant<Ignored, T>;
    
    Data data;
    
    Ignorable(): data(Ignored{}) {}
    
    Ignorable(T value): data(std::move(value)) {}
    
    Ignorable(Ignored): Ignorable() {}
    
    bool empty() const {
        return std::holds_alternative<Ignored>(this->data);
    }
    
    bool operator==(const Ignorable<T> &other) const {
        if (this->empty() || other.empty()) {
            return true;
        }
        const T &thisValue = std::get<T>(this->data);
        const T &otherValue = std::get<T>(other.data);
        return thisValue == otherValue;
    }
};

template<class T>
std::ostream& operator<<(std::ostream &os, const Ignorable<T> &ignorable) {
    std::visit([&os] (auto &value) {
        os << value;
    }, ignorable.data);
    return os;
}
