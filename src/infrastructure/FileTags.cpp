#include "FileTags.h"
#include "TagFields.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>

namespace dj::io
{
namespace
{
constexpr std::size_t kMetadataLimit = 2 * 1024 * 1024, kSeekTagLimit = 32 * 1024 * 1024;
constexpr int kHeaderLimit = 4096;
constexpr std::streamoff kId3Header = 10;
auto number(std::string_view bytes, unsigned bits = 8) -> std::uint32_t
{
    std::uint32_t value = 0;
    for (const auto byte : bytes)
        value = (value << bits) | static_cast<unsigned char>(byte);
    return value;
}

auto little32(std::string_view bytes) -> std::uint32_t
{
    std::uint32_t value = 0;
    for (int index = 3; index >= 0; --index)
        value = (value << 8U) | static_cast<unsigned char>(bytes[static_cast<std::size_t>(index)]);
    return value;
}

auto synchsafe(std::string_view bytes) -> std::optional<std::uint32_t>
{
    if (std::ranges::any_of(bytes,
                            [](char byte) { return static_cast<unsigned char>(byte) > 127; }))
        return {};
    return number(bytes, 7);
}

auto readAt(std::istream &input, std::streamoff position, std::span<char> bytes) -> bool
{
    return static_cast<bool>(
        input.seekg(position).read(bytes.data(), static_cast<std::streamsize>(bytes.size())));
}

void unstuff(std::string &bytes)
{
    bool previousFf = false;
    std::size_t output = 0;
    for (const auto byte : bytes)
    {
        if (!previousFf || byte != 0)
            bytes[output++] = byte;
        previousFf = static_cast<unsigned char>(byte) == 0xff;
    }
    bytes.resize(output);
}

void appendUtf8(std::string &text, std::uint32_t code)
{
    if (code > 0xffff)
    {
        text += static_cast<char>(0xf0 | (code >> 18U));
        text += static_cast<char>(0x80 | ((code >> 12U) & 63U));
    }
    else if (code > 0x7ff)
        text += static_cast<char>(0xe0 | (code >> 12U));
    if (code > 0x7ff)
        text += static_cast<char>(0x80 | ((code >> 6U) & 63U));
    else if (code > 0x7f)
        text += static_cast<char>(0xc0 | (code >> 6U));
    text += static_cast<char>(code > 0x7f ? 0x80 | (code & 63U) : code);
}

auto utf16(std::string_view bytes, unsigned encoding) -> std::string
{
    bool little = false;
    if (encoding == 1)
    {
        if (bytes.starts_with("\xff\xfe"))
            little = true;
        else if (!bytes.starts_with("\xfe\xff"))
            return {};
        bytes.remove_prefix(2);
    }
    if (bytes.size() % 2 != 0)
        return {};
    const auto unit = [bytes, little](std::size_t index)
    {
        return little ? (number(bytes.substr(index + 1, 1)) << 8U) | number(bytes.substr(index, 1))
                      : number(bytes.substr(index, 2));
    };
    std::string text;
    for (std::size_t index = 0; index < bytes.size(); index += 2)
    {
        auto code = unit(index);
        if (code >= 0xd800 && code < 0xdc00)
        {
            if (index + 2 >= bytes.size())
                return {};
            index += 2;
            const auto low = unit(index);
            if (low < 0xdc00 || low > 0xdfff)
                return {};
            code = 0x10000 + ((code - 0xd800) << 10U) + (low - 0xdc00);
        }
        else if (code >= 0xdc00 && code <= 0xdfff)
            return {};
        appendUtf8(text, code);
    }
    return text;
}

auto takeString(std::string_view &bytes, unsigned encoding, bool terminated = true)
    -> std::optional<std::string_view>
{
    const std::size_t width = encoding == 1 || encoding == 2 ? 2 : 1;
    for (std::size_t pos = 0; pos + width <= bytes.size(); pos += width)
    {
        if (bytes[pos] == 0 && (width == 1 || bytes[pos + 1] == 0))
        {
            const auto value = bytes.substr(0, pos);
            bytes.remove_prefix(pos + width);
            return value;
        }
    }
    return terminated ? std::nullopt : std::optional(bytes);
}

auto decode(std::string_view bytes, unsigned encoding) -> std::string
{
    if (encoding == 3)
        return std::string(bytes);
    if (encoding != 0)
        return utf16(bytes, encoding);
    std::string text;
    for (const auto byte : bytes)
        appendUtf8(text, static_cast<unsigned char>(byte));
    return text;
}

void textField(TagFields &fields, std::string_view key, std::string_view value)
{
    if (key.empty() || key.size() > 64)
        return;
    std::string upper(key);
    for (auto &byte : upper)
        if (byte >= 'a' && byte <= 'z')
            byte = static_cast<char>(byte - 'a' + 'A');
    fields.text(upper, value);
}

void id3Payload(TagFields &fields, std::string_view name, std::string_view bytes)
{
    if (bytes.empty() || static_cast<unsigned char>(bytes.front()) > 3)
        return;
    const auto encoding = static_cast<unsigned char>(bytes.front());
    bytes.remove_prefix(1);
    if (name == "GEOB")
    {
        if (!takeString(bytes, 0) || !takeString(bytes, encoding))
            return;
        const auto description = takeString(bytes, encoding);
        if (!description || description->size() > 128 || bytes.empty())
            return;
        const std::vector<std::uint8_t> payload(bytes.begin(), bytes.end());
        fields.object(decode(*description, encoding), payload);
        return;
    }
    std::string key(name);
    if (name == "TXXX")
    {
        const auto description = takeString(bytes, encoding);
        if (!description || description->size() > 128)
            return;
        key = decode(*description, encoding);
    }
    const auto value = takeString(bytes, encoding, false);
    if (value)
        textField(fields, key, decode(*value, encoding));
}

constexpr std::array<std::string_view, 4> kId3Frames{"TBPM", "TKEY", "GEOB", "TXXX"};

void readFrame(std::istream &input, TagFields &fields, std::streamoff start, std::streamoff size,
               std::string_view header, bool v4, bool unsync)
{
    const auto name = header.substr(0, 4);
    const auto flags = static_cast<unsigned char>(header[9]);
    // Skip encryption, compression and unknown format flags.
    if (size > static_cast<std::streamoff>(kMetadataLimit) ||
        std::ranges::find(kId3Frames, name) == kId3Frames.end() ||
        (flags & (v4 ? 0xbc : 0xdf)) != 0)
        return;
    std::string payload(static_cast<std::size_t>(size), '\0');
    if (!readAt(input, start, payload))
        return;
    if (v4 && (unsync || (flags & 2) != 0))
        unstuff(payload);
    std::string_view bytes(payload);
    const std::size_t groups = (flags & (v4 ? 0x40 : 0x20)) != 0 ? 1 : 0;
    if (groups > bytes.size())
        return;
    bytes.remove_prefix(groups);
    if (v4 && (flags & 1) != 0)
    {
        if (bytes.size() < 4 || synchsafe(bytes.substr(0, 4)) != bytes.size() - 4)
            return;
        bytes.remove_prefix(4);
    }
    id3Payload(fields, name, bytes);
}

void readFrames(std::istream &input, TagFields &fields, std::streamoff start, std::streamoff end,
                unsigned flags, bool v4)
{
    if ((flags & 0x40) != 0)
    {
        std::array<char, 4> bytes{};
        if (end - start < 4 || !readAt(input, start, bytes))
            return;
        const std::string_view view(bytes.data(), bytes.size());
        const auto size = v4 ? synchsafe(view) : number(view) + std::uint64_t{4};
        if (!size || *size < (v4 ? 6U : 10U) || *size > static_cast<std::uint64_t>(end - start))
            return;
        start += static_cast<std::streamoff>(*size);
    }
    for (int count = 0; count < kHeaderLimit && end - start >= kId3Header; ++count)
    {
        std::array<char, kId3Header> bytes{};
        if (!readAt(input, start, bytes) || bytes[0] == 0)
            return;
        const std::string_view header(bytes.data(), bytes.size());
        const auto length = v4 ? synchsafe(header.substr(4, 4)) : number(header.substr(4, 4));
        start += kId3Header;
        if (!length || *length > end - start)
            return;
        readFrame(input, fields, start, *length, header, v4, (flags & 0x80) != 0);
        start += *length;
    }
}

auto readId3(std::istream &input, TagFields &fields, std::streamoff start, std::streamoff end)
    -> std::optional<std::streamoff>
{
    std::array<char, kId3Header> bytes{};
    if (end - start < kId3Header || !readAt(input, start, bytes))
        return {};
    const std::string_view header(bytes.data(), bytes.size());
    const auto version = static_cast<unsigned char>(bytes[3]);
    const auto flags = static_cast<unsigned char>(bytes[5]);
    const auto size = synchsafe(header.substr(6, 4));
    if (!header.starts_with("ID3") || (version != 3 && version != 4) ||
        static_cast<unsigned char>(bytes[4]) == 0xff ||
        (flags & (version == 4 ? 0x0f : 0x1f)) != 0 || !size)
        return {};
    const auto footer = version == 4 && (flags & 0x10) != 0 ? kId3Header : 0;
    start += kId3Header;
    if (*size + footer > end - start)
        return {};
    const auto next = start + *size + footer;
    const bool unsyncV3 = version == 3 && (flags & 0x80) != 0;
    if (*size > (unsyncV3 ? kMetadataLimit : kSeekTagLimit))
        return next;
    if (unsyncV3)
    {
        // v2.3 applies unsynchronisation across frame boundaries, including frame headers.
        std::string body(*size, '\0');
        if (!readAt(input, start, body))
            return {};
        unstuff(body);
        const auto length = static_cast<std::streamoff>(body.size());
        std::istringstream restored(std::move(body));
        readFrames(restored, fields, 0, length, flags, false);
    }
    else
        readFrames(input, fields, start, start + *size, flags, version == 4);
    return next;
}

void readWave(std::istream &input, TagFields &fields, std::streamoff length)
{
    std::array<char, 8> bytes{};
    if (length < 12 || !readAt(input, 4, bytes))
        return;
    const std::string_view header(bytes.data(), bytes.size());
    const auto end = static_cast<std::streamoff>(little32(header)) + 8;
    if (header.substr(4) != "WAVE" || end > length)
        return;
    std::streamoff start = 12;
    for (int count = 0; count < kHeaderLimit && end - start >= 8; ++count)
    {
        if (!readAt(input, start, bytes))
            return;
        const std::string_view chunk(bytes.data(), bytes.size());
        const auto size = static_cast<std::streamoff>(little32(chunk.substr(4)));
        start += 8;
        if (size + size % 2 > end - start)
            return;
        const auto name = chunk.substr(0, 4);
        if (name == "id3 " || name == "ID3 ")
        {
            readId3(input, fields, start, start + size);
            return;
        }
        start += size + size % 2;
    }
}

auto takeVorbis(std::string_view &bytes) -> std::optional<std::string_view>
{
    if (bytes.size() < 4)
        return {};
    const auto size = little32(bytes);
    bytes.remove_prefix(4);
    if (size > bytes.size())
        return {};
    const auto value = bytes.substr(0, size);
    bytes.remove_prefix(size);
    return value;
}

void readVorbis(TagFields &fields, std::string_view bytes)
{
    if (!takeVorbis(bytes) || bytes.size() < 4)
        return;
    const auto count = little32(bytes);
    bytes.remove_prefix(4);
    if (count > kHeaderLimit)
        return;
    auto validation = bytes;
    for (std::uint32_t index = 0; index < count; ++index)
        if (!takeVorbis(validation))
            return;
    if (!validation.empty())
        return;
    while (const auto comment = takeVorbis(bytes))
    {
        const auto separator = comment->find('=');
        if (separator != std::string_view::npos)
            textField(fields, comment->substr(0, separator), comment->substr(separator + 1));
    }
}

void readFlac(std::istream &input, TagFields &fields, std::streamoff start, std::streamoff end)
{
    std::array<char, 4> bytes{};
    for (int count = 0; count < kHeaderLimit && end - start >= 4; ++count)
    {
        if (!readAt(input, start, bytes))
            return;
        const auto type = static_cast<unsigned char>(bytes[0]);
        const auto kind = type & 0x7f;
        const auto size = number(std::string_view(bytes.data(), bytes.size()).substr(1));
        start += 4;
        if (size > end - start || kind == 0x7f ||
            (count == 0 ? kind != 0 || size != 34 : kind == 0))
            return;
        if (kind == 4)
        {
            if (size <= kMetadataLimit)
            {
                std::string payload(size, '\0');
                if (readAt(input, start, payload))
                    readVorbis(fields, payload);
            }
            return;
        }
        if ((type & 0x80) != 0)
            return;
        start += size;
    }
}
} // namespace

auto readFileTags(const std::filesystem::path &path) -> library::FileAnalysis
{
    std::error_code error;
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error)))
        return {};
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = input.tellg();
    std::array<char, 4> bytes{};
    if (length < 4 || !readAt(input, 0, bytes))
        return {};
    std::string_view signature(bytes.data(), bytes.size());
    TagFields fields;
    if (signature == "RIFF")
        readWave(input, fields, length);
    else if (signature == "fLaC")
        readFlac(input, fields, 4, length);
    else if (signature.starts_with("ID3"))
    {
        const auto next = readId3(input, fields, 0, length);
        if (next && length - *next >= 4 && readAt(input, *next, bytes) && signature == "fLaC")
            readFlac(input, fields, *next + 4, length);
    }
    return std::move(fields.data);
}
} // namespace dj::io
