#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace ichnos::core {

/// Categorized error codes used across all Ichnos module boundaries.
enum class ErrorCode : std::uint8_t {
    InvalidArgument,
    NotFound,
    AlreadyExists,
    InvalidState,
    IoError,
    ParseError,
    LimitExceeded,
    SecurityViolation,
    UnsupportedFeature,
    InternalError,
};

/// Structured error payload returned across module boundaries.
struct Error {
    ErrorCode code{ErrorCode::InternalError};
    std::string message;

    [[nodiscard]] bool operator==(const Error&) const = default;
};

/// Helper wrapper representing an unexpected error value.
template <typename E>
struct Unexpected {
    E error;

    explicit Unexpected(E err) : error(std::move(err)) {}
};

template <typename E>
Unexpected(E) -> Unexpected<E>;

/// C++20 Expected<T, E> result type for exception-free module boundaries.
template <typename T, typename E = Error>
class [[nodiscard]] Expected {
public:
    Expected(T value) : storage_(std::move(value)) {}
    Expected(Unexpected<E> err) : storage_(std::move(err.error)) {}

    [[nodiscard]] bool has_value() const noexcept {
        return std::holds_alternative<T>(storage_);
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return has_value();
    }

    [[nodiscard]] T& value() & {
        return std::get<T>(storage_);
    }

    [[nodiscard]] const T& value() const& {
        return std::get<T>(storage_);
    }

    [[nodiscard]] T&& value() && {
        return std::get<T>(std::move(storage_));
    }

    [[nodiscard]] E& error() & {
        return std::get<E>(storage_);
    }

    [[nodiscard]] const E& error() const& {
        return std::get<E>(storage_);
    }

    [[nodiscard]] T& operator*() & {
        return value();
    }

    [[nodiscard]] const T& operator*() const& {
        return value();
    }

    [[nodiscard]] T* operator->() {
        return &value();
    }

    [[nodiscard]] const T* operator->() const {
        return &value();
    }

private:
    std::variant<T, E> storage_;
};

/// Specialization of Expected for void-returning operations.
template <typename E>
class [[nodiscard]] Expected<void, E> {
public:
    Expected() : has_value_(true) {}
    Expected(Unexpected<E> err) : has_value_(false), error_(std::move(err.error)) {}

    [[nodiscard]] bool has_value() const noexcept {
        return has_value_;
    }

    [[nodiscard]] explicit operator bool() const noexcept {
        return has_value_;
    }

    [[nodiscard]] const E& error() const& {
        return error_;
    }

    [[nodiscard]] E& error() & {
        return error_;
    }

private:
    bool has_value_{false};
    E error_{};
};

}  // namespace ichnos::core
