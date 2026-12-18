// transport.hpp - the HTTP layer under the client: exponential::Transport, and the libcurl transport that is the
// default (make_curl_transport(), when the library is built with libcurl).
//
// A transport sends one request and gives back the answer, whatever its status; the client does the rest (the
// headers, the status, the problem details, the JSON). To use another HTTP stack (an application's own, Boost.Beast,
// a test double), derive from Transport and pass it to the Client. send() may be called from several threads at once.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "exponential/result.hpp"
#include "exponential/version.hpp"

namespace exponential
{
    using Headers = std::vector<std::pair<std::string, std::string>>;

    // The value of a header in a list, matched without regard to case.
    std::optional<std::string> find_header(const Headers& headers, std::string_view name);

    struct HttpRequest
    {
        std::string method = "GET";
        std::string url;                         // the full address, with the query
        Headers headers;                         // Accept, User-Agent, Authorization, X-Siteaccess, If-None-Match ...
        std::optional<std::string> body;         // the JSON body of a POST, PUT, PATCH or DELETE (Content-Type in headers)
        std::chrono::milliseconds timeout{ 30000 };   // for the whole request
        bool verify_certificates = true;
    };

    struct HttpResponse
    {
        int status = 0;
        Headers headers;   // of the final answer (after redirects), names as the server sent them
        std::string body;

        std::optional<std::string> header(std::string_view name) const { return find_header(headers, name); }
    };

    class Transport
    {
    public:
        virtual ~Transport() = default;

        // Sends a request. An answer of any status is a value; an error is only for no answer, with ErrorKind
        // network, timeout or tls (or invalid_argument), its message and native_code.
        virtual Result<HttpResponse> send(const HttpRequest& request) = 0;
    };

#if EXPONENTIALCMS_CPP_HAS_CURL
    // The transport on libcurl: one easy handle per request, redirects followed (at most 5), compressed answers
    // accepted, proxies from the environment (http_proxy, https_proxy, no_proxy), the system's certificate store.
    std::shared_ptr<Transport> make_curl_transport();
#endif
}
