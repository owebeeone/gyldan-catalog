#pragma once
#include <string>
#include <string_view>
#include <gyldan/catalog/types.h>
#include <gyldan/files/names.h>

namespace gyldan::catalog {
class DatabaseStem {
    std::string text_;

    explicit DatabaseStem(std::string text) : text_(std::move(text)) {}

  public:
    static DatabaseStem from_text(std::string_view text) {
        if (text.empty()) {
            throw InvalidName(NameFault::empty);
        }
        if (text.size() > 64) {
            throw InvalidName(NameFault::too_long);
        }
        const auto alnum = [](char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
        };
        if (!alnum(text.front()) || !alnum(text.back()) || !std::ranges::all_of(text, [&](char ch) {
                return alnum(ch) || ch == '_' || ch == '-';
            })) {
            throw InvalidName(NameFault::invalid_character);
        }
        if (text == "con" || text == "prn" || text == "aux" || text == "nul" ||
            (text.size() == 4 && (text.starts_with("com") || text.starts_with("lpt")) &&
             text.back() >= '1' && text.back() <= '9')) {
            throw InvalidName(NameFault::reserved_stem);
        }
        return DatabaseStem(std::string(text));
    }

    std::string_view text() const noexcept {
        return text_;
    }

    friend auto operator<=>(const DatabaseStem &, const DatabaseStem &) = default;
};

class GeneratedName {
    std::string text_;

  public:
    explicit GeneratedName(std::string text) : text_(std::move(text)) {}

    std::string_view text() const noexcept {
        return text_;
    }
};

namespace detail {
inline std::string compact_uuid(base::Uuid uuid) {
    auto text = uuid.text();
    text.erase(std::remove(text.begin(), text.end(), '-'), text.end());
    return text;
}

inline std::string segment_text(SegmentNumber number) {
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result(16, '0');
    auto value = raw(number);
    for (std::size_t n = result.size(); n != 0; --n) {
        result[n - 1] = hex[value & 15];
        value >>= 4;
    }
    return result;
}
} // namespace detail

inline GeneratedName name_of(const DatabaseStem &stem, const CommonHeader &header) {
    auto result = std::string(stem.text());
    if (header.role == FileRole::root_journal) {
        return GeneratedName(result + ".jrnl");
    }
    result += ".u" + detail::compact_uuid(header.unit.uuid());
    if (header.role == FileRole::unit_journal) {
        return GeneratedName(result + ".jrnl");
    }
    const auto set = header.coordinates.working_set();
    if (!set) {
        throw InvalidHeaderArgument(HeaderArgumentFault::bad_coordinates);
    }
    result += ".w" + detail::compact_uuid(set->uuid());
    if (header.role == FileRole::unit_root && !header.coordinates.segment_number()) {
        return GeneratedName(result + ".root.gyldan");
    }
    if (header.role == FileRole::unit_segment && header.coordinates.segment_number()) {
        return GeneratedName(
            result + ".s" + detail::segment_text(*header.coordinates.segment_number()) + ".gyldan");
    }
    throw InvalidHeaderArgument(HeaderArgumentFault::bad_role);
}

// Infer a naming hint only when the complete owner-controlled rendering agrees
// with this exact header. Filenames never override persisted identities.
inline std::optional<DatabaseStem> stem_of(const CommonHeader &header, std::string_view filename) {
    constexpr std::string_view marker = "stem";
    try {
        const auto rendered = name_of(DatabaseStem::from_text(marker), header);
        const auto suffix = rendered.text().substr(marker.size());
        if (!filename.ends_with(suffix) || filename.size() <= suffix.size()) {
            return std::nullopt;
        }
        auto stem = DatabaseStem::from_text(filename.substr(0, filename.size() - suffix.size()));
        if (name_of(stem, header).text() != filename) {
            return std::nullopt;
        }
        return stem;
    } catch (const InvalidName &) {
        return std::nullopt;
    } catch (const InvalidHeaderArgument &) {
        return std::nullopt;
    }
}
enum class LockPurpose { writer, seal_job, maintenance };

inline GeneratedName lock_file_of(DatabaseId database, UnitId unit,
                                  LockPurpose purpose = LockPurpose::writer) {
    std::string token;
    switch (purpose) {
    case LockPurpose::writer:
        token = "writer";
        break;
    case LockPurpose::seal_job:
        token = "seal";
        break;
    case LockPurpose::maintenance:
        token = "maintenance";
        break;
    default:
        throw InvalidName(NameFault::invalid_character);
    }
    return GeneratedName(".gyldan-" + detail::compact_uuid(database.uuid()) + "-" +
                         detail::compact_uuid(unit.uuid()) + "-" + token + ".lock");
}

inline GeneratedName open_lock_file_of(DatabaseId database) {
    return GeneratedName(".gyldan-" + detail::compact_uuid(database.uuid()) + "-open.lock");
}

namespace detail {
inline bool operational_name(std::string_view text) {
    if (text == "logs") {
        return true;
    } // Shared's diagnostic directory, never a database file.
    constexpr std::size_t prefix = 8;
    constexpr std::size_t uuid_chars = 32;
    const auto uuid_text = [](std::string_view value) {
        return value.size() == uuid_chars && std::ranges::all_of(value, [](char ch) {
                   return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
               });
    };
    if (!text.starts_with(".gyldan-") || text.size() < prefix + uuid_chars ||
        !uuid_text(text.substr(prefix, uuid_chars))) {
        return false;
    }
    text.remove_prefix(prefix + uuid_chars);
    if (text == "-open.lock") {
        return true;
    }
    if (text.size() < uuid_chars + 1 || text.front() != '-' ||
        !uuid_text(text.substr(1, uuid_chars))) {
        return false;
    }
    text.remove_prefix(uuid_chars + 1);
    return text == "-writer.lock" || text == "-seal.lock" || text == "-maintenance.lock";
}
} // namespace detail

struct HandleIdentity {
    DatabaseId database;
    UnitId unit;
    std::vector<UnitId> parents;
};

struct NamingContext {
    DatabaseStem stem;
    HandleIdentity handle;
};
} // namespace gyldan::catalog
