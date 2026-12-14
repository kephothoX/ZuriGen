#pragma once

#include <variant>
#include <string>

namespace zg::domain {

/// Lightweight result type for operations that can fail.
/// Does NOT use exceptions as control flow.
template<typename T>
struct Result {
    std::variant<T, std::string> value_or_error;

    /// True when the result holds a value (success path).
    [[nodiscard]] bool ok() const noexcept {
        return std::holds_alternative<T>(value_or_error);
    }

    /// Returns the held value.  Behaviour is undefined if !ok().
    [[nodiscard]] const T& value() const noexcept {
        return std::get<T>(value_or_error);
    }

    /// Returns the error message.  Behaviour is undefined if ok().
    [[nodiscard]] const std::string& error() const noexcept {
        return std::get<std::string>(value_or_error);
    }

    /// Construct a successful result.
    [[nodiscard]] static Result<T> success(T v) {
        return Result<T>{ std::variant<T, std::string>{ std::move(v) } };
    }

    /// Construct a failure result with a human-readable message.
    [[nodiscard]] static Result<T> failure(std::string msg) {
        return Result<T>{ std::variant<T, std::string>{ std::move(msg) } };
    }
};

/// Convenience alias for operations that succeed with no value.
using VoidResult = Result<std::monostate>;

/// Convenience helper: a successful VoidResult.
[[nodiscard]] inline VoidResult ok_void() {
    return VoidResult::success(std::monostate{});
}

} // namespace zg::domain
