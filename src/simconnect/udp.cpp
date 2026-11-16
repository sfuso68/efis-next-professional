#include "efis/simconnect/udp.hpp"

#include <cerrno>
#include <cstring>
#include <string>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
using socket_t = SOCKET;
inline constexpr std::intptr_t invalid_socket_value = static_cast<std::intptr_t>(INVALID_SOCKET);
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
using socket_t = int;
inline constexpr std::intptr_t invalid_socket_value = -1;
#endif

namespace efis::simconnect {
namespace {

#if defined(_WIN32)
// Winsock pretende di essere avviato prima dell'uso e spento dopo. Farlo con
// uno statico di funzione significa che accade una volta sola, alla prima
// apertura, e che non accade affatto in un programma che non apre socket.
struct WinsockGuard final {
    bool ready{};
    WinsockGuard() {
        WSADATA data{};
        ready = ::WSAStartup(MAKEWORD(2, 2), &data) == 0;
    }
    ~WinsockGuard() {
        if (ready) ::WSACleanup();
    }
};

[[nodiscard]] bool ensure_started() {
    static WinsockGuard guard;
    return guard.ready;
}

[[nodiscard]] std::string last_error_text() {
    const int code = ::WSAGetLastError();
    return "errore di rete " + std::to_string(code);
}
#else
[[nodiscard]] bool ensure_started() { return true; }

[[nodiscard]] std::string last_error_text() {
    return std::string("errore di rete: ") + std::strerror(errno);
}
#endif

void close_socket(std::intptr_t handle) noexcept {
    if (handle == invalid_socket_value) return;
#if defined(_WIN32)
    ::closesocket(static_cast<socket_t>(handle));
#else
    ::close(static_cast<socket_t>(handle));
#endif
}

[[nodiscard]] bool set_non_blocking(std::intptr_t handle) noexcept {
#if defined(_WIN32)
    u_long mode = 1;
    return ::ioctlsocket(static_cast<socket_t>(handle), FIONBIO, &mode) == 0;
#else
    const int flags = ::fcntl(static_cast<socket_t>(handle), F_GETFL, 0);
    if (flags < 0) return false;
    return ::fcntl(static_cast<socket_t>(handle), F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

}  // namespace

// --- Mittente ---------------------------------------------------------------

UdpSender::UdpSender(UdpSender&& other) noexcept
    : socket_(other.socket_), destination_size_(other.destination_size_) {
    std::memcpy(destination_, other.destination_, sizeof(destination_));
    other.socket_ = invalid_socket_value;
    other.destination_size_ = 0;
}

UdpSender& UdpSender::operator=(UdpSender&& other) noexcept {
    if (this == &other) return *this;
    close();
    socket_ = other.socket_;
    destination_size_ = other.destination_size_;
    std::memcpy(destination_, other.destination_, sizeof(destination_));
    other.socket_ = invalid_socket_value;
    other.destination_size_ = 0;
    return *this;
}

UdpSender::~UdpSender() { close(); }

bool UdpSender::is_open() const noexcept { return socket_ != invalid_socket_value; }

void UdpSender::close() noexcept {
    close_socket(socket_);
    socket_ = invalid_socket_value;
    destination_size_ = 0;
}

bool UdpSender::open(const std::string& host, std::uint16_t port, std::string& error) {
    close();
    if (!ensure_started()) {
        error = "non si riesce ad avviare lo stack di rete";
        return false;
    }

    addrinfo hints{};
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    hints.ai_protocol = IPPROTO_UDP;

    addrinfo* resolved = nullptr;
    const std::string service = std::to_string(port);
    if (::getaddrinfo(host.c_str(), service.c_str(), &hints, &resolved) != 0 ||
        resolved == nullptr) {
        error = "nome o indirizzo non risolvibile: " + host;
        return false;
    }
    if (resolved->ai_addrlen > sizeof(destination_)) {
        ::freeaddrinfo(resolved);
        error = "indirizzo di destinazione piu' lungo del previsto";
        return false;
    }

    const std::intptr_t handle = static_cast<std::intptr_t>(
        ::socket(resolved->ai_family, resolved->ai_socktype, resolved->ai_protocol));
    if (handle == invalid_socket_value) {
        ::freeaddrinfo(resolved);
        error = last_error_text();
        return false;
    }

    std::memcpy(destination_, resolved->ai_addr, resolved->ai_addrlen);
    destination_size_ = static_cast<std::size_t>(resolved->ai_addrlen);
    ::freeaddrinfo(resolved);

    // Anche in scrittura: un socket bloccante puo' fermare il ciclo del
    // simulatore se il buffer di uscita si riempie, e un fotogramma perso e'
    // preferibile a un simulatore che singhiozza.
    if (!set_non_blocking(handle)) {
        error = last_error_text();
        close_socket(handle);
        return false;
    }
    socket_ = handle;
    return true;
}

bool UdpSender::send(std::span<const std::byte> datagram) noexcept {
    if (!is_open() || destination_size_ == 0) return false;
    const auto* address = reinterpret_cast<const sockaddr*>(destination_);
#if defined(_WIN32)
    const int sent = ::sendto(static_cast<socket_t>(socket_),
                              reinterpret_cast<const char*>(datagram.data()),
                              static_cast<int>(datagram.size()), 0, address,
                              static_cast<int>(destination_size_));
    return sent == static_cast<int>(datagram.size());
#else
    const ssize_t sent = ::sendto(static_cast<socket_t>(socket_), datagram.data(),
                                  datagram.size(), 0, address,
                                  static_cast<socklen_t>(destination_size_));
    return sent == static_cast<ssize_t>(datagram.size());
#endif
}

// --- Ricevitore -------------------------------------------------------------

UdpReceiver::UdpReceiver(UdpReceiver&& other) noexcept : socket_(other.socket_) {
    other.socket_ = invalid_socket_value;
}

UdpReceiver& UdpReceiver::operator=(UdpReceiver&& other) noexcept {
    if (this == &other) return *this;
    close();
    socket_ = other.socket_;
    other.socket_ = invalid_socket_value;
    return *this;
}

UdpReceiver::~UdpReceiver() { close(); }

bool UdpReceiver::is_open() const noexcept { return socket_ != invalid_socket_value; }

void UdpReceiver::close() noexcept {
    close_socket(socket_);
    socket_ = invalid_socket_value;
}

bool UdpReceiver::open(std::uint16_t port, const std::string& bind_address,
                       std::string& error) {
    close();
    if (!ensure_started()) {
        error = "non si riesce ad avviare lo stack di rete";
        return false;
    }

    const std::intptr_t handle =
        static_cast<std::intptr_t>(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
    if (handle == invalid_socket_value) {
        error = last_error_text();
        return false;
    }

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = ::htons(port);
    if (bind_address.empty()) {
        address.sin_addr.s_addr = ::htonl(INADDR_ANY);
    } else if (::inet_pton(AF_INET, bind_address.c_str(), &address.sin_addr) != 1) {
        close_socket(handle);
        error = "indirizzo di ascolto non valido: " + bind_address;
        return false;
    }

    if (::bind(static_cast<socket_t>(handle), reinterpret_cast<const sockaddr*>(&address),
               sizeof(address)) != 0) {
        error = last_error_text() + " (porta " + std::to_string(port) + ")";
        close_socket(handle);
        return false;
    }
    if (!set_non_blocking(handle)) {
        error = last_error_text();
        close_socket(handle);
        return false;
    }
    socket_ = handle;
    return true;
}

std::size_t UdpReceiver::receive(std::span<std::byte> out) noexcept {
    if (!is_open() || out.empty()) return 0;
#if defined(_WIN32)
    const int received = ::recvfrom(static_cast<socket_t>(socket_),
                                    reinterpret_cast<char*>(out.data()),
                                    static_cast<int>(out.size()), 0, nullptr, nullptr);
    if (received <= 0) return 0;
    return static_cast<std::size_t>(received);
#else
    const ssize_t received =
        ::recvfrom(static_cast<socket_t>(socket_), out.data(), out.size(), 0, nullptr,
                   nullptr);
    if (received <= 0) return 0;
    return static_cast<std::size_t>(received);
#endif
}

}  // namespace efis::simconnect
