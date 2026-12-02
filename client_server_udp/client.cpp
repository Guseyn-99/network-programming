#include "protocol.hpp"
#include "udp_socket.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace
{
GameState Request(const UdpSocket& socket, const UdpAddress& server,
                  int requestId, const std::string& command)
{
    const auto separator = command.find(' ');
    std::string data = command.substr(0, separator) + " " + std::to_string(requestId);
    if (separator != std::string::npos)
        data += command.substr(separator);
    for (int attempt = 0; attempt < 10; ++attempt)
    {
        socket.Send(server, data);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        while (std::chrono::steady_clock::now() < deadline)
        {
            const auto packet = socket.Receive(200);
            if (packet && packet->sender == server)
            {
                const auto state = DecodeState(packet->data, requestId);
                if (state)
                    return *state;
            }
        }
    }
    throw std::runtime_error("Server did not reply for 10 seconds");
}

void PrintBoard(const GameState& state)
{
    for (std::size_t i = 0; i < state.board.size(); ++i)
    {
        const char cell = state.board[i] == '.' ? static_cast<char>('1' + i) : state.board[i];
        std::cout << cell << ((i % 3 == 2) ? '\n' : ' ');
    }
}
}

int main()
{
    try
    {
        std::cout << "Server IPv4 address (Enter for 127.0.0.1):" << std::endl;
        std::string ip;
        if (!std::getline(std::cin, ip))
            return 0;
        if (ip.empty())
            ip = "127.0.0.1";

        UdpSocket socket("0.0.0.0", 0);
        const UdpAddress server{ip, GamePort};
        int requestId = 1;
        auto state = Request(socket, server, requestId++, "JOIN");
        if (state.player == 0)
            throw std::runtime_error("Cannot join: " + state.status);

        const int player = state.player;
        std::cout << "You are player " << player << " (" << (player == 1 ? 'X' : 'O') << ")."
                  << std::endl;
        int displayedRevision = -1;
        while (true)
        {
            if (state.revision != displayedRevision)
            {
                PrintBoard(state);
                displayedRevision = state.revision;
            }
            if (state.result != '-')
            {
                if (state.result == 'D')
                    std::cout << "Draw." << std::endl;
                else
                    std::cout << "Winner: " << state.result << std::endl;
                break;
            }

            if (state.turn == player)
            {
                std::cout << "Your move (1-9), or .exit:" << std::endl;
                std::string move;
                if (!std::getline(std::cin, move) || move == ".exit")
                    break;
                if (move.size() != 1 || move[0] < '1' || move[0] > '9')
                {
                    std::cout << "Enter a number from 1 to 9." << std::endl;
                    continue;
                }
                const int revision = state.revision;
                state = Request(socket, server, requestId++, "MOVE " + std::to_string(player)
                                + " " + std::to_string(revision) + " " + move);
                if (state.status != "OK" && state.status != "STALE")
                    std::cout << "Move rejected: " << state.status << std::endl;
            }
            else
            {
                std::cout << (state.turn == 0 ? "Waiting for player 2..." : "Waiting for opponent...")
                          << std::endl;
                const int revision = state.revision;
                do
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(300));
                    state = Request(socket, server, requestId++, "GET " + std::to_string(player));
                } while (state.revision == revision);
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "Client error: " << error.what() << std::endl;
        return 1;
    }
}
