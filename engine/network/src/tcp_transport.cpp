// Made by AI
// Messages over TCP, and searching for games over UDP, with what comes with Windows and Linux.

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#endif

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>

#include "accursed/network/network.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr std::size_t longestMessage = 256 * 1024;      // bytes. Anyone who sends more is dropped
constexpr std::size_t mostWaiting = 8 * 1024 * 1024;    // bytes for someone who is too slow, before they are dropped
constexpr std::size_t mostConnections = 64;
constexpr std::size_t mostReadAtOnce = 1024 * 1024;     // bytes from each, every frame
constexpr const char* searchWords = "accursed: any games?";
constexpr const char* answerWords = "accursed: ";
constexpr std::size_t mostNearby = 50;

// ---- Where Windows and Linux differ ----
#ifdef _WIN32
using Size = int;       // of an address
using Yes = BOOL;       // for turning something on
constexpr int calmly = 0;
constexpr int noTakingOver = SO_EXCLUSIVEADDRUSE; // nobody else may take over the port
bool wouldWait() {
    const int error = WSAGetLastError();
    return error == WSAEWOULDBLOCK || error == WSAEINPROGRESS;
}
// Windows also reports that nobody listens at a place that was asked.
bool nobodyThere() { return WSAGetLastError() == WSAECONNRESET; }
constexpr int noMoreSending = SD_SEND;
void startNetwork() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) throw NetworkError("Windows could not start its network");
}
void stopNetwork() { WSACleanup(); }
#else
using SOCKET = int;
using Size = socklen_t;
using Yes = int;
constexpr int INVALID_SOCKET = -1, SOCKET_ERROR = -1;
constexpr int calmly = MSG_NOSIGNAL; // or the program ends when the other one is gone
constexpr int noTakingOver = SO_REUSEADDR; // that is so already, and with this the port can be used again at once
int closesocket(int socket) { return ::close(socket); }
constexpr int noMoreSending = SHUT_WR;
bool wouldWait() { return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINPROGRESS; }
bool nobodyThere() { return errno == ECONNREFUSED; }
void startNetwork() {}
void stopNetwork() {}
#endif

class Socket {
public:
    Socket() = default;
    explicit Socket(SOCKET socket) : socket_(socket) {}
    ~Socket() { close(); }
    Socket(Socket&& other) noexcept : socket_(std::exchange(other.socket_, INVALID_SOCKET)) {}
    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) {
            close();
            socket_ = std::exchange(other.socket_, INVALID_SOCKET);
        }
        return *this;
    }
    void close() {
        if (socket_ != INVALID_SOCKET) closesocket(std::exchange(socket_, INVALID_SOCKET));
    }
    [[nodiscard]] SOCKET get() const { return socket_; }
    [[nodiscard]] bool open() const { return socket_ != INVALID_SOCKET; }

private:
    SOCKET socket_ = INVALID_SOCKET;
};

void neverWait(const Socket& socket) {
#ifdef _WIN32
    u_long yes = 1;
    ioctlsocket(socket.get(), FIONBIO, &yes);
#else
    if (socket.open()) fcntl(socket.get(), F_SETFL, fcntl(socket.get(), F_GETFL) | O_NONBLOCK);
#endif
}
void turnOn(const Socket& socket, int level, int what) {
    const Yes yes = 1;
    setsockopt(socket.get(), level, what, reinterpret_cast<const char*>(&yes), sizeof(yes));
}

sockaddr_in placeOf(std::uint32_t address, int port) {
    sockaddr_in place{};
    place.sin_family = AF_INET;
    place.sin_addr.s_addr = htonl(address);
    place.sin_port = htons(static_cast<u_short>(port));
    return place;
}

std::string textOfPlace(const sockaddr_in& place) {
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &place.sin_addr, text, sizeof(text));
    return text;
}

class TcpTransport final : public Transport {
public:
    TcpTransport() { startNetwork(); }
    ~TcpTransport() override {
        close();
        searching_.close();
        stopNetwork();
    }

    void host(int port, bool onlyHere, const std::string& title) override {
        close();
        const std::uint32_t where = onlyHere ? INADDR_LOOPBACK : INADDR_ANY;
        listening_ = Socket(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));
        neverWait(listening_);
        turnOn(listening_, SOL_SOCKET, noTakingOver);
        const sockaddr_in place = placeOf(where, port);
        if (bind(listening_.get(), reinterpret_cast<const sockaddr*>(&place), sizeof(place)) != 0 || listen(listening_.get(), SOMAXCONN) != 0) {
            listening_.close();
            throw NetworkError("Port " + std::to_string(port) + " could not be opened. Another game may be using it");
        }
        // Without this one the game still works, but others have to type the address.
        answering_ = Socket(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        neverWait(answering_);
        if (bind(answering_.get(), reinterpret_cast<const sockaddr*>(&place), sizeof(place)) != 0) answering_.close();
        title_ = title.substr(0, 200);
    }

    void join(const std::string& address, int port) override {
        close();
        addrinfo wanted{}, *found = nullptr;
        wanted.ai_family = AF_INET;
        wanted.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(address.c_str(), std::to_string(port).c_str(), &wanted, &found) != 0 || !found) throw NetworkError("There is no computer at '" + address + "'");
        Connection made{.socket = Socket(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP))};
        neverWait(made.socket);
        const int result = connect(made.socket.get(), found->ai_addr, static_cast<Size>(found->ai_addrlen));
        const bool waits = result != 0 && wouldWait();
        freeaddrinfo(found);
        if (result != 0 && !waits) throw NetworkError("Could not connect to '" + address + "'");
        connections_[++last_] = std::move(made);
    }

    void send(int to, const std::string& message) override {
        const auto found = connections_.find(to);
        if (found == connections_.end() || found->second.leaves || message.size() > longestMessage) return;
        const auto size = static_cast<std::uint32_t>(message.size());
        for (int i = 0; i < 4; ++i) found->second.out += static_cast<char>((size >> (8 * i)) & 0xFF);
        found->second.out += message;
    }

    void drop(int who) override {
        if (const auto found = connections_.find(who); found != connections_.end()) found->second.leaves = true;
    }

    std::vector<Arrival> take() override {
        std::vector<Arrival> all;
        accept(all);
        answer();
        for (auto entry = connections_.begin(); entry != connections_.end();) {
            auto& [number, one] = *entry;
            bool good = one.ready || begin(one);
            if (good && one.ready && !one.told) {
                one.told = true;
                all.push_back({Arrival::Kind::opened, number, ""});
            }
            if (good && one.ready) good = (one.leaves || read(one, number, all)) && write(one) && !(one.leaves && one.out.empty()); // reading first, because writing to someone who left can lose their last words
            if (good) {
                ++entry;
                continue;
            }
            all.push_back({Arrival::Kind::closed, number, ""});
            entry = connections_.erase(entry);
        }
        return all;
    }

    void close() override {
        for (auto& [number, one] : connections_) {
            if (!one.ready) continue;
            (void)write(one); // such as a last goodbye
            // With something unread left, the other side would get an error instead of that goodbye.
            shutdown(one.socket.get(), noMoreSending);
            char piece[16384];
            while (recv(one.socket.get(), piece, sizeof(piece), 0) > 0) {}
        }
        connections_.clear();
        listening_.close();
        answering_.close();
    }

    void search(int port, bool onlyHere) override {
        nearby_.clear();
        searching_ = Socket(socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        neverWait(searching_);
        turnOn(searching_, SOL_SOCKET, SO_BROADCAST);
        const std::string words = searchWords;
        for (const std::uint32_t where : {std::uint32_t{INADDR_LOOPBACK}, std::uint32_t{INADDR_BROADCAST}}) {
            if (onlyHere && where != INADDR_LOOPBACK) continue;
            const sockaddr_in place = placeOf(where, port);
            sendto(searching_.get(), words.data(), static_cast<int>(words.size()), 0, reinterpret_cast<const sockaddr*>(&place), sizeof(place));
        }
    }

    std::vector<GameNearby> nearby() override {
        const std::string start = answerWords;
        while (searching_.open() && nearby_.size() < mostNearby) {
            const auto heard = hear(searching_);
            if (!heard) break;
            if (!heard->second.starts_with(start)) continue;
            const std::string address = textOfPlace(heard->first);
            // This computer can answer twice, once for each of its addresses.
            const GameNearby game{address, heard->second.substr(start.size())};
            if (std::none_of(nearby_.begin(), nearby_.end(), [&](const GameNearby& other) { return other.address == address; })) nearby_.push_back(game);
        }
        return nearby_;
    }

private:
    struct Connection {
        Socket socket;
        std::string in = {}, out = {};
        bool ready = false, told = false, leaves = false;
    };

    void accept(std::vector<Arrival>&) {
        while (listening_.open()) {
            Socket next(::accept(listening_.get(), nullptr, nullptr));
            if (!next.open()) return;
            if (connections_.size() >= mostConnections) continue; // which closes it
            neverWait(next);
            Connection made{.socket = std::move(next)};
            made.ready = true;
            quick(made);
            connections_[++last_] = std::move(made);
        }
    }

    // Small messages should not wait to be sent together.
    static void quick(const Connection& one) { turnOn(one.socket, IPPROTO_TCP, TCP_NODELAY); }

    // Whether a connection that is being made can still work out.
    static bool begin(Connection& one) {
        fd_set done, failed;
        FD_ZERO(&done);
        FD_ZERO(&failed);
        FD_SET(one.socket.get(), &done);
        FD_SET(one.socket.get(), &failed);
        timeval now{};
        if (select(static_cast<int>(one.socket.get()) + 1, nullptr, &done, &failed, &now) == SOCKET_ERROR || FD_ISSET(one.socket.get(), &failed)) return false;
        one.ready = FD_ISSET(one.socket.get(), &done) != 0;
        if (!one.ready) return true;
        // Linux says that it is ready as well when nobody was there.
        int problem = 0;
        Size size = sizeof(problem);
        if (getsockopt(one.socket.get(), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&problem), &size) != 0 || problem != 0) return false;
        quick(one);
        return true;
    }

    static bool write(Connection& one) {
        std::size_t sent = 0;
        while (sent < one.out.size()) {
            const auto count = ::send(one.socket.get(), one.out.data() + sent, static_cast<int>(std::min<std::size_t>(one.out.size() - sent, 65536)), calmly);
            if (count <= 0) {
                if (!wouldWait()) return false;
                break;
            }
            sent += static_cast<std::size_t>(count);
        }
        one.out.erase(0, sent);
        return one.out.size() < mostWaiting;
    }

    static bool read(Connection& one, int number, std::vector<Arrival>& all) {
        char piece[16384];
        bool open = true;
        for (std::size_t total = 0; total < mostReadAtOnce;) {
            const auto count = recv(one.socket.get(), piece, sizeof(piece), 0);
            if (count <= 0) {
                open = count < 0 && wouldWait();
                break;
            }
            one.in.append(piece, static_cast<std::size_t>(count));
            total += static_cast<std::size_t>(count);
        }
        std::size_t at = 0;
        while (one.in.size() - at >= 4) {
            std::size_t size = 0;
            for (int i = 0; i < 4; ++i) size |= static_cast<std::size_t>(static_cast<unsigned char>(one.in[at + static_cast<std::size_t>(i)])) << (8 * i);
            if (size > longestMessage) return false;
            if (one.in.size() - at - 4 < size) break;
            all.push_back({Arrival::Kind::message, number, one.in.substr(at + 4, size)});
            at += 4 + size;
        }
        one.in.erase(0, at);
        return open;
    }

    static std::optional<std::pair<sockaddr_in, std::string>> hear(const Socket& socket) {
        char piece[512];
        sockaddr_in from{};
        Size size = sizeof(from);
        for (int tries = 0; tries < 8; ++tries) {
            const auto count = recvfrom(socket.get(), piece, sizeof(piece), 0, reinterpret_cast<sockaddr*>(&from), &size);
            if (count >= 0) return std::pair{from, std::string(piece, static_cast<std::size_t>(count))};
            if (!nobodyThere()) break;
        }
        return std::nullopt;
    }

    // Tells those who search about this game.
    void answer() {
        for (int i = 0; i < 20 && answering_.open(); ++i) {
            const auto heard = hear(answering_);
            if (!heard) return;
            if (heard->second != searchWords) continue;
            const std::string words = answerWords + title_;
            sendto(answering_.get(), words.data(), static_cast<int>(words.size()), 0, reinterpret_cast<const sockaddr*>(&heard->first), sizeof(heard->first));
        }
    }

    Socket listening_, answering_, searching_;
    std::string title_;
    std::map<int, Connection> connections_;
    std::vector<GameNearby> nearby_;
    int last_ = 0;
};

} // namespace

std::unique_ptr<Transport> makeTcpTransport() { return std::make_unique<TcpTransport>(); }

} // namespace accursed
