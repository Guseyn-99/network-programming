#include "udp_socket.hpp"

#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace
{
// Формат пакетов из примера преподавателя.
// https://github.com/worriedlemon/TOPCollege-SysNet/tree/tftp_proto
enum Opcode : std::uint16_t { RRQ = 1, WRQ, DATA, ACK, ERROR };
constexpr std::size_t HeaderSize = 4;
constexpr std::size_t BlockSize = 512;

std::uint16_t Number(const std::string& packet, std::size_t offset)
{
    return static_cast<std::uint16_t>(
        (static_cast<unsigned char>(packet[offset]) << 8)
        | static_cast<unsigned char>(packet[offset + 1]));
}

std::string Header(Opcode opcode, std::uint16_t block)
{
    return {0, static_cast<char>(opcode),
            static_cast<char>(block >> 8), static_cast<char>(block & 0xff)};
}

void SendError(const UdpSocket& socket, const UdpAddress& peer,
               std::uint16_t code, const std::string& message)
{
    socket.Send(peer, Header(ERROR, code) + message + '\0');
}

std::optional<std::string> Exchange(const UdpSocket& socket, const UdpAddress& peer,
                                    const std::string& reply, Opcode expected,
                                    std::uint16_t block)
{
    for (int attempt = 0; attempt < 5; ++attempt)
    {
        socket.Send(peer, reply);
        const auto deadline = Clock::now() + std::chrono::seconds(1);
        while (Clock::now() < deadline)
        {
            const auto packet = socket.Receive(100);
            if (!packet || packet->sender != peer || packet->data.size() < HeaderSize)
                continue;
            const auto opcode = Number(packet->data, 0);
            if (opcode == ERROR)
                return std::nullopt;
            if (opcode != expected || packet->data.size() > HeaderSize + BlockSize
                || (expected == ACK && packet->data.size() != HeaderSize))
                continue;
            const auto received = Number(packet->data, 2);
            if (received == block)
                return packet->data;
            if (expected == DATA && received == static_cast<std::uint16_t>(block - 1))
                socket.Send(peer, reply);
        }
    }
    return std::nullopt;
}

void SendFile(const UdpSocket& socket, const UdpAddress& peer, const fs::path& path)
{
    std::error_code error;
    if (!fs::is_regular_file(fs::symlink_status(path, error)))
    {
        SendError(socket, peer, 1, "File not found");
        return;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        SendError(socket, peer, 2, "Cannot read file");
        return;
    }

    for (std::uint16_t block = 1; ; ++block)
    {
        auto packet = Header(DATA, block);
        packet.resize(HeaderSize + BlockSize);
        file.read(packet.data() + HeaderSize, static_cast<std::streamsize>(BlockSize));
        if (file.bad() || (file.fail() && !file.eof()))
        {
            SendError(socket, peer, 0, "Read error");
            return;
        }
        packet.resize(HeaderSize + static_cast<std::size_t>(file.gcount()));
        if (!Exchange(socket, peer, packet, ACK, block) || packet.size() < HeaderSize + BlockSize)
            return;
    }
}

void StoreFile(const UdpSocket& socket, const UdpAddress& peer, fs::path path)
{
    const auto original = path;
    for (unsigned suffix = 1; fs::exists(fs::symlink_status(path)); ++suffix)
    {
        auto name = original.stem();
        name += "_" + std::to_string(suffix);
        name += original.extension();
        path = original.parent_path() / name;
    }

    // x запрещает перезапись, даже если имя заняли после проверки.
    std::FILE* file = std::fopen(path.string().c_str(), "wbx");
    if (!file)
    {
        SendError(socket, peer, 2, "Cannot create file");
        return;
    }

    bool saved = false;
    try
    {
        auto ack = Header(ACK, 0);
        for (std::uint16_t block = 1; ; ++block)
        {
            const auto packet = Exchange(socket, peer, ack, DATA, block);
            if (!packet)
                break;
            const auto size = packet->size() - HeaderSize;
            if (std::fwrite(packet->data() + HeaderSize, 1, size, file) != size)
            {
                SendError(socket, peer, 3, "Cannot write file");
                break;
            }

            ack = Header(ACK, block);
            if (size < BlockSize)
            {
                saved = std::fclose(file) == 0;
                file = nullptr;
                if (saved)
                {
                    socket.Send(peer, ack);
                    std::cout << "Saved: " << path << std::endl;
                    const auto duplicate = socket.Receive(1200);
                    if (duplicate && duplicate->sender == peer && duplicate->data == *packet)
                        socket.Send(peer, ack);
                }
                else
                    SendError(socket, peer, 3, "Cannot close file");
                break;
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "Upload failed: " << error.what() << std::endl;
    }
    if (file)
        std::fclose(file);
    if (!saved)
    {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
}

bool ValidName(std::string_view name)
{
    // Клиент задаёт только имя файла, без пути и специальных имён Windows.
    if (name.empty() || name.size() > 200 || name == "." || name == ".."
        || name.back() == '.' || name.back() == ' ')
        return false;
    for (unsigned char ch : name)
    {
        if (ch < 32 || ch == 127 || std::string_view("/\\:*?\"<>|").find(static_cast<char>(ch))
                                      != std::string_view::npos)
            return false;
    }

    auto base = std::string(name.substr(0, name.find('.')));
    while (!base.empty() && base.back() == ' ')
        base.pop_back();
    for (auto& ch : base)
        if (ch >= 'a' && ch <= 'z')
            ch = static_cast<char>(ch - 'a' + 'A');
    if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL"
        || base == "CONIN$" || base == "CONOUT$")
        return false;
    if (base.starts_with("COM") || base.starts_with("LPT"))
    {
        const auto digit = std::string_view(base).substr(3);
        if ((digit.size() == 1 && digit[0] >= '0' && digit[0] <= '9')
            || digit == "\xc2\xb9" || digit == "\xc2\xb2" || digit == "\xc2\xb3")
            return false;
    }
    return true;
}

void HandleRequest(const UdpSocket& socket, const Datagram& request)
{
    const auto& data = request.data;
    const auto opcode = Number(data, 0);
    const auto nameEnd = data.find('\0', 2);
    const auto modeEnd = nameEnd == std::string::npos
        ? std::string::npos : data.find('\0', nameEnd + 1);
    if (modeEnd == std::string::npos || (opcode != WRQ && opcode != RRQ))
    {
        SendError(socket, request.sender, 4, "Expected RRQ or WRQ");
        return;
    }
    const auto name = data.substr(2, nameEnd - 2);
    auto mode = data.substr(nameEnd + 1, modeEnd - nameEnd - 1);
    for (auto& ch : mode)
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    if (!ValidName(name) || mode != "octet")
    {
        SendError(socket, request.sender, 4, "Use a file name and octet mode");
        return;
    }

    const auto path = fs::path(TFTP_FILES_DIR) / fs::path(std::u8string(name.begin(), name.end()));
    if (opcode == WRQ)
        StoreFile(socket, request.sender, path);
    else
        SendFile(socket, request.sender, path);
}

std::uint16_t ParsePort(int argc, char* argv[])
{
    if (argc == 1)
        return 6969;
    const std::string text = argv[1];
    unsigned port = 0;
    const auto end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, port);
    if (argc != 2 || parsed.ec != std::errc{} || parsed.ptr != end || port == 0 || port > 65535)
        throw std::invalid_argument("Usage: server_tftp [port]");
    return static_cast<std::uint16_t>(port);
}
}

int main(int argc, char* argv[])
{
    try
    {
        const auto port = ParsePort(argc, argv);
        const UdpSocket listener("127.0.0.1", port);
        std::cout << "TFTP server listening on 127.0.0.1:" << port << std::endl;
        while (true)
        {
            const auto request = listener.Receive(1000);
            if (!request || request->data.size() < 2)
                continue;

            try
            {
                const UdpSocket transfer("127.0.0.1", std::uint16_t{0});
                HandleRequest(transfer, *request);
            }
            catch (const std::exception& error)
            {
                std::cerr << "Transfer failed: " << error.what() << std::endl;
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "TFTP server error: " << error.what() << std::endl;
        return 1;
    }
}
