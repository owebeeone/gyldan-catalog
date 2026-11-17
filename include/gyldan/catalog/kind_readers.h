#pragma once
#include <functional>
#include <gyldan/catalog/types.h>

namespace gyldan::catalog {
struct KindDescriptor {
    FileKind kind;
    MajorVersion major;
    base::ByteCount minimum;
    base::ByteCount maximum;
    std::vector<FileRole> roles;
};

class KindRegistry {
    std::vector<KindDescriptor> descriptors_;

  public:
    void add(KindDescriptor descriptor) {
        if (find(descriptor.kind, descriptor.major)) {
            throw RegistryError(RegistryFault::duplicate_registration);
        }
        if (descriptor.minimum > descriptor.maximum ||
            detail::raw(descriptor.maximum) > detail::maximum_header ||
            detail::raw(descriptor.minimum) % detail::alignment != 0 ||
            detail::raw(descriptor.maximum) % detail::alignment != 0) {
            throw RegistryError(RegistryFault::invalid_bounds);
        }
        if (descriptor.roles.empty() || detail::raw(descriptor.major) == 0) {
            throw RegistryError(RegistryFault::invalid_descriptor);
        }
        for (auto role : descriptor.roles) {
            if (role < FileRole::root_journal || role > FileRole::unit_segment) {
                throw RegistryError(RegistryFault::invalid_descriptor);
            }
        }
        descriptors_.push_back(std::move(descriptor));
    }

    bool knows(FileKind kind) const noexcept {
        return std::ranges::any_of(descriptors_,
                                   [&](const auto &item) { return item.kind == kind; });
    }

    const KindDescriptor *find(FileKind kind, MajorVersion major) const noexcept {
        for (const auto &item : descriptors_) {
            if (item.kind == kind && item.major == major) {
                return &item;
            }
        }
        return nullptr;
    }
};
enum class Lifetime { written, closed };
enum class KindCheck { good, damaged, unsupported };
enum class KindIssue {
    bad_length,
    bad_checksum,
    unsupported_version,
    invalid_value,
    missing_reader,
    other_damage
};

struct KindProblem {
    KindIssue issue;
    std::optional<KindDiagnosticCode> owner_code;
    std::optional<base::ByteOffset> offset;
};

struct KindMetadata {
    KindCheck check;
    std::optional<KindProblem> problem;
    std::optional<Lifetime> lifetime;
    std::optional<base::Checksum32> closed_contents;
};

using KindReader = std::function<KindMetadata(const CommonHeader &, base::ByteView)>;

class KindReaders {
    struct Entry {
        FileKind kind;
        MajorVersion major;
        KindReader reader;
    };

    KindRegistry registry_;
    std::vector<Entry> readers_;

  public:
    void add(KindDescriptor descriptor) {
        registry_.add(std::move(descriptor));
    }

    void add(KindDescriptor descriptor, KindReader reader) {
        if (!reader) {
            throw RegistryError(RegistryFault::empty_reader);
        }
        // Commit both owning containers together, including allocation failure.
        auto registry = registry_;
        auto readers = readers_;
        registry.add(descriptor);
        readers.push_back({descriptor.kind, descriptor.major, std::move(reader)});
        registry_ = std::move(registry);
        readers_ = std::move(readers);
    }

    const KindRegistry &registry() const noexcept {
        return registry_;
    }

    KindMetadata read(const CommonHeader &header, base::ByteView bytes) const {
        const auto found = std::ranges::find_if(readers_, [&](const auto &item) {
            return item.kind == header.kind && item.major == header.version.major;
        });
        if (found == readers_.end()) {
            return {KindCheck::unsupported, KindProblem{KindIssue::missing_reader, {}, {}}, {}, {}};
        }
        auto result = found->reader(header, bytes);
        if (result.check == KindCheck::good) {
            if (result.problem) {
                throw ReaderContractError(ReaderFault::inconsistent_status);
            }
            if (!result.lifetime) {
                throw ReaderContractError(ReaderFault::missing_lifetime);
            }
            if (*result.lifetime != Lifetime::written && *result.lifetime != Lifetime::closed) {
                throw ReaderContractError(ReaderFault::inconsistent_status);
            }
            if (*result.lifetime == Lifetime::closed && !result.closed_contents) {
                throw ReaderContractError(ReaderFault::missing_closed_checksum);
            }
            if (*result.lifetime == Lifetime::written && result.closed_contents) {
                throw ReaderContractError(ReaderFault::checksum_for_written);
            }
        } else if ((result.check != KindCheck::damaged && result.check != KindCheck::unsupported) ||
                   !result.problem || result.lifetime || result.closed_contents) {
            throw ReaderContractError(ReaderFault::inconsistent_status);
        }
        return result;
    }
};
} // namespace gyldan::catalog
