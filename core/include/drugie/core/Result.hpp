#pragma once
// Minimal Result<T> (portable stand-in for std::expected, which is not yet
// available on every mobile toolchain we target).

#include <string>
#include <utility>
#include <variant>

namespace drugie::core {

enum class ErrorCode {
    NotFound,
    NestingViolation,   // parent kind may not contain child kind
    CycleDetected,      // move would put an object inside its own subtree
    RootImmutable,      // root cannot be moved / deleted / re-kinded
    InvalidField,       // field not applicable to this kind (e.g. schedule on a Note)
    InvalidArgument,
    ParseError,
    UnsupportedVersion,
};

struct Error {
    ErrorCode code;
    std::string message;
};

template <class T>
class [[nodiscard]] Result {
public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error error) : data_(std::move(error)) {}

    bool ok() const { return std::holds_alternative<T>(data_); }
    explicit operator bool() const { return ok(); }

    T& value() & { return std::get<T>(data_); }
    const T& value() const& { return std::get<T>(data_); }
    T&& value() && { return std::get<T>(std::move(data_)); }

    const Error& error() const { return std::get<Error>(data_); }

private:
    std::variant<T, Error> data_;
};

struct Ok {};
using Status = Result<Ok>;

inline Error makeError(ErrorCode code, std::string message) { return Error{code, std::move(message)}; }

}  // namespace drugie::core
