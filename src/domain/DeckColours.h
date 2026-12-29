#pragma once
#include <array>
#include <optional>
#include <string_view>

namespace dj::appearance
{
inline constexpr auto kDeckColoursFilename = "deck-colours-v1.txt";
inline constexpr std::string_view kDeckColourCodes = "0123456789ABCDE";
inline constexpr int kDeckColourCount = static_cast<int>(kDeckColourCodes.size());

struct DeckColours
{
    int a{0}, b{1};
    auto operator==(const DeckColours &) const -> bool = default;
};

[[nodiscard]] constexpr auto encodeDeckColours(DeckColours colours)
    -> std::optional<std::array<char, 2>>
{
    if (colours.a < 0 || colours.a >= kDeckColourCount || colours.b < 0 ||
        colours.b >= kDeckColourCount || colours.a == colours.b)
        return {};
    return std::array{kDeckColourCodes[static_cast<std::size_t>(colours.a)],
                      kDeckColourCodes[static_cast<std::size_t>(colours.b)]};
}

[[nodiscard]] constexpr auto decodeDeckColours(std::string_view text) -> std::optional<DeckColours>
{
    if (text.size() != 2 || text[0] == text[1])
        return {};
    const auto a = kDeckColourCodes.find(text[0]);
    const auto b = kDeckColourCodes.find(text[1]);
    if (a == std::string_view::npos || b == std::string_view::npos)
        return {};
    return DeckColours{static_cast<int>(a), static_cast<int>(b)};
}
} // namespace dj::appearance
