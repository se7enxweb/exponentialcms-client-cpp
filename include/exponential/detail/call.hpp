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

        void query(std::string_view name, bool value) { query(name, std::string_view{ value ? "true" : "false" }); }
        void query(std::string_view name, double value) { query(name, std::string_view{ number_text(value) }); }

        void query(std::string_view name, const std::optional<bool>& value)
        {
            if (value)
            {
                query(name, *value);
            }
        }

        void query(std::string_view name, const std::optional<double>& value)
        {
            if (value)
            {
                query(name, *value);
            }
        }

        // A list: its values comma separated (style form, explode false), each escaped; nothing when it is empty.
        void query(std::string_view name, const std::vector<std::string>& values)
        {
            if (values.empty())
            {
                return;
            }
            std::string joined;
            for (std::size_t i = 0; i < values.size(); i++)
            {
                joined += (i ? "," : "") + escape(values[i]);
            }
            raw_query(name, joined);
        }

        void query(std::string_view name, const std::vector<std::int64_t>& values)
        {
            if (values.empty())
            {
                return;
            }
            std::string joined;
            for (std::size_t i = 0; i < values.size(); i++)
            {
                joined += (i ? "," : "") + std::to_string(values[i]);
            }
            raw_query(name, joined);
        }

        template <typename T>
        void query(std::string_view name, const std::optional<std::vector<T>>& values)
        {
            if (values)
            {
                query(name, *values);
            }
        }

        // The method of the request (GET unless an operation says otherwise) and its body, JSON text.
        void method(std::string value) { m_method = std::move(value); }
        void body(std::string json) { m_body = std::move(json); }
        const std::string& method() const noexcept { return m_method; }
        const std::optional<std::string>& body() const noexcept { return m_body; }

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
        static std::string number_text(double value)
        {
            std::string text = std::to_string(value);
            while (text.find('.') != std::string::npos && (text.back() == '0' || text.back() == '.'))
            {
                bool dot = text.back() == '.';
                text.pop_back();
                if (dot)
                {
                    break;
                }
            }
            return text;
        }

        // name=text, where text is already escaped
        void raw_query(std::string_view name, const std::string& text)
        {
            m_path += m_has_query ? '&' : '?';
            m_has_query = true;
            m_path += name;
            m_path += '=';
            m_path += text;
        }

        std::string m_path;
        std::string m_method = "GET";
        std::optional<std::string> m_body;
        bool m_has_query = false;
        std::vector<std::pair<std::string, std::string>> m_headers;
    };
}
