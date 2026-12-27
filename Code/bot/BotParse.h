#pragma once

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>

/** Reading the words of the bot's script lines: numbers, hex form ids, and item stacks. */
namespace BotParse
{
//! The temper a stack marked "tempered" gets in a script line: the game's "Fine" grade.
constexpr float kFineTemper = 1.1f;

/**
 * Read a decimal number.
 *
 * @param acText The word.
 * @param aOut Receives the number.
 * @return False when the word is not a number.
 */
inline bool ParseFloat(const std::string& acText, float& aOut) noexcept
{
    try
    {
        aOut = std::stof(acText);
        return true;
    }
    catch (...)
    {
        return false;
    }
}

/**
 * Read a hexadecimal number, such as a form id.
 *
 * @param acText The word, without "0x".
 * @param aOut Receives the number.
 * @return False when the word is not a hex number.
 */
inline bool ParseHex(const std::string& acText, uint32_t& aOut) noexcept
{
    try
    {
        aOut = static_cast<uint32_t>(std::stoul(acText, nullptr, 16));
        return true;
    }
    catch (...)
    {
        return false;
    }
}

/**
 * Read one item stack written <base hex>:<count>[:<mark>].
 *
 * @param acWord The word.
 * @param aBaseId Receives the base form id.
 * @param aCount Receives the count, positive.
 * @param aMark Receives the mark after the second colon; empty when there is none.
 * @return False when the base or the count cannot be read, or the count is not positive.
 */
inline bool ParseStack(const std::string& acWord, uint32_t& aBaseId, int32_t& aCount, std::string& aMark) noexcept
{
    const size_t cFirstColon = acWord.find(':');
    if (cFirstColon == std::string::npos)
        return false;
    const size_t cSecondColon = acWord.find(':', cFirstColon + 1);
    const size_t cCountLength = cSecondColon == std::string::npos ? std::string::npos : cSecondColon - cFirstColon - 1;

    aMark = cSecondColon == std::string::npos ? std::string{} : acWord.substr(cSecondColon + 1);
    aCount = std::atoi(acWord.substr(cFirstColon + 1, cCountLength).c_str());
    // A second colon must be followed by its mark.
    if (cSecondColon != std::string::npos && aMark.empty())
        return false;
    return ParseHex(acWord.substr(0, cFirstColon), aBaseId) && aCount > 0;
}

/**
 * Compare a number seen with a wanted one, as a condition's operator says.
 *
 * @param acOp The operator: ==, >=, <=, > or <.
 * @param aValue The number seen.
 * @param aWanted The number wanted.
 * @return Whether it holds; nothing for an operator it does not know.
 */
inline std::optional<bool> Compare(const std::string& acOp, const float aValue, const float aWanted) noexcept
{
    if (acOp == "==")
        return aValue == aWanted;
    if (acOp == ">=")
        return aValue >= aWanted;
    if (acOp == "<=")
        return aValue <= aWanted;
    if (acOp == ">")
        return aValue > aWanted;
    if (acOp == "<")
        return aValue < aWanted;
    return std::nullopt;
}
} // namespace BotParse
