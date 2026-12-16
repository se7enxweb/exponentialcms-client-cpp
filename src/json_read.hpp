// json_read.hpp - the readers the generated decoders use (internal, not installed). Every reader is lenient: a
// member that is absent, null or of another type than the contract says reads as nullopt, nullptr or empty.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "exponential/result.hpp"
#include "exponential/types.hpp"

namespace exponential::detail
{
    inline const nlohmann::json* member(const nlohmann::json& o, const char* key)
    {
        if (!o.is_object())
        {
            return nullptr;
        }
        auto it = o.find(key);
        return it == o.end() ? nullptr : &*it;
    }

    inline std::optional<std::int64_t> as_integer(const nlohmann::json& v)
    {
        if (v.is_number_integer())
        {
            if (v.is_number_unsigned()
                && v.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
            {
                return std::nullopt;
            }
            return v.get<std::int64_t>();
        }
        if (v.is_number_float())
        {
            // 3.0: an integer written as a number
            double d = v.get<double>();
            if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 9.0e15)
            {
                return static_cast<std::int64_t>(d);
            }
        }
        return std::nullopt;
    }

    inline std::optional<std::string> str(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        return v && v->is_string() ? std::optional<std::string>{ v->get<std::string>() } : std::nullopt;
    }

    inline std::optional<std::int64_t> integer(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        return v ? as_integer(*v) : std::nullopt;
    }

    inline std::optional<double> number(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        return v && v->is_number() ? std::optional<double>{ v->get<double>() } : std::nullopt;
    }

    inline std::optional<bool> boolean(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        return v && v->is_boolean() ? std::optional<bool>{ v->get<bool>() } : std::nullopt;
    }

    // Any member as JSON (null when absent).
    inline nlohmann::json node(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        return v ? *v : nlohmann::json{};
    }

    inline std::vector<std::string> strings(const nlohmann::json& o, const char* key)
    {
        std::vector<std::string> values;
        auto v = member(o, key);
        if (v && v->is_array())
        {
            for (const auto& item : *v)
            {
                if (item.is_string())
                {
                    values.push_back(item.get<std::string>());
                }
            }
        }
        return values;
    }

    inline std::vector<std::int64_t> integers(const nlohmann::json& o, const char* key)
    {
        std::vector<std::int64_t> values;
        auto v = member(o, key);
        if (v && v->is_array())
        {
            for (const auto& item : *v)
            {
                if (auto i = as_integer(item))
                {
                    values.push_back(*i);
                }
            }
        }
        return values;
    }

    // An object member decoded into a T, or nullptr.
    template <typename T>
    std::shared_ptr<T> one(const nlohmann::json& o, const char* key)
    {
        auto v = member(o, key);
        if (!v || !v->is_object())
        {
            return nullptr;
        }
        auto value = std::make_shared<T>();
        read(*v, *value);
        return value;
    }

    // The objects of an array member, each decoded into a T.
    template <typename T>
    std::vector<T> list(const nlohmann::json& o, const char* key)
    {
        std::vector<T> values;
        auto v = member(o, key);
        if (v && v->is_array())
        {
            values.reserve(v->size());
            for (const auto& item : *v)
            {
                if (item.is_object())
                {
                    read(item, values.emplace_back());
                }
            }
        }
        return values;
    }

    // The answer of an operation decoded into a T: an error stays the error, an answer that is not a JSON object is
    // an Error of kind decode.
    template <typename T>
    Result<T> decode(Result<nlohmann::json> answer)
    {
        ResponseMeta meta = answer.meta();
        if (!answer)
        {
            return Result<T>(std::move(answer).error(), std::move(meta));
        }
        if (!answer->is_object())
        {
            Error error;
            error.kind = ErrorKind::decode;
            error.status = meta.status;
            error.message = "the answer is not a JSON object";
            return Result<T>(std::move(error), std::move(meta));
        }
        T value;
        read(*answer, value);
        return Result<T>(std::move(value), std::move(meta));
    }
}
