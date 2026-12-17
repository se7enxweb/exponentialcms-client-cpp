# exponentialcms-client-cpp

The standard C++ client of the [Exponential](https://github.com/se7enxweb/exponential) content REST API
(`/api/content/v1`): a library in plain ISO C++17 (it builds as C++17, 20 and 23) for Linux, macOS, Windows and
anything else with a C++17 compiler, with no Qt, no WinRT and no framework. HTTP goes through a small transport
interface whose default is the C API of libcurl; JSON is nlohmann/json. It builds with CMake and installs as a CMake
package (`find_package(ExponentialCMSCpp)`) and a pkg-config module, with a vcpkg port and a Conan recipe; `expcat`
is a command line example.

It is generated from the kernel's headless contract: the OpenAPI 3.1 document every installation serves at
`/api/openapi.json` and the kernel keeps as `share/api/exponential-core.openapi.json` (copied to `schema/`, with
its source commit and schema hash in `schema/SOURCE.json`). `scripts/generate.py` writes
`include/exponential/types.hpp`, `include/exponential/operations.hpp` and `src/api.cpp`: a struct and a decoder per
object schema, a member function per operation. It walks the contract the way the generators of the
[C](https://github.com/se7enxweb/exponentialcms-client-c), [Qt](https://github.com/se7enxweb/exponentialcms-client-qt)
and [C++/WinRT](https://github.com/se7enxweb/exponentialcms-client-cppwinrt) clients do, so the types have the same
names and fields. The client, the transports and the result type are written by hand.

## Getting started

```cpp
#include <exponential/client.hpp>
#include <iostream>

int main()
{
    exponential::Client client{ "https://www.example.com" };
    auto page = client.list_children(2, exponential::ListChildrenParams{}.set_limit(20));
    if (!page)
    {
        std::cerr << page.error().message << '\n';
        return 1;
    }
    for (const exponential::Content& item : page->items)
    {
        // item.name, item.class_identifier, item.location->id, item.fields (the class's fields as JSON) ...
        std::cout << item.name.value_or("") << '\n';
    }
}
```

- The operations: `get_version`, `get_content`, `get_content_by_remote_id`, `get_location`, `list_children`,
  `search`, `resolve_path`, `list_classes`, `get_class`, `get_open_api_document`, and `get(path)` for any other
  path. Path parameters and required query parameters are arguments; the optional ones are a `<Operation>Params`
  struct with a chainable `set_<name>()` per member (or set the `std::optional` members directly).
- Every operation is synchronous and returns an `exponential::Result<T>`: the value or an `exponential::Error`. It
  has the interface of C++23's `std::expected<T, Error>` (`has_value()`, `value()`, `error()`, `value_or()`, `*`,
  `->`, `explicit operator bool`) and works from C++17 on. `value()` on an error throws
  `exponential::BadResultAccess`; nothing else throws but the `Client` constructor, for an address that is not
  `http://` or `https://` (`Client::create()` returns that as a `Result` too).
- `result.meta()` is the metadata of the HTTP answer, on success and on failure: `status`, `etag`, `schema`
  (`X-Exponential-Schema`), `cache_tags`, `retry_after`.
- Fields that may be null or absent are `std::optional` (strings, numbers, booleans) or `std::shared_ptr`
  (objects); lists are `std::vector`; every struct keeps the JSON it was read from in `raw`. A content's `fields`
  depend on its class and stay JSON (`nlohmann::json`); a rich text field has `text` and `html`. The decoders are
  lenient: a member of another type than the contract says reads as absent.

### Errors

`Error::kind` says what went wrong:

| `ErrorKind` | |
|---|---|
| `network` | no answer: the host was not found, the connection was refused or broke |
| `timeout` | no answer in time (`client.timeout()`, default 30 seconds) |
| `tls` | the TLS handshake or the certificate failed |
| `not_modified` | 304: the ETag sent as `If-None-Match` is current |
| `http` | any other status than 2xx; `problem` is the RFC 9457 problem the server sent |
| `decode` | a 2xx answer that is not the JSON the contract describes |
| `invalid_argument` | the client was used wrongly |

`status` is the HTTP status (0 without an answer), `message` a sentence for a log, `problem` the typed
`exponential::Problem` (`type`, `title`, `status`, `detail`, `code`, `request_id`) and `code` its code as an
`exponential::ProblemCode` (`not_found`, `unauthorized`, `rate_limited` ...; `unknown` for a code this version does
not know), `native_code` the transport's own code (the `CURLcode`).

```cpp
auto content = client.get_content(42);
if (!content && content.error().code == exponential::ProblemCode::not_found) { ... }
```

### ETag and If-None-Match

Every answer carries an ETag (`result.meta().etag`). Send it back with `set_if_none_match()` on the operations whose
contract takes `If-None-Match`, or with `client.get(path, etag)` for any path; while the copy is current the answer
is `ErrorKind::not_modified` (304), without a body:

```cpp
auto first = client.get_content(42);
auto again = client.get_content(42, exponential::GetContentParams{}.set_if_none_match(first.meta().etag));
if (!again && again.error().is_not_modified()) { /* first is still current */ }
```

### Settings

`client.api_key("expk_...")` sends an API key or OAuth2 token as `Authorization: Bearer`;
`client.siteaccess("<name>")` sets `X-Siteaccess`; `client.timeout(std::chrono::seconds(10))`;
`client.user_agent("...")`; `client.verify_certificates(false)` only for a test installation with a self-signed
certificate. `client.served_schema()` is the server's `X-Exponential-Schema`; when it differs from
`exponential::schema_hash`, the site serves a newer contract and the client can be regenerated.

A `Client` is a reference to shared state: copies share the transport and the settings, and it may be used from
several threads at once.

### Transports

`exponential::Transport` is the HTTP layer: one virtual `send(const HttpRequest&)` that returns the
`HttpResponse` (status, headers, body) or an `Error` of kind `network`, `timeout` or `tls`. The default,
`exponential::make_curl_transport()`, uses the C API of libcurl directly: one easy handle per request, redirects
followed, compressed answers accepted, proxies from the environment, the system's certificates. To use an
application's own HTTP stack (or a test double), derive from `Transport` and pass it:

```cpp
exponential::Client client{ "https://www.example.com", std::make_shared<MyTransport>() };
```

Built with `-DEXPONENTIALCMS_CPP_WITH_CURL=OFF`, the library has no libcurl dependency and every `Client` needs a
transport of its own (`EXPONENTIALCMS_CPP_HAS_CURL` is 0).

### Async

The operations block. `exponential::run_async()` runs one on a thread of its own and gives a `std::future`:

```cpp
auto future = exponential::run_async([client] { return client.get_version(); });
// ...
auto version = future.get();
```

### Why libcurl and nlohmann/json

- **libcurl, through its C API**: it is on every platform the client targets (part of macOS, every Linux
  distribution, vcpkg and Conan), it does TLS, HTTP/2, proxies and compression, and the C API is stable across
  versions. A C++ wrapper (cpr and the like) would add a dependency for some forty lines of `curl_easy_setopt`.
- **nlohmann/json**: header-only, in every package manager and distribution, and the JSON library C++ programs most
  often already have. Its `nlohmann::json` is also the type of the members whose shape the contract leaves open (a
  content's `fields`, `raw`), so a caller works with one JSON type throughout.

## Install

**CMake package** (from a `cmake --install`, vcpkg or Conan):

```cmake
find_package(ExponentialCMSCpp CONFIG REQUIRED)
target_link_libraries(main PRIVATE ExponentialCMSCpp::ExponentialCMSCpp)
```

**pkg-config**: `pkg-config --cflags --libs exponentialcms-cpp` (add `--static` for the static library, which is
the default build).

**vcpkg** (the port in this repository, until the registry has it):

```
vcpkg install exponentialcms-client-cpp --overlay-ports=<clone>/ports
```

**Conan 2** (the recipe of this checkout, until ConanCenter has it):

```
conan create <clone> --test-folder conan/test_package --build=missing
```

then `requires = "exponentialcms-client-cpp/0.0.1"` and the same `find_package()`.

**CMake** without a package manager: `add_subdirectory(<clone>)` or `FetchContent` with the release archive, then
the same target. Requirements: CMake 3.16, a C++17 compiler (GCC 8, Clang 7, Apple Clang 11, MSVC 2019 or later),
nlohmann/json 3.2 or later, libcurl 7.62 or later.

The [releases](https://github.com/se7enxweb/exponentialcms-client-cpp/releases) carry the source archive
`exponentialcms-client-cpp-<version>.tar.gz` and its `SHA256SUMS`.

Version 0.0.1:

- [exponentialcms-client-cpp-0.0.1.tar.gz](https://exponential.gateway.scarf.sh/exponentialcms-client-cpp/v0.0.1/exponentialcms-client-cpp-0.0.1.tar.gz)
- [SHA256SUMS](https://exponential.gateway.scarf.sh/exponentialcms-client-cpp/v0.0.1/SHA256SUMS)

The links of every version are in its release notes. A download link has the form
`https://exponential.gateway.scarf.sh/exponentialcms-client-cpp/v<version>/<file>`: it redirects to the file of
the GitHub release and counts the download in the project's download statistics.

## expcat

```
expcat https://www.example.com version
expcat https://www.example.com children 2
expcat https://www.example.com location 89
expcat https://www.example.com search exponential 10
expcat https://www.example.com resolve /About
expcat https://www.example.com get /classes
```

`EXP_API_KEY=expk_...` and `EXP_SITEACCESS=<name>` as in the C clients; `EXP_INSECURE=1` accepts any certificate.

## Build

```
cmake -B build
cmake --build build
ctest --test-dir build
cmake --install build --prefix /usr/local
```

Options: `-DEXPONENTIALCMS_CPP_WITH_CURL=OFF`, `-DBUILD_SHARED_LIBS=ON`, `-DCMAKE_CXX_STANDARD=20` (or 23),
`-DEXPONENTIALCMS_CPP_BUILD_TESTS=OFF`, `-DEXPONENTIALCMS_CPP_BUILD_EXAMPLES=OFF`. The tests use
[doctest](https://github.com/doctest/doctest): an installed copy when there is one, otherwise CMake fetches it.

## How it is tested

On GitHub-hosted runners only. On Linux, GCC and Clang build the library, `expcat` and the tests with warnings as
errors in C++17, 20 and 23, static and shared, with and without libcurl; on macOS, Apple Clang with the system's
libcurl; on Windows, MSVC with the dependencies from vcpkg. The tests run the generated decoders on fixtures of the
contract, every operation against a transport of the test's own (the request it makes, escaping, ETag and 304,
problem details, answers that are not JSON, `Result`, `run_async`), and the libcurl transport against a mock HTTP
server on 127.0.0.1 (the headers on the wire, 304, a problem, a timeout, a refused connection). An installed copy is
built against through the CMake package and pkg-config, through the vcpkg overlay port (Linux and Windows) and
through the Conan recipe. The contract is checked as OpenAPI 3.1 and the committed C++ layer as what it generates.
Nothing talks to a live site in CI.

## vcpkg registry and ConanCenter

`ports/exponentialcms-client-cpp` is an overlay port that installs the checkout it lives in.
`vcpkg/upstream/ports/exponentialcms-client-cpp` is the port prepared for
[microsoft/vcpkg](https://github.com/microsoft/vcpkg): it takes the release tag from GitHub (`vcpkg_from_github`
with the archive's SHA512). To submit it, copy it to `ports/` of a vcpkg fork, run
`vcpkg x-add-version exponentialcms-client-cpp`, check it with
`vcpkg install exponentialcms-client-cpp --overlay-ports=ports` and open the pull request.

`conanfile.py` is the Conan recipe of this checkout. `conan/recipes/exponentialcms-client-cpp` is the recipe
prepared for [conan-center-index](https://github.com/conan-io/conan-center-index) (`config.yml`, `all/conanfile.py`,
`all/conandata.yml` with the release archive and its SHA256, `all/test_package`): copy it to `recipes/` of a fork,
check it with `conan create all --version <version>` and open the pull request. Neither has been submitted.

## The contract, and your own classes

The Contract workflow takes the kernel's current contract every day, validates it as OpenAPI 3.1, regenerates the
C++ layer and opens a pull request; CI fails when the committed layer differs from what the contract generates. A
site's own content classes are in its document (`https://www.example.com/api/openapi.json`); run
`scripts/generate.py <document> <output root>` with that file to generate structs for them as well. Generating
needs Python 3; building the client does not.

## More

- The headless guide: [doc/eng-us/headless](https://github.com/se7enxweb/exponential/tree/main/doc/eng-us/headless)
  in the kernel repository, and [eZpedia: Exponential headless](https://ezpedia.exponential.earth/en/exp/headless).

## Other clients

The same contract, generated for other platforms. The contract itself is described in the
[headless guides](https://github.com/se7enxweb/exponential/tree/main/doc/eng-us/headless) and on
[eZpedia](https://ezpedia.exponential.earth/en/exp/headless).

- **TypeScript**: typed client for browsers, Node.js and edge runtimes. `npm install @exponentialcms/client-typescript` from [npm](https://www.npmjs.com/package/@exponentialcms/client-typescript), source [exponentialcms-client-typescript](https://github.com/se7enxweb/exponentialcms-client-typescript).
- **Dart and Flutter**: client for Dart and Flutter apps on every Flutter platform. `dart pub add exponentialcms_client` from [pub.dev](https://pub.dev/packages/exponentialcms_client), source [exponentialcms-client-dart](https://github.com/se7enxweb/exponentialcms-client-dart).
- **PHP**: client for PHP applications. `composer require se7enxweb/exponentialcms-client-php` from [Packagist](https://packagist.org/packages/se7enxweb/exponentialcms-client-php), source [exponentialcms-client-php](https://github.com/se7enxweb/exponentialcms-client-php).
- **Python**: client for Python, also from PyQt and PyGObject applications. `pip install exponentialcms-client` from [PyPI](https://pypi.org/project/exponentialcms-client/), source [exponentialcms-client-python](https://github.com/se7enxweb/exponentialcms-client-python).
- **Swift and Objective-C**: Swift package for Linux and Apple platforms, with an Objective-C bridge and SwiftUI examples. `.package(url: "https://github.com/se7enxweb/exponentialcms-client-swift.git", from: "0.0.2")` from [Swift Package Index](https://swiftpackageindex.com/se7enxweb/exponentialcms-client-swift), source [exponentialcms-client-swift](https://github.com/se7enxweb/exponentialcms-client-swift).
- **.NET (C#)**: client for .NET 8 and .NET Standard 2.0 (.NET Framework 4.6.2+, Unity, MAUI). `dotnet add package ExponentialCMS.Client` from [NuGet](https://www.nuget.org/packages/ExponentialCMS.Client), source [exponentialcms-client-dotnet](https://github.com/se7enxweb/exponentialcms-client-dotnet).
- **PowerShell**: module on the .NET client for Windows PowerShell 5.1 and PowerShell 7. `Install-Module ExponentialCMS` from [PowerShell Gallery](https://www.powershellgallery.com/packages/ExponentialCMS), source [exponentialcms-powershell](https://github.com/se7enxweb/exponentialcms-powershell).
- **Rust**: async client on reqwest and Tokio, with an optional blocking feature ([docs.rs](https://docs.rs/exponentialcms-client/0.0.1/exponentialcms_client/)). `cargo add exponentialcms-client` from [crates.io](https://crates.io/crates/exponentialcms-client), source [exponentialcms-client-rust](https://github.com/se7enxweb/exponentialcms-client-rust).
- **Go**: client on the standard library's net/http. `go get github.com/se7enxweb/exponentialcms-client-go@v0.0.1` from [pkg.go.dev](https://pkg.go.dev/github.com/se7enxweb/exponentialcms-client-go), source [exponentialcms-client-go](https://github.com/se7enxweb/exponentialcms-client-go).
- **Zig**: native client on std.http.Client and std.json for Zig 0.17 and 0.16. `zig fetch --save git+https://github.com/se7enxweb/exponentialcms-client-zig#v0.0.1` from [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-zig/releases), source [exponentialcms-client-zig](https://github.com/se7enxweb/exponentialcms-client-zig).
- **WebAssembly (WASI)**: WASI 0.2 component built from the Rust client on wasi-http, for wasmtime, jco (Node.js and browsers), Spin and wasmCloud. `wkg oci pull ghcr.io/se7enxweb/exponentialcms-client-wasm:0.0.1` from [GitHub Container Registry](https://github.com/se7enxweb/exponentialcms-client-wasm/pkgs/container/exponentialcms-client-wasm), source [exponentialcms-client-wasm](https://github.com/se7enxweb/exponentialcms-client-wasm).
- **Kotlin and Java**: client for Android (API 24+) and the JVM (11+). `implementation("earth.exponential:exponentialcms-client:0.0.1")` from [Maven Central](https://central.sonatype.com/artifact/earth.exponential/exponentialcms-client), source [exponentialcms-client-kotlin](https://github.com/se7enxweb/exponentialcms-client-kotlin).
- **Java**: pure Java client for Java 11+ on java.net.http and Jackson, synchronous and CompletableFuture, with a JPMS module. `implementation("earth.exponential:exponentialcms-client-java:0.0.1")` from [Maven Central](https://central.sonatype.com/artifact/earth.exponential/exponentialcms-client-java), source [exponentialcms-client-java](https://github.com/se7enxweb/exponentialcms-client-java).
- **Ruby**: client for Ruby 3.1+ on Faraday 2. `gem install exponentialcms-client` from [RubyGems](https://rubygems.org/gems/exponentialcms-client), source [exponentialcms-client-ruby](https://github.com/se7enxweb/exponentialcms-client-ruby).
- **Elixir and Erlang**: client on Req and Finch with Telemetry events, and the module exponentialcms for Erlang and rebar3. `{:exponentialcms_client, "~> 0.0.1"}` from [Hex](https://hex.pm/packages/exponentialcms_client), source [exponentialcms-client-elixir](https://github.com/se7enxweb/exponentialcms-client-elixir).
- **Lua**: client for Lua 5.1 to 5.4 and LuaJIT, on OpenResty (lua-resty-http), LuaSocket and Neovim. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-lua/releases), source [exponentialcms-client-lua](https://github.com/se7enxweb/exponentialcms-client-lua).
- **Perl**: CPAN distribution for Perl 5.16 and later, on HTTP::Tiny, LWP or Mojo::UserAgent. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-perl/releases), source [exponentialcms-client-perl](https://github.com/se7enxweb/exponentialcms-client-perl).
- **Tcl**: package for Tcl 8.6 and 9, on the http and tls packages. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-tcl/releases), source [exponentialcms-client-tcl](https://github.com/se7enxweb/exponentialcms-client-tcl).
- **R**: R package on httr2, with content lists as data frames (tibbles when installed). From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-r/releases), source [exponentialcms-client-r](https://github.com/se7enxweb/exponentialcms-client-r).
- **Julia**: Julia package ExponentialCMS on HTTP.jl and JSON3, with typed results. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-julia/releases), source [exponentialcms-client-julia](https://github.com/se7enxweb/exponentialcms-client-julia).
- **D**: DUB package on Phobos (std.net.curl, std.json) for DMD and LDC on Linux, macOS and Windows. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-d/releases), source [exponentialcms-client-d](https://github.com/se7enxweb/exponentialcms-client-d).
- **C++/Qt**: library for KDE and other Qt 5 and Qt 6 applications, built with CMake. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-qt/releases), source [exponentialcms-client-qt](https://github.com/se7enxweb/exponentialcms-client-qt).
- **Vala/GObject**: library for GNOME applications, built with Meson. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-vala/releases), source [exponentialcms-client-vala](https://github.com/se7enxweb/exponentialcms-client-vala).
- **Haiku**: native C++ on the Network Kit, with a HaikuPorts recipe. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-haiku/releases), source [exponentialcms-client-haiku](https://github.com/se7enxweb/exponentialcms-client-haiku).
- **Amiga**: C89 library for AmigaOS 3.x with HTTPS through AmiSSL, also AmigaOS 4.x and MorphOS, as LHA archives. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-amiga/releases), source [exponentialcms-client-amiga](https://github.com/se7enxweb/exponentialcms-client-amiga).
- **C++/WinRT**: header-only client for Windows 10 1809+ desktop and packaged apps, with a vcpkg port. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-cppwinrt/releases), source [exponentialcms-client-cppwinrt](https://github.com/se7enxweb/exponentialcms-client-cppwinrt).
- **C++** (this repo): standard C++17 library on libcurl and nlohmann/json for Linux, macOS and Windows, with a CMake package, pkg-config, a vcpkg port and a Conan recipe. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-cpp/releases), source [exponentialcms-client-cpp](https://github.com/se7enxweb/exponentialcms-client-cpp).
- **C for Windows**: WinHTTP client from Windows 7 SP1 to 11, with a legacy build for Windows 2000 to Vista. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-win32/releases), source [exponentialcms-client-win32](https://github.com/se7enxweb/exponentialcms-client-win32).
- **C for DOS**: client for 32-bit DOS with DJGPP and Watt-32, TLS through Mbed TLS. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-dos/releases), source [exponentialcms-client-dos](https://github.com/se7enxweb/exponentialcms-client-dos).
- **C for POSIX and embedded systems**: libexponentialcms for Linux, the BSDs, macOS and illumos (libcurl or Mbed TLS) and for ESP-IDF, Zephyr and FreeRTOS with lwIP, with expcat and the curses reader expread; the canonical copy of the shared C core. From [GitHub releases](https://exponential.gateway.scarf.sh/exponentialcms-client-c/releases), source [exponentialcms-client-c](https://github.com/se7enxweb/exponentialcms-client-c).
- **COBOL**: batch programs on fixed-length records generated from the contract: GnuCOBOL 3.x on libexponentialcms (Linux, the BSDs, macOS, Windows) and a z/OS Enterprise COBOL set on the Client Web Enablement Toolkit (HWTHTTP, HWTJSON). From [GitHub releases](https://github.com/se7enxweb/exponentialcms-client-cobol/releases), source [exponentialcms-client-cobol](https://github.com/se7enxweb/exponentialcms-client-cobol).
- **Scala**: client for Scala 3 and 2.13 on sttp client 4 and circe, for any sttp backend (JDK HTTP client, Futures, cats-effect, ZIO). `libraryDependencies += "earth.exponential" %% "exponentialcms-client-scala" % "0.0.1"` from [Maven Central](https://central.sonatype.com/artifact/earth.exponential/exponentialcms-client-scala_3), source [exponentialcms-client-scala](https://github.com/se7enxweb/exponentialcms-client-scala).
- **Flutter example**: a reader app built on the Dart client, source [exponentialcms-example-flutter](https://github.com/se7enxweb/exponentialcms-example-flutter).
- **Swift server example**: a Vapor web server that renders a site and serves JSON for apps, built on the Swift client, source [exponential-swift-server](https://github.com/se7enxweb/exponential-swift-server).

### Tools

- **Command line and shells**: `exp`, the content tree as a file system, with an interactive shell and completion for bash, zsh and fish. `pipx install exponentialcms-cli` from [PyPI](https://pypi.org/project/exponentialcms-cli/), source [exponentialcms-cli](https://github.com/se7enxweb/exponentialcms-cli).
- **DuckDB extension**: table functions exp_children, exp_search, exp_content, exp_resolve and exp_classes, with filter pushdown, paging and secrets. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-duckdb/releases), source [exponentialcms-duckdb](https://github.com/se7enxweb/exponentialcms-duckdb).
- **PostgreSQL foreign data wrapper**: foreign tables exp_locations, exp_content and exp_search, IMPORT FOREIGN SCHEMA per content class, qual and LIMIT pushdown. From [GitHub releases](https://github.com/se7enxweb/exponentialcms-pg-fdw/releases), source [exponentialcms-pg-fdw](https://github.com/se7enxweb/exponentialcms-pg-fdw).

<img referrerpolicy="no-referrer-when-downgrade" src="https://static.scarf.sh/a.png?x-pxid=869297bb-1dda-405a-a9e2-5536a4422dde" alt="" />

## Versions

The first version is 0.0.1 (`VERSION`). A version is a tag `v<version>` on `main`; a published version is never
changed or replaced.

## Licensing

MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later, at your choice. See [LICENSING.md](LICENSING.md).
