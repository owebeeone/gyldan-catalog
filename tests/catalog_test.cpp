#include <gtest/gtest.h>
#include <gyldan/catalog/catalog.h>
#include <gyldan/testing/reason.h>
#include <gyldan/testing/worlds.h>
#include <filesystem>
#include <fstream>
#include <random>
namespace c = gyldan::catalog;
namespace b = gyldan::base;
namespace f = gyldan::files;
using Count = b::ByteCount;
using Offset = b::ByteOffset;

static b::Uuid uuid(std::uint64_t number) {
    b::Uuid::Bytes bytes{};
    for (std::size_t n = 0; n < 8; ++n) {
        bytes[15 - n] = static_cast<std::uint8_t>(number & 255);
        number >>= 8;
    }
    return b::Uuid::from_bytes(bytes);
}

static auto db(std::uint64_t n = 1) {
    return c::DatabaseId::from_uuid(uuid(n));
}

static auto unit(std::uint64_t n = 1) {
    return c::UnitId::from_uuid(uuid(n));
}

static auto fid(std::uint64_t n = 10) {
    return c::FileId::from_uuid(uuid(n));
}

static auto set() {
    return c::WorkingSetId::from_uuid(uuid(50));
}

static c::CommonHeader journal() {
    return {c::FileKind::journal(),
            {c::MajorVersion::of(1), c::MinorVersion::of(0)},
            c::CommonVersion::current(),
            db(),
            fid(),
            unit(),
            c::FileRole::root_journal,
            c::Coordinates::none(),
            {},
            {}};
}

static c::CommonHeader segment() {
    auto header = journal();
    header.kind = c::FileKind::segment();
    header.role = c::FileRole::unit_segment;
    header.file = fid(11);
    header.coordinates = c::Coordinates::segment(set(), c::SegmentNumber::of(7));
    return header;
}

static c::KindDescriptor descriptor(c::FileKind kind) {
    auto roles = std::vector{c::FileRole::unit_segment};
    if (kind == c::FileKind::journal()) {
        roles = {c::FileRole::root_journal, c::FileRole::unit_journal};
    }
    if (kind == c::FileKind::root()) {
        roles = {c::FileRole::unit_root};
    }
    return {kind, c::MajorVersion::of(1), Count::bytes(8), Count::bytes(1024), roles};
}

static c::KindMetadata written(const c::CommonHeader &, b::ByteView) {
    return {c::KindCheck::good, {}, c::Lifetime::written, {}};
}

static c::KindReaders readers() {
    c::KindReaders result;
    for (auto kind : {c::FileKind::journal(), c::FileKind::root(), c::FileKind::segment()}) {
        result.add(descriptor(kind), written);
    }
    return result;
}

static b::Bytes encode(const c::CommonHeader &header) {
    return c::encode_header(header, b::Bytes(8, 0), readers().registry()).bytes;
}

static void recalc(b::Bytes &bytes) {
    const auto common = static_cast<std::size_t>(c::detail::get(bytes, 24, 4));
    c::detail::put(bytes, common - 4, 4,
                   b::NumberAccess::raw(b::Crc32c::of(b::ByteView(bytes).first(common - 4))));
}

static bool has(std::span<const c::Problem> problems, c::ProblemKind kind) {
    return std::ranges::any_of(problems, [&](const auto &problem) { return problem.kind == kind; });
}

TEST(Header, IndependentGoldenVectorsAndChecksumDomain) {
    auto root = journal();
    root.database =
        c::DatabaseId::from_uuid(b::Uuid::parse("00112233-4455-6677-8899-aabbccddeeff"));
    root.unit = c::UnitId::from_uuid(root.database.uuid());
    root.file = c::FileId::from_uuid(b::Uuid::parse("10213243-5465-7687-98a9-bacbdcedfe0f"));
    auto bytes = encode(root);
    const std::string hex = "8947594c0d0a1a0a6a6f75726e616c2000010000000000700000006800010000"
                            "00112233445566778899aabbccddeeff102132435465768798a9bacbdcedfe0f"
                            "00112233445566778899aabbccddeeff00010000000000000000000000000000"
                            "0000000084e810930000000000000000";
    b::Bytes expected;
    for (std::size_t n = 0; n < hex.size(); n += 2) {
        expected.push_back(static_cast<std::uint8_t>(std::stoul(hex.substr(n, 2), nullptr, 16)));
    }
    EXPECT_EQ(bytes, expected);
    const auto decoded = c::read_header(bytes, readers().registry());
    ASSERT_EQ(decoded.check, c::HeaderCheck::good);
    EXPECT_EQ(decoded.header, root);
    EXPECT_EQ(decoded.layout->body, Offset::at(112));
    bytes.back() = 0x80;
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::good);
    auto child = segment();
    child.database = root.database;
    child.file = root.file;
    child.unit = c::UnitId::from_uuid(b::Uuid::parse("11112222-3333-4444-5555-666677778888"));
    child.parents = {root.unit};
    child.coordinates = c::Coordinates::segment(
        c::WorkingSetId::from_uuid(b::Uuid::parse("fedcba98-7654-3210-ffff-eeeeccccaaaa")),
        c::SegmentNumber::of(7));
    bytes = encode(child);
    EXPECT_EQ(bytes.size(), 152U);
    EXPECT_EQ(c::detail::get(bytes, 140, 4), 0xcfadaa09U);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).header, child);
}

TEST(Header, TruncationAndFirstFaultPrecedence) {
    const auto good = encode(journal());
    for (std::size_t n = 0; n < good.size(); ++n) {
        EXPECT_EQ(c::read_header(b::ByteView(good).first(n), readers().registry()).check,
                  n == 0 ? c::HeaderCheck::not_ours : c::HeaderCheck::cut_short)
            << n;
    }
    auto bytes = good;
    bytes[16] = 1;
    bytes[20] = 255;
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::unknown_major);
    bytes = good;
    bytes[28] = 1;
    auto bad = c::read_header(bytes, readers().registry());
    EXPECT_EQ(bad.check, c::HeaderCheck::unknown_major);
    EXPECT_EQ(bad.detail->version, c::VersionDomain::common);
    bytes = good;
    bytes[20] = 255;
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::bad_length);
    bytes = good;
    bytes[84] = 255;
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::bad_length);
    bytes = good;
    bytes[47] = 0;
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::bad_checksum);
    recalc(bytes);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::nil_identity);
    bytes = good;
    bytes[92] = 1;
    recalc(bytes);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::unused_not_zero);
    bytes = good;
    bytes[81] = 99;
    recalc(bytes);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::unknown_role);
    bytes = good;
    bytes[81] = 3;
    recalc(bytes);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::bad_role);
    bytes = good;
    bytes.insert(bytes.end(), 100, 0xab);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::good);
}

TEST(Header, FutureMinorExtensionsAndProducerValidation) {
    auto header = journal();
    header.common_version.minor = c::MinorVersion::of(1);
    header.extensions = {{c::ExtensionType::of(2), {1, 0, 3}}};
    auto bytes = encode(header);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).header, header);
    bytes[99] = 1;
    recalc(bytes);
    auto bad = c::read_header(bytes, readers().registry());
    EXPECT_EQ(bad.check, c::HeaderCheck::bad_extension);
    EXPECT_EQ(bad.detail->extension, c::ExtensionFault::unsupported_flags);
    header.common_version = c::CommonVersion::current();
    EXPECT_EQ(gyldan::testing::reason_of(&c::InvalidHeaderArgument::fault, [&] { encode(header); }),
              c::HeaderArgumentFault::bad_extension);
    header.extensions.clear();
    header.parents = {unit(3), unit(2)};
    EXPECT_EQ(c::read_header(encode(header), readers().registry()).header, header);
    header.parents = {unit(2), unit(3), unit(2)};
    EXPECT_EQ(gyldan::testing::reason_of(&c::InvalidHeaderArgument::fault, [&] { encode(header); }),
              c::HeaderArgumentFault::repeated_parent);
    header.parents = {unit(2), unit(3)};
    EXPECT_EQ(c::read_header(encode(header), readers().registry()).header, header);
    EXPECT_THROW(c::DatabaseId::from_uuid(b::Uuid{}), c::InvalidHeaderArgument);
}

TEST(Header, DeterministicMutationAndRoundTripCorpus) {
    std::mt19937_64 random(0x1933);
    auto registered = readers();
    for (std::size_t n = 0; n < 1000; ++n) {
        auto header = segment();
        header.file = fid(random() | 1);
        header.coordinates = c::Coordinates::segment(set(), c::SegmentNumber::of(random()));
        header.parents = {unit(2), unit(3)};
        auto bytes = encode(header);
        EXPECT_EQ(c::read_header(bytes, registered.registry()).header, header);
        bytes[static_cast<std::size_t>(random() % bytes.size())] ^=
            static_cast<std::uint8_t>((random() % 255) + 1);
        EXPECT_NO_THROW(c::read_header(bytes, registered.registry()));
    }
}

TEST(Readers, MissingIndependentAndInvalidCallbacks) {
    c::KindReaders missing;
    missing.add(descriptor(c::FileKind::journal()));
    EXPECT_EQ(missing.read(journal(), b::Bytes(8)).problem->issue, c::KindIssue::missing_reader);
    EXPECT_THROW(missing.add(descriptor(c::FileKind::journal())), c::RegistryError);
    c::KindReaders broken;
    broken.add(descriptor(c::FileKind::journal()), [](const auto &, auto) -> c::KindMetadata {
        return {c::KindCheck::good, {}, {}, {}};
    });
    EXPECT_EQ(gyldan::testing::reason_of(&c::ReaderContractError::fault,
                                         [&] { broken.read(journal(), {}); }),
              c::ReaderFault::missing_lifetime);
    c::KindReaders closed;
    closed.add(descriptor(c::FileKind::segment()), [](const auto &, auto) -> c::KindMetadata {
        return {
            c::KindCheck::good, {}, c::Lifetime::closed, b::NumberAccess::make<b::Checksum32>(0)};
    });
    EXPECT_EQ(closed.read(segment(), {}).closed_contents, b::NumberAccess::make<b::Checksum32>(0));
    EXPECT_EQ(readers().read(journal(), {}).lifetime, c::Lifetime::written);
    c::KindReaders throws;
    throws.add(descriptor(c::FileKind::journal()),
               [](const auto &, auto) -> c::KindMetadata { throw std::runtime_error("callback"); });
    EXPECT_THROW(throws.read(journal(), {}), std::runtime_error);
}

TEST(Names, PortableStemsCoordinatesAndLockDomains) {
    for (auto bad : {"", "Foo", "a/b", "a.b", "-a", "a_", "nul", "com1", "lpt9"}) {
        EXPECT_THROW(c::DatabaseStem::from_text(bad), c::InvalidName);
    }
    auto stem = c::DatabaseStem::from_text("alpha-1");
    EXPECT_EQ(c::name_of(stem, journal()).text(), "alpha-1.jrnl");
    EXPECT_EQ(c::name_of(stem, segment()).text(),
              "alpha-1.u00000000000000000000000000000001.w00000000000000000000000000000032."
              "s0000000000000007.gyldan");
    auto writer = c::lock_file_of(db(), unit());
    auto seal = c::lock_file_of(db(), unit(), c::LockPurpose::seal_job);
    EXPECT_NE(writer.text(), seal.text());
    EXPECT_TRUE(c::detail::operational_name(writer.text()));
    EXPECT_TRUE(c::detail::operational_name(c::open_lock_file_of(db()).text()));
    EXPECT_FALSE(c::detail::operational_name(".gyldan-nonsense-open.lock"));
}

TEST(Names, StemInferenceUsesTheCompleteTypedHeaderRendering) {
    const auto stem = c::DatabaseStem::from_text("alpha-1");
    for (const auto &header : {journal(), segment()}) {
        const auto filename = c::name_of(stem, header);
        EXPECT_EQ(c::stem_of(header, filename.text()), stem);
        EXPECT_EQ(c::stem_of(header, f::FileName::from_native(std::string(filename.text()))), stem);
    }
    EXPECT_FALSE(c::stem_of(segment(), std::string_view("alpha-1.jrnl")));
    EXPECT_FALSE(c::stem_of(journal(), std::string_view("UPPER.jrnl")));
    EXPECT_FALSE(c::stem_of(journal(), std::string_view("renamed-without-extension")));
}

struct MemoryWorld {
    static constexpr std::string_view name = "Memory";
    using Folders = f::MemoryFolders;

    static auto setup(Folders &folders, const std::filesystem::path &root) {
        return folders.make(f::FolderPath::from_native(root));
    }

    static void alias(typename Folders::folder &folder, const std::filesystem::path &,
                      const f::TemporaryName &from, const f::FileName &to) {
        folder.add_name(from, to);
    }

    static void named_alias(typename Folders::folder &folder, const std::filesystem::path &,
                            const f::FileName &from, const f::FileName &to) {
        folder.add_name(from, to);
    }

    static void leftover(typename Folders::folder &folder, const std::filesystem::path &,
                         const f::FileName &target, b::ByteView bytes) {
        folder.fail_naming();
        folder.faults().fail_always(f::IoFault::remove, std::make_error_code(std::errc::io_error));
        EXPECT_THROW(folder.create(target, [&](auto &file) { file.append(bytes); }),
                     f::CreationFailed);
        folder.heal();
    }
};

struct DiskWorld {
    static constexpr std::string_view name = "Disk";
    using Folders = f::DiskFolders;

    static auto setup(Folders &folders, const std::filesystem::path &root) {
        std::filesystem::create_directories(root);
        return folders.open(f::FolderPath::from_native(root));
    }

    static void alias(typename Folders::folder &, const std::filesystem::path &root,
                      const f::TemporaryName &from, const f::FileName &to) {
        std::filesystem::create_hard_link(root / from.native(), root / to.native());
    }

    static void named_alias(typename Folders::folder &, const std::filesystem::path &root,
                            const f::FileName &from, const f::FileName &to) {
        std::filesystem::create_hard_link(root / from.native(), root / to.native());
    }

    static void leftover(typename Folders::folder &folder, const std::filesystem::path &root,
                         const f::FileName &target, b::ByteView bytes) {
        std::optional<f::TemporaryName> temporary;
        folder.create(target, [&](auto &file) {
            file.append(bytes);
            for (const auto &item : folder.leftovers()) {
                if (item.made_for == target) {
                    temporary = item.temporary;
                }
            }
            if (!temporary) {
                throw std::runtime_error("creation's temporary name was not observed");
            }
        });
        // External fixture for an interrupted creation, using a name observed
        // through the public Files API, without its private name encoder.
        std::filesystem::rename(root / target.native(), root / temporary->native());
    }
};

template <class World> class CatalogContract : public ::testing::Test {
  protected:
    typename World::Folders folders;
    std::filesystem::path path =
        std::filesystem::temp_directory_path() / ("catalog-" + f::SystemUuidSource{}.next().text());
    typename World::Folders::folder folder = World::setup(folders, path);
    using Traits = c::CatalogTraits<typename World::Folders::folder>;
    c::Catalog<Traits> catalog{folder, readers()};

    static auto name(std::string_view text) {
        return Traits::file_access::name_from_ascii(text);
    }

    void put(std::string_view text, const c::CommonHeader &header) {
        const auto bytes = encode(header);
        ASSERT_EQ(folder.create(name(text), [&](auto &file) { file.append(bytes); }),
                  f::Creation::created);
    }

    void put_bytes(std::string_view text, b::ByteView bytes) {
        ASSERT_EQ(folder.create(name(text), [&](auto &file) { file.append(bytes); }),
                  f::Creation::created);
    }

    ~CatalogContract() override {
        std::error_code ignored;
        std::filesystem::remove_all(path, ignored);
    }
};

using Worlds = gyldan::testing::WorldList<MemoryWorld, DiskWorld>;
GYLDAN_WORLD_TESTS(CatalogContract, Worlds);

using NativeCatalog = CatalogContract<DiskWorld>;

TEST_F(NativeCatalog, ScanPrunesExpiredIdentitiesAndPreservesMappedAliases) {
    put("alpha.jrnl", journal());
    auto file = folder.open(name("alpha.jrnl"), {f::FileAccess::read_write});
    file.allocate(Count::kibibytes(64));
    auto mapping = f::Mapping::map(file, b::Alignment::bytes(65536), f::MappingAccess::read_write);
    DiskWorld::named_alias(folder, path, name("alpha.jrnl"), name("alias"));

    for (int index = 0; index < 16; ++index) {
        put_bytes("unrelated-" + std::to_string(index), b::view_of("unrelated"));
    }
    ASSERT_EQ(catalog.scan().databases().size(), 1U);
    EXPECT_EQ(f::detail::NativeOperations::prune_expired_identities(),
              f::detail::IdentityPruning::unchanged);

    auto alias = folder.open(name("alias"), {f::FileAccess::read_write});
    EXPECT_EQ(file.physical(), alias.physical());
    EXPECT_THROW(alias.append(b::view_of("blocked while mapped")), f::InvalidFileUse);
}

TYPED_TEST(CatalogContract, ScanSelectionCreationAndLookup) {
    const auto header = journal();
    const auto context = c::NamingContext{c::DatabaseStem::from_text("alpha"),
                                          {header.database, header.unit, header.parents}};
    auto created =
        this->catalog.create_file(context, header, b::Bytes(8, 0), [](auto &file, const auto &) {
            file.append(b::view_of("body"));
        });
    EXPECT_EQ(created.outcome, f::Creation::created);
    EXPECT_EQ(created.file, header.file);
    auto content = this->folder.open(created.name).read(Offset::zero(), Count::bytes(1000));
    auto expected = encode(header);
    b::append(expected, b::view_of("body"));
    EXPECT_EQ(content, expected);
    auto collision =
        this->catalog.create_file(context, header, b::Bytes(8, 0), [](auto &, const auto &) {});
    EXPECT_EQ(collision.outcome, f::Creation::name_taken);
    EXPECT_FALSE(collision.file);
    const auto observed = this->catalog.scan_and_select(c::DatabaseSelector::only_database());
    ASSERT_EQ(observed.selection.state, c::SelectionState::selected);
    ASSERT_EQ(observed.inventory.databases().size(), 1U);
    const auto *database = observed.inventory.database(db());
    ASSERT_NE(database, nullptr);
    EXPECT_EQ(database->completeness(), c::Completeness::complete);
    auto found = this->catalog.lookup(observed.inventory, db(), fid());
    ASSERT_EQ(found.state, c::LookupState::found);
    ASSERT_TRUE(found.opened);
    EXPECT_THROW(found.opened->file.append(b::view_of("x")), f::InvalidFileUse);
    this->folder.remove(created.name);
    EXPECT_EQ(this->catalog.lookup(observed.inventory, db(), fid()).state, c::LookupState::missing);
    this->put("alpha.jrnl", header);
    EXPECT_EQ(this->catalog.lookup(observed.inventory, db(), fid()).state, c::LookupState::changed);
    EXPECT_EQ(database->files().size(), 1U);
    c::Catalog<typename TestFixture::Traits> independent(this->folder, readers());
    EXPECT_THROW(independent.lookup(observed.inventory, db(), fid()), c::InvalidObservation);
}

TYPED_TEST(CatalogContract, FullScanFindsRenamedMembersAndOtherDatabases) {
    this->put("alpha.jrnl", journal());
    this->put("renamed-data", segment());
    auto second = journal();
    second.database = db(2);
    second.unit = unit(2);
    second.file = fid(20);
    this->put("beta.jrnl", second);
    this->put_bytes("unrelated", b::view_of("hello"));
    this->put_bytes(".gyldan-nonsense-open.lock", b::view_of("hello"));
    auto inventory = this->catalog.scan();
    EXPECT_EQ(inventory.databases().size(), 2U);
    EXPECT_EQ(inventory.select(c::DatabaseSelector::only_database()).state,
              c::SelectionState::ambiguous);
    EXPECT_EQ(inventory.select(c::DatabaseSelector::by_id(db())).state,
              c::SelectionState::selected);
    EXPECT_EQ(
        inventory.select(c::DatabaseSelector::by_stem(c::DatabaseStem::from_text("beta"))).database,
        db(2));
    EXPECT_EQ(
        inventory.select(c::DatabaseSelector::by_root_journal(this->name("renamed-data"))).state,
        c::SelectionState::invalid_entry_point);
    EXPECT_TRUE(has(inventory.database(db())->problems(), c::ProblemKind::name_mismatch));
    EXPECT_EQ(inventory.database(db())->completeness(), c::Completeness::complete);
    auto damaged = encode(journal());
    damaged[32] ^= 1;
    this->put_bytes("bad", damaged);
    inventory = this->catalog.scan();
    EXPECT_EQ(inventory.unassigned().size(), 1U);
    EXPECT_EQ(inventory.select(c::DatabaseSelector::by_id(db())).state,
              c::SelectionState::selected);
    EXPECT_FALSE(inventory.select(c::DatabaseSelector::by_id(db())).problems.empty());
}

TYPED_TEST(CatalogContract, DuplicateIdsRolesAndCoordinatesNeverPickWinner) {
    this->put("alpha.jrnl", journal());
    auto conflicting = journal();
    conflicting.file = fid(12);
    this->put("renamed.jrnl", conflicting);
    this->put("one", segment());
    auto segment2 = segment();
    segment2.file = fid(13);
    this->put("two", segment2);
    this->put("duplicate", segment2);
    auto inventory = this->catalog.scan();
    const auto *database = inventory.database(db());
    ASSERT_NE(database, nullptr);
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::role_conflict));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::coordinate_conflict));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::duplicate_file_id));
    EXPECT_FALSE(database->root_journal());
    EXPECT_FALSE(database->find(fid(13)));
    EXPECT_EQ(database->files().size(), 5U);
    EXPECT_EQ(
        inventory.select(c::DatabaseSelector::by_root_journal(this->name("alpha.jrnl"))).state,
        c::SelectionState::conflicted);
    EXPECT_EQ(this->catalog.lookup(inventory, db(), fid(11)).state, c::LookupState::conflicted);
    EXPECT_EQ(this->catalog.lookup(inventory, db(), fid(13)).state, c::LookupState::conflicted);
}

TYPED_TEST(CatalogContract, ExplicitAliasLookupPreservesDiagnosticsAndReadOnlyIdentity) {
    this->put("alpha.jrnl", journal());
    TypeParam::named_alias(this->folder, this->path, this->name("alpha.jrnl"),
                           this->name("renamed.jrnl"));
    const auto inventory = this->catalog.scan();
    const auto *observed = inventory.database(db());
    ASSERT_NE(observed, nullptr);
    ASSERT_EQ(observed->files().size(), 2U);
    EXPECT_TRUE(has(observed->problems(), c::ProblemKind::duplicate_file_id));
    EXPECT_TRUE(has(observed->problems(), c::ProblemKind::role_conflict));
    EXPECT_TRUE(has(observed->problems(), c::ProblemKind::second_name_on_written_file));
    EXPECT_EQ(this->catalog.lookup(inventory, db(), fid()).state, c::LookupState::conflicted);
    auto alias =
        this->catalog.lookup(inventory, db(), fid(), c::LookupPolicy::same_physical_aliases);
    ASSERT_EQ(alias.state, c::LookupState::found);
    ASSERT_TRUE(alias.opened);
    EXPECT_EQ(alias.opened->physical, observed->files().front().physical);
    EXPECT_THROW(alias.opened->file.append(b::view_of("not writable")), f::InvalidFileUse);
    EXPECT_EQ(observed->files().size(), 2U);
    c::Catalog<typename TestFixture::Traits> independent(this->folder, readers());
    EXPECT_THROW(independent.lookup(inventory, db(), fid(), c::LookupPolicy::same_physical_aliases),
                 c::InvalidObservation);
    auto other = journal();
    other.file = fid(99);
    this->put("competing.jrnl", other);
    const auto conflicted = this->catalog.scan();
    EXPECT_EQ(
        this->catalog.lookup(conflicted, db(), fid(), c::LookupPolicy::same_physical_aliases).state,
        c::LookupState::conflicted);
}

TYPED_TEST(CatalogContract, AliasPolicyRefusesDistinctPhysicalCopiesAndChangedNames) {
    this->put("alpha.jrnl", journal());
    this->put("copied.jrnl", journal());
    const auto copies = this->catalog.scan();
    EXPECT_EQ(
        this->catalog.lookup(copies, db(), fid(), c::LookupPolicy::same_physical_aliases).state,
        c::LookupState::conflicted);
    this->folder.remove(this->name("copied.jrnl"));
    TypeParam::named_alias(this->folder, this->path, this->name("alpha.jrnl"),
                           this->name("renamed.jrnl"));
    const auto aliases = this->catalog.scan();
    this->folder.remove(this->name("renamed.jrnl"));
    this->put("renamed.jrnl", journal());
    EXPECT_EQ(
        this->catalog.lookup(aliases, db(), fid(), c::LookupPolicy::same_physical_aliases).state,
        c::LookupState::changed);
}

TYPED_TEST(CatalogContract, AliasPolicyRevalidatesCommonEnvelope) {
    this->put("alpha.jrnl", journal());
    TypeParam::named_alias(this->folder, this->path, this->name("alpha.jrnl"),
                           this->name("renamed.jrnl"));
    const auto aliases = this->catalog.scan();
    auto changed = journal();
    changed.file = fid(99);
    auto file = this->folder.open(this->name("alpha.jrnl"));
    file.write_at(Offset::zero(), encode(changed));
    EXPECT_EQ(
        this->catalog.lookup(aliases, db(), fid(), c::LookupPolicy::same_physical_aliases).state,
        c::LookupState::changed);
}

TYPED_TEST(CatalogContract, DifferentWorkingSetRootsAreFactsAndWithinSetConflictsRefuse) {
    this->put("alpha.jrnl", journal());
    auto old_root = journal();
    old_root.kind = c::FileKind::root();
    old_root.role = c::FileRole::unit_root;
    old_root.file = fid(20);
    old_root.coordinates = c::Coordinates::root(set());
    auto candidate = old_root;
    candidate.file = fid(21);
    candidate.coordinates = c::Coordinates::root(c::WorkingSetId::from_uuid(uuid(51)));
    this->put(c::name_of(c::DatabaseStem::from_text("alpha"), old_root).text(), old_root);
    this->put(c::name_of(c::DatabaseStem::from_text("alpha"), candidate).text(), candidate);
    const auto inventory = this->catalog.scan();
    ASSERT_NE(inventory.database(db()), nullptr);
    EXPECT_FALSE(has(inventory.database(db())->problems(), c::ProblemKind::role_conflict));
    EXPECT_EQ(this->catalog.lookup(inventory, db(), old_root.file).state, c::LookupState::found);
    EXPECT_EQ(this->catalog.lookup(inventory, db(), candidate.file).state, c::LookupState::found);
    EXPECT_FALSE(inventory.database(db())->root(unit()));
    auto conflict = candidate;
    conflict.file = fid(22);
    this->put("competing-root", conflict);
    const auto conflicted = this->catalog.scan();
    EXPECT_TRUE(has(conflicted.database(db())->problems(), c::ProblemKind::role_conflict));
    EXPECT_EQ(this->catalog.lookup(conflicted, db(), old_root.file).state, c::LookupState::found);
    EXPECT_EQ(this->catalog.lookup(conflicted, db(), candidate.file).state,
              c::LookupState::conflicted);
    EXPECT_EQ(this->catalog
                  .lookup(conflicted, db(), conflict.file, c::LookupPolicy::same_physical_aliases)
                  .state,
              c::LookupState::conflicted);
}

TYPED_TEST(CatalogContract, PrivateTemporaryUsesCatalogNamingWithoutChangingPublishedFile) {
    const auto header = journal();
    const c::NamingContext context{c::DatabaseStem::from_text("private"),
                                   {header.database, header.unit, header.parents}};
    const auto made =
        this->catalog.create_file(context, header, b::Bytes(8, 0), [](auto &, const auto &) {});
    const auto original = this->folder.physical(made.name);
    auto retained = this->catalog.with_temporary_file(context, header, [](auto &file) {
        file.append(b::view_of("unpublished image"));
        return std::move(file);
    });
    EXPECT_EQ(retained.names(), f::NameCount::none());
    EXPECT_TRUE(std::ranges::equal(retained.read(Offset::zero(), Count::bytes(17)),
                                   b::view_of("unpublished image")));
    EXPECT_NE(retained.physical(), original);
    EXPECT_EQ(this->folder.physical(made.name), original);
    EXPECT_TRUE(this->folder.leftovers().empty());
    EXPECT_EQ(this->folder.entries(), std::vector{made.name});
    auto wrong = context;
    wrong.handle.unit = unit(99);
    bool invoked = false;
    EXPECT_THROW(this->catalog.with_temporary_file(wrong, header, [&](auto &) { invoked = true; }),
                 c::InvalidHeaderArgument);
    EXPECT_FALSE(invoked);
    EXPECT_TRUE(this->folder.leftovers().empty());
}

TYPED_TEST(CatalogContract, ScopedReplacementPreservesCompleteCommonIdentityAndOldPins) {
    this->put("alpha.jrnl", journal());
    this->put("segment", segment());
    auto old = this->folder.open(this->name("segment"));
    old.make_read_only();
    const auto previous_physical = old.physical();
    const auto inventory = this->catalog.scan();
    const auto observed = *inventory.database(db())->find(segment().file);
    const auto result = this->catalog.replace_file(
        inventory, db(), segment().file, [&](auto &candidate, const c::KnownFile &original) {
            EXPECT_EQ(original.header, observed.header);
            EXPECT_EQ(original.physical, previous_physical);
            candidate.append(encode(original.header));
            candidate.append(b::view_of("repaired"));
            candidate.make_read_only();
        });
    ASSERT_EQ(result.outcome, f::Replacement::replaced);
    EXPECT_NE(result.installed, previous_physical);
    EXPECT_EQ(old.read(Offset::zero(), old.length()), encode(segment()));
    EXPECT_EQ(this->catalog.lookup(inventory, db(), segment().file).state, c::LookupState::changed);
    const auto current = this->catalog.scan();
    const auto found = this->catalog.lookup(current, db(), segment().file);
    ASSERT_EQ(found.state, c::LookupState::found);
    EXPECT_EQ(found.metadata->physical, result.installed);
    EXPECT_EQ(found.metadata->header, observed.header);
    EXPECT_EQ(found.metadata->common_bytes, observed.common_bytes);
    EXPECT_TRUE(this->folder.leftovers().empty());
}

TYPED_TEST(CatalogContract, ScopedReplacementRejectsRewrittenIdentityAndAliasWinner) {
    this->put("alpha.jrnl", journal());
    this->put("segment", segment());
    const auto inventory = this->catalog.scan();
    const auto previous = this->folder.physical(this->name("segment"));
    try {
        this->catalog.replace_file(inventory, db(), segment().file,
                                   [](auto &candidate, const auto &original) {
                                       auto changed = original.header;
                                       changed.file = fid(99);
                                       candidate.append(encode(changed));
                                   });
        FAIL();
    } catch (const f::ReplacementFailed &error) {
        try {
            std::rethrow_exception(error.primary());
        } catch (const c::ReplacementRefused &refused) {
            EXPECT_EQ(refused.reason(), c::LookupState::changed);
        }
        EXPECT_EQ(error.observation().final_name.observed_identity, previous);
    }
    EXPECT_EQ(this->folder.physical(this->name("segment")), previous);
    TypeParam::named_alias(this->folder, this->path, this->name("segment"),
                           this->name("segment-alias"));
    bool invoked = false;
    EXPECT_THROW(this->catalog.replace_file(inventory, db(), segment().file,
                                            [&](auto &, const auto &) { invoked = true; }),
                 c::ReplacementRefused);
    EXPECT_FALSE(invoked);
    EXPECT_TRUE(this->folder.leftovers().empty());
    c::Catalog<typename TestFixture::Traits> independent(this->folder, readers());
    EXPECT_THROW(
        independent.replace_file(inventory, db(), segment().file, [](auto &, const auto &) {}),
        c::InvalidObservation);
}

TYPED_TEST(CatalogContract, ParentGraphResolvesUnitDomainAndRetainsConflicts) {
    this->put("alpha.jrnl", journal());
    auto child = segment();
    child.unit = unit(2);
    child.parents = {unit(3)};
    this->put("child", child);
    auto grandchild = child;
    grandchild.unit = unit(3);
    grandchild.parents = {unit(2)};
    grandchild.file = fid(12);
    this->put("grandchild", grandchild);
    auto disagree = child;
    disagree.file = fid(13);
    disagree.parents = {unit(4)};
    this->put("disagree", disagree);
    auto inventory = this->catalog.scan();
    const auto *database = inventory.database(db());
    ASSERT_NE(database, nullptr);
    EXPECT_EQ(database->parents_of(unit(2)).state, c::ParentState::conflicted);
    EXPECT_EQ(database->parents_of(unit(99)).state, c::ParentState::unknown_unit);
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::parent_list_conflict));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::parent_cycle));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::missing_parent_handle));
    EXPECT_EQ(database->completeness(), c::Completeness::incomplete);
    auto foreign = journal();
    foreign.database = db(4);
    foreign.unit = unit(4);
    foreign.file = fid(40);
    this->put("foreign.jrnl", foreign);
    inventory = this->catalog.scan();
    EXPECT_TRUE(has(inventory.database(db())->problems(), c::ProblemKind::foreign_parent_handle));
}

TYPED_TEST(CatalogContract, TempAliasDiscountUsesPhysicalIdentityNotTargetHint) {
    this->put("alpha.jrnl", journal());
    auto header = segment();
    const auto target = this->name(c::name_of(c::DatabaseStem::from_text("alpha"), header).text());
    const auto outcome = this->folder.create(target, [&](auto &candidate) {
        candidate.append(encode(header));
        const auto temporary = this->folder.leftovers().front().temporary;
        TypeParam::alias(this->folder, this->path, temporary, target);
        const auto inventory = this->catalog.scan();
        EXPECT_EQ(inventory.database(db())->files().size(), 2U);
        EXPECT_FALSE(
            has(inventory.database(db())->problems(), c::ProblemKind::second_name_on_written_file));
    });
    EXPECT_EQ(outcome, f::Creation::name_taken);
    const auto bytes = encode(header);
    TypeParam::leftover(this->folder, this->path, this->name("different"), bytes);
    auto inventory = this->catalog.scan();
    EXPECT_EQ(inventory.database(db())->files().size(), 2U);
    EXPECT_FALSE(
        has(inventory.database(db())->problems(), c::ProblemKind::second_name_on_written_file));
}

TYPED_TEST(CatalogContract, LeftoverOwnershipRequiresValidHeaderAndCanonicalTarget) {
    this->put("alpha.jrnl", journal());
    const auto inventory = this->catalog.scan();
    auto header = segment();
    auto target = this->name(c::name_of(c::DatabaseStem::from_text("alpha"), header).text());
    TypeParam::leftover(this->folder, this->path, target, encode(header));
    TypeParam::leftover(this->folder, this->path, this->name("wrong-target"), encode(header));
    TypeParam::leftover(this->folder, this->path, this->name("truncated"), b::view_of("junk"));
    auto other = header;
    other.database = db(9);
    TypeParam::leftover(this->folder, this->path, this->name("foreign"), encode(other));
    const auto found = this->catalog.leftovers_of(inventory, db(), unit());
    ASSERT_EQ(found.size(), 1U);
    EXPECT_EQ(found.front().made_for, target);
    EXPECT_EQ(this->folder.leftovers().size(), 4U);
    EXPECT_TRUE(this->catalog.leftovers_of(inventory, db(), unit(99)).empty());
    c::Catalog<typename TestFixture::Traits> independent(this->folder, readers());
    EXPECT_THROW(independent.leftovers_of(inventory, db(), unit()), c::InvalidObservation);
}

TYPED_TEST(CatalogContract, CreationRejectsIdentityAndParentPolicyBeforeAnyIo) {
    auto header = journal();
    const auto context = c::NamingContext{c::DatabaseStem::from_text("alpha"), {db(), unit(), {}}};
    header.file = fid(50);
    header.unit = unit(2);
    EXPECT_THROW(
        this->catalog.create_file(context, header, b::Bytes(8), [](auto &, const auto &) {}),
        c::InvalidHeaderArgument);
    header = journal();
    header.parents = {unit(2), unit(3)};
    const auto multi = c::NamingContext{context.stem, {db(), unit(), header.parents}};
    EXPECT_EQ(gyldan::testing::reason_of(&c::InvalidHeaderArgument::fault,
                                         [&] {
                                             this->catalog.create_file(multi, header, b::Bytes(8),
                                                                       [](auto &, const auto &) {});
                                         }),
              c::HeaderArgumentFault::bad_role);
    EXPECT_TRUE(this->folder.entries().empty());
    EXPECT_TRUE(this->folder.leftovers().empty());
}

TYPED_TEST(CatalogContract, CreationPreservesOrderedSecondaryParents) {
    auto header = journal();
    header.file = fid(50);
    header.unit = unit(4);
    header.role = c::FileRole::unit_journal;
    header.parents = {unit(3), unit(2)};
    const auto context =
        c::NamingContext{c::DatabaseStem::from_text("alpha"), {db(), header.unit, header.parents}};
    this->catalog.create_file(context, header, b::Bytes(8), [](auto &, const auto &) {});
    ASSERT_EQ(this->folder.entries().size(), 1U);
}

// A substitutable Files collaborator records actual requested byte ranges.
// It forwards exclusively through Files' public memory binding.
struct ReadRequest {
    Offset from;
    Count count;
    bool temporary;
};

struct ReadAudit {
    std::vector<ReadRequest> reads;
};

class AuditedFile {
    f::MemoryFile actual_;
    std::shared_ptr<ReadAudit> audit_;
    bool temporary_;

  public:
    AuditedFile(f::MemoryFile actual, std::shared_ptr<ReadAudit> audit, bool temporary)
        : actual_(std::move(actual)), audit_(std::move(audit)), temporary_(temporary) {}

    Count length() const {
        return actual_.length();
    }

    b::Bytes read(Offset from, Count count) const {
        audit_->reads.push_back({from, count, temporary_});
        return actual_.read(from, count);
    }

    void append(b::ByteView bytes) {
        actual_.append(bytes);
    }

    void write_at(Offset from, b::ByteView bytes) {
        actual_.write_at(from, bytes);
    }

    auto sync() {
        return actual_.sync();
    }

    void truncate(Count count) {
        actual_.truncate(count);
    }

    auto allocate(Count count) {
        return actual_.allocate(count);
    }

    void make_read_only() {
        actual_.make_read_only();
    }

    auto physical() const {
        return actual_.physical();
    }

    auto names() const {
        return actual_.names();
    }
};

class AuditedFolder {
  public:
    using file = AuditedFile;
    using lock = f::MemoryFolder::lock;
    f::MemoryFolder actual;
    std::shared_ptr<ReadAudit> audit = std::make_shared<ReadAudit>();

    explicit AuditedFolder(f::MemoryFolder folder) : actual(std::move(folder)) {}

    auto entries() const {
        return actual.entries();
    }

    auto leftovers() const {
        return actual.leftovers();
    }

    auto open(const f::FileName &name, f::OpenOptions options = {}) {
        return file(actual.open(name, options), audit, false);
    }

    auto open(const f::TemporaryName &name) {
        return file(actual.open(name), audit, true);
    }

    auto physical(const f::FileName &name) const {
        return actual.physical(name);
    }

    auto physical(const f::TemporaryName &name) const {
        return actual.physical(name);
    }

    auto sync() {
        return actual.sync();
    }

    template <class Prepare> auto create(const f::FileName &name, Prepare &&prepare) {
        return actual.create(name, [&](auto &underlying) {
            auto wrapped = file(underlying, audit, false);
            std::invoke(prepare, wrapped);
        });
    }
};

TEST(Bounds, HeaderOnlyReadsTempMetadataAndPreallocationValidation) {
    f::MemoryFolders folders;
    AuditedFolder folder(folders.make(f::FolderPath::from_native("audit")));
    using Traits = c::CatalogTraits<AuditedFolder>;
    c::Catalog<Traits> catalog(folder, readers());
    const auto header = journal();
    folder.create(f::FileName::from_native("alpha.jrnl"), [&](auto &file) {
        file.append(encode(header));
        file.append(b::Bytes(200, 0xff));
    });
    const auto inventory = catalog.scan();
    ASSERT_EQ(inventory.databases().size(), 1U);
    ASSERT_EQ(folder.audit->reads.size(), 3U);
    for (const auto &request : folder.audit->reads) {
        EXPECT_LE(request.from + request.count, Offset::at(112));
        EXPECT_FALSE(request.temporary);
    }
    folder.audit->reads.clear();
    auto bad = encode(header);
    bad[20] = 255;
    folder.create(f::FileName::from_native("bad"), [&](auto &file) { file.append(bad); });
    catalog.scan();
    ASSERT_EQ(folder.audit->reads.size(), 4U);
    EXPECT_EQ(folder.audit->reads.back().count, Count::bytes(32));
    folder.actual.remove(f::FileName::from_native("bad"));
    auto temporary = segment();
    const auto target =
        f::FileName::from_native(c::name_of(c::DatabaseStem::from_text("alpha"), temporary).text());
    MemoryWorld::leftover(folder.actual, {}, target, encode(temporary));
    folder.audit->reads.clear();
    catalog.scan();
    EXPECT_TRUE(std::ranges::none_of(folder.audit->reads,
                                     [](const auto &request) { return request.temporary; }));
    folder.audit->reads.clear();
    EXPECT_EQ(catalog.leftovers_of(inventory, db(), unit()).size(), 1U);
    ASSERT_EQ(folder.audit->reads.size(), 3U);
    for (const auto &request : folder.audit->reads) {
        EXPECT_TRUE(request.temporary);
        EXPECT_LE(request.from + request.count, Offset::at(128));
    }
}

struct DisappearingAccess : c::FileAccess<f::MemoryFolder> {
    static c::OpenedFile<f::MemoryFile> open_read(f::MemoryFolder &folder,
                                                  const f::FileName &name) {
        folder.remove(name);
        return c::FileAccess<f::MemoryFolder>::open_read(folder, name);
    }
};

struct DisappearingTraits {
    using folder = f::MemoryFolder;
    using file_access = DisappearingAccess;
};

TEST(Errors, DisappearingNamesOmittedPermissionErrorsAndCallbackErrorsPropagate) {
    f::MemoryFolders folders;
    auto folder = folders.make(f::FolderPath::from_native("errors"));
    const auto target = f::FileName::from_native("alpha.jrnl");
    folder.create(target, [&](auto &file) { file.append(encode(journal())); });
    c::Catalog<DisappearingTraits> disappearing(folder, readers());
    EXPECT_TRUE(disappearing.scan().databases().empty());
    folder.create(target, [&](auto &file) { file.append(encode(journal())); });
    c::Catalog<c::CatalogTraits<f::MemoryFolder>> catalog(folder, readers());
    folder.faults().fail_always(f::IoFault::open_file,
                                std::make_error_code(std::errc::permission_denied));
    try {
        catalog.scan();
        FAIL() << "permission failure was swallowed";
    } catch (const f::IoError &error) {
        EXPECT_EQ(error.code(), std::make_error_code(std::errc::permission_denied));
    }
    folder.heal();
    auto broken = c::KindReaders{};
    broken.add(descriptor(c::FileKind::journal()), [](const auto &, auto) -> c::KindMetadata {
        throw f::NotFound(f::IoSubject::file("callback's unrelated file"));
    });
    c::Catalog<c::CatalogTraits<f::MemoryFolder>> unexpected(folder, broken);
    EXPECT_THROW(unexpected.scan(), f::NotFound);
    const auto observed = catalog.scan();
    auto handle = folder.open(target);
    auto changed = journal();
    changed.file = fid(99);
    handle.write_at(Offset::zero(), encode(changed));
    EXPECT_EQ(catalog.lookup(observed, db(), fid()).state, c::LookupState::changed);
    auto bytes = encode(changed);
    bytes[32] ^= 1;
    handle.write_at(Offset::zero(), bytes);
    EXPECT_EQ(catalog.lookup(observed, db(), fid()).state, c::LookupState::invalid_header);
}

TEST(Creation, PreservesPrimaryAndCompoundProviderFailures) {
    f::MemoryFolders folders;
    auto folder = folders.make(f::FolderPath::from_native("failures"));
    c::Catalog<c::CatalogTraits<f::MemoryFolder>> catalog(folder, readers());
    auto header = journal();
    const auto context = c::NamingContext{c::DatabaseStem::from_text("alpha"), {db(), unit(), {}}};

    struct BodyError {};

    try {
        catalog.create_file(context, header, b::Bytes(8),
                            [](auto &, const auto &) { throw BodyError{}; });
        FAIL() << "body failure was swallowed";
    } catch (const f::CreationFailed &error) {
        EXPECT_THROW(std::rethrow_exception(error.primary()), BodyError);
        EXPECT_TRUE(error.cleanup_failures().empty());
    }
    EXPECT_TRUE(folder.entries().empty());
    folder.fail_naming();
    folder.faults().fail_always(f::IoFault::remove,
                                std::make_error_code(std::errc::permission_denied));
    try {
        catalog.create_file(context, header, b::Bytes(8), [](auto &, const auto &) {});
        FAIL() << "compound failure was swallowed";
    } catch (const f::CreationFailed &error) {
        EXPECT_THROW(std::rethrow_exception(error.primary()), f::IoError);
        EXPECT_EQ(error.cleanup_failures().size(), 1U);
    }
    folder.heal();
    EXPECT_EQ(folder.leftovers().size(), 1U);
    EXPECT_TRUE(folder.entries().empty());
}

TYPED_TEST(CatalogContract, MaximumPortableNamesCanBeStaged) {
    const auto stem = c::DatabaseStem::from_text(std::string(64, 'a'));
    auto header = segment();
    const c::NamingContext context{stem, {db(), unit(), {}}};
    const auto created =
        this->catalog.create_file(context, header, b::Bytes(8), [](auto &, const auto &) {});
    EXPECT_EQ(created.outcome, f::Creation::created);
    EXPECT_EQ(c::name_of(stem, header).text().size(), 157U);
}

TYPED_TEST(CatalogContract, DuplicateRootAndParentListsRetainAllObservations) {
    this->put("alpha.jrnl", journal());
    auto a = segment();
    a.unit = unit(2);
    a.parents = {unit(), unit(3)};
    auto bytes = encode(a);
    // Observe both valid orders and a separate malformed duplicate.
    const auto first = c::detail::uuid_at(bytes, 120);
    c::detail::put_uuid(bytes, 120, c::detail::uuid_at(bytes, 136));
    c::detail::put_uuid(bytes, 136, first);
    recalc(bytes);
    this->put_bytes("parents", bytes);
    a.file = fid(13);
    this->put("original-order", a);
    auto duplicate = a;
    duplicate.file = fid(12);
    bytes = encode(duplicate);
    c::detail::put_uuid(bytes, 136, c::detail::uuid_at(bytes, 120));
    recalc(bytes);
    this->put_bytes("repeated", bytes);
    const auto inventory = this->catalog.scan();
    const auto *database = inventory.database(db());
    ASSERT_NE(database, nullptr);
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::parent_list_conflict));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::repeated_parent));
    EXPECT_EQ(database->parents_of(unit(2)).state, c::ParentState::conflicted);
    EXPECT_EQ(database->parents_of(unit(2)).lists.size(), 3U);
}

TEST(Header, ExtensionAndRoleFaultDetailsAreStable) {
    auto header = journal();
    header.common_version.minor = c::MinorVersion::of(4);
    header.extensions = {{c::ExtensionType::of(2), {1}}, {c::ExtensionType::of(3), {2}}};
    const auto original = encode(header);
    auto bytes = original;
    bytes[92] = 1;
    recalc(bytes);
    EXPECT_EQ(c::read_header(bytes, readers().registry()).check, c::HeaderCheck::good);
    bytes = original;
    bytes[110] = 1;
    recalc(bytes);
    auto bad = c::read_header(bytes, readers().registry());
    ASSERT_EQ(bad.check, c::HeaderCheck::bad_extension);
    EXPECT_EQ(bad.detail->extension, c::ExtensionFault::nonzero_padding);
    bytes = original;
    c::detail::put(bytes, 112, 2, 2);
    recalc(bytes);
    bad = c::read_header(bytes, readers().registry());
    EXPECT_EQ(bad.detail->extension, c::ExtensionFault::duplicate_type);
    bytes = original;
    c::detail::put(bytes, 100, 4, 0xffffffff);
    recalc(bytes);
    bad = c::read_header(bytes, readers().registry());
    EXPECT_EQ(bad.detail->extension, c::ExtensionFault::bad_length);
    bytes = encode(segment());
    std::fill(bytes.begin() + 96, bytes.begin() + 112, 0);
    recalc(bytes);
    bad = c::read_header(bytes, readers().registry());
    EXPECT_EQ(bad.check, c::HeaderCheck::nil_identity);
    EXPECT_EQ(bad.detail->field, c::HeaderField::working_set);
}

TEST(Readers, EnforcesEveryLifetimeAndErrorCombination) {
    const auto invoke = [](c::KindMetadata metadata) {
        c::KindReaders registry;
        registry.add(descriptor(c::FileKind::segment()),
                     [metadata](const auto &, auto) { return metadata; });
        return registry.read(segment(), {});
    };
    EXPECT_EQ(gyldan::testing::reason_of(
                  &c::ReaderContractError::fault,
                  [&] { invoke({c::KindCheck::good, {}, c::Lifetime::closed, {}}); }),
              c::ReaderFault::missing_closed_checksum);
    EXPECT_EQ(gyldan::testing::reason_of(&c::ReaderContractError::fault,
                                         [&] {
                                             invoke({c::KindCheck::good,
                                                     {},
                                                     c::Lifetime::written,
                                                     b::NumberAccess::make<b::Checksum32>(0)});
                                         }),
              c::ReaderFault::checksum_for_written);
    EXPECT_EQ(gyldan::testing::reason_of(&c::ReaderContractError::fault,
                                         [&] { invoke({c::KindCheck::damaged, {}, {}, {}}); }),
              c::ReaderFault::inconsistent_status);
    auto damaged = invoke(
        {c::KindCheck::damaged,
         c::KindProblem{c::KindIssue::bad_checksum, c::KindDiagnosticCode::of(9), Offset::at(2)},
         {},
         {}});
    EXPECT_EQ(damaged.problem->owner_code, c::KindDiagnosticCode::of(9));
}

TYPED_TEST(CatalogContract, MissingReaderAndUnknownCandidatesAreNeverHealthyDefaults) {
    this->put("alpha.jrnl", journal());
    c::KindReaders registered;
    registered.add(descriptor(c::FileKind::journal()));
    c::Catalog<typename TestFixture::Traits> catalog(this->folder, registered);
    auto inventory = catalog.scan();
    EXPECT_TRUE(has(inventory.database(db())->problems(), c::ProblemKind::missing_kind_reader));
    EXPECT_EQ(inventory.database(db())->completeness(), c::Completeness::incomplete);
    auto bad = encode(segment());
    bad[16] = 9;
    this->put_bytes("unsupported-major", bad);
    bad = encode(segment());
    bad[8] = 'x';
    this->put_bytes("unknown-kind", bad);
    inventory = this->catalog.scan();
    EXPECT_EQ(inventory.unassigned().size(), 2U);
    EXPECT_EQ(inventory.select(c::DatabaseSelector::only_database()).state,
              c::SelectionState::conflicted);
    EXPECT_EQ(inventory.select(c::DatabaseSelector::by_id(db())).state,
              c::SelectionState::selected);
}

TYPED_TEST(CatalogContract, UnitRootUniquenessIgnoresWorkingSetAndRootRoleRejectsChildJournal) {
    this->put("alpha.jrnl", journal());
    auto root = segment();
    root.kind = c::FileKind::root();
    root.role = c::FileRole::unit_root;
    root.coordinates = c::Coordinates::root(set());
    this->put("root-one", root);
    root.file = fid(12);
    root.coordinates = c::Coordinates::root(c::WorkingSetId::from_uuid(uuid(60)));
    this->put("root-two", root);
    auto wrong = journal();
    wrong.role = c::FileRole::unit_journal;
    wrong.file = fid(13);
    this->put("wrong-owner", wrong);
    const auto inventory = this->catalog.scan();
    const auto *database = inventory.database(db());
    ASSERT_NE(database, nullptr);
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::role_conflict));
    EXPECT_TRUE(has(database->problems(), c::ProblemKind::role_owner_mismatch));
    EXPECT_FALSE(database->root(unit()));
    EXPECT_FALSE(database->root_journal());
    EXPECT_TRUE(this->catalog.leftovers_of(inventory, db(), unit()).empty());
}

TEST(Lookup, MutableKindMetadataIsRereadAndCommonIdentityIsStable) {
    f::MemoryFolders folders;
    auto folder = folders.make(f::FolderPath::from_native("mutable"));
    // Separate registry so this owner replaces no existing registration.
    c::KindReaders owner;
    owner.add(descriptor(c::FileKind::journal()), written);
    owner.add(descriptor(c::FileKind::segment()),
              [](const auto &, b::ByteView bytes) -> c::KindMetadata {
                  if (bytes.size() != 8) {
                      throw std::logic_error("unexpected private span");
                  }
                  return bytes.front() == 0
                             ? c::KindMetadata{c::KindCheck::good, {}, c::Lifetime::written, {}}
                             : c::KindMetadata{c::KindCheck::good,
                                               {},
                                               c::Lifetime::closed,
                                               b::NumberAccess::make<b::Checksum32>(0)};
              });
    c::Catalog<c::CatalogTraits<f::MemoryFolder>> catalog(folder, owner);
    auto target = f::FileName::from_native("data");
    folder.create(f::FileName::from_native("alpha.jrnl"),
                  [&](auto &file) { file.append(encode(journal())); });
    folder.create(target, [&](auto &file) { file.append(encode(segment())); });
    auto inventory = catalog.scan();
    ASSERT_EQ(inventory.database(db())->find(fid(11))->metadata.lifetime, c::Lifetime::written);
    folder.open(target).write_at(Offset::at(128), b::Bytes{1});
    auto found = catalog.lookup(inventory, db(), fid(11));
    ASSERT_EQ(found.state, c::LookupState::found);
    EXPECT_EQ(found.metadata->metadata.lifetime, c::Lifetime::closed);
    EXPECT_EQ(inventory.database(db())->find(fid(11))->metadata.lifetime, c::Lifetime::written);
}

TEST(Replacement, CandidateKindMustRemainAdmittedBeforeAtomicInstallation) {
    f::MemoryFolders folders;
    auto folder = folders.make(f::FolderPath::from_native("replacement-kind"));
    c::KindReaders owner;
    owner.add(descriptor(c::FileKind::journal()), written);
    owner.add(descriptor(c::FileKind::segment()),
              [](const auto &, b::ByteView private_bytes) -> c::KindMetadata {
                  if (private_bytes.front() == 0) {
                      return {c::KindCheck::good, {}, c::Lifetime::written, {}};
                  }
                  return {c::KindCheck::damaged,
                          c::KindProblem{c::KindIssue::invalid_value, {}, {}},
                          {},
                          {}};
              });
    c::Catalog<c::CatalogTraits<f::MemoryFolder>> catalog(folder, std::move(owner));
    folder.create(f::FileName::from_native("alpha.jrnl"),
                  [](auto &file) { file.append(encode(journal())); });
    const auto target = f::FileName::from_native("segment");
    folder.create(target, [](auto &file) { file.append(encode(segment())); });
    const auto previous = folder.physical(target);
    const auto inventory = catalog.scan();
    try {
        catalog.replace_file(inventory, db(), segment().file,
                             [](auto &candidate, const auto &original) {
                                 candidate.append(encode(original.header));
                                 candidate.write_at(original.layout.kind.from, b::Bytes{1});
                             });
        FAIL();
    } catch (const f::ReplacementFailed &error) {
        try {
            std::rethrow_exception(error.primary());
        } catch (const c::ReplacementRefused &refused) {
            EXPECT_EQ(refused.reason(), c::LookupState::invalid_header);
        }
    }
    EXPECT_EQ(folder.physical(target), previous);
    EXPECT_TRUE(folder.leftovers().empty());
}
