# Changelog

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
