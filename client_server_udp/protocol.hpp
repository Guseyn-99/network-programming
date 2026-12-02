#pragma once

#include <cstdint>
#include <optional>
#include <sstream>
#include <string>

inline constexpr std::uint16_t GamePort = 12348;

struct GameState
{
    int player = 0;
    int revision = 0;
    int turn = 0;
    std::string board = ".........";
    char result = '-';
    std::string status = "OK";
};

inline std::string EncodeState(int requestId, const GameState& state)
{
    std::ostringstream out;
    out << "STATE " << requestId << ' ' << state.player << ' ' << state.revision
        << ' ' << state.turn << ' ' << state.board << ' ' << state.result << ' ' << state.status;
    return out.str();
}

inline std::optional<GameState> DecodeState(const std::string& text, int expectedRequest)
{
    std::istringstream input(text);
    std::string tag;
    int requestId = 0;
    GameState state;
    if (!(input >> tag >> requestId >> state.player >> state.revision >> state.turn
                >> state.board >> state.result >> state.status))
        return std::nullopt;
    input >> std::ws;
    if (!input.eof() || tag != "STATE" || requestId != expectedRequest
        || state.player < 0 || state.player > 2 || state.revision < 0 || state.revision > 11
        || state.turn < 0 || state.turn > 2 || state.board.size() != 9
        || state.board.find_first_not_of(".XO") != std::string::npos
        || std::string("-XOD").find(state.result) == std::string::npos)
        return std::nullopt;
    return state;
}
