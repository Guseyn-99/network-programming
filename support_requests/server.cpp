#include "request.hpp"
#include "tcp_server.hpp"

#include <exception>
#include <fstream>
#include <iostream>

int main()
{
    try
    {
        TcpServer server;
        server.Listen("127.0.0.1", 12349);
        std::cout << "Support server listening on 127.0.0.1:12349\n"
                  << "Requests are appended to requests.txt in the working directory.\n";
        while (true)
        {
            auto client = server.AcceptClient();
            std::string reply;
            try
            {
                const auto request = Request::Deserialize(ReceiveMessage(client));
                std::ofstream file("requests.txt", std::ios::app);
                file << request << "---\n";
                file.close();
                if (!file)
                    throw std::runtime_error("Cannot save requests.txt");
                std::cout << request << "---\n" << std::flush;
                reply = "Request saved";
            }
            catch (const std::exception& error)
            {
                std::cerr << "Request rejected: " << error.what() << '\n';
                reply = std::string("Request rejected: ") + error.what();
            }
            try
            {
                SendMessage(client, reply);
            }
            catch (const std::exception& error)
            {
                std::cerr << "Cannot send reply: " << error.what() << '\n';
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
