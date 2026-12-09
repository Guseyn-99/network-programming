#include "udp_socket.hpp"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace
{
// Как в базовом примере, два байта кода операции и два байта номера блока.
enum Opcode : std::uint16_t { RRQ = 1, WRQ, DATA, ACK, ERROR };
constexpr std::size_t HeaderSize = 4;
constexpr std::size_t BlockSize = 512;

std::uint16_t ReadNumber(const std::string& packet, std::size_t offset)
{
    return static_cast<std::uint16_t>(
        (static_cast<unsigned char>(packet[offset]) << 8)
        | static_cast<unsigned char>(packet[offset + 1]));
}

std::string Header(Opcode opcode, std::uint16_t number)
{
    return {0, static_cast<char>(opcode),
            static_cast<char>(number >> 8), static_cast<char>(number & 0xff)};
}

void SendError(const UdpSocket& socket, const UdpAddress& peer,
               std::uint16_t code, std::string_view message)
{
    auto packet = Header(ERROR, code);
    packet.append(message);
    packet.push_back('\0');
    socket.Send(peer, packet);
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

class UploadFile
{
public:
    UploadFile(const fs::path& directory, const fs::path& name)
    {
        for (unsigned suffix = 0; ; ++suffix)
        {
            actualPath_ = directory / name;
            if (suffix != 0)
            {
                auto uniqueName = name.stem();
                uniqueName += "_" + std::to_string(suffix);
                uniqueName += name.extension();
                actualPath_ = directory / uniqueName;
            }

            std::error_code statusError;
            if (fs::exists(fs::symlink_status(actualPath_, statusError)))
                continue;

            // Режим x создаёт файл только при отсутствии этого имени.
#ifdef _WIN32
            const int error = _wfopen_s(&file_, actualPath_.c_str(), L"wbx");
#else
            file_ = std::fopen(actualPath_.c_str(), "wbx");
            const int error = errno;
#endif
            if (file_)
                return;
            if (error != EEXIST)
                throw std::system_error(error, std::generic_category(), "create file");
        }
    }

    ~UploadFile()
    {
        if (file_)
            std::fclose(file_);
        if (!finished_)
        {
            std::error_code ignored;
            fs::remove(actualPath_, ignored);
        }
    }

    UploadFile(const UploadFile&) = delete;
    UploadFile& operator=(const UploadFile&) = delete;

    bool Write(std::string_view bytes)
    {
        return std::fwrite(bytes.data(), 1, bytes.size(), file_) == bytes.size();
    }

    bool Finish()
    {
        const int result = std::fclose(file_);
        file_ = nullptr;
        finished_ = (result == 0);
        return finished_;
    }

    const fs::path& Path() const { return actualPath_; }

private:
    fs::path actualPath_;
    std::FILE* file_ = nullptr;
    bool finished_ = false;
};

struct FinishedWrite
{
    std::unique_ptr<UdpSocket> socket;
    UdpAddress peer;
    std::string lastData;
    std::string lastAck;
    Clock::time_point expires;
};

class TftpServer
{
public:
    explicit TftpServer(std::uint16_t port) : listener_("127.0.0.1", port) {}

    void Run()
    {
        while (true)
        {
            RepeatFinalAcks();
            const auto request = listener_.Receive(100);
            if (!request || request->data.size() < 2)
                continue;
            try
            {
                HandleRequest(*request);
            }
            catch (const std::exception& error)
            {
                std::cerr << "Transfer failed: " << error.what() << std::endl;
            }
        }
    }

private:
    UdpSocket listener_;
    std::vector<FinishedWrite> finished_;

    void RepeatFinalAcks()
    {
        std::erase_if(finished_, [](const FinishedWrite& item) {
            return item.expires <= Clock::now();
        });
        for (const auto& item : finished_)
        {
            const auto packet = item.socket->Receive(0);
            if (packet && packet->sender == item.peer && packet->data == item.lastData)
                item.socket->Send(item.peer, item.lastAck);
        }
    }

    std::optional<std::string> Exchange(const UdpSocket& transfer, const Datagram& request,
                                        const std::string& reply, Opcode expected,
                                        std::uint16_t block)
    {
        for (int attempt = 0; attempt < 5; ++attempt)
        {
            transfer.Send(request.sender, reply);
            const auto deadline = Clock::now() + std::chrono::seconds(1);
            while (Clock::now() < deadline)
            {
                RepeatFinalAcks();
                if (const auto pending = listener_.Receive(0))
                {
                    if (pending->sender == request.sender && pending->data == request.data)
                    {
                        if (block == 1)
                            transfer.Send(request.sender, reply);
                    }
                    else if (pending->data.size() >= 2
                             && (ReadNumber(pending->data, 0) == RRQ
                                 || ReadNumber(pending->data, 0) == WRQ))
                        SendError(listener_, pending->sender, 0, "Server busy, try again");
                }

                const auto packet = transfer.Receive(100);
                if (!packet || packet->data.size() < 2)
                    continue;
                if (packet->sender != request.sender)
                {
                    SendError(transfer, packet->sender, 5, "Unknown transfer ID");
                    continue;
                }
                const auto opcode = ReadNumber(packet->data, 0);
                if (opcode == ERROR)
                    return std::nullopt;
                if (opcode != expected || packet->data.size() < HeaderSize
                    || (expected == ACK && packet->data.size() != HeaderSize)
                    || packet->data.size() > HeaderSize + BlockSize)
                {
                    SendError(transfer, request.sender, 4, "Invalid TFTP packet");
                    return std::nullopt;
                }

                const auto receivedBlock = ReadNumber(packet->data, 2);
                if (receivedBlock == block)
                    return packet->data;
                // Повтор предыдущего DATA подтверждаем, но второй раз не записываем.
                if (expected == DATA && receivedBlock == static_cast<std::uint16_t>(block - 1))
                    transfer.Send(request.sender, reply);
            }
        }
        std::cerr << "Transfer timed out for " << request.sender.ip << ':' << request.sender.port
                  << std::endl;
        return std::nullopt;
    }

    void HandleRequest(const Datagram& request)
    {
        const auto opcode = ReadNumber(request.data, 0);
        if (opcode != WRQ && opcode != RRQ)
        {
            if (opcode != ERROR)
                SendError(listener_, request.sender, 4, "Expected RRQ or WRQ");
            return;
        }

        auto transfer = std::make_unique<UdpSocket>("127.0.0.1", 0);
        const auto nameEnd = request.data.find('\0', 2);
        const auto modeEnd = nameEnd == std::string::npos
            ? std::string::npos : request.data.find('\0', nameEnd + 1);
        if (modeEnd == std::string::npos)
        {
            SendError(*transfer, request.sender, 4, "Invalid TFTP request");
            return;
        }
        const auto name = request.data.substr(2, nameEnd - 2);
        if (!ValidName(name))
        {
            SendError(*transfer, request.sender, 2, "Invalid file name");
            return;
        }

        auto mode = request.data.substr(nameEnd + 1, modeEnd - nameEnd - 1);
        for (auto& ch : mode)
            if (ch >= 'A' && ch <= 'Z')
                ch = static_cast<char>(ch - 'A' + 'a');
        if (mode != "octet")
        {
            SendError(*transfer, request.sender, 4, "Use octet mode");
            return;
        }

        const fs::path fileName{std::u8string(name.begin(), name.end())};
        try
        {
            if (opcode == WRQ)
                StoreFile(transfer, request, fileName);
            else
                SendFile(*transfer, request, fileName);
        }
        catch (const std::system_error& error)
        {
            SendError(*transfer, request.sender, 2, "Cannot access file or complete transfer");
            throw;
        }
    }

    void StoreFile(std::unique_ptr<UdpSocket>& transfer, const Datagram& request,
                   const fs::path& fileName)
    {
        UploadFile file(fs::path(TFTP_FILES_DIR), fileName);
        auto ack = Header(ACK, 0);
        for (std::uint16_t block = 1; ; ++block)
        {
            const auto packet = Exchange(*transfer, request, ack, DATA, block);
            if (!packet)
                return;
            const auto bytes = std::string_view(*packet).substr(HeaderSize);
            if (!file.Write(bytes) || (bytes.size() < BlockSize && !file.Finish()))
            {
                SendError(*transfer, request.sender, 3, "Cannot write file");
                return;
            }

            ack = Header(ACK, block);
            if (bytes.size() < BlockSize)
            {
                transfer->Send(request.sender, ack);
                std::cout << "Saved: " << file.Path() << std::endl;
                // Оставляем порт передачи доступным для повтора последнего ACK.
                if (finished_.size() == 16)
                    finished_.erase(finished_.begin());
                finished_.push_back({std::move(transfer), request.sender, *packet, ack,
                                     Clock::now() + std::chrono::seconds(6)});
                return;
            }
        }
    }

    void SendFile(const UdpSocket& transfer, const Datagram& request, const fs::path& name)
    {
        const auto path = fs::path(TFTP_FILES_DIR) / name;
        std::error_code error;
        if (!fs::is_regular_file(fs::symlink_status(path, error)) || error)
        {
            SendError(transfer, request.sender, 1, "File not found");
            return;
        }
        std::ifstream file(path, std::ios::binary);
        if (!file.is_open())
        {
            SendError(transfer, request.sender, 2, "Cannot read file");
            return;
        }
        for (std::uint16_t block = 1; ; ++block)
        {
            auto packet = Header(DATA, block);
            packet.resize(HeaderSize + BlockSize);
            file.read(packet.data() + HeaderSize, static_cast<std::streamsize>(BlockSize));
            if (file.bad() || (file.fail() && !file.eof()))
            {
                SendError(transfer, request.sender, 0, "Read error");
                return;
            }
            packet.resize(HeaderSize + static_cast<std::size_t>(file.gcount()));
            if (!Exchange(transfer, request, packet, ACK, block)
                || packet.size() < HeaderSize + BlockSize)
                return;
        }
    }
};

std::uint16_t ParsePort(int argc, char* argv[])
{
    if (argc == 1)
        return 6969;
    const std::string_view value = argv[1];
    unsigned port = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), port);
    if (argc != 2 || parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()
        || port == 0 || port > 65535)
        throw std::invalid_argument("Usage: server_tftp [port]");
    return static_cast<std::uint16_t>(port);
}
}

int main(int argc, char* argv[])
{
    try
    {
        const auto port = ParsePort(argc, argv);
        TftpServer server(port);
        std::cout << "TFTP server listening on 127.0.0.1:" << port << std::endl;
        server.Run();
    }
    catch (const std::exception& error)
    {
        std::cerr << "TFTP server error: " << error.what() << std::endl;
        return 1;
    }
}
