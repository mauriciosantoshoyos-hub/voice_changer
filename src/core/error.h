// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <variant>

namespace vc {

/// @brief What kind of thing went wrong. Short and machine-readable, so callers can branch on it.
enum class ErrorKind { NotFound, Invalid, ReadOnly, Exists, Io, NoDevice };

/// @brief An expected failure, returned as a value. `context` says which file, name or device.
struct Error {
    ErrorKind kind;
    std::string context;
};

/// @brief Either a value or the Error that kept it from being made.
template <typename T>
using Result = std::variant<T, Error>;

/// @brief Return the value inside `r`, or nullptr when `r` holds an Error.
template <typename T>
const T* valueOf(const Result<T>& r) {
    return std::get_if<T>(&r);
}

/// @brief Return the Error inside `r`, or nullptr when `r` holds a value.
template <typename T>
const Error* errorOf(const Result<T>& r) {
    return std::get_if<Error>(&r);
}

/// @brief Return a short sentence for an Error, for the status line.
std::string describe(const Error& e);

}  // namespace vc
