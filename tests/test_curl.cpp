// The libcurl transport against a mock HTTP server on 127.0.0.1: the request on the wire, the answer, ETag and
// 304, problem details, a timeout and a refused connection.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#include <doctest/doctest.h>

#include <fstream>
#include <sstream>
#include <string>

#include <exponential/client.hpp>

#include "mock_server.hpp"

using namespace exponential;

#if EXPONENTIALCMS_CPP_HAS_CURL

namespace
{
    std::string fixture(const std::string& name)
    {
        std::ifstream in(std::string(EXP_FIXTURES_DIR) + "/" + name, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    mock::Response site(const mock::Request& request)
    {
        mock::Response r;
        r.headers.emplace_back("Content-Type", "application/json");
        r.headers.emplace_back("X-Exponential-Schema", "32822b8b68a6");
        if (request.target == "/api/content/v1/version")
        {
            auto match = request.headers.find("if-none-match");
            if (match != request.headers.end() && match->second == "\"v7\"")
            {
                r.status = 304;
                r.headers.emplace_back("ETag", "\"v7\"");
                return r;
            }
            r.headers.emplace_back("ETag", "\"v7\"");
            r.body = fixture("version.json");
            return r;
        }
        if (request.target.rfind("/api/content/v1/locations/2/children", 0) == 0)
        {
            r.body = fixture("children.json");
            return r;
        }
        if (request.target == "/api/content/v1/editorial/objects/87/drafts" && request.method == "POST")
        {
            r.body = R"({"objectId":87,"version":4,"status":"draft"})";
            return r;
        }
        if (request.target == "/api/content/v1/editorial/objects/87/versions/4/publish" && request.method == "POST")
        {
            r.body = R"({"objectId":87,"version":4,"status":"published"})";
            return r;
        }
        if (request.target == "/api/content/v1/editorial/objects/87/versions/4/discard" && request.method == "POST")
        {
            r.body = R"({"objectId":87,"version":4,"status":"archived"})";
            return r;
        }
        if (request.target == "/api/content/v1/slow")
        {
            r.delay_ms = 1500;
            r.body = "{}";
            return r;
        }
        r.status = 404;
        r.headers[0].second = "application/problem+json";
        r.body = R"({"type":"about:blank","title":"Not found","status":404,"detail":"Nothing at )" + request.target
                 + R"(","code":"not_found"})";
        return r;
    }
}

TEST_CASE("libcurl: an operation against the mock server")
{
    mock::Server server(site);
    Client client{ server.url() };
    client.api_key(std::string("expk_wire")).siteaccess(std::string("site"));

    auto version = client.get_version();
    REQUIRE_MESSAGE(version, (version ? std::string() : version.error().message));
    CHECK(version->kernel == std::string("6.0.15stable"));
    CHECK(version.meta().status == 200);
    CHECK(version.meta().etag == "\"v7\"");
    CHECK(client.served_schema() == "32822b8b68a6");

    auto requests = server.requests();
    REQUIRE(requests.size() == 1);
    const mock::Request& seen = requests[0];
    CHECK(seen.method == "GET");
    CHECK(seen.target == "/api/content/v1/version");
    CHECK(seen.headers.at("authorization") == "Bearer expk_wire");
    CHECK(seen.headers.at("x-siteaccess") == "site");
    CHECK(seen.headers.at("accept") == "application/json");
    CHECK(seen.headers.at("user-agent") == std::string("exponentialcms-client-cpp/") + client_version);

    auto page = client.list_children(2, ListChildrenParams{}.set_limit(2).set_lang("eng-US"));
    REQUIRE(page);
    CHECK(page->items.size() == 2);
    CHECK(server.requests().back().target == "/api/content/v1/locations/2/children?lang=eng-US&limit=2");
}

TEST_CASE("libcurl: a POST with a JSON body, and one without")
{
    mock::Server server(site);
    Client client{ server.url() };
    auto draft = client.editorial_drafts_create(87, EditorialDraftsCreateBody{}.set_from_version(3));
    REQUIRE_MESSAGE(draft, (draft ? std::string() : draft.error().message));
    CHECK(draft->version == 4);
    mock::Request seen = server.requests().back();
    CHECK(seen.method == "POST");
    CHECK(seen.headers.at("content-type") == "application/json");
    CHECK(seen.body == R"({"fromVersion":3})");

    // an optional body the caller leaves out is the empty object
    auto published = client.editorial_drafts_publish(87, 4);
    REQUIRE(published);
    seen = server.requests().back();
    CHECK(seen.method == "POST");
    CHECK(seen.headers.at("content-type") == "application/json");
    CHECK(seen.body == "{}");

    auto discarded = client.editorial_drafts_discard(87, 4);
    REQUIRE(discarded);
    seen = server.requests().back();
    CHECK(seen.method == "POST");
    CHECK(seen.body.empty());
    CHECK(seen.headers.count("content-type") == 0);
}

TEST_CASE("libcurl: If-None-Match and 304")
{
    mock::Server server(site);
    Client client{ server.url() };
    auto first = client.get_version();
    REQUIRE(first);
    auto again = client.get("/version", first.meta().etag);
    REQUIRE(!again);
    CHECK(again.error().kind == ErrorKind::not_modified);
    CHECK(again.meta().status == 304);
    CHECK(again.meta().etag == "\"v7\"");
    CHECK(server.requests().back().headers.at("if-none-match") == "\"v7\"");
}

TEST_CASE("libcurl: a problem")
{
    mock::Server server(site);
    Client client{ server.url() };
    auto missing = client.get_content(999);
    REQUIRE(!missing);
    CHECK(missing.error().kind == ErrorKind::http);
    CHECK(missing.error().status == 404);
    CHECK(missing.error().code == ProblemCode::not_found);
    CHECK(missing.error().detail() == "Nothing at /api/content/v1/content/999");
}

TEST_CASE("libcurl: a timeout, and a refused connection")
{
    std::string refused_url;
    {
        mock::Server server(site);
        Client client{ server.url() };
        client.timeout(std::chrono::milliseconds(300));
        auto slow = client.get("/slow");
        REQUIRE(!slow);
        CHECK(slow.error().kind == ErrorKind::timeout);
        CHECK(slow.error().native_code != 0);
        refused_url = server.url();
    }
    Client client{ refused_url };
    client.timeout(std::chrono::seconds(5));
    auto refused = client.get_version();
    REQUIRE(!refused);
    CHECK(refused.error().kind == ErrorKind::network);
    CHECK(refused.error().status == 0);
}

#endif
