// An installed copy builds and links (CMake package, pkg-config, vcpkg): a client is made, its base address read and
// an operation answered by a transport of its own (no network).
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#include <cstdio>
#include <memory>

#include <exponential/client.hpp>

namespace
{
    class Canned : public exponential::Transport
    {
    public:
        exponential::Result<exponential::HttpResponse> send(const exponential::HttpRequest&) override
        {
            exponential::HttpResponse response;
            response.status = 200;
            response.body = R"({"api":1,"kernel":"6.0.15"})";
            return exponential::Result<exponential::HttpResponse>(response);
        }
    };
}

int main()
{
    exponential::Client client{ "https://www.example.com", std::make_shared<Canned>() };
    auto version = client.get_version();
    bool ok = client.base_url() == "https://www.example.com/api/content/v1" && version && version->api == 1;
    std::printf("%s the installed client %s works (contract %s, libcurl %d)\n", ok ? "PASS" : "FAIL",
                exponential::client_version, exponential::schema_hash, EXPONENTIALCMS_CPP_HAS_CURL);
    return ok ? 0 : 1;
}
