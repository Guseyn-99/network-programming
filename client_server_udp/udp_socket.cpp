#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "udp_socket.hpp"

#include <array>
#include <stdexcept>
#include <system_error>

namespace
{
#ifdef _WIN32
using NativeSocket = SOCKET;
using AddressSize = int;
constexpr NativeSocket InvalidSocket = INVALID_SOCKET;
int LastError() { return WSAGetLastError(); }

struct SocketRuntime
{
    SocketRuntime()
    {
        WSADATA data{};
        const int error = WSAStartup(MAKEWORD(2, 2), &data);
        if (error != 0)
            throw std::system_error(error, std::system_category(), "WSAStartup");
    }
    ~SocketRuntime() { WSACleanup(); }
};
#else
using NativeSocket = int;
using AddressSize = socklen_t;
constexpr NativeSocket InvalidSocket = -1;
int LastError() { return errno; }
#endif

sockaddr_in NativeAddress(const UdpAddress& address)
{
    sockaddr_in result{};
    result.sin_family = AF_INET;
    result.sin_port = htons(address.port);
    if (::inet_pton(AF_INET, address.ip.c_str(), &result.sin_addr) != 1)
        throw std::invalid_argument("Invalid IPv4 address");
    return result;
}
}

struct UdpSocket::Handle
{
#ifdef _WIN32
    SocketRuntime runtime;
#endif
    NativeSocket value = InvalidSocket;

    ~Handle()
    {
        if (value == InvalidSocket)
            return;
#ifdef _WIN32
        ::closesocket(value);
#else
        ::close(value);
#endif
    }
};

UdpSocket::UdpSocket(const std::string& ip, std::uint16_t port)
    : handle_(std::make_unique<Handle>())
{
    handle_->value = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (handle_->value == InvalidSocket)
        throw std::system_error(LastError(), std::system_category(), "socket");
    const auto address = NativeAddress({ip, port});
    if (::bind(handle_->value, reinterpret_cast<const sockaddr*>(&address),
               static_cast<AddressSize>(sizeof(address))) != 0)
        throw std::system_error(LastError(), std::system_category(), "bind");
}

UdpSocket::~UdpSocket() = default;

void UdpSocket::Send(const UdpAddress& destination, const std::string& data) const
{
    if (data.size() > 1024)
        throw std::invalid_argument("UDP message is too long");
    const auto address = NativeAddress(destination);
    const auto sent = ::sendto(handle_->value, data.data(), static_cast<int>(data.size()), 0,
                               reinterpret_cast<const sockaddr*>(&address),
                               static_cast<AddressSize>(sizeof(address)));
    if (sent < 0)
        throw std::system_error(LastError(), std::system_category(), "sendto");
    if (static_cast<std::size_t>(sent) != data.size())
        throw std::runtime_error("Incomplete UDP send");
}

std::optional<Datagram> UdpSocket::Receive(int timeoutMs) const
{
    fd_set readers;
    FD_ZERO(&readers);
    FD_SET(handle_->value, &readers);
    timeval timeout{};
    timeout.tv_sec = timeoutMs / 1000;
    timeout.tv_usec = (timeoutMs % 1000) * 1000;
#ifdef _WIN32
    const int ready = ::select(0, &readers, nullptr, nullptr, &timeout);
#else
    const int ready = ::select(handle_->value + 1, &readers, nullptr, nullptr, &timeout);
#endif
    if (ready < 0)
        throw std::system_error(LastError(), std::system_category(), "select");
    if (ready == 0)
        return std::nullopt;

    // Полный UDP-буфер позволяет безопасно отбросить слишком длинную датаграмму.
    std::array<char, 65536> buffer{};
    sockaddr_in sender{};
    AddressSize length = sizeof(sender);
    const auto count = ::recvfrom(handle_->value, buffer.data(), static_cast<int>(buffer.size()), 0,
                                   reinterpret_cast<sockaddr*>(&sender), &length);
    if (count < 0)
    {
#ifdef _WIN32
        // ICMP-ответ от закрытого порта одного клиента не завершает UDP-сервер.
        if (LastError() == WSAECONNRESET)
            return std::nullopt;
#endif
        throw std::system_error(LastError(), std::system_category(), "recvfrom");
    }
    if (count > 1024)
        return std::nullopt;

    std::array<char, INET_ADDRSTRLEN> ip{};
    if (!::inet_ntop(AF_INET, &sender.sin_addr, ip.data(), static_cast<AddressSize>(ip.size())))
        throw std::system_error(LastError(), std::system_category(), "inet_ntop");
    return Datagram{{std::string(ip.data()), ntohs(sender.sin_port)},
                    std::string(buffer.data(), static_cast<std::size_t>(count))};
}
