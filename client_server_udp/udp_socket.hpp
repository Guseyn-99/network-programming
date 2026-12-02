#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

struct UdpAddress
{
    std::string ip;
    std::uint16_t port;
    bool operator==(const UdpAddress&) const = default;
};

struct Datagram
{
    UdpAddress sender;
    std::string data;
};

class UdpSocket
{
public:
    UdpSocket(const std::string& ip, std::uint16_t port);
    ~UdpSocket();
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    void Send(const UdpAddress& destination, const std::string& data) const;
    std::optional<Datagram> Receive(int timeoutMs) const;

private:
    struct Handle;
    std::unique_ptr<Handle> handle_;
};
