#pragma once

#include <initializer_list>
#include <utility>  //  std::move

template<class T>
void append(T &container, std::initializer_list<typename T::value_type> listToPush) {
    for (auto &value : listToPush) {
        container.push_back(std::move(value));
    }
}

template<class T>
void append(T &container, const T &values) {
    container.insert(container.end(), values.begin(), values.end());
}
