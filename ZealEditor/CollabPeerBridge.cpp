#include "../EngineRuntimeZeal/ZealConstants.h"
#include "CollabPeerBridge.h"
#include <asio.hpp>
#include <json.hpp>
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

constexpr const char* kCodeAlphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; // 32 unambiguous chars
constexpr std::size_t kChunkBytes = 12 * 1024;
constexpr int kMaxTunnels = 32;

std::string RandomHex(std::size_t bytes) {
    static constexpr char hex[] = "0123456789abcdef";
    std::random_device rd;
    std::string out;
    out.reserve(bytes * 2);
    for (std::size_t i = 0; i < bytes; ++i) {
        const unsigned int v = rd() & 0xFFu;
        out.push_back(hex[(v >> 4) & 0xF]);
        out.push_back(hex[v & 0xF]);
    }
    return out;
}

// Compact RFC 3174 SHA-1 used strictly for RFC 6455 Sec-WebSocket-Accept handshake.
std::array<std::uint8_t, 20> Sha1(const std::string& input) {
    std::uint32_t h0 = 0x67452301u;
    std::uint32_t h1 = 0xEFCDAB89u;
    std::uint32_t h2 = 0x98BADCFEu;
    std::uint32_t h3 = 0x10325476u;
    std::uint32_t h4 = 0xC3D2E1F0u;

    std::vector<std::uint8_t> msg(input.begin(), input.end());
    const std::uint64_t bitLen = static_cast<std::uint64_t>(msg.size()) * 8u;
    msg.push_back(0x80u);
    while ((msg.size() % 64) != 56) msg.push_back(0x00u);
    for (int i = 7; i >= 0; --i) {
        msg.push_back(static_cast<std::uint8_t>((bitLen >> (i * 8)) & 0xFFu));
    }

    auto rol = [](std::uint32_t v, unsigned int bits) { return (v << bits) | (v >> (32 - bits)); };

    for (std::size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        std::uint32_t w[80]{};
        for (int i = 0; i < 16; ++i) {
            const std::size_t o = chunk + static_cast<std::size_t>(i) * 4;
            w[i] = (static_cast<std::uint32_t>(msg[o]) << 24) |
                   (static_cast<std::uint32_t>(msg[o + 1]) << 16) |
                   (static_cast<std::uint32_t>(msg[o + 2]) << 8) |
                   static_cast<std::uint32_t>(msg[o + 3]);
        }
        for (int i = 16; i < 80; ++i) {
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        }

        std::uint32_t a = h0, b = h1, c = h2, d = h3, e = h4;
        for (int i = 0; i < 80; ++i) {
            std::uint32_t f = 0, k = 0;
            if (i < 20)      { f = (b & c) | ((~b) & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d;            k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else             { f = b ^ c ^ d;            k = 0xCA62C1D6u; }
            const std::uint32_t temp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = temp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d; h4 += e;
    }

    std::array<std::uint8_t, 20> out{};
    const std::uint32_t hs[5] = {h0, h1, h2, h3, h4};
    for (int i = 0; i < 5; ++i) {
        out[static_cast<std::size_t>(i) * 4 + 0] = static_cast<std::uint8_t>((hs[i] >> 24) & 0xFFu);
        out[static_cast<std::size_t>(i) * 4 + 1] = static_cast<std::uint8_t>((hs[i] >> 16) & 0xFFu);
        out[static_cast<std::size_t>(i) * 4 + 2] = static_cast<std::uint8_t>((hs[i] >> 8) & 0xFFu);
        out[static_cast<std::size_t>(i) * 4 + 3] = static_cast<std::uint8_t>(hs[i] & 0xFFu);
    }
    return out;
}

std::string Base64Encode(const std::uint8_t* data, std::size_t len) {
    static constexpr char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (std::size_t i = 0; i < len; i += 3) {
        const std::uint32_t b0 = data[i];
        const std::uint32_t b1 = (i + 1 < len) ? data[i + 1] : 0;
        const std::uint32_t b2 = (i + 2 < len) ? data[i + 2] : 0;
        const std::uint32_t tri = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(tbl[(tri >> 18) & 63]);
        out.push_back(tbl[(tri >> 12) & 63]);
        out.push_back(i + 1 < len ? tbl[(tri >> 6) & 63] : '=');
        out.push_back(i + 2 < len ? tbl[tri & 63] : '=');
    }
    return out;
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::string ReadFileBytes(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string ExtractQueryParam(const std::string& query, const std::string& key) {
    std::size_t pos = 0;
    while (pos < query.size()) {
        const std::size_t amp = query.find('&', pos);
        const std::string pair = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
        const std::size_t eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key) {
            return pair.substr(eq + 1);
        }
        if (amp == std::string::npos) break;
        pos = amp + 1;
    }
    return {};
}

bool WriteWsFrame(asio::ip::tcp::socket& sock, std::mutex& writeMutex,
                  std::uint8_t opcode, const std::uint8_t* body, std::size_t count) {
    std::uint8_t header[4];
    std::size_t headerLen = 2;
    header[0] = static_cast<std::uint8_t>(0x80u | (opcode & 0x0Fu));
    if (count < 126) {
        header[1] = static_cast<std::uint8_t>(count);
    } else {
        header[1] = 126;
        header[2] = static_cast<std::uint8_t>((count >> 8) & 0xFFu);
        header[3] = static_cast<std::uint8_t>(count & 0xFFu);
        headerLen = 4;
    }

    std::lock_guard<std::mutex> lock(writeMutex);
    asio::error_code ec;
    asio::write(sock, asio::buffer(header, headerLen), ec);
    if (ec) return false;
    if (count > 0) {
        asio::write(sock, asio::buffer(body, count), ec);
        if (ec) return false;
    }
    return true;
}

} // namespace

struct CollabPeerBridge::Impl : public std::enable_shared_from_this<CollabPeerBridge::Impl>
{
    asio::io_context io;
    asio::ip::tcp::acceptor webAcceptor{io};
    asio::ip::tcp::acceptor localClientAcceptor{io};

    std::atomic_bool active{false};
    std::atomic_bool stopping{false};
    std::atomic_int tunnelCount{0};
    bool host = false;
    std::uint16_t hostTcpPort = 0;
    std::uint16_t webPort = 0;
    std::uint16_t clientPort = 0;
    std::filesystem::path webDir;
    std::string token;
    std::string code;
    std::string url;
    std::string expectedOrigin;
    std::string configJson;

    mutable std::mutex stateMutex;
    std::string status = "opening";
    std::string lastError;
    std::chrono::steady_clock::time_point lastReportTime{};
    bool hasReport = false;

    std::mutex socketMutex;
    std::set<std::shared_ptr<asio::ip::tcp::socket>> activeSockets;

    std::mutex acceptedMutex;
    std::condition_variable acceptedCv;
    std::deque<std::shared_ptr<asio::ip::tcp::socket>> acceptedClients;

    struct WorkerEntry {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> finished;
    };

    std::mutex threadMutex;
    std::vector<WorkerEntry> workers;

    void TrackSocket(const std::shared_ptr<asio::ip::tcp::socket>& sock) {
        std::lock_guard<std::mutex> lock(socketMutex);
        activeSockets.insert(sock);
    }

    void UntrackSocket(const std::shared_ptr<asio::ip::tcp::socket>& sock) {
        std::lock_guard<std::mutex> lock(socketMutex);
        activeSockets.erase(sock);
    }

    void ReapFinishedWorkersLocked() {
        for (auto it = workers.begin(); it != workers.end(); ) {
            if (it->finished->load(std::memory_order_acquire)) {
                if (it->thread.joinable()) it->thread.join();
                it = workers.erase(it);
            } else {
                ++it;
            }
        }
    }

    void SpawnWorker(std::function<void()> fn) {
        std::lock_guard<std::mutex> lock(threadMutex);
        ReapFinishedWorkersLocked();
        if (stopping.load()) return;
        auto done = std::make_shared<std::atomic<bool>>(false);
        workers.push_back({
            std::thread([fn = std::move(fn), done]() {
                try { fn(); } catch (...) {}
                done->store(true, std::memory_order_release);
            }),
            done
        });
    }

    bool Start(bool asHost, std::uint16_t targetHostPort, const std::string& sessionCode,
               const std::filesystem::path& dir, const CollabPeerSettings& settings, std::string& outError) {
        Stop();

        const auto normalized = CollabPeerBridge::NormalizeCode(sessionCode);
        if (!normalized) {
            outError = "Use a valid 16-character session code (XXXX-XXXX-XXXX-XXXX).";
            return false;
        }
        if (!std::filesystem::is_regular_file(dir / "peerjs.js") ||
            !std::filesystem::is_regular_file(dir / "bridge.js") ||
            !std::filesystem::is_regular_file(dir / "helper.html")) {
            outError = "Missing CollabWeb helper files next to the engine.";
            return false;
        }

        stopping = false;
        host = asHost;
        hostTcpPort = targetHostPort;
        webDir = dir;
        code = sessionCode;
        token = RandomHex(24);
        {
            std::lock_guard<std::mutex> lock(stateMutex);
            status = "opening";
            lastError.clear();
            hasReport = false;
        }

        asio::error_code ec;
        const asio::ip::tcp::endpoint loopbackAny(asio::ip::address_v4::loopback(), 0);

        if (!asHost) {
            localClientAcceptor.open(loopbackAny.protocol(), ec);
            if (!ec) localClientAcceptor.bind(loopbackAny, ec);
            if (!ec) localClientAcceptor.listen(asio::socket_base::max_listen_connections, ec);
            if (ec) {
                outError = "Could not open local tunnel port: " + ec.message();
                Stop();
                return false;
            }
            clientPort = localClientAcceptor.local_endpoint().port();
        }

        webAcceptor.open(loopbackAny.protocol(), ec);
        if (!ec) webAcceptor.bind(loopbackAny, ec);
        if (!ec) webAcceptor.listen(asio::socket_base::max_listen_connections, ec);
        if (ec) {
            outError = "Could not open local web helper port: " + ec.message();
            Stop();
            return false;
        }
        webPort = webAcceptor.local_endpoint().port();
        expectedOrigin = "http://127.0.0.1:" + std::to_string(webPort);
        url = expectedOrigin + "/?token=" + token;

        const std::string targetId = "zeal-v1-" + *normalized;
        const std::string peerId = asHost ? targetId : ("zeal-guest-" + RandomHex(8));

        const nlohmann::json cfg = {
            {"host", asHost},
            {"peerId", peerId},
            {"targetId", targetId},
            {"token", token},
            {"code", code},
            {"settings", {
                {"signalingHost", settings.signalingHost},
                {"signalingPort", settings.signalingPort},
                {"signalingPath", settings.signalingPath},
                {"secure", settings.secure},
                {"stunUrl", settings.stunUrl},
                {"turnUrl", settings.turnUrl},
                {"turnUsername", settings.turnUsername},
                {"turnCredential", settings.turnCredential},
                {"relayOnly", settings.relayOnly}
            }}
        };
        configJson = cfg.dump();
        active = true;

        auto self = shared_from_this();
        SpawnWorker([self]() { self->AcceptWebLoop(); });
        if (!asHost) {
            SpawnWorker([self]() { self->AcceptLocalClientLoop(); });
        }
        return true;
    }

    void Stop() {
        stopping = true;
        active = false;

        asio::error_code ignored;
        if (webAcceptor.is_open()) webAcceptor.close(ignored);
        if (localClientAcceptor.is_open()) localClientAcceptor.close(ignored);

        {
            std::lock_guard<std::mutex> lock(acceptedMutex);
            for (const auto& s : acceptedClients) {
                if (s && s->is_open()) { s->shutdown(asio::ip::tcp::socket::shutdown_both, ignored); s->close(ignored); }
            }
            acceptedClients.clear();
        }
        acceptedCv.notify_all();

        {
            std::lock_guard<std::mutex> lock(socketMutex);
            for (const auto& s : activeSockets) {
                if (s && s->is_open()) { s->shutdown(asio::ip::tcp::socket::shutdown_both, ignored); s->close(ignored); }
            }
        }

        std::vector<WorkerEntry> toJoin;
        {
            std::lock_guard<std::mutex> lock(threadMutex);
            toJoin.swap(workers);
        }
        for (WorkerEntry& entry : toJoin) {
            if (entry.thread.joinable()) entry.thread.join();
        }

        {
            std::lock_guard<std::mutex> lock(socketMutex);
            activeSockets.clear();
        }
        webPort = 0;
        clientPort = 0;
        tunnelCount = 0;
    }

    void AcceptLocalClientLoop() {
        while (!stopping.load()) {
            auto sock = std::make_shared<asio::ip::tcp::socket>(io);
            asio::error_code ec;
            localClientAcceptor.accept(*sock, ec);
            if (ec || stopping.load()) break;
            sock->set_option(asio::ip::tcp::no_delay(true), ec);
            TrackSocket(sock);
            {
                std::lock_guard<std::mutex> lock(acceptedMutex);
                acceptedClients.push_back(std::move(sock));
            }
            acceptedCv.notify_one();
        }
    }

    void AcceptWebLoop() {
        while (!stopping.load()) {
            auto sock = std::make_shared<asio::ip::tcp::socket>(io);
            asio::error_code ec;
            webAcceptor.accept(*sock, ec);
            if (ec || stopping.load()) break;
            sock->set_option(asio::ip::tcp::no_delay(true), ec);
            TrackSocket(sock);
            auto self = shared_from_this();
            SpawnWorker([self, sock]() { self->HandleWebConnection(sock); });
        }
    }

    void SendHttpResponse(asio::ip::tcp::socket& sock, int codeNum, const char* reason,
                          const char* contentType, const std::string& body) {
        std::ostringstream res;
        res << "HTTP/1.1 " << codeNum << ' ' << reason << "\r\n"
            << "Content-Type: " << contentType << "\r\n"
            << "Content-Length: " << body.size() << "\r\n"
            << "Cache-Control: no-store\r\n"
            << "Connection: close\r\n\r\n";
        const std::string header = res.str();
        asio::error_code ec;
        asio::write(sock, asio::buffer(header), ec);
        if (!ec && !body.empty()) {
            asio::write(sock, asio::buffer(body), ec);
        }
    }

    void HandleWebConnection(const std::shared_ptr<asio::ip::tcp::socket>& sock) {
        auto cleanup = [&]() {
            asio::error_code ignored;
            if (sock->is_open()) sock->close(ignored);
            UntrackSocket(sock);
        };

        std::string reqBuf;
        asio::error_code ec;
        const std::size_t headerBytes = asio::read_until(*sock, asio::dynamic_buffer(reqBuf, 16384), "\r\n\r\n", ec);
        if (ec || headerBytes < 4) { cleanup(); return; }

        const std::string headerBlock = reqBuf.substr(0, headerBytes - 4);
        std::string extraBody = reqBuf.substr(headerBytes);

        std::istringstream stream(headerBlock);
        std::string requestLine;
        if (!std::getline(stream, requestLine)) { cleanup(); return; }
        if (!requestLine.empty() && requestLine.back() == '\r') requestLine.pop_back();

        std::istringstream rl(requestLine);
        std::string method, target;
        rl >> method >> target;
        if (method.empty() || target.empty()) { cleanup(); return; }

        std::string path = target;
        std::string query;
        const std::size_t qpos = target.find('?');
        if (qpos != std::string::npos) {
            path = target.substr(0, qpos);
            query = target.substr(qpos + 1);
        }

        const std::string suppliedToken = ExtractQueryParam(query, "token");
        if (suppliedToken != token) {
            SendHttpResponse(*sock, 403, "Forbidden", "text/plain", "Forbidden");
            cleanup();
            return;
        }

        std::unordered_map<std::string, std::string> headers;
        std::string line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const std::size_t colon = line.find(':');
            if (colon != std::string::npos) {
                headers[Lower(Trim(line.substr(0, colon)))] = Trim(line.substr(colon + 1));
            }
        }

        // Reject cross-origin requests from unrelated browser tabs.
        auto originIt = headers.find("origin");
        if (originIt != headers.end() && originIt->second != expectedOrigin) {
            SendHttpResponse(*sock, 403, "Forbidden", "text/plain", "Origin rejected");
            cleanup();
            return;
        }

        if (path == "/tunnel") {
            auto keyIt = headers.find("sec-websocket-key");
            auto upgIt = headers.find("upgrade");
            auto verIt = headers.find("sec-websocket-version");
            if (keyIt == headers.end() || upgIt == headers.end() || verIt == headers.end() ||
                Lower(upgIt->second) != "websocket" || verIt->second != "13") {
                SendHttpResponse(*sock, 400, "Bad Request", "text/plain", "Invalid WebSocket request");
                cleanup();
                return;
            }
            if (++tunnelCount > kMaxTunnels) {
                --tunnelCount;
                SendHttpResponse(*sock, 503, "Service Unavailable", "text/plain", "Too many tunnels");
                cleanup();
                return;
            }

            const auto digest = Sha1(keyIt->second + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11");
            const std::string acceptKey = Base64Encode(digest.data(), digest.size());
            const std::string wsResp =
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Accept: " + acceptKey + "\r\n\r\n";
            asio::write(*sock, asio::buffer(wsResp), ec);
            if (!ec) {
                RunTunnel(sock);
            }
            --tunnelCount;
            cleanup();
            return;
        }

        if (path == "/report" && method == "POST") {
            int contentLen = 0;
            auto clIt = headers.find("content-length");
            if (clIt != headers.end()) {
                try { contentLen = std::stoi(clIt->second); } catch (...) { contentLen = -1; }
            }
            if (contentLen < 0 || contentLen > 4096) {
                SendHttpResponse(*sock, 400, "Bad Request", "text/plain", "Bad Content-Length");
                cleanup();
                return;
            }
            while (static_cast<int>(extraBody.size()) < contentLen) {
                char chunk[ZealConstants::Buffers::CollabPeerBridge::ChunkCapacity];
                const std::size_t need = static_cast<std::size_t>(contentLen) - extraBody.size();
                const std::size_t n = sock->read_some(asio::buffer(chunk, std::min(need, sizeof(chunk))), ec);
                if (ec || n == 0) break;
                extraBody.append(chunk, n);
            }
            try {
                const auto doc = nlohmann::json::parse(extraBody.substr(0, static_cast<std::size_t>(contentLen)));
                std::lock_guard<std::mutex> lock(stateMutex);
                status = doc.value("status", std::string("opening"));
                lastError = doc.value("error", std::string());
                lastReportTime = std::chrono::steady_clock::now();
                hasReport = true;
            } catch (...) {}
            SendHttpResponse(*sock, 200, "OK", "text/plain", "ok");
            cleanup();
            return;
        }

        if (path == "/config") {
            SendHttpResponse(*sock, 200, "OK", "application/json", configJson);
            cleanup();
            return;
        }

        std::string fileName;
        const char* mime = "text/plain";
        if (path == "/") { fileName = "helper.html"; mime = "text/html; charset=utf-8"; }
        else if (path == "/bridge.js") { fileName = "bridge.js"; mime = "application/javascript; charset=utf-8"; }
        else if (path == "/peerjs.js") { fileName = "peerjs.js"; mime = "application/javascript; charset=utf-8"; }

        if (fileName.empty()) {
            SendHttpResponse(*sock, 404, "Not Found", "text/plain", "Not Found");
            cleanup();
            return;
        }
        const std::string content = ReadFileBytes(webDir / fileName);
        if (content.empty()) {
            SendHttpResponse(*sock, 404, "Not Found", "text/plain", "Asset missing");
            cleanup();
            return;
        }
        SendHttpResponse(*sock, 200, "OK", mime, content);
        cleanup();
    }

    void RunTunnel(const std::shared_ptr<asio::ip::tcp::socket>& browserSock) {
        std::shared_ptr<asio::ip::tcp::socket> nativeSock;
        asio::error_code ec;

        if (host) {
            nativeSock = std::make_shared<asio::ip::tcp::socket>(io);
            const asio::ip::tcp::endpoint target(asio::ip::address_v4::loopback(), hostTcpPort);
            nativeSock->connect(target, ec);
            if (ec) return;
            nativeSock->set_option(asio::ip::tcp::no_delay(true), ec);
            TrackSocket(nativeSock);
        } else {
            std::unique_lock<std::mutex> lock(acceptedMutex);
            const bool got = acceptedCv.wait_for(lock, std::chrono::seconds(15), [&]() {
                return stopping.load() || !acceptedClients.empty();
            });
            if (!got || stopping.load() || acceptedClients.empty()) return;
            nativeSock = std::move(acceptedClients.front());
            acceptedClients.pop_front();
        }

        std::mutex wsWriteMutex;
        std::mutex creditMutex;
        std::condition_variable creditCv;
        int credits = 32;
        std::atomic_bool tunnelEnded{false};

        auto closeBoth = [&]() {
            tunnelEnded = true;
            creditCv.notify_all();
            asio::error_code ignored;
            if (nativeSock && nativeSock->is_open()) {
                nativeSock->shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
                nativeSock->close(ignored);
            }
            if (browserSock && browserSock->is_open()) {
                browserSock->shutdown(asio::ip::tcp::socket::shutdown_both, ignored);
                browserSock->close(ignored);
            }
        };

        // Native TCP -> Browser WebSocket
        std::thread forwardThread([&]() {
            std::vector<std::uint8_t> buf(kChunkBytes + 1);
            buf[0] = 0; // Packet type 0 = raw stream bytes
            while (!stopping.load() && !tunnelEnded.load()) {
                {
                    std::unique_lock<std::mutex> lock(creditMutex);
                    creditCv.wait(lock, [&]() { return stopping.load() || tunnelEnded.load() || credits > 0; });
                    if (stopping.load() || tunnelEnded.load()) break;
                    --credits;
                }
                asio::error_code readEc;
                const std::size_t n = nativeSock->read_some(asio::buffer(buf.data() + 1, kChunkBytes), readEc);
                if (readEc || n == 0) break;
                if (!WriteWsFrame(*browserSock, wsWriteMutex, 2, buf.data(), n + 1)) break;
            }
            closeBoth();
        });

        // Browser WebSocket -> Native TCP
        auto readExact = [&](std::uint8_t* dst, std::size_t len) -> bool {
            asio::error_code readEc;
            const std::size_t n = asio::read(*browserSock, asio::buffer(dst, len), readEc);
            return !readEc && n == len;
        };

        while (!stopping.load() && !tunnelEnded.load()) {
            std::uint8_t hdr[2]{};
            if (!readExact(hdr, 2)) break;
            const std::uint8_t opcode = hdr[0] & 0x0Fu;
            const bool fin = (hdr[0] & 0x80u) != 0;
            const bool masked = (hdr[1] & 0x80u) != 0;
            if ((hdr[0] & 0x70u) != 0 || !masked) break;

            std::size_t payloadLen = hdr[1] & 0x7Fu;
            if (payloadLen == 127) break;
            if (payloadLen == 126) {
                std::uint8_t ext[2]{};
                if (!readExact(ext, 2)) break;
                payloadLen = (static_cast<std::size_t>(ext[0]) << 8) | static_cast<std::size_t>(ext[1]);
            }
            if (payloadLen > kChunkBytes + 1 || (opcode >= 8 && payloadLen > 125)) break;

            std::uint8_t mask[4]{};
            if (!readExact(mask, 4)) break;
            std::vector<std::uint8_t> body(payloadLen);
            if (payloadLen > 0 && !readExact(body.data(), payloadLen)) break;
            for (std::size_t i = 0; i < payloadLen; ++i) body[i] ^= mask[i & 3];

            if (opcode == 8) break; // Close
            if (opcode == 9) { // Ping -> Pong
                if (!WriteWsFrame(*browserSock, wsWriteMutex, 10, body.data(), body.size())) break;
                continue;
            }
            if (opcode == 10) continue; // Pong
            if (opcode != 2 || !fin) break;

            if (payloadLen == 1 && body[0] == 1) {
                {
                    std::lock_guard<std::mutex> lock(creditMutex);
                    ++credits;
                }
                creditCv.notify_one();
                continue;
            }
            if (payloadLen < 2 || body[0] != 0) break;

            asio::error_code writeEc;
            asio::write(*nativeSock, asio::buffer(body.data() + 1, payloadLen - 1), writeEc);
            if (writeEc) break;

            const std::uint8_t ack = 1;
            if (!WriteWsFrame(*browserSock, wsWriteMutex, 2, &ack, 1)) break;
        }

        closeBoth();
        if (forwardThread.joinable()) forwardThread.join();
        UntrackSocket(nativeSock);
    }
};

CollabPeerBridge::CollabPeerBridge()
    : impl(std::make_shared<Impl>())
{
}

CollabPeerBridge::~CollabPeerBridge()
{
    if (impl) impl->Stop();
}

std::string CollabPeerBridge::NewCode()
{
    std::random_device rd;
    std::string raw;
    raw.reserve(19);
    for (int i = 0; i < 16; ++i) {
        if (i > 0 && (i % 4) == 0) raw.push_back('-');
        raw.push_back(kCodeAlphabet[rd() & 31u]);
    }
    return raw;
}

std::optional<std::string> CollabPeerBridge::NormalizeCode(const std::string& input)
{
    std::string normalized;
    normalized.reserve(16);
    for (unsigned char c : input) {
        if (c == '-' || std::isspace(c)) continue;
        const char up = static_cast<char>(std::toupper(c));
        if (std::strchr(kCodeAlphabet, up) == nullptr) return std::nullopt;
        normalized.push_back(up);
    }
    if (normalized.size() != 16) return std::nullopt;
    return normalized;
}

bool CollabPeerBridge::StartHost(std::uint16_t hostTcpPort, const std::filesystem::path& webDir,
                                 const CollabPeerSettings& settings, std::string& outError)
{
    return impl->Start(true, hostTcpPort, NewCode(), webDir, settings, outError);
}

bool CollabPeerBridge::StartGuest(const std::string& sessionCode, const std::filesystem::path& webDir,
                                  const CollabPeerSettings& settings, std::string& outError)
{
    return impl->Start(false, 0, sessionCode, webDir, settings, outError);
}

void CollabPeerBridge::Stop()
{
    impl->Stop();
}

bool CollabPeerBridge::IsActive() const { return impl->active.load(); }
bool CollabPeerBridge::IsHost() const { return impl->host; }

bool CollabPeerBridge::IsReady() const
{
    std::lock_guard<std::mutex> lock(impl->stateMutex);
    return impl->status == "ready" || impl->status == "connected";
}

bool CollabPeerBridge::HelperAlive() const
{
    std::lock_guard<std::mutex> lock(impl->stateMutex);
    if (!impl->hasReport) return false;
    const auto age = std::chrono::steady_clock::now() - impl->lastReportTime;
    return age < std::chrono::seconds(12);
}

std::string CollabPeerBridge::Status() const
{
    std::lock_guard<std::mutex> lock(impl->stateMutex);
    return impl->status;
}

std::string CollabPeerBridge::LastError() const
{
    std::lock_guard<std::mutex> lock(impl->stateMutex);
    return impl->lastError;
}

std::string CollabPeerBridge::Code() const { return impl->code; }
std::string CollabPeerBridge::Url() const { return impl->url; }
std::uint16_t CollabPeerBridge::ClientPort() const { return impl->clientPort; }
