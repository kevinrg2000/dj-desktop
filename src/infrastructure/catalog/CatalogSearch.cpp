#include "infrastructure/catalog/CatalogSearch.h"
#include "infrastructure/catalog/Sqlite.h"

#include <algorithm>
#include <array>
#include <memory>
#include <stdexcept>
#include <type_traits>
#include <vector>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

namespace dj::library::search
{
namespace
{
constexpr int kMaxQueryCharacters = 128;
constexpr int kMaxTerms = 8;

auto digit(char byte) noexcept -> bool { return byte >= '0' && byte <= '9'; }

struct DigitRun
{
    std::string_view significant;
    std::size_t leadingZeros{};
};

auto takeDigits(std::string_view &text) noexcept -> DigitRun
{
    std::size_t length{}, zeros{};
    while (length < text.size() && digit(text[length]))
        ++length;
    while (zeros < length && text[zeros] == '0')
        ++zeros;
    const DigitRun run{{text.data() + zeros, length - zeros}, zeros};
    text.remove_prefix(length);
    return run;
}

auto naturalCompare(void *, int aSize, const void *aText, int bSize, const void *bText) noexcept
    -> int
{
    std::string_view a(static_cast<const char *>(aText), static_cast<std::size_t>(aSize));
    std::string_view b(static_cast<const char *>(bText), static_cast<std::size_t>(bSize));
    int zeroOrder{};
    while (!a.empty() && !b.empty())
    {
        if (digit(a.front()) && digit(b.front()))
        {
            const auto left = takeDigits(a);
            const auto right = takeDigits(b);
            // Compare by length first, including numbers larger than machine integers.
            if (left.significant.size() != right.significant.size())
                return left.significant.size() < right.significant.size() ? -1 : 1;
            if (const auto cmp = left.significant.compare(right.significant); cmp != 0)
                return cmp;
            if (zeroOrder == 0 && left.leadingZeros != right.leadingZeros)
                zeroOrder = left.leadingZeros < right.leadingZeros ? -1 : 1;
            continue;
        }
        if (a.front() != b.front())
            return static_cast<unsigned char>(a.front()) < static_cast<unsigned char>(b.front())
                       ? -1
                       : 1;
        a.remove_prefix(1);
        b.remove_prefix(1);
    }
    return a.empty() && b.empty() ? zeroOrder : a.empty() ? -1 : 1;
}

#if defined(__APPLE__)
template <class Pointer>
using CfOwner = std::unique_ptr<std::remove_pointer_t<Pointer>, decltype(&CFRelease)>;

auto normalized(std::string_view value) -> std::string
{
    const auto *bytes = static_cast<const UInt8 *>(static_cast<const void *>(value.data()));
    CfOwner<CFStringRef> original(CFStringCreateWithBytes(nullptr, bytes,
                                                          static_cast<CFIndex>(value.size()),
                                                          kCFStringEncodingUTF8, false),
                                  CFRelease);
    if (!original)
        throw std::runtime_error("La biblioteca recibió texto UTF-8 inválido.");
    CfOwner<CFMutableStringRef> folded(CFStringCreateMutableCopy(nullptr, 0, original.get()),
                                       CFRelease);
    if (!folded)
        throw std::bad_alloc{};
    CFStringNormalize(folded.get(), kCFStringNormalizationFormC);
    CFStringFold(folded.get(), kCFCompareCaseInsensitive, nullptr);
    CFStringNormalize(folded.get(), kCFStringNormalizationFormC);
    CFStringTrimWhitespace(folded.get());
    const auto length = CFStringGetLength(folded.get());
    const auto capacity = CFStringGetMaximumSizeForEncoding(length, kCFStringEncodingUTF8);
    if (capacity < 0)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    std::vector<UInt8> utf8(static_cast<std::size_t>(capacity));
    CFIndex used{};
    if (CFStringGetBytes(folded.get(), CFRangeMake(0, length), kCFStringEncodingUTF8, 0, false,
                         utf8.data(), capacity, &used) != length)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    return std::string(utf8.begin(), utf8.begin() + used);
}
#elif defined(_WIN32)
auto widen(std::string_view value) -> std::wstring
{
    const auto bytes = static_cast<int>(value.size());
    const auto length =
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), bytes, nullptr, 0);
    if (length <= 0)
        throw std::runtime_error("La biblioteca recibió texto UTF-8 inválido.");
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), bytes, result.data(),
                            length) != length)
        throw std::runtime_error("La biblioteca recibió texto UTF-8 inválido.");
    return result;
}

auto narrow(std::wstring_view value) -> std::string
{
    const auto count = static_cast<int>(value.size());
    const auto length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), count,
                                            nullptr, 0, nullptr, nullptr);
    if (length <= 0)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    std::string result(static_cast<std::size_t>(length), '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), count, result.data(),
                            length, nullptr, nullptr) != length)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    return result;
}

auto nfc(std::wstring_view value) -> std::wstring
{
    const auto length = static_cast<int>(value.size());
    auto capacity = NormalizeString(NormalizationC, value.data(), length, nullptr, 0);
    for (int retry = 0; retry < 4 && capacity > 0; ++retry)
    {
        std::wstring result(static_cast<std::size_t>(capacity), L'\0');
        const auto count =
            NormalizeString(NormalizationC, value.data(), length, result.data(), capacity);
        if (count > 0)
        {
            result.resize(static_cast<std::size_t>(count));
            return result;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || count >= -capacity)
            break;
        capacity = -count;
    }
    throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
}

auto normalized(std::string_view value) -> std::string
{
    const auto result = nfc(widen(value));
    const auto count = static_cast<int>(result.size());
    const auto foldSize = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, result.data(),
                                        count, nullptr, 0, nullptr, nullptr, 0);
    if (foldSize <= 0)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    std::wstring folded(static_cast<std::size_t>(foldSize), L'\0');
    if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, result.data(), count, folded.data(),
                      foldSize, nullptr, nullptr, 0) != foldSize)
        throw std::runtime_error("No se pudo normalizar el texto de la biblioteca.");
    return narrow(nfc(folded));
}
#endif

struct Fragments
{
    int terms{};
    std::string value;
};

auto acceptToken(void *opaque, int, const char *token, int size, int, int) noexcept -> int
{
    auto &query = *static_cast<Fragments *>(opaque);
    if (query.terms == kMaxTerms)
        return SQLITE_DONE;
    try
    {
        if (query.terms++ > 0)
            query.value += ' ';
        query.value.append(token, static_cast<std::size_t>(size));
        return SQLITE_OK;
    }
    catch (const std::bad_alloc &)
    {
        return SQLITE_NOMEM;
    }
    catch (...)
    {
        return SQLITE_ERROR;
    }
}

auto tokenizerApi(sqlite3 *db) -> fts5_api &
{
    fts5_api *api = nullptr;
    sql::Statement statement(db, "SELECT fts5(?1)");
    sql::check(sqlite3_bind_pointer(statement.native(), 1, &api, "fts5_api_ptr", nullptr));
    statement.finish();
    if (api == nullptr)
        throw std::runtime_error("SQLite no incluye el índice de búsqueda FTS5.");
    return *api;
}

auto createTokenizer(sqlite3 *db, fts5_tokenizer &tokenizer) -> Fts5Tokenizer *
{
    auto &api = tokenizerApi(db);

    void *context = nullptr;
    sql::check(api.xFindTokenizer(&api, "unicode61", &context, &tokenizer));
    std::array<const char *, 2> options{"remove_diacritics", "2"};
    Fts5Tokenizer *raw = nullptr;
    sql::check(tokenizer.xCreate(context, options.data(), static_cast<int>(options.size()), &raw));
    return raw;
}

struct Tokenizer
{
    fts5_tokenizer api{};
    std::unique_ptr<Fts5Tokenizer, decltype(api.xDelete)> instance;

    explicit Tokenizer(sqlite3 *db) : instance(nullptr, nullptr)
    {
        auto *raw = createTokenizer(db, api);
        instance = decltype(instance)(raw, api.xDelete);
    }

    auto scan(std::string_view text, void *state, int flags, decltype(&acceptToken) callback) const
        -> int
    {
        return api.xTokenize(instance.get(), state, flags, text.data(),
                             static_cast<int>(text.size()), callback);
    }
};

struct Match
{
    std::array<std::string_view, kMaxTerms> terms{};
    std::size_t left{};

    explicit Match(std::string_view query)
    {
        while (!query.empty() && left < terms.size())
        {
            const auto space = query.find(' ');
            terms[left++] = query.substr(0, space);
            if (space == std::string_view::npos)
                break;
            query.remove_prefix(space + 1);
        }
    }
};

auto matchToken(void *opaque, int, const char *token, int size, int, int) noexcept -> int
{
    auto &match = *static_cast<Match *>(opaque);
    const std::string_view word(token, static_cast<std::size_t>(size));
    for (auto i = match.left; i > 0; --i)
        if (word.find(match.terms[i - 1]) != std::string_view::npos)
            match.terms[i - 1] = match.terms[--match.left];
    return match.left == 0 ? SQLITE_DONE : SQLITE_OK;
}

auto column(sqlite3_value *value) noexcept -> std::string_view
{
    const void *data = sqlite3_value_text(value);
    if (!data)
        return {};
    return {static_cast<const char *>(data), static_cast<std::size_t>(sqlite3_value_bytes(value))};
}

void matches(sqlite3_context *context, int count, sqlite3_value **fields) noexcept
{
    const auto &tokenizer = *static_cast<const Tokenizer *>(sqlite3_user_data(context));
    Match match(column(fields[0]));
    for (int i = 1; i < count && match.left > 0; ++i)
    {
        auto value = column(fields[i]);
        if (i == count - 1)
        {
            const auto slash = value.find_last_of("/\\");
            if (slash != std::string_view::npos)
                value.remove_prefix(slash + 1);
        }
        if (value.empty())
            continue;
        const auto result = tokenizer.scan(value, &match, FTS5_TOKENIZE_DOCUMENT, matchToken);
        if (result != SQLITE_OK && result != SQLITE_DONE)
        {
            sqlite3_result_error_code(context, result);
            return;
        }
    }
    sqlite3_result_int(context, match.left == 0);
}

auto truncate(std::string_view value) -> std::string_view
{
    int characters{};
    for (std::size_t i = 0; i < value.size(); ++i)
    {
        const auto byte = static_cast<unsigned char>(value[i]);
        if ((byte & 0xc0) != 0x80 && ++characters > kMaxQueryCharacters)
            return value.substr(0, i);
    }
    return value;
}
} // namespace

auto key(std::string_view value) -> std::string
{
    if (value.empty())
        return {};
    return normalized(value);
}

void registerNaturalOrder(sqlite3 *db)
{
    auto tokenizer = std::make_unique<Tokenizer>(db);
    // SQLite owns the tokenizer even if function registration fails.
    sql::check(sqlite3_create_function_v2(
        db, "dj_fragments", 7, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_DIRECTONLY,
        tokenizer.release(), matches, nullptr, nullptr,
        [](void *raw) { std::unique_ptr<Tokenizer> owner(static_cast<Tokenizer *>(raw)); }));
    sql::check(sqlite3_create_collation(db, "dj_natural", SQLITE_UTF8, nullptr, naturalCompare));
}

auto expression(sqlite3 *db, std::string_view value) -> std::optional<std::string>
{
    const auto text = truncate(value);
    const auto folded = key(text);
    if (std::ranges::all_of(
            folded,
            [](char c) { return std::string_view(" \t\r\n").find(c) != std::string_view::npos; }))
        return std::nullopt;
    const Tokenizer tokenizer(db);
    Fragments query;
    // Use the same Unicode folding for both sides, including letters such as sharp s.
    const auto result = tokenizer.scan(text, &query, FTS5_TOKENIZE_QUERY, acceptToken);
    if (result != SQLITE_DONE)
        sql::check(result);
    return query.value;
}
} // namespace dj::library::search
