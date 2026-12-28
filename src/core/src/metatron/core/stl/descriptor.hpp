#pragma once
#include <type_traits>

namespace mttr::core {

template<typename T>
concept descriptable = std::is_aggregate_v<T> || requires { typename T::Descriptor; };

template<typename T>
using descriptor = decltype([] {
    if constexpr (requires { typename T::Descriptor; }) return std::type_identity<typename T::Descriptor>{};
    else return std::type_identity<T>{};
}())::type;

}
