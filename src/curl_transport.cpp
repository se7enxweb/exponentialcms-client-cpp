// curl_transport.cpp - the default transport, on the C API of libcurl (7.62 or later).
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#include "exponential/transport.hpp"

#include <memory>
#include <mutex>
#include <string>

#include <curl/curl.h>

namespace exponential
{
    namespace
    {
        const std::string empty_body;

        void global_init()
        {
            static std::once_flag once;
            std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
        }

        std::size_t on_body(char* data, std::size_t size, std::size_t count, void* user)
        {
            static_cast<std::string*>(user)->append(data, size * count);
            return size * count;
        }

        std::string trim(std::string text)
        {
            std::size_t begin = text.find_first_not_of(" \t\r\n");
            std::size_t end = text.find_last_not_of(" \t\r\n");
            return begin == std::string::npos ? std::string{} : text.substr(begin, end - begin + 1);
        }

        std::size_t on_header(char* data, std::size_t size, std::size_t count, void* user)
        {
            auto* headers = static_cast<Headers*>(user);
            std::string line(data, size * count);
            if (line.compare(0, 5, "HTTP/") == 0)
            {
                headers->clear();   // a new answer (after a redirect or a 100 Continue): only the last one counts
                return size * count;
            }
            std::size_t colon = line.find(':');
            if (colon != std::string::npos && colon > 0)
            {
                headers->emplace_back(trim(line.substr(0, colon)), trim(line.substr(colon + 1)));
            }
            return size * count;
        }

        ErrorKind kind_of(CURLcode code)
        {
            switch (code)
            {
            case CURLE_OPERATION_TIMEDOUT:
                return ErrorKind::timeout;
            case CURLE_SSL_CONNECT_ERROR:
            case CURLE_PEER_FAILED_VERIFICATION:
            case CURLE_SSL_CERTPROBLEM:
            case CURLE_SSL_CIPHER:
            case CURLE_SSL_CACERT_BADFILE:
            case CURLE_SSL_ISSUER_ERROR:
            case CURLE_SSL_PINNEDPUBKEYNOTMATCH:
            case CURLE_SSL_INVALIDCERTSTATUS:
                return ErrorKind::tls;
            case CURLE_URL_MALFORMAT:
            case CURLE_UNSUPPORTED_PROTOCOL:
                return ErrorKind::invalid_argument;
            default:
                return ErrorKind::network;
            }
        }

        class CurlTransport : public Transport
        {
        public:
            CurlTransport() { global_init(); }

            Result<HttpResponse> send(const HttpRequest& request) override
            {
                std::unique_ptr<CURL, void (*)(CURL*)> handle(curl_easy_init(), curl_easy_cleanup);
                if (!handle)
                {
                    return failure(ErrorKind::network, "libcurl could not make a handle", 0);
                }
                std::unique_ptr<curl_slist, void (*)(curl_slist*)> list(nullptr, curl_slist_free_all);
                for (const auto& [name, value] : request.headers)
                {
                    // an empty value takes the header away (curl would otherwise add its own Content-Type)
                    std::string line = value.empty() ? name + ":" : name + ": " + value;
                    curl_slist* grown = curl_slist_append(list.get(), line.c_str());
                    if (!grown)
                    {
                        return failure(ErrorKind::network, "libcurl is out of memory", 0);
                    }
                    list.release();
                    list.reset(grown);
                }

                HttpResponse response;
                char message[CURL_ERROR_SIZE] = {};
                CURL* h = handle.get();
                curl_easy_setopt(h, CURLOPT_URL, request.url.c_str());
                curl_easy_setopt(h, CURLOPT_CUSTOMREQUEST, request.method == "GET" ? nullptr : request.method.c_str());
                if (request.method != "GET")
                {
                    // the body as it is (none: Content-Length 0); the method stays the one set above
                    const std::string& text = request.body ? *request.body : empty_body;
                    curl_easy_setopt(h, CURLOPT_POSTFIELDS, text.c_str());
                    curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(text.size()));
                }
                curl_easy_setopt(h, CURLOPT_HTTPHEADER, list.get());
                curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
                curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 1L);
                curl_easy_setopt(h, CURLOPT_MAXREDIRS, 5L);
                curl_easy_setopt(h, CURLOPT_ACCEPT_ENCODING, "");   // every encoding this libcurl can decode
                curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, static_cast<long>(request.timeout.count()));
                curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, request.verify_certificates ? 1L : 0L);
                curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, request.verify_certificates ? 2L : 0L);
                curl_easy_setopt(h, CURLOPT_ERRORBUFFER, message);
                curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, on_body);
                curl_easy_setopt(h, CURLOPT_WRITEDATA, &response.body);
                curl_easy_setopt(h, CURLOPT_HEADERFUNCTION, on_header);
                curl_easy_setopt(h, CURLOPT_HEADERDATA, &response.headers);

                CURLcode code = curl_easy_perform(h);
                if (code != CURLE_OK)
                {
                    std::string text = message[0] ? std::string(message) : std::string(curl_easy_strerror(code));
                    while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
                    {
                        text.pop_back();
                    }
                    return failure(kind_of(code), text, static_cast<int>(code));
                }
                long status = 0;
                curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
                response.status = static_cast<int>(status);
                return Result<HttpResponse>(std::move(response));
            }

        private:
            static Result<HttpResponse> failure(ErrorKind kind, std::string message, int native)
            {
                Error error;
                error.kind = kind;
                error.message = std::move(message);
                error.native_code = native;
                return Result<HttpResponse>(std::move(error));
            }
        };
    }

    std::shared_ptr<Transport> make_curl_transport()
    {
        return std::make_shared<CurlTransport>();
    }
}
