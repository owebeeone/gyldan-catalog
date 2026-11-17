#pragma once
#include <gyldan/catalog/names.h>
#include <gyldan/files/files.h>

namespace gyldan::catalog {
template <class File> struct OpenedFile {
    File file;
    files::PhysicalFile physical;
    files::NameCount names;

    OpenedFile(File value, files::PhysicalFile identity, files::NameCount count)
        : file(std::move(value)), physical(identity), names(count) {}

    OpenedFile(OpenedFile &&) = default;
    OpenedFile &operator=(OpenedFile &&) = default;
    OpenedFile(const OpenedFile &) = delete;
    OpenedFile &operator=(const OpenedFile &) = delete;
};

namespace detail {
struct NativeNames {
    static std::strong_ordering compare_names(const files::FileName &left,
                                              const files::FileName &right) {
        return left.native().native() <=> right.native().native();
    }

    static files::FileName name_from_ascii(std::string_view text) {
        // Constructing a path value performs no filesystem operation.
        return files::FileName::from_native(std::string(text));
    }

    static std::optional<std::string> ascii_name(const files::FileName &name) {
        std::string text;
        for (auto ch : name.native().native()) {
            if (static_cast<std::uint32_t>(ch) > 127) {
                return {};
            }
            text.push_back(static_cast<char>(ch));
        }
        return text;
    }
};
} // namespace detail

inline std::optional<DatabaseStem> stem_of(const CommonHeader &header,
                                           const files::FileName &name) {
    const auto ascii = detail::NativeNames::ascii_name(name);
    return ascii ? stem_of(header, std::string_view(*ascii)) : std::nullopt;
}

template <files::Folder Folder> struct FileAccess : detail::NativeNames {
    static OpenedFile<typename Folder::file> open_read(Folder &folder,
                                                       const files::FileName &name) {
        auto file = folder.open(name, {files::FileAccess::read_only});
        auto identity = file.physical();
        auto count = file.names();
        return {std::move(file), identity, count};
    }

    static files::PhysicalFile identity_of_name(Folder &folder, const files::FileName &name) {
        return folder.physical(name);
    }

    static files::PhysicalFile identity_of_temporary(Folder &folder,
                                                     const files::TemporaryName &name) {
        return folder.physical(name);
    }

    static auto open_temporary(Folder &folder, const files::TemporaryName &name) {
        return folder.open(name);
    }
};

template <files::Folder Folder> struct CatalogTraits {
    using folder = Folder;
    using file_access = FileAccess<Folder>;
};
} // namespace gyldan::catalog
