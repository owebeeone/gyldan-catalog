# gyldan-catalog: requirements

Status: 16 November 2026. Requirements, with proposed interfaces. A signature
marked *proposed* is a starting point, not a decision.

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
- **CAT-5.** A file or folder the catalogue cannot open or read is an I/O
  error to the caller, as gyldan-files raises it. It is never reported as
  missing, as damaged or as not gyldan's.

### The common header

- **CAT-10.** Every file of a gyldan database starts with the same header,
  defined once, here. No other repository restates it.
- **CAT-11.** The header begins with a fixed part that never changes:
  - a family signature of eight bytes, built so that a file passed through a
    text-mode transfer is recognised as damaged and the file is not taken for
    text;
  - the kind of file, eight characters;
  - a major and a minor version of that kind;
  - the length of the whole header.

  A header that is cut short is caught by its length and its checksum, not by
  the signature.
- **CAT-12.** A reader refuses a major version it does not know. It accepts a
  higher minor version, skipping what it does not understand, and a lower
  one, taking each property that version lacks as absent. A minor version
  only adds: in bytes that earlier versions left zero, or past their end.
- **CAT-13.** After the fixed part the header carries, for every kind:
  - the UUID of the database the file belongs to;
  - the UUID of the file itself;
  - its role among the database's files;
  - the UUIDs of the files it depends on;
  - a checksum, CRC-32C, of every byte of the header before it: the fixed
    part and this part.
- **CAT-14.** The kind's own header follows, and is defined by the repository
  that owns the kind. The common header's checksum does not cover it, for
  any kind. Its owner protects it and may change it after the file has its
  name.
- **CAT-15.** Every number in the header is big-endian, the fixed byte order
  of gyldan-base, so a header reads the same on every machine. No header
  records a byte order.
- **CAT-16.** A dependency on a file that never changes carries that file's
  checksum as well as its UUID, so that a different file with the same UUID
  is detected. Open decision 1 says which checksum it is and where the
  catalogue reads the other side of the comparison.
- **CAT-17.** The common part also carries the UUID of the unit of the
  database the file belongs to. A unit is a part of a database that is
  written independently of the rest, with its own journal and its own
  writer's lock. The catalogue does not know what a unit holds.
- **CAT-18.** The format fixes a largest length for a header. A header whose
  stated length is shorter than the smallest header there can be, or longer
  than that largest length, is refused by name as damaged, before anything
  past the fixed part is read.
- **CAT-19.** A header whose database UUID or file UUID is nil is refused as
  damaged. Bytes the format leaves unused are written as zero, and a reader
  refuses, as damaged, a header of its own minor version or a lower one in
  which they are not.
- **CAT-70.** A header's checks are made in one order, and the first that
  fails names the result: the signature; long enough to hold the fixed part;
  the kind; the major version; the stated length (CAT-18); long enough to
  hold that length; the checksum; then nil UUIDs and unused bytes (CAT-19).
  So a major version this code does not know is reported as that, whatever
  its checksum.
- **CAT-71.** The length of the fixed part with the common part, and the
  length of the whole header, are multiples of eight bytes, so that what
  follows each is aligned.

### Kinds of file

- **CAT-20.** The kinds are: a journal, a segment, and a root file, which
  holds what is current for one unit. A unit has at most one root file
  (CAT-22), so a database with several units can have several, one for each
  unit. The journal kind is gyldan-journal's, and the segment and root kinds
  are gyldan-mapped's; each owner defines its kind's own header (CAT-14).
  New kinds can be added without changing the fixed part.
- **CAT-21.** Dependencies point one way. Following them from any file never
  returns to it.
- **CAT-22.** Each role says two things the catalogue needs: whether a unit
  may have one file of that role or several, and whether a file of that role
  must be named among another file's dependencies. Both are fixed with the
  role, so the catalogue judges them from common headers alone.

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
  this code does not know, is reported and not used (CAT-43).
- **CAT-34.** Nothing is ever combined across folders. The same UUIDs found in
  two folders are two copies, each opened on its own.
- **CAT-35.** The files of a database are exactly the files in one folder
  whose headers carry its database UUID. Nothing else lists them: not a root
  file, and not a journal.
- **CAT-36.** That folder is named `.gyldan`.
- **CAT-37.** A file under a temporary name is not one of a database's files.
  It is never listed, read or counted, by a reading from names or by a full
  scan.
- **CAT-38.** A file that is removed between the listing of the folder and
  the reading of its header is left out of that reading. It is not an error
  and not a damaged header. A file replaced in that time is read as the file
  now there.

### The control object

- **CAT-40.** The control object for a database lists its units and, for each
  unit, its root file, its journals and its segments. Each file is given
  with its UUID, its unit, its role, what it depends on, and whether it is
  still written or closed for good. Open decision 1 says where that last is
  read.
- **CAT-41.** It states every problem it finds as a fact, each with a named
  kind:
  - a file is named by another and is not there;
  - two files have the same file UUID;
  - a file of a role that must be named (CAT-22) belongs to this database and
    nothing refers to it;
  - a file's name does not match its header;
  - a file that is still written has a second name somewhere. A leftover
    temporary name of the same file is not a second name;
  - a dependency's checksum does not match the file found;
  - two files of one unit claim a role that only one file may have (CAT-22).
    The problem names both;
  - dependencies lead from a file back to itself.
- **CAT-42.** The control object says whether the set is complete: every file
  that is named is present and sound, no two files claim one place, and no
  dependencies lead back to where they started.
- **CAT-43.** A file of the family that cannot be assigned to a database is
  reported as a problem of the folder, apart from every database's control
  object: a header that is cut short or fails another check of CAT-70, an
  unknown kind, or a major version this code does not know. Only a file whose
  header passes every check is assigned to a database.
- **CAT-44.** The catalogue never chooses between two files that claim one
  place: not by name, not by time and not by which holds the newer state.
  The control object gives neither as the file of that role.

### Names

- **CAT-50.** A file's name is derived from its common header, so that a file
  can be found without reading every header in the folder. Open decision 3
  says which of the header's properties a name is made from, and so what a
  finder must know.
- **CAT-51.** If a name and a header disagree, the header is believed and the
  disagreement is reported.
- **CAT-52.** A full scan of every header is always possible and gives the
  same control object. It is the repair path when names cannot be trusted.
- **CAT-53.** No name is compared without regard to case, and no name relies
  on case to be distinct.
- **CAT-54.** Every creator of the same file is given the same name for it:
  the name depends on nothing that one creator has and another lacks. So two
  creations of one file collide, exactly one succeeds, and the other is told
  the name is taken (CAT-60). The same file means one place among a
  database's files: the one file a unit may have of a role, such as a unit's
  root file, or one of the several a unit may have, such as one segment,
  which its kind's owner tells from the others.

### Creating files

- **CAT-60.** A new file of any kind is created through the catalogue. The
  catalogue chooses its name, writes its common header, and makes it appear
  only once it is complete, by the staged creation of gyldan-files. The
  kind's owner gives the values of the common header and the bytes of its
  kind's own header, and writes nothing of the common header itself. The
  catalogue writes both at the front of the file, the kind's own header as
  it was given, before the owner writes what follows.
- **CAT-61.** The catalogue says, for each unit of a database, which file
  that unit's writer's lock is taken on. A lock file has no header and is not
  one of the database's files; it is known by its name alone, which is
  derived from the database's UUID and the unit's. The lock itself is
  gyldan-files'.
- **CAT-62.** Making an independent database from a copy is a catalogue
  operation: the files that are still written get new UUIDs before first
  use. Files that never change keep theirs and can be shared. It runs only on
  a copy that nothing has opened. Open decision 2 says what database UUID the
  new database has.
- **CAT-63.** Every file of a database is inside its folder.
- **CAT-64.** Once a file has its real name, its common header is never
  changed. So a folder is read with no lock, while writers run. The one
  operation that rewrites common headers is CAT-62.
- **CAT-65.** What an interrupted creation left is removed only by a holder
  of the writer's lock of the unit the file was being made for, and never
  while the creation that made it can still be running. The catalogue lists
  a unit's leftovers and removes none itself. A file that cannot be shown to
  be a leftover of that unit is not listed and is kept.
- **CAT-66.** A lock file, once made, is never removed, renamed or replaced
  while the database exists, by a rebuild or by anything else. Two holders
  could otherwise each lock a different file.
- **CAT-67.** The catalogue also says, for each database, which file the lock
  of its opens is taken on: the lock an open holds for as long as it is
  open, by which gyldan-shared keeps a rebuild from replacing files under
  another open (SHR-28 there). It is a lock file as CAT-61 describes, with a
  name derived from the database's UUID alone. It is a different file from
  every unit's lock file, and CAT-66 holds for it.

## Interface (proposed)

Namespace `gyldan::catalog`.

```cpp
class DatabaseId;       // a base::Uuid that names a database
class UnitId;           // a base::Uuid that names a unit of a database (CAT-17)
class FileId;           // a base::Uuid that names a file
class FileKind;         // eight characters: journal(), segment(), root(), ...
class FormatVersion;    // the major and the minor version of a kind, each a typed number
enum class Holders { one_in_a_unit, several };                 // CAT-22
enum class Naming  { must_be_named, need_not_be_named };       // CAT-22
class FileRole {        // named roles; defined with the kinds
public:
    Holders holders() const noexcept;
    Naming naming() const noexcept;
};
enum class Lifetime { written, closed };

struct Dependency { FileId file; std::optional<base::Sha256::Digest> checksum; };

struct CommonHeader {                    // as a value; its bytes are private to this repository
    FileKind kind;
    FormatVersion version;
    DatabaseId database;
    UnitId unit;
    FileId file;
    FileRole role;
    std::vector<Dependency> depends_on;
};

enum class HeaderCheck {                 // after good, in the order the checks are made (CAT-70)
    good, not_ours, cut_short, unknown_kind, unknown_major, bad_length, bad_checksum,
    nil_identity, unused_not_zero,
};
struct HeaderRead { HeaderCheck check; std::optional<CommonHeader> header; base::ByteCount header_length; };

base::ByteCount largest_header() noexcept;                     // CAT-18
HeaderRead read_header(base::ByteView front_of_file);          // the first largest_header() bytes, or the whole file if it is shorter
base::Bytes encode_header(const CommonHeader&, base::ByteView kind_header);

enum class ProblemKind {
    missing_file, duplicate_file_id, damaged_header, orphan, name_mismatch,
    second_name_on_written_file, dependency_mismatch, unknown_kind, unknown_major,
    role_conflict, dependency_cycle,
};
struct Problem {                         // every file and name the problem concerns
    ProblemKind kind;
    std::vector<FileId> files;
    std::vector<files::FileName> names;
};

struct KnownFile { CommonHeader header; files::FileName name; Lifetime lifetime; };

enum class Completeness { complete, incomplete };              // CAT-42

class DatabaseFiles {                    // the control object
public:
    DatabaseId database() const noexcept;
    std::span<const UnitId> units() const noexcept;
    std::vector<KnownFile> files_of(UnitId) const;
    // CAT-20: a unit's root file; none if missing, or if two files claim to be it (CAT-44).
    std::optional<KnownFile> root(UnitId) const;
    std::span<const KnownFile> journals() const noexcept;
    std::span<const KnownFile> segments() const noexcept;
    std::optional<KnownFile> find(FileId) const;
    std::span<const Problem> problems() const noexcept;
    Completeness completeness() const noexcept;
};

enum class Created { created, name_taken };                    // CAT-60

template<files::Folder Folder>
class Catalog {
public:
    explicit Catalog(Folder& folder);
    std::vector<DatabaseFiles> databases() const;              // by names, then headers
    std::vector<DatabaseFiles> scan() const;                   // every header (CAT-52)
    std::optional<DatabaseFiles> database(DatabaseId) const;
    std::vector<Problem> unassigned() const;                   // CAT-43: problems of the folder

    // CAT-60: makes the file under the name of CAT-54, writes its common header and then
    // `kind_header` as given, then calls `write_body`.
    template<class WriteBody>
    Created create_file(const CommonHeader&, base::ByteView kind_header, WriteBody&& write_body);
    files::FileName name_of(const CommonHeader&) const;        // CAT-50, CAT-54; open decision 3
    files::FileName lock_file_of(DatabaseId, UnitId) const;    // CAT-61
    files::FileName open_lock_file_of(DatabaseId) const;       // CAT-67
    std::vector<files::Leftover> leftovers_of(DatabaseId, UnitId) const;   // CAT-65
};
```

## Tests required

All on a folder in memory, and a selection again on disk.

- The header: round trip; every way of damaging it refused by name; a higher
  minor version accepted and a higher major refused; a lower minor version
  read with the properties it lacks absent.
- The header's checks: for each pair of faults in one header, the result is
  the one CAT-70 puts first; an unknown major version with a bad checksum is
  reported as an unknown major version.
- A stated length below the smallest and above the largest, each refused as
  damaged with nothing past the fixed part read; a nil database UUID, a nil
  file UUID and unused bytes that are not zero, each refused as damaged.
- A change to the kind's own header leaves the common header's check good
  (CAT-14).
- A folder with several databases, each found with exactly its own files.
- A database with two units: each unit's root file, journals and segments are
  given for that unit and for no other (CAT-20, CAT-40).
- Each problem of CAT-41 set up and reported, and nothing else reported. Among
  them: two root files of one unit, reported with both and neither chosen;
  dependencies that lead back to where they started.
- CAT-43: a file with a damaged header, one of an unknown kind and one of an
  unknown major version are reported for the folder and for no database.
- Names: a renamed file is still found by a scan and the mismatch reported.
- CAT-54: two creators of one unit's root file, and two creators of one
  segment, are each given the same name; one creation succeeds and the other
  is told the name is taken.
- CAT-60: a file made through the catalogue holds the kind's own header, as
  it was given, directly after the common header.
- A creation interrupted at each point leaves nothing that is listed, by a
  reading from names or by a scan; a leftover temporary name that is a
  second name of a real file is not reported as a second name.
- A file removed between the listing and the reading of its header is left
  out; a file that cannot be read is an I/O error to the caller.
- A folder is read while files are being created in it, with no lock, and
  every reading is of whole headers.
- CAT-61 and CAT-67: two units of one database have different lock files;
  the lock file of the database's opens differs from both and from another
  database's; no lock file is ever listed as one of the database's files.
- CAT-65: a unit's leftovers are listed for that unit only, and a file whose
  name only resembles a temporary one is not listed.
- Two folders holding copies of one database are never combined.

## Out of scope

- Whether a journal's contents are sound, or a segment's:
  [gyldan-journal](../../gyldan-journal/dev-docs/REQUIREMENTS.md) and
  [gyldan-mapped](../../gyldan-mapped/dev-docs/REQUIREMENTS.md).
- Deciding what to do about a problem, and when leftovers are removed:
  [gyldan-shared](../../gyldan-shared/dev-docs/REQUIREMENTS.md). The
  leftovers of a unit's segment creations are also removed by gyldan-mapped,
  before it makes a segment (MAP-84 there).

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

1. **How the catalogue learns what only a kind's own header says.** Two
   things the control object reports are recorded outside the common header:
   whether a file is closed for good, and the checksum of a closed file's
   contents. For a segment both are in the seal record of the segment's own
   header (MAP-22 and MAP-23 of gyldan-mapped), which the catalogue does not
   understand (CAT-2). The options:
   - **The kind's owner reads it for the catalogue.** For each kind, its
     owner supplies a function from the kind's own header to the file's
     lifetime and, for a closed file, its checksum. The catalogue calls it
     and still understands nothing of that header. CAT-16, CAT-40 and CAT-41
     stand as written.
   - **The catalogue does not report it.** Lifetime leaves the control
     object. The two problems that need it, a second name on a file still
     written and a dependency's checksum that does not match, are found by
     gyldan-shared with the kinds' owners, and CAT-62 is told by its caller
     which files are still written.
   - **A dependency carries a checksum of the other file's whole header,** as
     it stands once that file is closed. A closed file's own header holds the
     checksum of its contents, so this fixes the contents too, and the
     catalogue compares it by reading only the front of the file. This
     settles the checksum and not the lifetime.

   Until it is settled, CAT-16, CAT-40 and those two problems of CAT-41 say
   what is reported and not how it is read. It also settles which checksum a
   seal holds of its segment's contents, which is open decision 1 of
   gyldan-mapped; the two are settled together.
2. **What database UUID a database made from a copy has.** CAT-62 lets the new
   database share the files that never change. Their headers are not
   rewritten, so they still carry the original's database UUID, and CAT-35
   counts as a database's files exactly those that carry its own. The
   options:
   - **The copy keeps the database UUID.** Only the file UUIDs of the files
     still written change. CAT-35 holds as written, and the two databases are
     told apart by their folders (CAT-34) and by the UUIDs of their files.
   - **The copy gets a new database UUID,** written into the files still
     written. CAT-35 then also counts a file that never changes and that one
     of the database's own files depends on, whatever database UUID it
     carries.

   The deferred third identity, for a family of databases, is what would let
   the second option remember the original.
3. **What a name is made from** (CAT-50, CAT-54). A name has to be the same
   for every creator of one file, has to let a file be found without a scan,
   and has to show which unit a leftover was being made for (CAT-65). A file
   UUID that each creator makes at random gives the second and not the
   first. The options:
   - **The place is in the common header.** The header gains the file's
     place among the files of its role in its unit: a number that its kind's
     owner gives and the catalogue does not interpret, a segment's number
     say. A name is made from the database, the unit, the kind, the role and
     the place. A dependency then carries the place of the file it names as
     well as its UUID, so that the file is found by name, and two files of
     one place are the conflict CAT-41 reports.
   - **A file's UUID is made from its place.** The creator of a file that
     only one creator may make derives the file's UUID from the database,
     the unit, the role and the place, and a name is made from the unit, the
     kind and the file UUID. The header stays as written. A file made again
     in the place of another then has the UUID of the one it replaces, so
     the two cannot both be in the folder, and two files with one file UUID
     (CAT-41) are the same conflict as two files of one place.

   The answer must leave room for a rebuild, which prepares new files beside
   the old ones (SHR-43 of gyldan-shared): the new file of a place needs a
   name the old one does not have, and an opener must be able to tell a new
   file from the old file of the same place, a segment of the same number
   say, so that it never uses files of both sets together (MAP-62 of
   gyldan-mapped). Until it is settled, `name_of` takes the whole common
   header.
