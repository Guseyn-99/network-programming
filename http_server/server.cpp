#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "tcp_server.hpp"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace
{
std::mutex outputMutex;
constexpr auto NotFound = "404 Not Found";
constexpr auto MissingFile = "404 NOT_FOUND: File not found.\n";

bool IsTextFile(const fs::path& path)
{
    const auto extension = path.extension();
    return extension == ".txt" || extension == ".log";
}

// Определяем каталог именно исполняемого файла, независимо от рабочей папки.
fs::path ExecutableDirectory()
{
#ifdef _WIN32
    std::vector<wchar_t> path(32768);
    const auto count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (count == 0 || count >= path.size())
        throw std::runtime_error("Cannot determine executable path");
    return fs::canonical(fs::path(std::wstring(path.data(), count)).parent_path());
#else
    return fs::canonical(fs::read_symlink("/proc/self/exe").parent_path());
#endif
}

int HexDigit(char value)
{
    if (value >= '0' && value <= '9')
        return value - '0';
    if (value >= 'a' && value <= 'f')
        return value - 'a' + 10;
    if (value >= 'A' && value <= 'F')
        return value - 'A' + 10;
    return -1;
}

std::optional<fs::path> FilePath(const fs::path& root, std::string uri)
try
{
    // Query-параметры не являются частью имени файла.
    const auto query = uri.find_first_of("?#");
    if (query != std::string::npos)
        uri.erase(query);
    if (uri.empty() || uri.front() != '/')
        return std::nullopt;

    std::string decoded;
    for (std::size_t i = 1; i < uri.size(); ++i)
    {
        char value = uri[i];
        if (value == '%')
        {
            if (i + 2 >= uri.size())
                return std::nullopt;
            const int high = HexDigit(uri[i + 1]);
            const int low = HexDigit(uri[i + 2]);
            if (high < 0 || low < 0)
                return std::nullopt;
            value = static_cast<char>(high * 16 + low);
            i += 2;
        }
        // Запрещаем нулевые байты, Windows-пути и альтернативные потоки NTFS.
        if (value == '\0' || value == '\\' || value == ':')
            return std::nullopt;
        decoded += value;
    }

    const fs::path relative(std::u8string(decoded.begin(), decoded.end()));
    if (relative.empty() || relative.is_absolute() || relative.has_root_path())
        return std::nullopt;
    for (const auto& part : relative)
    {
        if (part == "..")
            return std::nullopt;
    }

    if (!IsTextFile(relative))
        return std::nullopt;

    std::error_code error;
    const auto path = fs::canonical(root / relative, error);
    if (error || !IsTextFile(path) || !fs::is_regular_file(path, error))
        return std::nullopt;

    // Символическая ссылка также должна вести внутрь каталога сервера.
    const auto match = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
    if (match.first != root.end())
        return std::nullopt;
    return path;
}
catch (const fs::filesystem_error&)
{
    return std::nullopt;
}

std::string Response(const std::string& status, const std::string& body)
{
    return "HTTP/1.1 " + status + "\r\n"
        "Content-Type: text/plain; charset=utf-8\r\n"
        "Content-Length: " + std::to_string(body.size()) + "\r\n"
        "Connection: close\r\n"
        "X-Content-Type-Options: nosniff\r\n\r\n" + body;
}

std::string HandleRequest(const fs::path& root, const std::string& request)
try
{
    std::istringstream firstLine(request.substr(0, request.find("\r\n")));
    std::string method, uri, version, extra;
    if (!(firstLine >> method >> uri >> version) || firstLine >> extra
        || (version != "HTTP/1.0" && version != "HTTP/1.1"))
        return Response("400 Bad Request", "Invalid HTTP request.\n");
    if (method != "GET")
        return Response("405 Method Not Allowed", "Use GET.\n");

    const auto path = FilePath(root, uri);
    if (!path)
        return Response(NotFound, MissingFile);

    // binary сохраняет байты и переводы строк файла, Content-Length считается в байтах.
    std::ifstream file(*path, std::ios::binary);
    if (!file.is_open())
        return Response(NotFound, MissingFile);

    const std::string body{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    if (file.bad())
        return Response(NotFound, MissingFile);
    return Response("200 OK", body);
}
catch (const std::ios_base::failure&)
{
    return Response(NotFound, MissingFile);
}

void HandleClient(TcpClient client, const fs::path& root)
{
    try
    {
        std::string request;
        constexpr std::size_t MaxHeaders = 16384;
        while (request.find("\r\n\r\n") == std::string::npos && request.size() < MaxHeaders)
        {
            const auto part = client.Receive();
            if (part.empty())
                return;
            request += part;
        }
        if (request.size() > MaxHeaders || request.find("\r\n\r\n") == std::string::npos)
            client.Send(Response("400 Bad Request", "Invalid HTTP headers.\n"));
        else
            client.Send(HandleRequest(root, request));
    }
    catch (const std::exception& error)
    {
        const std::lock_guard lock(outputMutex);
        std::cerr << "Request error: " << error.what() << std::endl;
    }
}
}

int main()
{
    try
    {
        const auto root = ExecutableDirectory();
        TcpServer server;
        server.Listen("127.0.0.1", 8080);
        std::cout << "HTTP server: http://127.0.0.1:8080\n"
                  << "Files directory: " << root << std::endl;
        while (true)
        {
            auto client = server.AcceptClient();
            std::thread(HandleClient, std::move(client), root).detach();
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "Server error: " << error.what() << std::endl;
        return 1;
    }
}
