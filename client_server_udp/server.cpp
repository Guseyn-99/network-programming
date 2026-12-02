#include "protocol.hpp"
#include "udp_socket.hpp"

#include <array>
#include <exception>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>

namespace
{
char Result(const std::string& board)
{
    constexpr std::array<std::array<int, 3>, 8> lines{{
        {{0, 1, 2}}, {{3, 4, 5}}, {{6, 7, 8}}, {{0, 3, 6}},
        {{1, 4, 7}}, {{2, 5, 8}}, {{0, 4, 8}}, {{2, 4, 6}}
    }};
    for (const auto& line : lines)
    {
        if (board[line[0]] != '.' && board[line[0]] == board[line[1]]
            && board[line[1]] == board[line[2]])
            return board[line[0]];
    }
    return board.find('.') == std::string::npos ? 'D' : '-';
}
}

int main()
{
    try
    {
        UdpSocket socket("0.0.0.0", GamePort);
        std::array<std::optional<UdpAddress>, 2> players;
        GameState state;
        std::cout << "UDP tic-tac-toe listening on port " << GamePort << std::endl;

        auto reply = [&](const UdpAddress& address, int requestId, int player,
                         const std::string& status)
        {
            auto response = state;
            response.player = player;
            response.status = status;
            try
            {
                socket.Send(address, EncodeState(requestId, response));
            }
            catch (const std::system_error& error)
            {
                std::cerr << "Reply error: " << error.what() << std::endl;
            }
        };

        while (true)
        {
            const auto packet = socket.Receive(1000);
            if (!packet)
                continue;

            int player = 0;
            for (int i = 0; i < 2; ++i)
            {
                if (players[i] && *players[i] == packet->sender)
                    player = i + 1;
            }

            std::istringstream input(packet->data);
            std::string command;
            int requestId = 0;
            if (!(input >> command >> requestId) || requestId <= 0)
                continue;

            int claimedPlayer = 0;
            int revision = 0;
            int cell = 0;
            bool valid = true;
            if (command == "MOVE")
                valid = static_cast<bool>(input >> claimedPlayer >> revision >> cell);
            else if (command == "GET")
                valid = static_cast<bool>(input >> claimedPlayer);
            else if (command != "JOIN")
                valid = false;
            input >> std::ws;
            if (!valid || !input.eof())
            {
                reply(packet->sender, requestId, player, "BAD_PACKET");
                continue;
            }

            bool changed = false;
            std::string status = "OK";
            if (command == "JOIN")
            {
                if (player == 0)
                {
                    if (players[0] && players[1])
                        status = "BUSY";
                    else
                    {
                        player = players[0] ? 2 : 1;
                        players[player - 1] = packet->sender;
                        ++state.revision;
                        state.turn = players[1] ? 1 : 0;
                        changed = true;
                        std::cout << "Player " << player << " joined from "
                                  << packet->sender.ip << ':' << packet->sender.port << std::endl;
                    }
                }
            }
            else if (player == 0)
                status = "NOT_JOINED";
            else if (claimedPlayer != player)
                status = "WRONG_PLAYER";
            else if (command == "MOVE")
            {
                if (revision != state.revision)
                    status = "STALE";
                else if (state.result != '-')
                    status = "FINISHED";
                else if (state.turn == 0)
                    status = "WAITING";
                else if (state.turn != player)
                    status = "NOT_YOUR_TURN";
                else if (cell < 1 || cell > 9)
                    status = "OUT_OF_RANGE";
                else if (state.board[static_cast<std::size_t>(cell - 1)] != '.')
                    status = "OCCUPIED";
                else
                {
                    state.board[static_cast<std::size_t>(cell - 1)] = player == 1 ? 'X' : 'O';
                    ++state.revision;
                    state.result = Result(state.board);
                    state.turn = state.result == '-' ? 3 - player : 0;
                    changed = true;
                    std::cout << "Player " << player << " -> " << cell << std::endl;
                }
            }

            reply(packet->sender, requestId, player, status);
            if (changed)
            {
                // Уведомляем обоих игроков, в том числе при победе или ничьей.
                for (int i = 0; i < 2; ++i)
                {
                    if (players[i])
                        reply(*players[i], 0, i + 1, "OK");
                }
            }
        }
    }
    catch (const std::exception& error)
    {
        std::cerr << "Server error: " << error.what() << std::endl;
        return 1;
    }
}
