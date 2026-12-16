// call.hpp - the path, query and headers of one request (exponential::detail::Call), with UTF-8 percent-escaping.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace exponential::detail
{
    // Escapes everything but A-Z a-z 0-9 - _ . ~ as %XX of its bytes (UTF-8 stays UTF-8, escaped).
    inline std::string escape(std::string_view value)
    {
        static const char hex[] = "0123456789ABCDEF";
        std::string out;
        out.reserve(value.size() * 3);
        for (char ch : value)
        {
            auto c = static_cast<unsigned char>(ch);
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'
                || c == '.' || c == '~')
            {
                out.push_back(static_cast<char>(c));
            }
            else
            {
                out.push_back('%');
                out.push_back(hex[c >> 4]);
                out.push_back(hex[c & 15]);
            }
        }
        return out;
    }

    // A request relative to the API root: its path with the query (path()), and its own headers (headers()).
    class Call
    {
    public:
        Call() = default;
        explicit Call(std::string path_and_query) : m_path(std::move(path_and_query))
        {
            m_has_query = m_path.find('?') != std::string::npos;
        }

        void add(std::string_view literal) { m_path += literal; }
        void segment(std::int64_t value) { m_path += std::to_string(value); }
        void segment(std::string_view value) { m_path += escape(value); }

        void query(std::string_view name, std::string_view value)
        {
            m_path += m_has_query ? '&' : '?';
            m_has_query = true;
            m_path += name;
            m_path += '=';
            m_path += escape(value);
        }

        void query(std::string_view name, const std::string& value) { query(name, std::string_view{ value }); }
        void query(std::string_view name, const char* value) { query(name, std::string_view{ value }); }
        void query(std::string_view name, std::int64_t value) { query(name, std::string_view{ std::to_string(value) }); }

        void query(std::string_view name, const std::optional<std::string>& value)
        {
            if (value)
            {
                query(name, std::string_view{ *value });
            }
        }

        void query(std::string_view name, const std::optional<std::int64_t>& value)
        {
            if (value)
            {
                query(name, *value);
            }
        }

        void header(std::string name, std::string value) { m_headers.emplace_back(std::move(name), std::move(value)); }

        void header(std::string name, const std::optional<std::string>& value)
        {
            if (value && !value->empty())
            {
                header(std::move(name), *value);
            }
        }

        const std::string& path() const noexcept { return m_path; }
        const std::vector<std::pair<std::string, std::string>>& headers() const noexcept { return m_headers; }

    private:
        std::string m_path;
        bool m_has_query = false;
        std::vector<std::pair<std::string, std::string>> m_headers;
    };
}
