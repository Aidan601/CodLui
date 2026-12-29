// One editor on a local port: messages of the Debug Adapter Protocol in and out.
// The folder is the one of CodGsc in a namespace of its own, so that a program can link both.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include "json.h"
#pragma comment(lib, "ws2_32.lib")

namespace codlui::dap
{
    // One editor at a time. A message is a Content-Length line, an empty line and JSON.
    class Wire
    {
    public:
        ~Wire()
        {
            m_stop = true;
            { std::lock_guard<std::mutex> l(m_lock); Drop(); }
            if (m_listen != INVALID_SOCKET) closesocket(m_listen);
            if (m_thread.joinable()) m_thread.join();
            if (m_started) WSACleanup();
        }
        bool Start(int port, std::string& error)
        {
            WSADATA d; if (WSAStartup(MAKEWORD(2, 2), &d)) { error = "no sockets"; return false; } m_started = true;
            m_listen = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP); const BOOL own = TRUE; setsockopt(m_listen, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&own), sizeof own);
            sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(u_short(port)); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if (m_listen == INVALID_SOCKET || bind(m_listen, reinterpret_cast<sockaddr*>(&a), sizeof a) || listen(m_listen, 1)) { error = "port " + std::to_string(port) + " is taken"; return false; }
            m_thread = std::thread([this] { try { Serve(); } catch (...) {} }); return true;
        }
        void Send(const std::string& body)
        {
            const std::string all = "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
            std::lock_guard<std::mutex> l(m_lock); if (m_client == INVALID_SOCKET) return;
            for (size_t at = 0; at < all.size();) { const int n = send(m_client, all.data() + at, int((std::min)(all.size() - at, size_t(1) << 20)), 0); if (n <= 0) { Drop(); return; } at += size_t(n); }
        }
        bool Next(std::string& body)
        {
            if (!waiting) return false;
            std::lock_guard<std::mutex> l(m_inLock); if (m_in.empty()) return false;
            body = std::move(m_in.front()); m_in.pop_front(); waiting = !m_in.empty(); return true;
        }
        std::atomic<bool> waiting{ false }, there{ false };

    private:
        // Closing is what ends a recv that waits, shutdown does not. With m_lock.
        void Drop() { if (m_client != INVALID_SOCKET) { shutdown(m_client, SD_SEND); closesocket(m_client); } m_client = INVALID_SOCKET; }
        void Put(std::string s) { std::lock_guard<std::mutex> l(m_inLock); m_in.push_back(std::move(s)); waiting = true; }
        void Serve()
        {
            while (!m_stop)
            {
                const SOCKET c = accept(m_listen, nullptr, nullptr); if (c == INVALID_SOCKET) { if (m_stop) return; Sleep(50); continue; }
                const BOOL now = TRUE; setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&now), sizeof now); const DWORD wait = 5000; setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&wait), sizeof wait);
                { std::lock_guard<std::mutex> l(m_lock); m_client = c; if (m_stop) { Drop(); return; } } there = true;
                Read(c);
                there = false; { std::lock_guard<std::mutex> l(m_lock); Drop(); } Put("");   // an empty message: the editor is gone
            }
        }
        // Anything that does not begin with the length is no debugger, so a web page cannot talk to the port.
        void Read(SOCKET c)
        {
            static const std::string kHead = "Content-Length: "; std::string in; char buffer[16384];
            while (!m_stop)
            {
                const int n = recv(c, buffer, sizeof buffer, 0); if (n <= 0) return; in.append(buffer, size_t(n));
                for (;;)
                {
                    if (in.compare(0, (std::min)(in.size(), kHead.size()), kHead, 0, (std::min)(in.size(), kHead.size()))) return;
                    const size_t end = in.find("\r\n\r\n"); if (end == std::string::npos) { if (in.size() > 4096) return; break; }
                    const long size = strtol(in.c_str() + kHead.size(), nullptr, 10); if (size <= 0 || size > (8 << 20)) return;
                    if (in.size() < end + 4 + size_t(size)) break;
                    Put(in.substr(end + 4, size_t(size))); in.erase(0, end + 4 + size_t(size));
                }
            }
        }
        SOCKET m_listen = INVALID_SOCKET, m_client = INVALID_SOCKET; std::thread m_thread; std::mutex m_lock, m_inLock; std::deque<std::string> m_in; std::atomic<bool> m_stop{ false }; bool m_started = false;
    };
}
