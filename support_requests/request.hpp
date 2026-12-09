#pragma once

#include "tcp_client.hpp"

#include <cmath>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <string>

struct Request
{
    std::string name;
    std::string problem;
    int priority = 0;
    double hours = 0;

    void Validate() const
    {
        if (name.empty() || name.size() > 200 || problem.empty() || problem.size() > 10000 ||
            priority < 1 || priority > 3 || !std::isfinite(hours) || hours <= 0)
            throw std::invalid_argument("Invalid request fields");
    }

    std::string Serialize() const
    {
        Validate();
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::quoted(name) << ' ' << std::quoted(problem) << ' ' << priority << ' '
            << std::setprecision(std::numeric_limits<double>::max_digits10) << hours;
        return out.str();
    }

    static Request Deserialize(const std::string& data)
    {
        Request request;
        std::istringstream in(data);
        in.imbue(std::locale::classic());
        if (!(in >> std::quoted(request.name) >> std::quoted(request.problem)
                 >> request.priority >> request.hours))
            throw std::invalid_argument("Malformed request");
        in >> std::ws;
        if (!in.eof())
            throw std::invalid_argument("Unexpected data after request");
        request.Validate();
        return request;
    }
};

inline std::ostream& operator<<(std::ostream& out, const Request& request)
{
    return out << "Applicant: " << request.name << '\n'
               << "Problem: " << request.problem << '\n'
               << "Priority: " << request.priority << " (1=low, 2=normal, 3=high)\n"
               << "Resolution time: " << request.hours << " hours\n";
}

// TCP is a byte stream: the first four bytes contain the message size, high byte first.
inline void SendMessage(const TcpClient& client, const std::string& data)
{
    if (data.size() > 65536)
        throw std::length_error("Message too large");
    const auto size = static_cast<std::uint32_t>(data.size());
    std::string packet;
    for (int shift = 24; shift >= 0; shift -= 8)
        packet += static_cast<char>((size >> shift) & 255U);
    client.Send(packet + data);
}

inline std::string ReceiveMessage(const TcpClient& client)
{
    std::string packet;
    while (packet.size() < 4)
    {
        const auto part = client.Receive();
        if (part.empty())
            throw std::runtime_error("Connection closed before message header");
        packet += part;
    }
    std::uint32_t size = 0;
    for (std::size_t i = 0; i < 4; ++i)
        size = (size << 8) | static_cast<unsigned char>(packet[i]);
    if (size > 65536)
        throw std::length_error("Message too large");
    while (packet.size() < 4 + size)
    {
        const auto part = client.Receive();
        if (part.empty())
            throw std::runtime_error("Connection closed before message body");
        packet += part;
    }
    if (packet.size() != 4 + size)
        throw std::invalid_argument("Expected one message per connection");
    return packet.substr(4);
}
