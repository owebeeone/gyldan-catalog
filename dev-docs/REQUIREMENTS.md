# gyldan-catalog: requirements

Status: 16 November 2026. Requirements, with proposed interfaces. A signature
marked *proposed* is a starting point for review, not a decision.

## Purpose

A gyldan database is a set of files that work together, kept in a folder.
gyldan-catalog answers, for a folder: what databases are here, which files
make up each, how those files relate, and what is missing or inconsistent.

It works from what each file says about itself in a common header at its
front. A file's name is a convenience, never the evidence. It reads only the
front of each file and never changes a file's body.

## Where it sits

- **Uses:** [gyldan-files](../../gyldan-files/dev-docs/REQUIREMENTS.md) and
  [gyldan-base](../../gyldan-base/dev-docs/REQUIREMENTS.md).
- **Used by:** gyldan-journal and gyldan-mapped, for the common header, and
  gyldan-shared, to open a database. See
  [the repository map](../../dev-docs/repo-map.md).
- **Rules for the code:**
  [C++ coding standards](../../dev-docs/CPP_CODING_STANDARDS.md).

## Requirements

### General

- **CAT-1.** It names no idea of the model.
- **CAT-2.** It can classify and relate every file from the common header
  alone. It does not understand the inside of a journal or a segment.
- **CAT-3.** It reaches files only through the `Folder` and `File` concepts of
  gyldan-files, so all of it runs on a folder in memory.
- **CAT-4.** It reports. It does not repair, rebuild or delete a database's
  files; that is for gyldan-shared.

### The common header

- **CAT-10.** Every file of a gyldan database starts with the same header,
  defined once, here. No other repository restates it.
- **CAT-11.** The header begins with a fixed part that never changes:
  - a family signature of eight bytes, built so that a file sent as text or
    cut short is recognised as damaged;
  - the kind of file, eight characters;
  - a major and a minor version of that kind;
  - the length of the whole header.
- **CAT-12.** A reader refuses a major version it does not know, and accepts a
  higher minor version, skipping what it does not understand.
- **CAT-13.** After the fixed part the header carries, for every kind:
  - the UUID of the database the file belongs to;
  - the UUID of the file itself;
  - its role among the database's files;
  - the UUIDs of the files it depends on;
  - a checksum of the header.
- **CAT-14.** The kind's own header follows, and is defined by the repository
  that owns the kind.
- **CAT-15.** Every number in the header is in the fixed byte order of
  gyldan-base, so a header reads the same on every machine.
- **CAT-16.** A dependency on a file that never changes carries that file's
  checksum as well as its UUID, so that a different file with the same UUID
  is detected.

### Kinds of file

- **CAT-20.** The kinds are: a journal, a segment, and the root file of a
  database, which holds what is current. New kinds can be added without
  changing the fixed part.
- **CAT-21.** Dependencies point one way. Following them from any file never
  returns to it.

### Reading a folder

- **CAT-30.** One catalogue object is one folder. It holds no state shared
  across a process, so any number can be open at once, including two on the
  same folder.
- **CAT-31.** A folder can hold several databases. Files are grouped by the
  database UUID in their headers. The catalogue gives one control object for
  each database.
- **CAT-32.** A file that does not start with the family signature is not
  gyldan's and is ignored.
- **CAT-33.** A file of the family with an unknown kind, or a major version
  this code does not know, is reported and not used.
- **CAT-34.** Nothing is ever combined across folders. The same UUIDs found in
  two folders are two copies, each opened on its own.
- **CAT-35.** The files of a database are exactly the files in one folder
  whose headers carry its database UUID. Nothing else lists them: not a root
  file, and not a journal.
- **CAT-36.** That folder is named `.gyldan`.

### The control object

- **CAT-40.** The control object for a database lists its root file, its
  journals and its segments, each with its UUID, its role, what it depends
  on, and whether it is still written or closed for good.
- **CAT-41.** It states every problem it finds as a fact, each with a named
  kind:
  - a file is named by another and is not there;
  - two files have the same file UUID;
  - a file's header is cut short or fails its checksum;
  - a file belongs to this database and nothing refers to it;
  - a file's name does not match its header;
  - a file that is still written has a second name somewhere;
  - a dependency's checksum does not match the file found.
- **CAT-42.** The control object says whether the set is complete: every file
  that is named is present and sound.

### Names

- **CAT-50.** A file's name is derived from its header, so that a file can be
  found from its UUID and kind without reading every header in the folder.
- **CAT-51.** If a name and a header disagree, the header is believed and the
  disagreement is reported.
- **CAT-52.** A full scan of every header is always possible and gives the
  same control object. It is the repair path when names cannot be trusted.
- **CAT-53.** No name is compared without regard to case, and no name relies
  on case to be distinct.

### Creating files

- **CAT-60.** A new file of any kind is created through the catalogue. The
  catalogue chooses its name, writes its common header, and makes it appear
  only once it is complete, by the staged creation of gyldan-files.
- **CAT-61.** The catalogue says which file a database's writer lock is taken
  on. The lock itself is gyldan-files'.
- **CAT-62.** Making an independent database from a copy is a catalogue
  operation: the files that are still written get new UUIDs before first
  use. Files that never change keep theirs and can be shared.
- **CAT-63.** Every file of a database is inside its folder.

## Interface (proposed)

Namespace `gyldan::catalog`.

```cpp
class DatabaseId;       // a base::Uuid that names a database
class FileId;           // a base::Uuid that names a file
class FileKind;         // eight characters: journal(), segment(), root(), ...
class FileRole;         // named roles; defined with the kinds
enum class Lifetime { written, closed };

struct Dependency { FileId file; std::optional<base::Sha256::Digest> checksum; };

struct CommonHeader {                    // as a value; its bytes are private to this repository
    FileKind kind;
    FormatVersion version;
    DatabaseId database;
    FileId file;
    FileRole role;
    std::vector<Dependency> depends_on;
};

enum class HeaderCheck { good, not_ours, cut_short, bad_checksum, unknown_kind, unknown_major };
struct HeaderRead { HeaderCheck check; std::optional<CommonHeader> header; base::ByteCount header_length; };

HeaderRead read_header(base::ByteView front_of_file);
base::Bytes encode_header(const CommonHeader&, base::ByteView kind_header);

enum class ProblemKind {
    missing_file, duplicate_file_id, damaged_header, orphan, name_mismatch,
    second_name_on_written_file, dependency_mismatch, unknown_kind, unknown_major,
};
struct Problem { ProblemKind kind; std::optional<FileId> file; std::optional<files::FileName> name; };

struct KnownFile { CommonHeader header; files::FileName name; Lifetime lifetime; };

class DatabaseFiles {                    // the control object
public:
    DatabaseId database() const noexcept;
    std::optional<KnownFile> root() const;
    std::span<const KnownFile> journals() const noexcept;
    std::span<const KnownFile> segments() const noexcept;
    std::optional<KnownFile> find(FileId) const;
    std::span<const Problem> problems() const noexcept;
    Completeness completeness() const noexcept;        // complete, incomplete
};

template<files::Folder Folder>
class Catalog {
public:
    explicit Catalog(Folder& folder);
    std::vector<DatabaseFiles> databases() const;              // by names, then headers
    std::vector<DatabaseFiles> scan() const;                   // every header (CAT-52)
    std::optional<DatabaseFiles> database(DatabaseId) const;

    // CAT-60: makes the file, writes its common header, then calls `write_body`.
    template<class WriteBody>
    Created create_file(const CommonHeader&, base::ByteView kind_header, WriteBody&& write_body);
    files::FileName name_of(FileKind, FileId) const;           // CAT-50
    files::FileName lock_file_of(DatabaseId) const;            // CAT-61
};
```

## Tests required

All on a folder in memory, and a selection again on disk.

- The header: round trip; every way of damaging it refused by name; a higher
  minor version accepted and a higher major refused.
- A folder with several databases, each found with exactly its own files.
- Each problem of CAT-41 set up and reported, and nothing else reported.
- Names: a renamed file is still found by a scan and the mismatch reported.
- A creation interrupted at each point leaves nothing that is listed.
- Two folders holding copies of one database are never combined.

## Out of scope

- Whether a journal's contents are sound, or a segment's:
  [gyldan-journal](../../gyldan-journal/dev-docs/REQUIREMENTS.md) and
  [gyldan-mapped](../../gyldan-mapped/dev-docs/REQUIREMENTS.md).
- Deciding what to do about a problem:
  [gyldan-shared](../../gyldan-shared/dev-docs/REQUIREMENTS.md).

## Settled choices

Choices that need no further decision.

- **The family signature** is the eight bytes `89 47 59 4C 0D 0A 1A 0A`.
- **A file in the folder that is not gyldan's is ignored** (CAT-32).
- **A missing file that no header names** is not the catalogue's to notice.
  gyldan-shared notices it, because making a child is a change in the
  parent's journal (SHR-64 there).

## Deferred

Not in the first build. Each is an addition that can be made later without
undoing what is built first.

- **A database made from a copy remembering where it came from.** It needs a
  third identity in the header, for a family of databases. CAT-62 is in the
  first build without it.
- **A database spanning folders.** In the first build every file of a
  database is in its one folder (CAT-63).

## Open decisions

None.
