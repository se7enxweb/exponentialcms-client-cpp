// client.cpp - exponential::Client: the settings, the request of an operation and the reading of its answer.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#include "exponential/client.hpp"

#include <cctype>
#include <mutex>
#include <stdexcept>

#include "json_read.hpp"

namespace exponential
{
    const char* to_string(ErrorKind kind) noexcept
    {
        switch (kind)
        {
        case ErrorKind::invalid_argument:
            return "invalid_argument";
        case ErrorKind::network:
            return "network";
        case ErrorKind::timeout:
            return "timeout";
        case ErrorKind::tls:
            return "tls";
        case ErrorKind::not_modified:
            return "not_modified";
        case ErrorKind::http:
            return "http";
        case ErrorKind::decode:
            return "decode";
        }
        return "unknown";
    }

    std::optional<std::string> find_header(const Headers& headers, std::string_view name)
    {
        for (const auto& [key, value] : headers)
        {
            if (key.size() != name.size())
            {
                continue;
            }
            bool same = true;
            for (std::size_t i = 0; i < key.size() && same; i++)
            {
                same = std::tolower(static_cast<unsigned char>(key[i]))
                       == std::tolower(static_cast<unsigned char>(name[i]));
            }
            if (same)
            {
                return value;
            }
        }
        return std::nullopt;
    }

    namespace
    {
        bool starts_with(std::string_view text, std::string_view prefix)
        {
            return text.substr(0, prefix.size()) == prefix;
        }

        // ".../api/content/v<digits>"
        bool ends_with_api_root(const std::string& url)
        {
            std::size_t at = url.rfind("/api/content/v");
            if (at == std::string::npos || at + 14 >= url.size())
            {
                return false;
            }
            for (std::size_t i = at + 14; i < url.size(); i++)
            {
                if (url[i] < '0' || url[i] > '9')
                {
                    return false;
                }
            }
            return true;
        }

        // The API root of an address, or an empty string and the reason.
        std::string api_root(std::string_view base_url, std::string& why)
        {
            std::string url{ base_url };
            if (!starts_with(url, "https://") && !starts_with(url, "http://"))
            {
                why = "not an http:// or https:// address";
                return {};
            }
            std::size_t host = url.find("://") + 3;
            if (host >= url.size() || url[host] == '/' || url[host] == ':' || url[host] == '?' || url[host] == '#')
            {
                why = "the address has no host";
                return {};
            }
            for (char c : url)
            {
                if (static_cast<unsigned char>(c) <= 0x20 || c == '?' || c == '#')
                {
                    why = "the address has a space, a control character, a query or a fragment";
                    return {};
                }
            }
            while (!url.empty() && url.back() == '/')
            {
                url.pop_back();
            }
            if (!ends_with_api_root(url))
            {
                url += "/api/content/v1";
            }
            return url;
        }

        Error invalid(std::string message)
        {
            Error error;
            error.kind = ErrorKind::invalid_argument;
            error.message = std::move(message);
            return error;
        }
    }

    struct Client::State
    {
        mutable std::mutex lock;
        std::string base;
        std::shared_ptr<Transport> transport;
        std::optional<std::string> api_key;
        std::optional<std::string> siteaccess;
        std::chrono::milliseconds timeout{ std::chrono::seconds(30) };
        bool verify = true;
        std::string user_agent = std::string("exponentialcms-client-cpp/") + client_version;
        std::string served_schema;
    };

    Client::Client(std::string_view base_url, std::shared_ptr<Transport> transport) : m(std::make_shared<State>())
    {
        std::string why;
        m->base = api_root(base_url, why);
        if (m->base.empty())
        {
            throw std::invalid_argument(why);
        }
#if EXPONENTIALCMS_CPP_HAS_CURL
        m->transport = transport ? std::move(transport) : make_curl_transport();
#else
        m->transport = std::move(transport);
#endif
    }

    Result<Client> Client::create(std::string_view base_url, std::shared_ptr<Transport> transport)
    {
        std::string why;
        if (api_root(base_url, why).empty())
        {
            return Result<Client>(invalid(why));
        }
        return Result<Client>(Client(base_url, std::move(transport)));
    }

    const std::string& Client::base_url() const noexcept
    {
        return m->base;   // never changes after the constructor
    }

    Client& Client::api_key(std::optional<std::string> key)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        m->api_key = std::move(key);
        return *this;
    }

    Client& Client::siteaccess(std::optional<std::string> siteaccess)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        m->siteaccess = std::move(siteaccess);
        return *this;
    }

    Client& Client::timeout(std::chrono::milliseconds timeout)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        m->timeout = timeout.count() > 0 ? timeout : std::chrono::milliseconds(std::chrono::seconds(30));
        return *this;
    }

    Client& Client::verify_certificates(bool verify)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        m->verify = verify;
        return *this;
    }

    Client& Client::user_agent(std::string user_agent)
    {
        std::lock_guard<std::mutex> guard(m->lock);
        m->user_agent = std::move(user_agent);
        return *this;
    }

    std::string Client::served_schema() const
    {
        std::lock_guard<std::mutex> guard(m->lock);
        return m->served_schema;
    }

    Result<nlohmann::json> Client::get(std::string_view path_and_query, std::optional<std::string> if_none_match) const
    {
        std::string path{ path_and_query };
        if (path.empty() || path[0] != '/')
        {
            path.insert(path.begin(), '/');
        }
        detail::Call call{ std::move(path) };
        call.header("If-None-Match", if_none_match);
        return perform(call);
    }

    Result<Content> Client::resolve(std::string_view alias, ResolvePathParams params) const
    {
        // urlAlias for a current kernel, path for one before the 6.0.15 contract: urlAlias wins when both are sent
        params.url_alias = std::string{ alias };
        params.path = std::string{ alias };
        return resolve_path(params);
    }

    Result<nlohmann::json> Client::request(std::string_view method, std::string_view path_and_query,
                                           std::optional<nlohmann::json> body) const
    {
        std::string path{ path_and_query };
        if (path.empty() || path[0] != '/')
        {
            path.insert(path.begin(), '/');
        }
        detail::Call call{ std::move(path) };
        call.method(std::string{ method });
        if (body)
        {
            call.body(body->dump());
        }
        return perform(call);
    }

    Result<nlohmann::json> Client::perform(const detail::Call& call) const
    {
        HttpRequest request;
        std::shared_ptr<Transport> transport;
        {
            std::lock_guard<std::mutex> guard(m->lock);
            transport = m->transport;
            request.method = call.method();
            request.body = call.body();
            request.url = m->base + call.path();
            request.timeout = m->timeout;
            request.verify_certificates = m->verify;
            request.headers.emplace_back("Accept", "application/json");
            request.headers.emplace_back("User-Agent", m->user_agent);
            if (m->api_key && !m->api_key->empty())
            {
                request.headers.emplace_back("Authorization", "Bearer " + *m->api_key);
            }
            if (m->siteaccess && !m->siteaccess->empty())
            {
                request.headers.emplace_back("X-Siteaccess", *m->siteaccess);
            }
        }
        if (request.body)
        {
            request.headers.emplace_back("Content-Type", "application/json");
        }
        else if (request.method != "GET")
        {
            request.headers.emplace_back("Content-Type", "");   // no body: no Content-Type
        }
        for (const auto& header : call.headers())
        {
            request.headers.push_back(header);
        }
        if (!transport)
        {
            return Result<nlohmann::json>(
                invalid("no transport: the library was built without libcurl, and the Client was given none"));
        }

        Result<HttpResponse> sent = transport->send(request);
        if (!sent)
        {
            Error error = std::move(sent).error();
            error.message = "the request to " + request.url + " failed: " + error.message;
            return Result<nlohmann::json>(std::move(error));
        }
        HttpResponse& response = *sent;

        ResponseMeta meta;
        meta.status = response.status;
        meta.etag = response.header("ETag").value_or("");
        meta.schema = response.header("X-Exponential-Schema").value_or("");
        meta.cache_tags = response.header("X-Exponential-Cache-Tags").value_or("");
        meta.retry_after = response.header("Retry-After").value_or("");
        {
            std::lock_guard<std::mutex> guard(m->lock);
            m->served_schema = meta.schema;
        }

        if (response.status == 304)
        {
            Error error;
            error.kind = ErrorKind::not_modified;
            error.status = 304;
            error.message = "not modified: the ETag sent as If-None-Match is current";
            return Result<nlohmann::json>(std::move(error), std::move(meta));
        }

        nlohmann::json value = nlohmann::json::parse(response.body, nullptr, false);
        bool parsed = !value.is_discarded();
        if (response.status < 200 || response.status >= 300)
        {
            // an RFC 9457 problem: its title and detail are the message
            Error error;
            error.kind = ErrorKind::http;
            error.status = response.status;
            if (parsed && value.is_object())
            {
                Problem problem;
                detail::read(value, problem);
                error.code = problem.code ? problem_code(*problem.code) : ProblemCode::unknown;
                error.problem = std::move(problem);
            }
            error.message = "HTTP " + std::to_string(response.status);
            if (!error.title().empty())
            {
                error.message += ": " + error.title();
            }
            if (!error.detail().empty())
            {
                error.message += " - " + error.detail();
            }
            return Result<nlohmann::json>(std::move(error), std::move(meta));
        }
        if (!parsed)
        {
            Error error;
            error.kind = ErrorKind::decode;
            error.status = response.status;
            error.message = "the answer is not JSON";
            return Result<nlohmann::json>(std::move(error), std::move(meta));
        }
        return Result<nlohmann::json>(std::move(value), std::move(meta));
    }
}
