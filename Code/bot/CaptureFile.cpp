#include "CaptureFile.h"

#include <TiltedCore/Buffer.hpp>

#include <fstream>

namespace CaptureFile
{
namespace
{
// The first bytes of a capture file, with its format's version.
constexpr char kMagic[8] = {'S', 'T', 'C', 'A', 'P', '0', '0', '1'};
constexpr uint8_t kHasUpdate = 1;
constexpr uint8_t kDied = 2;
// A movement update with a full VR pose stays far below this.
constexpr size_t kUpdateBufferSize = 1 << 16;
// More entries than a capture of several hours: a larger count means the file is not a capture.
constexpr uint32_t kMostEntries = 10'000'000;

/**
 * Write one plain value in the file's byte order (the machine's own: captures are made and read on Windows x64).
 *
 * @param aOut The file.
 * @param acValue The value.
 */
template <class T> void Put(std::ostream& aOut, const T& acValue)
{
    aOut.write(reinterpret_cast<const char*>(&acValue), sizeof(T));
}

/**
 * Read one plain value written by Put.
 *
 * @param aIn The file.
 * @param aValue Set to the value read.
 * @return True when it was read whole.
 */
template <class T> bool Get(std::istream& aIn, T& aValue)
{
    aIn.read(reinterpret_cast<char*>(&aValue), sizeof(T));
    return static_cast<bool>(aIn);
}

/**
 * Write a text with its length first.
 *
 * @param aOut The file.
 * @param acText The text.
 */
void PutText(std::ostream& aOut, const TiltedPhoques::String& acText)
{
    Put(aOut, static_cast<uint32_t>(acText.size()));
    aOut.write(acText.data(), acText.size());
}

/**
 * Read a text written by PutText.
 *
 * @param aIn The file.
 * @param aText Set to the text.
 * @return True when it was read whole.
 */
bool GetText(std::istream& aIn, TiltedPhoques::String& aText)
{
    uint32_t size = 0;
    if (!Get(aIn, size) || size > kUpdateBufferSize)
        return false;
    aText.resize(size);
    aIn.read(aText.data(), size);
    return static_cast<bool>(aIn);
}

/**
 * Write a list of plain values with its count first.
 *
 * @param aOut The file.
 * @param acValues The values.
 */
template <class T> void PutList(std::ostream& aOut, const TiltedPhoques::Vector<T>& acValues)
{
    Put(aOut, static_cast<uint32_t>(acValues.size()));
    for (const auto& value : acValues)
        Put(aOut, static_cast<T>(value));
}

/**
 * Read a list written by PutList.
 *
 * @param aIn The file.
 * @param aValues Set to the values.
 * @return True when it was read whole.
 */
template <class T> bool GetList(std::istream& aIn, TiltedPhoques::Vector<T>& aValues)
{
    uint32_t count = 0;
    if (!Get(aIn, count) || count > kUpdateBufferSize)
        return false;
    aValues.resize(count);
    for (uint32_t i = 0; i < count; ++i)
    {
        T value{};
        if (!Get(aIn, value))
            return false;
        aValues[i] = value;
    }
    return true;
}

/**
 * Write one action, its names as text.
 *
 * @param aOut The file.
 * @param acAction The action.
 */
void PutAction(std::ostream& aOut, const ActionEvent& acAction)
{
    Put(aOut, acAction.Tick);
    Put(aOut, acAction.ActorId);
    Put(aOut, acAction.ActionId);
    Put(aOut, acAction.TargetId);
    Put(aOut, acAction.IdleId);
    Put(aOut, acAction.State1);
    Put(aOut, acAction.State2);
    Put(aOut, acAction.Type);
    PutText(aOut, acAction.EventName);
    PutText(aOut, acAction.TargetEventName);
    PutList(aOut, acAction.Variables.Booleans);
    PutList(aOut, acAction.Variables.Integers);
    PutList(aOut, acAction.Variables.Floats);
}

/**
 * Read one action written by PutAction.
 *
 * @param aIn The file.
 * @param aAction Set to the action.
 * @return True when it was read whole.
 */
bool GetAction(std::istream& aIn, ActionEvent& aAction)
{
    TiltedPhoques::String eventName, targetEventName;
    const bool cRead = Get(aIn, aAction.Tick) && Get(aIn, aAction.ActorId) && Get(aIn, aAction.ActionId) && Get(aIn, aAction.TargetId) &&
                       Get(aIn, aAction.IdleId) && Get(aIn, aAction.State1) && Get(aIn, aAction.State2) && Get(aIn, aAction.Type) &&
                       GetText(aIn, eventName) && GetText(aIn, targetEventName) && GetList(aIn, aAction.Variables.Booleans) &&
                       GetList(aIn, aAction.Variables.Integers) && GetList(aIn, aAction.Variables.Floats);
    aAction.EventName = eventName;
    aAction.TargetEventName = targetEventName;
    return cRead;
}

/**
 * Write one movement update as the network encodes it, with its length first.
 *
 * @param aOut The file.
 * @param acUpdate The update.
 */
void PutUpdate(std::ostream& aOut, const ReferenceUpdate& acUpdate)
{
    TiltedPhoques::Buffer buffer(kUpdateBufferSize);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    acUpdate.Serialize(writer);
    const auto cSize = static_cast<uint32_t>(writer.Size());
    Put(aOut, cSize);
    aOut.write(reinterpret_cast<const char*>(buffer.GetData()), cSize);
}

/**
 * Read one movement update written by PutUpdate.
 *
 * @param aIn The file.
 * @param aUpdate Set to the update.
 * @return True when it was read whole.
 */
bool GetUpdate(std::istream& aIn, ReferenceUpdate& aUpdate)
{
    uint32_t size = 0;
    if (!Get(aIn, size) || size > kUpdateBufferSize)
        return false;
    TiltedPhoques::Buffer buffer(kUpdateBufferSize);
    aIn.read(reinterpret_cast<char*>(buffer.GetWriteData()), size);
    if (!aIn)
        return false;
    TiltedPhoques::Buffer::Reader reader(&buffer);
    aUpdate.Deserialize(reader);
    return true;
}
} // namespace

/**
 * Write a captured stream to a file, replacing any file of that name.
 *
 * @param acPath Where to write it.
 * @param acCapture The stream, in the order it arrived.
 * @return True when the whole stream was written.
 */
bool Save(const std::string& acPath, const std::vector<CapturedUpdate>& acCapture) noexcept
{
    std::ofstream out(acPath, std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(kMagic, sizeof(kMagic));
    Put(out, static_cast<uint32_t>(acCapture.size()));
    for (const auto& entry : acCapture)
    {
        Put(out, entry.AtMs);
        Put(out, static_cast<uint8_t>((entry.HasUpdate ? kHasUpdate : 0) | (entry.Died ? kDied : 0)));
        if (entry.HasUpdate)
            PutUpdate(out, entry.Update);
        Put(out, static_cast<uint32_t>(entry.Actions.size()));
        for (const auto& action : entry.Actions)
            PutAction(out, action);
    }
    return static_cast<bool>(out);
}

/**
 * Read a captured stream written by Save.
 *
 * @param acPath The file.
 * @param aOut Filled with the stream; left empty when the file is missing or not a capture.
 * @return True when the whole file was read.
 */
bool Load(const std::string& acPath, std::vector<CapturedUpdate>& aOut) noexcept
{
    aOut.clear();
    std::ifstream in(acPath, std::ios::binary);
    char magic[sizeof(kMagic)] = {};
    uint32_t count = 0;
    if (!in || !in.read(magic, sizeof(magic)) || !std::equal(std::begin(magic), std::end(magic), std::begin(kMagic)) || !Get(in, count) || count > kMostEntries)
        return false;
    std::vector<CapturedUpdate> capture(count);
    for (auto& entry : capture)
    {
        uint8_t flags = 0;
        uint32_t actions = 0;
        if (!Get(in, entry.AtMs) || !Get(in, flags))
            return false;
        entry.HasUpdate = (flags & kHasUpdate) != 0;
        entry.Died = (flags & kDied) != 0;
        if (entry.HasUpdate && !GetUpdate(in, entry.Update))
            return false;
        if (!Get(in, actions) || actions > kUpdateBufferSize)
            return false;
        entry.Actions.resize(actions);
        for (auto& action : entry.Actions)
            if (!GetAction(in, action))
                return false;
    }
    aOut = std::move(capture);
    return true;
}
} // namespace CaptureFile
