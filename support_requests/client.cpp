#include "request.hpp"

#include <exception>
#include <iostream>

int main()
{
    try
    {
        Request request;
        std::string priority, hours;
        std::cout << "Applicant name: ";
        std::getline(std::cin, request.name);
        std::cout << "Problem description: ";
        std::getline(std::cin, request.problem);
        std::cout << "Priority (1=low, 2=normal, 3=high): ";
        std::getline(std::cin, priority);
        std::cout << "Resolution time in hours (e.g. 1.5): ";
        std::getline(std::cin, hours);
        std::istringstream numbers(priority + " " + hours);
        numbers.imbue(std::locale::classic());
        if (!(numbers >> request.priority >> request.hours))
            throw std::invalid_argument("Enter an integer priority and a numeric time");
        numbers >> std::ws;
        if (!numbers.eof())
            throw std::invalid_argument("Unexpected characters in numeric fields");
        const auto data = request.Serialize();
        TcpClient client;
        client.Connect("127.0.0.1", 12349);
        SendMessage(client, data);
        const auto reply = ReceiveMessage(client);
        std::cout << reply << '\n';
        return reply == "Request saved" ? 0 : 1;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
