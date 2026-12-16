// result.hpp - the answer of an operation: exponential::Result<T>, a value or an exponential::Error, with the
// metadata of the HTTP answer (ResponseMeta: status, ETag, schema hash, cache tags) in both cases.
//
// Result<T> follows the interface of C++23's std::expected<T, Error> (has_value(), value(), error(), value_or(),
// operator*, operator->, explicit operator bool) and works from C++17 on. It is the client's own type rather than
// std::expected or tl::expected because it also carries the metadata of the answer, which a caller needs on success
// (the ETag to send back) and on failure (the status of a 304, the Retry-After of a 429), and because it adds no
// dependency.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "exponential/types.hpp"

namespace exponential
{
    // What went wrong.
    enum class ErrorKind
    {
        invalid_argument,   // the client was used wrongly (an address that is not http(s), no transport)
        network,            // no answer: the host was not found, the connection was refused or broke
        timeout,            // no answer in time (Client::timeout())
        tls,                // the TLS handshake or the certificate failed
        not_modified,       // 304: the ETag sent as If-None-Match is current; the copy the caller has is the answer
        http,               // an answer with a status other than 2xx and 304; problem holds its RFC 9457 details
        decode              // a 2xx answer that is not the JSON the contract describes
    };

    const char* to_string(ErrorKind kind) noexcept;

    // The metadata of an HTTP answer. status is 0 when there was no answer.
    struct ResponseMeta
    {
        int status = 0;
        std::string etag;          // ETag: send it back as if_none_match to get ErrorKind::not_modified
        std::string schema;        // X-Exponential-Schema: the schema hash of the contract the answer follows
        std::string cache_tags;    // X-Exponential-Cache-Tags
        std::string retry_after;   // Retry-After of a 429 or 503
    };

    // A failed operation. status is the HTTP status (0 when there was no answer); problem is the RFC 9457 problem
    // the server sent (application/problem+json), and code its code as a ProblemCode.
    struct Error
    {
        ErrorKind kind = ErrorKind::network;
        std::string message;
        int status = 0;
        std::optional<Problem> problem;
        ProblemCode code = ProblemCode::unknown;
        int native_code = 0;   // the transport's own code (libcurl: the CURLcode), 0 when there is none

        // The problem's title and detail ("" when there is no problem).
        std::string title() const { return problem && problem->title ? *problem->title : std::string{}; }
        std::string detail() const { return problem && problem->detail ? *problem->detail : std::string{}; }
        bool is_not_modified() const noexcept { return kind == ErrorKind::not_modified; }
    };

    // Thrown by Result<T>::value() when the result holds an error.
    class BadResultAccess : public std::runtime_error
    {
    public:
        explicit BadResultAccess(Error error) : std::runtime_error(error.message), m_error(std::move(error)) {}
        const Error& error() const noexcept { return m_error; }

    private:
        Error m_error;
    };

    template <typename T>
    class [[nodiscard]] Result
    {
        static_assert(!std::is_same_v<std::decay_t<T>, Error>, "Result<Error> is not a result");

    public:
        using value_type = T;
        using error_type = Error;

        Result(T value, ResponseMeta meta = {}) : m_value(std::in_place_index<0>, std::move(value)), m_meta(std::move(meta)) {}
        Result(Error error, ResponseMeta meta = {}) : m_value(std::in_place_index<1>, std::move(error)), m_meta(std::move(meta)) {}

        bool has_value() const noexcept { return m_value.index() == 0; }
        explicit operator bool() const noexcept { return has_value(); }

        // The value; throws BadResultAccess when the result holds an error.
        T& value() &
        {
            check();
            return std::get<0>(m_value);
        }
        const T& value() const&
        {
            check();
            return std::get<0>(m_value);
        }
        T&& value() &&
        {
            check();
            return std::get<0>(std::move(m_value));
        }

        // The error; only when !has_value().
        const Error& error() const& { return std::get<1>(m_value); }
        Error&& error() && { return std::get<1>(std::move(m_value)); }

        // The value without a check: only when has_value().
        T& operator*() & { return *std::get_if<0>(&m_value); }
        const T& operator*() const& { return *std::get_if<0>(&m_value); }
        T&& operator*() && { return std::move(*std::get_if<0>(&m_value)); }
        T* operator->() { return std::get_if<0>(&m_value); }
        const T* operator->() const { return std::get_if<0>(&m_value); }

        template <typename U>
        T value_or(U&& fallback) const&
        {
            return has_value() ? std::get<0>(m_value) : static_cast<T>(std::forward<U>(fallback));
        }
        template <typename U>
        T value_or(U&& fallback) &&
        {
            return has_value() ? std::get<0>(std::move(m_value)) : static_cast<T>(std::forward<U>(fallback));
        }

        // The metadata of the HTTP answer, on success and on failure.
        const ResponseMeta& meta() const noexcept { return m_meta; }

    private:
        void check() const
        {
            if (!has_value())
            {
                throw BadResultAccess(std::get<1>(m_value));
            }
        }

        std::variant<T, Error> m_value;
        ResponseMeta m_meta;
    };
}
