// client.hpp - the Exponential content REST API client for standard C++ (C++17, 20 and 23).
//
//     #include <exponential/client.hpp>
//
//     exponential::Client client{ "https://www.example.com" };
//     auto page = client.list_children(2, exponential::ListChildrenParams{}.set_limit(20));
//     if (!page)
//     {
//         std::cerr << page.error().message << '\n';   // page.error().status, .code, .problem ...
//         return 1;
//     }
//     for (const exponential::Content& item : page->items) { ... item.name.value_or("") ... }
//
// The value types and the operations are generated from the kernel's contract (types.hpp, operations.hpp). Every
// operation is synchronous and returns a Result<T>: the value or an Error, with the metadata of the answer
// (meta(): status, ETag, schema hash). Nothing throws but the constructor (an address that is not http(s)) and
// Result::value() on an error. run_async() runs any of them on a thread of its own.
//
// A Client is a reference to shared state: copies share the transport and the settings, and it may be used from
// several threads at once.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <chrono>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include <nlohmann/json.hpp>

#include "exponential/detail/call.hpp"
#include "exponential/operations.hpp"
#include "exponential/result.hpp"
#include "exponential/transport.hpp"
#include "exponential/types.hpp"
#include "exponential/version.hpp"

namespace exponential
{
    class Client : public detail::Operations
    {
    public:
        // base_url: "https://www.example.com" or a full ".../api/content/v1". Throws std::invalid_argument when it
        // is not an http:// or https:// address with a host. transport: nullptr for the libcurl transport.
        explicit Client(std::string_view base_url, std::shared_ptr<Transport> transport = nullptr);

        // The same without an exception: the client, or an Error of kind invalid_argument.
        static Result<Client> create(std::string_view base_url, std::shared_ptr<Transport> transport = nullptr);

        // The API root every path is relative to (https://www.example.com/api/content/v1).
        const std::string& base_url() const noexcept;

        // An API key (expk_...) or OAuth2 access token, sent as Authorization: Bearer; nullopt: anonymous.
        Client& api_key(std::optional<std::string> key);

        // The siteaccess, sent as X-Siteaccess; nullopt: the one the host chooses.
        Client& siteaccess(std::optional<std::string> siteaccess);

        // How long a request may take in all (default 30 seconds).
        Client& timeout(std::chrono::milliseconds timeout);

        // false accepts any certificate: only for a test installation with a self-signed one.
        Client& verify_certificates(bool verify);

        // The User-Agent (default exponentialcms-client-cpp/<version>).
        Client& user_agent(std::string user_agent);

        // The X-Exponential-Schema of the last answer; when it differs from exponential::schema_hash, the site serves
        // a newer contract and the client can be regenerated.
        std::string served_schema() const;

        // A GET of any path (with its query) relative to the API root ("/version"): the parsed JSON of a 2xx answer.
        // if_none_match is sent as If-None-Match.
        Result<nlohmann::json> get(std::string_view path_and_query,
                                   std::optional<std::string> if_none_match = std::nullopt) const;

        // Any request relative to the API root: method ("POST", "PUT", "PATCH", "DELETE", "GET"), path with its
        // query, and a JSON body (sent as application/json); the parsed JSON of a 2xx answer.
        Result<nlohmann::json> request(std::string_view method, std::string_view path_and_query,
                                       std::optional<nlohmann::json> body = std::nullopt) const;

        // Resolves a URL alias ("/About") to its content. The alias is sent as urlAlias and as the deprecated path:
        // a kernel before the 6.0.15 contract knows only path, a current one takes urlAlias when both are sent.
        Result<Content> resolve(std::string_view alias, ResolvePathParams params = {}) const;

    protected:
        Result<nlohmann::json> perform(const detail::Call& call) const override;

    private:
        struct State;
        std::shared_ptr<State> m;
    };

    // Runs f (an operation in a lambda) on a thread of its own: client.get_version() as a std::future.
    //
    //     auto future = exponential::run_async([client] { return client.get_version(); });
    //     auto version = future.get();
    template <typename F>
    auto run_async(F&& f) -> std::future<std::invoke_result_t<std::decay_t<F>>>
    {
        return std::async(std::launch::async, std::forward<F>(f));
    }
}
