// mock_server.hpp - a small HTTP/1.1 server on 127.0.0.1 for the tests of the libcurl transport: it accepts one
// connection at a time, reads a request (and its body, by Content-Length), answers what the handler gives and closes
// the connection.
// POSIX sockets and Winsock.
//
// SPDX-FileCopyrightText: 2026 7x (se7enx.com), Exponential Foundation and 7x
// SPDX-License-Identifier: MIT OR LGPL-2.1-or-later OR GPL-2.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cctype>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace mock
{
#ifdef _WIN32
    using socket_t = SOCKET;
    inline const socket_t no_socket = INVALID_SOCKET;
    inline void close_socket(socket_t s) { closesocket(s); }
#else
    using socket_t = int;
    inline const socket_t no_socket = -1;
    inline void close_socket(socket_t s) { ::close(s); }
#endif

    struct Request
    {
        std::string method;
        std::string target;                          // the path with the query
        std::map<std::string, std::string> headers;   // names in lower case
        std::string body;
    };

    struct Response
    {
        int status = 200;
        std::vector<std::pair<std::string, std::string>> headers;
        std::string body;
        int delay_ms = 0;   // waits before answering
    };

    class Server
    {
    public:
        using Handler = std::function<Response(const Request&)>;

        explicit Server(Handler handler) : m_handler(std::move(handler))
        {
#ifdef _WIN32
            WSADATA data;
            WSAStartup(MAKEWORD(2, 2), &data);
#else
            std::signal(SIGPIPE, SIG_IGN);   // a client that gave up must not end the test
#endif
            m_listen = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (m_listen == no_socket)
            {
                throw std::runtime_error("socket() failed");
            }
            sockaddr_in address{};
            address.sin_family = AF_INET;
            address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            address.sin_port = 0;
            if (::bind(m_listen, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0
                || ::listen(m_listen, 16) != 0)
            {
                close_socket(m_listen);
                throw std::runtime_error("bind() or listen() failed");
            }
            socklen_t length = sizeof address;
            ::getsockname(m_listen, reinterpret_cast<sockaddr*>(&address), &length);
            m_port = ntohs(address.sin_port);
            m_thread = std::thread([this] { run(); });
        }

        ~Server()
        {
            m_stop = true;
            // wake accept() with a connection of our own
            socket_t wake = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (wake != no_socket)
            {
                sockaddr_in address{};
                address.sin_family = AF_INET;
                address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
                address.sin_port = htons(static_cast<unsigned short>(m_port));
                ::connect(wake, reinterpret_cast<sockaddr*>(&address), sizeof address);
                close_socket(wake);
            }
            m_thread.join();
            close_socket(m_listen);
#ifdef _WIN32
            WSACleanup();
#endif
        }

        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        int port() const { return m_port; }
        std::string url() const { return "http://127.0.0.1:" + std::to_string(m_port); }

        std::vector<Request> requests() const
        {
            std::lock_guard<std::mutex> guard(m_lock);
            return m_requests;
        }

    private:
        void run()
        {
            while (!m_stop)
            {
                socket_t client = ::accept(m_listen, nullptr, nullptr);
                if (client == no_socket)
                {
                    continue;
                }
                if (m_stop)
                {
                    close_socket(client);
                    break;
                }
                serve(client);
                close_socket(client);
            }
        }

        void serve(socket_t client)
        {
            std::string data;
            char buffer[4096];
            while (data.find("\r\n\r\n") == std::string::npos && data.size() < 65536)
            {
                auto got = ::recv(client, buffer, static_cast<int>(sizeof buffer), 0);
                if (got <= 0)
                {
                    return;
                }
                data.append(buffer, static_cast<std::size_t>(got));
            }
            Request request;
            std::size_t line_end = data.find("\r\n");
            std::string first = data.substr(0, line_end);
            std::size_t space = first.find(' ');
            std::size_t space2 = first.find(' ', space + 1);
            request.method = first.substr(0, space);
            request.target = first.substr(space + 1, space2 - space - 1);
            std::size_t at = line_end + 2;
            while (at < data.size())
            {
                std::size_t end = data.find("\r\n", at);
                if (end == std::string::npos || end == at)
                {
                    break;
                }
                std::string line = data.substr(at, end - at);
                std::size_t colon = line.find(':');
                if (colon != std::string::npos)
                {
                    std::string name = line.substr(0, colon);
                    for (auto& c : name)
                    {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    std::size_t value = line.find_first_not_of(' ', colon + 1);
                    request.headers[name] = value == std::string::npos ? std::string{} : line.substr(value);
                }
                at = end + 2;
            }
            std::size_t head = data.find("\r\n\r\n") + 4;
            auto length = request.headers.find("content-length");
            std::size_t want = length == request.headers.end() ? 0 : std::stoul(length->second);
            while (data.size() - head < want)
            {
                auto got = ::recv(client, buffer, static_cast<int>(sizeof buffer), 0);
                if (got <= 0)
                {
                    break;
                }
                data.append(buffer, static_cast<std::size_t>(got));
            }
            request.body = data.substr(head, want);
            {
                std::lock_guard<std::mutex> guard(m_lock);
                m_requests.push_back(request);
            }

            Response response = m_handler(request);
            if (response.delay_ms > 0)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(response.delay_ms));
            }
            std::string out = "HTTP/1.1 " + std::to_string(response.status) + " Mock\r\n";
            for (const auto& [name, value] : response.headers)
            {
                out += name + ": " + value + "\r\n";
            }
            out += "Content-Length: " + std::to_string(response.status == 304 ? 0 : response.body.size()) + "\r\n";
            out += "Connection: close\r\n\r\n";
            if (response.status != 304)
            {
                out += response.body;
            }
            std::size_t sent = 0;
            while (sent < out.size())
            {
                auto put = ::send(client, out.data() + sent, static_cast<int>(out.size() - sent), 0);
                if (put <= 0)
                {
                    return;
                }
                sent += static_cast<std::size_t>(put);
            }
        }

        Handler m_handler;
        socket_t m_listen = no_socket;
        int m_port = 0;
        std::atomic<bool> m_stop{ false };
        std::thread m_thread;
        mutable std::mutex m_lock;
        std::vector<Request> m_requests;
    };
}
