// expcat - read an Exponential installation from the command line, with the standard C++ client.
//
//   expcat <url> version
//   expcat <url> content <id>
//   expcat <url> location <id>
//   expcat <url> children <location id> [limit]
//   expcat <url> search <text> [limit]
//   expcat <url> resolve <path>
//   expcat <url> classes
//   expcat <url> class <identifier>
//   expcat <url> get <path>              the JSON of any path below /api/content/v1
//
// The environment variables EXP_API_KEY and EXP_SITEACCESS add an API key and a siteaccess, as in the expcat of the
// C clients; EXP_INSECURE=1 accepts any certificate (a test installation only). The exit status is 0 on success,
// 1 when the request failed and 2 for a wrong command line.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS   // std::getenv
#endif
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <string>

#include <exponential/client.hpp>

using namespace exponential;

namespace
{
    std::string text(const std::optional<std::string>& value)
    {
        return value.value_or("");
    }

    long long number(const std::optional<std::int64_t>& value)
    {
        return value ? static_cast<long long>(*value) : -1;
    }

    const char* env(const char* name)
    {
        const char* value = std::getenv(name);
        return value && *value ? value : nullptr;
    }

    long long to_number(const char* text, long long fallback)
    {
        try
        {
            return std::stoll(text);
        }
        catch (const std::exception&)
        {
            return fallback;
        }
    }

    template <typename T>
    int fail(const Result<T>& result)
    {
        const Error& e = result.error();
        std::cerr << "expcat: " << e.message;
        if (e.problem && e.problem->request_id)
        {
            std::cerr << " (request " << *e.problem->request_id << ")";
        }
        std::cerr << '\n';
        return 1;
    }

    void print_content(const Content& c)
    {
        std::cout << text(c.name) << "\n  id " << number(c.id) << ", class " << text(c.class_identifier);
        if (c.location)
        {
            std::cout << ", location " << number(c.location->id) << " (parent " << number(c.location->parent_id) << ")";
        }
        std::cout << "\n  " << text(c.url) << '\n';
        if (!c.fields.is_object())
        {
            return;
        }
        for (const auto& [name, value] : c.fields.items())
        {
            std::string shown;
            if (value.is_string())
            {
                shown = value.get<std::string>();
            }
            else if (value.is_object() && value.contains("text") && value["text"].is_string())
            {
                shown = value["text"].get<std::string>();   // a rich text field
            }
            if (!shown.empty())
            {
                std::cout << "  " << name << ": " << shown << '\n';
            }
        }
    }

    void print_page(const ContentPage& page)
    {
        for (const auto& c : page.items)
        {
            long long id = c.location ? number(c.location->id) : number(c.main_location_id);
            std::printf("%6lld  %-20.20s %s\n", id, text(c.class_identifier).c_str(), text(c.name).c_str());
        }
        std::printf("%zu of %lld\n", page.items.size(), number(page.total));
    }

    int usage()
    {
        std::fprintf(stderr,
                     "expcat %s (contract %s)\n"
                     "usage: expcat <url> version | content <id> | location <id> | children <id> [limit]\n"
                     "                    | search <text> [limit] | resolve <path> | classes | class <identifier>\n"
                     "                    | get <path>\n",
                     client_version, schema_hash);
        return 2;
    }
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        return usage();
    }
    auto made = Client::create(argv[1]);
    if (!made)
    {
        std::cerr << "expcat: " << made.error().message << '\n';
        return 2;
    }
    Client client = *made;
    if (const char* key = env("EXP_API_KEY"))
    {
        client.api_key(std::string(key));
    }
    if (const char* siteaccess = env("EXP_SITEACCESS"))
    {
        client.siteaccess(std::string(siteaccess));
    }
    if (const char* insecure = env("EXP_INSECURE"))
    {
        client.verify_certificates(std::string(insecure) != "1");
    }

    std::string command = argv[2];
    const char* argument = argc > 3 ? argv[3] : nullptr;
    long long limit = argc > 4 ? to_number(argv[4], 25) : 25;

    if (command == "version")
    {
        auto v = client.get_version();
        if (!v)
        {
            return fail(v);
        }
        std::printf("kernel %s, API %lld, siteaccess %s, %lld classes\n", text(v->kernel).c_str(), number(v->api),
                    text(v->siteaccess).c_str(), number(v->classes));
        std::printf("contract %s (this client: %s), ETag %s\n", text(v->schema_hash).c_str(), schema_hash,
                    v.meta().etag.c_str());
        return 0;
    }
    if ((command == "content" || command == "location") && argument)
    {
        auto c = command == "content" ? client.get_content(to_number(argument, 0))
                                      : client.get_location(to_number(argument, 0));
        if (!c)
        {
            return fail(c);
        }
        print_content(*c);
        return 0;
    }
    if (command == "children" && argument)
    {
        auto page = client.list_children(to_number(argument, 0), ListChildrenParams{}.set_limit(limit));
        if (!page)
        {
            return fail(page);
        }
        print_page(*page);
        return 0;
    }
    if (command == "search" && argument)
    {
        auto page = client.search(argument, SearchParams{}.set_limit(limit));
        if (!page)
        {
            return fail(page);
        }
        print_page(*page);
        return 0;
    }
    if (command == "resolve" && argument)
    {
        auto c = client.resolve_path(argument);
        if (!c)
        {
            return fail(c);
        }
        print_content(*c);
        return 0;
    }
    if (command == "classes")
    {
        auto list = client.list_classes();
        if (!list)
        {
            return fail(list);
        }
        std::cout << list->raw.dump(2) << '\n';
        return 0;
    }
    if (command == "class" && argument)
    {
        auto c = client.get_class(argument);
        if (!c)
        {
            return fail(c);
        }
        std::cout << c->raw.dump(2) << '\n';
        return 0;
    }
    if (command == "get" && argument)
    {
        auto json = client.get(argument);
        if (!json)
        {
            return fail(json);
        }
        std::cout << json->dump(2) << '\n';
        return 0;
    }
    return usage();
}
