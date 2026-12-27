// The client against a transport of the test's own (no network): the generated decoders on fixtures of the
// contract, the request every operation makes, the answers (ETag, 304, problem details, JSON that is not), Result.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#include <doctest/doctest.h>

#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>

#include <exponential/client.hpp>

using namespace exponential;

namespace
{
    std::string fixture(const std::string& name)
    {
        std::ifstream in(std::string(EXP_FIXTURES_DIR) + "/" + name, std::ios::binary);
        REQUIRE(in.good());
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }

    // Answers every request with the same response, and keeps the requests.
    class FakeTransport : public Transport
    {
    public:
        HttpResponse response;
        std::optional<Error> failure;
        std::vector<HttpRequest> requests;

        Result<HttpResponse> send(const HttpRequest& request) override
        {
            std::lock_guard<std::mutex> guard(lock);
            requests.push_back(request);
            if (failure)
            {
                return Result<HttpResponse>(*failure);
            }
            return Result<HttpResponse>(response);
        }

        const HttpRequest& last() const { return requests.back(); }

    private:
        std::mutex lock;
    };

    HttpResponse answer(int status, std::string body, Headers headers = {})
    {
        HttpResponse r;
        r.status = status;
        r.body = std::move(body);
        r.headers = std::move(headers);
        return r;
    }
}

TEST_CASE("the generated decoders read a page of the contract")
{
    ContentPage page;
    detail::read(nlohmann::json::parse(fixture("children.json")), page);
    CHECK(page.items.size() == 2);
    CHECK(page.total == 3);
    CHECK(page.limit == 2);
    CHECK(page.next_cursor == std::string("ZXhwOjA="));
    REQUIRE(page.links);
    CHECK(!page.links->prev);
    CHECK(page.links->next.value_or("").find("offset=2") != std::string::npos);
    const Content& first = page.items[0];
    const Content& second = page.items[1];
    CHECK(first.id == 87);
    CHECK(first.name == std::string("Fit & Healthy"));
    CHECK(first.languages.size() == 2);
    CHECK(first.languages[1] == "ger-DE");
    REQUIRE(first.location);
    CHECK(first.location->id == 89);
    CHECK(first.location->parent_id == 2);
    CHECK(first.location->hidden == false);
    CHECK(first.fields["title"] == "Fit & Healthy");
    CHECK(!second.location);
    CHECK(!second.owner_id);
    CHECK(!second.published);
    // UTF-8 from \u escapes and a surrogate pair
    CHECK(second.name == std::string("Gr\xC3\xBC\xC3\x9F" "e aus K\xC3\xB6ln \xF0\x9F\x98\x80"));
    CHECK(second.fields["body"]["text"] == "Hello \"Amiga\"\nSecond line");
    CHECK(second.fields["rating"]["average"] == 4.5);
    // a rich text field with a custom tag inside a custom tag
    RichText body;
    detail::read(second.fields["body"], body);
    REQUIRE(body.custom_tags.size() == 1);
    CHECK(body.custom_tags[0].name == std::string("factbox"));
    CHECK(body.custom_tags[0].library == true);
    REQUIRE(body.custom_tags[0].attributes.size() == 1);
    CHECK(body.custom_tags[0].attributes[0].value == std::string("Facts"));
    REQUIRE(body.custom_tags[0].children.size() == 1);
    CHECK(body.custom_tags[0].children[0].name == std::string("note"));
    CHECK(!body.custom_tags[0].children[0].tag);
    CHECK(body.custom_tags[0].children[0].text == std::string("Nested"));
    CHECK(first.raw.is_object());
}

TEST_CASE("the generated decoders read the version, and are lenient")
{
    Version v;
    detail::read(nlohmann::json::parse(fixture("version.json")), v);
    CHECK(v.api == 1);
    REQUIRE(v.api_versions.size() == 1);
    CHECK(v.api_versions[0] == 1);
    REQUIRE(v.openapi);
    CHECK(v.openapi->hash == std::string("89e87004e090"));
    REQUIRE(v.graphql);
    CHECK(v.graphql->enabled == true);
    CHECK(v.kernel == std::string("6.0.15stable"));
    CHECK(v.classes == 95);

    Version odd;
    detail::read(nlohmann::json::parse(R"({"api":"one","classes":3.0,"kernel":7,"apiVersions":[1,"x",2],"openapi":null})"),
                 odd);
    CHECK(!odd.api);
    CHECK(odd.classes == 3);
    CHECK(!odd.kernel);
    CHECK(odd.api_versions == std::vector<std::int64_t>{ 1, 2 });
    CHECK(!odd.openapi);
}

TEST_CASE("the base address")
{
    auto fake = std::make_shared<FakeTransport>();
    CHECK(Client("https://www.example.com:8443/", fake).base_url() == "https://www.example.com:8443/api/content/v1");
    CHECK(Client("http://www.example.com/api/content/v2", fake).base_url() == "http://www.example.com/api/content/v2");
    CHECK(Client("https://www.example.com/sub", fake).base_url() == "https://www.example.com/sub/api/content/v1");
    CHECK_THROWS_AS(Client("ftp://www.example.com", fake), std::invalid_argument);
    CHECK_THROWS_AS(Client("https://", fake), std::invalid_argument);
    CHECK_THROWS_AS(Client("https://www.example.com/?a=b", fake), std::invalid_argument);
    auto made = Client::create("www.example.com", fake);
    REQUIRE(!made);
    CHECK(made.error().kind == ErrorKind::invalid_argument);
    auto good = Client::create("https://www.example.com", fake);
    REQUIRE(good);
    CHECK(good->base_url() == "https://www.example.com/api/content/v1");
}

TEST_CASE("an operation: the request, the decoded answer and its metadata")
{
    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(200, fixture("version.json"),
                            { { "etag", "\"v1\"" }, { "X-Exponential-Schema", "da5fb4df49c5" },
                              { "X-Exponential-Cache-Tags", "exp-version" } });
    Client client{ "https://www.example.com", fake };
    client.api_key(std::string("expk_test")).siteaccess(std::string("site")).timeout(std::chrono::seconds(5));

    auto version = client.get_version();
    REQUIRE(version);
    CHECK(version->kernel == std::string("6.0.15stable"));
    CHECK(version.value().classes == 95);
    CHECK(version.meta().status == 200);
    CHECK(version.meta().etag == "\"v1\"");
    CHECK(version.meta().schema == "da5fb4df49c5");
    CHECK(version.meta().cache_tags == "exp-version");
    CHECK(client.served_schema() == "da5fb4df49c5");

    const HttpRequest& request = fake->last();
    CHECK(request.method == "GET");
    CHECK(request.url == "https://www.example.com/api/content/v1/version");
    CHECK(request.timeout == std::chrono::seconds(5));
    CHECK(request.verify_certificates);
    CHECK(find_header(request.headers, "accept") == std::string("application/json"));
    CHECK(find_header(request.headers, "Authorization") == std::string("Bearer expk_test"));
    CHECK(find_header(request.headers, "X-Siteaccess") == std::string("site"));
    CHECK(find_header(request.headers, "User-Agent") == std::string("exponentialcms-client-cpp/") + client_version);
    CHECK(!find_header(request.headers, "If-None-Match"));

    client.api_key(std::nullopt);
    (void) client.get_version();
    CHECK(!find_header(fake->last().headers, "Authorization"));
}

TEST_CASE("path and query parameters, escaped")
{
    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(200, fixture("children.json"));
    Client client{ "https://www.example.com", fake };

    auto page = client.list_children(2, ListChildrenParams{}.set_limit(20).set_sort("NAME").set_order("ASC"));
    REQUIRE(page);
    CHECK(page->items.size() == 2);
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/locations/2/children?limit=20&sort=NAME&order=ASC");

    (void) client.search("caf\xC3\xA9 & tea/x", SearchParams{}.set_limit(10));
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/search?q=caf%C3%A9%20%26%20tea%2Fx&limit=10");

    SearchParams params;
    params.class_ = "article,blog_post";
    params.parent_location_id = 89;
    (void) client.search("x", params);
    CHECK(fake->last().url
          == "https://www.example.com/api/content/v1/search?q=x&class=article%2Cblog_post&parentLocationId=89");

    (void) client.get_content_by_remote_id("a b/c");
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/content/remote/a%20b%2Fc");

    // the alias as urlAlias and as the deprecated path: kernels before the 6.0.15 contract know only path
    (void) client.resolve("/About Us", ResolvePathParams{}.set_lang("ger-DE"));
    CHECK(fake->last().url
          == "https://www.example.com/api/content/v1/resolve?urlAlias=%2FAbout%20Us&path=%2FAbout%20Us&lang=ger-DE");

    // a list, comma separated, each value escaped
    (void) client.access_check({ "content/read", "content/edit" });
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/access/check?functions=content%2Fread,content%2Fedit");
    (void) client.access_capabilities({ 2, 43 });
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/access/capabilities?nodeIds=2,43");

    (void) client.get_class("article");
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/classes/article");
}

TEST_CASE("POST, PUT, PATCH and DELETE: the method and the JSON body")
{
    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(200, R"({"objectId":87,"version":4,"status":"draft","mine":true,"languages":["eng-GB"]})");
    Client client{ "https://www.example.com", fake };

    auto draft = client.editorial_drafts_create(87, EditorialDraftsCreateBody{}.set_from_version(3).set_language("eng-GB"));
    REQUIRE(draft);
    CHECK(draft->version == 4);
    CHECK(draft->status == std::string("draft"));
    CHECK(fake->last().method == "POST");
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/editorial/objects/87/drafts");
    CHECK(find_header(fake->last().headers, "Content-Type") == std::string("application/json"));
    REQUIRE(fake->last().body);
    CHECK(nlohmann::json::parse(*fake->last().body) == nlohmann::json{ { "fromVersion", 3 }, { "language", "eng-GB" } });

    // a member that is not set is not written
    (void) client.editorial_drafts_create(87);
    REQUIRE(fake->last().body);
    CHECK(*fake->last().body == "{}");

    // an optional body the caller leaves out is the empty object
    fake->response = answer(200, R"({"objectId":87,"version":4,"status":"published"})");
    auto published = client.editorial_drafts_publish(87, 4);
    REQUIRE(published);
    CHECK(fake->last().method == "POST");
    REQUIRE(fake->last().body);
    CHECK(*fake->last().body == "{}");

    // an operation without a request body sends none
    fake->response = answer(200, R"({"objectId":87,"version":4,"status":"archived"})");
    auto discarded = client.editorial_drafts_discard(87, 4);
    REQUIRE(discarded);
    CHECK(fake->last().method == "POST");
    CHECK(!fake->last().body);

    fake->response = answer(200, R"({"contentId":87})");
    (void) client.editorial_translation_remove(87, "ger-DE");
    CHECK(fake->last().method == "DELETE");
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/editorial/objects/87/translations/ger-DE");

    // a problem of a POST: 403, typed
    fake->response = answer(403, R"({"type":"about:blank","title":"Forbidden","status":403,"code":"forbidden"})");
    auto refused = client.editorial_lock_acquire(87, EditorialLockAcquireBody{}.set_language("eng-GB"));
    REQUIRE(!refused);
    CHECK(refused.error().status == 403);
    CHECK(refused.error().code == ProblemCode::forbidden);

    (void) client.request("PATCH", "/anything", nlohmann::json{ { "a", 1 } });
    CHECK(fake->last().method == "PATCH");
    CHECK(fake->last().body == std::string(R"({"a":1})"));
}

TEST_CASE("ETag and If-None-Match: 304 is not_modified")
{
    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(304, "", { { "ETag", "\"abc\"" } });
    Client client{ "https://www.example.com", fake };

    auto content = client.get_content(87, GetContentParams{}.set_if_none_match("\"abc\""));
    CHECK(find_header(fake->last().headers, "If-None-Match") == std::string("\"abc\""));
    REQUIRE(!content);
    CHECK(content.error().kind == ErrorKind::not_modified);
    CHECK(content.error().is_not_modified());
    CHECK(content.error().status == 304);
    CHECK(content.meta().status == 304);
    CHECK(content.meta().etag == "\"abc\"");

    auto raw = client.get("/content/87", std::string("\"abc\""));
    CHECK(fake->last().url == "https://www.example.com/api/content/v1/content/87");
    CHECK(find_header(fake->last().headers, "If-None-Match") == std::string("\"abc\""));
    CHECK(!raw);
    CHECK(raw.error().is_not_modified());
}

TEST_CASE("problem details are typed errors")
{
    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(404,
                            R"({"type":"https://www.example.com/problems/not_found","title":"Not found","status":404,)"
                            R"("detail":"No content 999.","code":"not_found","requestId":"r-1"})",
                            { { "Content-Type", "application/problem+json" } });
    Client client{ "https://www.example.com", fake };

    auto content = client.get_content(999);
    REQUIRE(!content);
    const Error& e = content.error();
    CHECK(e.kind == ErrorKind::http);
    CHECK(e.status == 404);
    CHECK(e.code == ProblemCode::not_found);
    CHECK(e.title() == "Not found");
    CHECK(e.detail() == "No content 999.");
    REQUIRE(e.problem);
    CHECK(e.problem->request_id == std::string("r-1"));
    CHECK(e.message == "HTTP 404: Not found - No content 999.");
    CHECK_THROWS_AS((void) content.value(), BadResultAccess);
    try
    {
        (void) content.value();
    }
    catch (const BadResultAccess& thrown)
    {
        CHECK(thrown.error().status == 404);
    }

    fake->response = answer(429, R"({"type":"about:blank","title":"Too many","status":429,"code":"rate_limited"})",
                            { { "Retry-After", "30" } });
    auto limited = client.get_version();
    REQUIRE(!limited);
    CHECK(limited.error().code == ProblemCode::rate_limited);
    CHECK(limited.meta().retry_after == "30");

    fake->response = answer(500, "<html>oops</html>");
    auto broken = client.get_version();
    REQUIRE(!broken);
    CHECK(broken.error().kind == ErrorKind::http);
    CHECK(broken.error().status == 500);
    CHECK(!broken.error().problem);
    CHECK(broken.error().code == ProblemCode::unknown);
    CHECK(broken.error().message == "HTTP 500");

    CHECK(problem_code("forbidden") == ProblemCode::forbidden);
    CHECK(problem_code("something new") == ProblemCode::unknown);
    CHECK(std::string(to_string(ProblemCode::rate_limited)) == "rate_limited");
}

TEST_CASE("answers that are not the JSON of the contract, and transport failures")
{
    auto fake = std::make_shared<FakeTransport>();
    Client client{ "https://www.example.com", fake };

    fake->response = answer(200, "not json");
    auto a = client.get_version();
    REQUIRE(!a);
    CHECK(a.error().kind == ErrorKind::decode);

    fake->response = answer(200, "[1,2]");
    auto b = client.get_version();
    REQUIRE(!b);
    CHECK(b.error().kind == ErrorKind::decode);
    auto c = client.get("/version");
    REQUIRE(c);
    CHECK(c->is_array());

    fake->response = answer(200, R"({"openapi":"3.1.0"})");
    auto document = client.get_open_api_document();
    REQUIRE(document);
    CHECK((*document)["openapi"] == "3.1.0");

    Error down;
    down.kind = ErrorKind::timeout;
    down.message = "too slow";
    fake->failure = down;
    auto d = client.get_version();
    REQUIRE(!d);
    CHECK(d.error().kind == ErrorKind::timeout);
    CHECK(d.error().status == 0);
    CHECK(d.error().message.find("too slow") != std::string::npos);
    CHECK(d.meta().status == 0);
}

TEST_CASE("Result, and run_async")
{
    Result<int> good(3);
    CHECK(good.has_value());
    CHECK(*good == 3);
    CHECK(good.value_or(4) == 3);
    Error e;
    e.kind = ErrorKind::network;
    e.message = "down";
    Result<int> bad(e);
    CHECK(!bad);
    CHECK(bad.value_or(4) == 4);
    CHECK(std::string(to_string(bad.error().kind)) == "network");

    auto fake = std::make_shared<FakeTransport>();
    fake->response = answer(200, fixture("version.json"));
    Client client{ "https://www.example.com", fake };
    auto first = run_async([client] { return client.get_version(); });
    auto second = run_async([client] { return client.get_version(); });
    auto one = first.get();
    auto two = second.get();
    CHECK(one);
    CHECK(two);
    CHECK(fake->requests.size() == 2);
}
