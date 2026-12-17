# Changelog

## 0.0.2

- Updated: The client is generated from the kernel's core contract `share/api/exponential-core.openapi.json` (schema
  `32822b8b68a6`, published by se7enxweb/exponential since `d867300022`, before `da5fb4df49c5`), the read API with
  the editorial, media and access feature sets. The scripts take `CONTRACT=core|extended` (default core).
- Added: The operations of the editorial, media and access feature sets: drafts, versions, diff, locks, locations,
  translations, approval, scheduling, preview tokens, uploads, image aliases and focal points, access checks.
- Updated: `GET /resolve` takes `urlAlias`; `path` is deprecated and still accepted.
- Updated: `Content` is one object schema instead of an `allOf`, every cacheable GET takes `If-None-Match`, and
  eztags fields carry `<field>_tags`.
- Added: Every operation of the contract is generated, not only GET: POST, PUT, PATCH and DELETE with their request
  body as a typed `<Operation>Body` (a `std::optional` member and a chainable `set_<name>()` per property, sent as
  JSON with only the members that are set). List parameters are `std::vector`, sent comma separated; booleans and
  numbers are typed.
- Added: `Client::resolve(alias)` sends the alias as `urlAlias` and as the deprecated `path` (a kernel before the
  6.0.15 contract knows only `path`); `expcat resolve` uses it. `Client::request(method, path, body)` sends any
  method with a JSON body.
- Updated: `resolve_path()` takes only its `ResolvePathParams` (`url_alias` and `path` are both optional in the
  contract); the transport's `HttpRequest` has a `body`, and the libcurl transport sends it with the method.
- Added: Tests: a POST with a JSON body (on the wire too), a POST without one, a DELETE, a 403 problem of a POST,
  comma separated lists, `/resolve` with `urlAlias` and `path`.

## 0.0.1

- Added: The standard C++ client of the content REST API `/api/content/v1`: a C++17 library (also C++20 and 23)
  whose value types, decoders and operations (`types.hpp`, `operations.hpp`, `api.cpp`) are generated from the
  kernel's core contract (OpenAPI 3.1, schema da5fb4df49c5) by `scripts/generate.py`.
- Added: Every operation returns `exponential::Result<T>`, a value or a typed `exponential::Error` (network,
  timeout, TLS, 304, HTTP with the RFC 9457 problem and its `ProblemCode`, decode) with the metadata of the answer
  (status, ETag, schema hash, cache tags, Retry-After); `If-None-Match` on the operations that take it and on
  `get()`; `run_async()` for a `std::future`.
- Added: The HTTP layer behind `exponential::Transport`, with a default transport on the C API of libcurl; a build
  without libcurl takes a transport of the application's own.
- Added: `expcat`, a command line example (version, content, location, children, search, resolve, classes, class,
  get).
- Added: The CMake package `ExponentialCMSCpp` (target `ExponentialCMSCpp::ExponentialCMSCpp`), the pkg-config
  module `exponentialcms-cpp`, a vcpkg overlay port in `ports/` and the port prepared for the vcpkg registry in
  `vcpkg/upstream/`, the Conan recipe `conanfile.py` and the recipe prepared for ConanCenter in `conan/recipes/`.
- Added: CI on GitHub-hosted runners builds and tests with GCC and Clang (C++17, 20, 23; static and shared; with
  and without libcurl) on Linux, Apple Clang on macOS and MSVC on Windows, the libcurl transport against a mock HTTP
  server, installed copies through CMake, pkg-config, vcpkg and Conan, and checks that the generated layer is
  current; the Contract workflow regenerates it from the kernel's current contract every day.
