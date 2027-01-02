#pragma once

#include "../common/AuditKinds.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

/**
 * Reads the numbers of an audit record from a script's words ("audit keep"), so a test can say what this bot's game shows.
 */
namespace AuditPlant
{
/**
 * Read a hex form id of Skyrim.esm.
 *
 * @param acText The text.
 * @param aFormId Set to the id.
 * @return False when it is not hex.
 */
inline bool ReadForm(const std::string& acText, uint32_t& aFormId) noexcept
{
    char* pEnd = nullptr;
    aFormId = static_cast<uint32_t>(std::strtoul(acText.c_str(), &pEnd, 16));
    return !acText.empty() && *pEnd == '\0';
}

/**
 * Add the numbers that say which pieces someone wears: how many, a fingerprint, and the pieces, as a game reports them (AuditKinds::kNpcWorn).
 *
 * @param acList The pieces' hex form ids, separated by commas; empty for none.
 * @param aSkyrimModId The server's id for Skyrim.esm.
 * @param aNumbers Where the numbers go.
 * @return False when one is not hex.
 */
template <class TNumbers> bool AddPieces(const std::string& acList, const uint32_t aSkyrimModId, TNumbers& aNumbers) noexcept
{
    std::vector<uint64_t> pieces;
    for (size_t start = 0; start < acList.size();)
    {
        const size_t cEnd = std::min(acList.find(',', start), acList.size());
        uint32_t formId = 0;
        if (!ReadForm(acList.substr(start, cEnd - start), formId))
            return false;
        pieces.push_back(AuditKinds::PackGameId(aSkyrimModId, formId));
        start = cEnd + 1;
    }
    std::sort(pieces.begin(), pieces.end());
    aNumbers.push_back(static_cast<int64_t>(pieces.size()));
    aNumbers.push_back(static_cast<int64_t>(AuditKinds::FingerprintOfList(pieces)));
    for (const uint64_t cPiece : pieces)
        aNumbers.push_back(static_cast<int64_t>(cPiece));
    return true;
}

/**
 * Read a record's numbers from a script's words.
 *
 * @param acWords Each a number, "form:<hex>" for a Skyrim form's mod and base, or "pieces:<hex>,..." for worn pieces.
 * @param aSkyrimModId The server's id for Skyrim.esm.
 * @param aNumbers Where the numbers go.
 * @return False when there is none, or one cannot be read.
 */
template <class TNumbers> bool ReadNumbers(const std::vector<std::string>& acWords, const uint32_t aSkyrimModId, TNumbers& aNumbers) noexcept
{
    const std::string cForm = "form:";
    const std::string cPieces = "pieces:";
    for (const std::string& acWord : acWords)
    {
        if (acWord.starts_with(cPieces))
        {
            if (!AddPieces(acWord.substr(cPieces.size()), aSkyrimModId, aNumbers))
                return false;
            continue;
        }
        if (acWord.starts_with(cForm))
        {
            uint32_t formId = 0;
            if (!ReadForm(acWord.substr(cForm.size()), formId))
                return false;
            aNumbers.push_back(aSkyrimModId);
            aNumbers.push_back(formId);
            continue;
        }
        char* pEnd = nullptr;
        aNumbers.push_back(std::strtoll(acWord.c_str(), &pEnd, 10));
        if (acWord.empty() || *pEnd != '\0')
            return false;
    }
    return !acWords.empty();
}
} // namespace AuditPlant
