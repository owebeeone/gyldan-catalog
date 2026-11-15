# gyldan-catalog design

Status: 16 November 2026. Implementation design, not implemented code.
Requirement identifiers refer to [REQUIREMENTS.md](REQUIREMENTS.md).
Proposed interfaces and byte layouts below are design choices for provider
and consumer review; they do not amend the requirements silently.

## Responsibility and boundary

The catalog owns common file identity, names, header parsing, relationships,
discovery, staged creation and the identity plan for an independent copy. It
answers what a folder contains and reports inconsistencies. It does not decide
whether to recover a journal, rebuild a segment, discard a file or make a
database usable after damage.

Its only production dependencies are [gyldan-base](../../gyldan-base/dev-docs/DESIGN.md)
for bytes, semantic quantities, UUIDs, checksums and errors, and
[gyldan-files](../../gyldan-files/dev-docs/REQUIREMENTS.md) for folder/file
operations. Test dependencies are gyldan-testing and GoogleTest. There is no
dependency on journal, mapped, shared, core, the engine or the Python model.
Those consumers supply kind-specific metadata and callbacks through a generic
catalog contract.

An implementation agent may change this repository's source, tests, build
description and documentation. Dependency changes are outside that scope;
coordinate interfaces with their owners. This design pass changes only this
document. Follow the [shared brief](../../dev-docs/DESIGN_BRIEF.md),
[contract record](../../dev-docs/DEPENDENCY_CONTRACTS.md) and
[C++ standards](../../dev-docs/CPP_CODING_STANDARDS.md).

## Public values and contracts

`DatabaseId` and `FileId` are distinct UUID values. `OwnerId` is an opaque
UUID identifying the independently coordinated owner of files; the catalog
does not know that shared maps it to a handle/unit. `FileKind` is eight bytes;
the initial known codes are ASCII `journal `, `segment ` and `root    `.
`FileRole` names a metadata role, such as database anchor, unit publication,
unit journal or unit segment, together with an optional `OwnerId`. A journal's
owner is mandatory. The sole database-anchor role is distinguished from unit
publication files even though both have root kind.

`HeaderLayout` contains typed offsets for fixed identity fields, dependency
receipt banks, generic closure slots, kind-specific header and body. Consumers use these returned
offsets, never their own constants for the common header. Kind owners choose
their own major/minor version and kind-header bytes. The catalog has a
registry value describing supported kind-major pairs; callers can extend it
without changing the fixed prefix or linking kind implementations into catalog.

`DatabaseFiles` is an owning, immutable observation of one folder scan. It
contains all observed headers, named problems and the dependency graph, not
live file objects. An entry retains its observed physical identity, raw name
and file UUID; opening it later must revalidate those values. A change to the
folder does not mutate an earlier observation.

The proposed operations are:

| Operation | Contract |
| --- | --- |
| `read_header(bytes)` | Pure bounded parser; distinguishes not-ours, truncated, damaged, unsupported and valid metadata. |
| `encode_header(common, kind_bytes)` | Canonical initial bytes plus `HeaderLayout`; generic closure starts written. |
| `name_of(kind, file_id)` | A deterministic basename, independent of paths and case folding. |
| `lookup(kind, file_id)` | Exact-name open and header/physical-identity validation; a mismatch is never silently accepted. |
| `scan()` / `databases()` | Full observations grouped by database UUID, including renamed family files. |
| `database(id)` | Selects from a full observation unless given a validated lookup token. |
| `create_file(header, kind_bytes, write_body)` | Catalog owns header/naming; callback initializes opaque kind content before publication. |
| `prepare_dependencies(file, edges)` | Encodes the next bounded dependency receipt in reserved common-header space; validates identities and graph rules without resizing the header. |
| `finalize_dependencies(file, closed_edges)` | Returns a typed finalized receipt after validating every required closed digest; the owner supplies it when encoding the closure record. |
| `lock_file_of(database, owner, purpose)` | Deterministic per-owner/purpose lock basename; returns no held lock. |
| `prepare_independent_copy(observation, uuid_source)` | Validates a source set and returns the identity/dependency transformation and owner callbacks needed to create a copy. |

Exact C++ spellings remain provisional. `root()` returns the database anchor;
an added `controls()`/role-filtered accessor exposes per-unit publication
files. A single root accessor cannot represent all independently written units
and must not cause the catalog to combine them into one writer lock.

## Common header format

### Fixed identity envelope

The proposed version-one envelope is canonical big-endian bytes, never a
native C++ struct image. Padding and reserved bytes are zero. The fixed prefix
is 32 bytes and retains its positions in future formats:

| Offset | Width | Field |
| --- | --- | --- |
| 0 | 8 | Family signature `89 47 59 4c 0d 0a 1a 0a` |
| 8 | 8 | Kind code |
| 16 | 2 | Kind major version |
| 18 | 2 | Kind minor version |
| 20 | 4 | Total header length, ending at the body |
| 24 | 4 | Common envelope length, ending at the kind header |
| 28 | 2 | Common envelope major version |
| 30 | 2 | Common envelope minor version |

The fixed identity area follows in this order:

| Offset | Width | Field |
| --- | --- | --- |
| 32 | 16 | Database UUID |
| 48 | 16 | File UUID |
| 64 | 2 | Role code |
| 66 | 2 | Role payload byte length |
| 68 | 4 | Reserved dependency capacity |
| 72 | 4 | Extension-area byte length |
| 76 | 4 | Reserved, zero |
| 80 | Variable | Role payload, extensions, then identity SHA-256 checksum |

Every variable field carries an explicit typed byte length. The role payload
holds the optional owner UUID without imposing any model semantics. Each
dependency carries file UUID, kind code and an optional content digest.
Including kind in a dependency is a proposed addition needed to derive its
exact filename without scanning unrelated files.

A dependency entry is 72 bytes: kind (8), file UUID (16), digest tag (1),
reserved zero bytes (7), expected content extent (8), and digest (32). Tag zero
means no digest and requires zero extent/digest; tag one means SHA-256 of the
kind's closed content. The initial database-anchor role has an empty payload;
unit roles have a 16-byte owner UUID. Optional extensions are length-delimited
records with type (2), flags (2), value length (4), value and zero padding to
eight bytes. This field order and width, rather than native type sizes, defines
the proposed wire format.

The parser first checks prefix availability, nested lengths, checked sums,
alignment and a configured resource limit; it never allocates the declared
size before those checks. A resource-limit refusal is distinct from corrupt
encoding. Dependency capacity and receipt counts must fit inside the available
common bytes. No native integer arithmetic may wrap while calculating extents.

The identity checksum covers the fixed prefix and fixed identity bytes,
excluding the checksum itself, dependency receipts and closure slots. It does
**not** cover the kind header or body. Otherwise a journal's mutable end state
or a segment's seal update would invalidate catalog identity. Kind owners
checksum their own fields. The prefix's length fields still protect every
boundary.

The identity checksum is followed by two preallocated dependency-receipt banks,
then two fixed-size generic closure slots, then zero padding to an eight-byte
boundary, then the kind header. The kind header's end is also padded to an
eight-byte boundary. All offsets are returned in `HeaderLayout`. Catalog owns
these bytes and layout definitions; journal and mapped must not restate them.

CAT-11 makes the fixed prefix permanent; it does not require the whole common
header to be immutable from creation. Identity and reserved lengths stay
fixed, but dependency metadata can be completed while the file remains
written. Every common-header byte becomes immutable when the file closes.

Unknown optional extension fields are skipped by their encoded length. A
future minor version may add optional metadata but cannot make an old field
change meaning or introduce a new mandatory interpretation; that requires a
major version. The identity checksum still covers unknown extension bytes.
Unknown kinds and unknown majors remain visible as named observations, but
their files are not handed to a kind owner as usable files.

### Reserved dependency receipts

Each bank has a sequence (8 bytes), entry count (4), reserved zero bytes (4),
the fixed-capacity array of 72-byte dependency entries, and a SHA-256 checksum
(32). Its size is `48 + 72 * capacity` bytes and cannot change after creation.
Unused entry bytes are zero. Its checksum covers the bank except its own
checksum and is bound to the fixed identity checksum. A valid initial bank
exists even when its dependency count is zero; an all-zero second bank is
unused. Sequence numbers are checked, increasing quantities, with exhaustion
reported instead of wrapping.

The owner supplies edges to `prepare_dependencies`; catalog resolves their
IDs/kinds, checks folder/database membership and rejects cycles. Catalog writes
the next receipt into the older bank through gyldan-files' positional-write
capability. On a written file a reader uses the highest fully valid sequence;
a torn newer bank does not override a valid older one. Concurrent observations
revalidate the selected sequence before claiming a stable header observation.
An incomplete/torn receipt is diagnostic evidence, never permission to close
or reuse a file as immutable.

An edge to a still-written predecessor may initially carry its ID and kind
without a closed digest. Before closure the owner supplies final edges to
`finalize_dependencies`. Catalog verifies their target identities, closed
receipts, extents and digests and produces a `FinalizedDependencies` value
containing the selected sequence and receipt digest. This value is bound to
the source file/open and cannot be applied to another file. The common closure
record names that exact finalized receipt; a different later bank cannot
silently alter a closed file's dependencies.

The segment graph and its required capacity remain an integration gate,
**S-05** in the [dependency contract record](../../dev-docs/DEPENDENCY_CONTRACTS.md).
A same-tier predecessor chain covers references to earlier segments, but
GEN-71 also permits a transaction-owned object in `S` to refer to a later
allocation in `S+1`. That requires `S -> S+1`; adding the conservative
predecessor edge `S+1 -> S` creates a cycle forbidden by CAT-21. The general
case therefore has no established two-entry or predecessor-only proof.

Reserved receipt capacity solves when dependency metadata can be completed;
it does not solve this graph conflict. A larger configurable capacity does
not remove cycles. Before the segment format is accepted, generations,
mapped, shared and catalog must agree a requirement-compatible definition and
encoding of those dependencies and establish its finite capacity. This design
does not prohibit forward references, cap transactions, impose a new
topological allocation order, omit required edges or redefine catalog
dependencies to make that proof appear complete. Catalog still rejects a
cycle and cannot claim that every currently permitted generational object
graph can consequently be closed. Root and journal kinds likewise declare
their direct-edge scheme and capacity during format agreement.

### Lifetime and closed-file digest

CAT-2 and CAT-40 require common metadata to report lifetime. The illustrative
`CommonHeader` omits it; this design adds generic closure state rather than
having catalog decode each kind's private header. The initial state is
`written`. A kind owner freezes a file and supplies a `ContentDigest` and
extent, then writes an encoded closure receipt through gyldan-files.

Proposed slot layout is 96 bytes: sequence (8), state (1), digest algorithm
(1), slot version (2), content extent (8), content digest (32), finalized
dependency sequence (8), finalized dependency digest (32), and CRC-32C (4).
The CRC also includes the fixed identity digest so a receipt copied to another
file does not validate. Sequence is a named
quantity and does not wrap. All-zero slots mean no closure receipt. The
highest valid receipt describes the claimed closed state; a malformed
nonzero receipt is reported. Uncertain state is never permission to write.

`ContentDigest` is SHA-256 of the kind's canonical immutable content, with
the scheme identified by kind major. For a segment it is the deterministic
object-body extent, including padding, excluding all headers. The fixed
identity checksum and selected dependency-receipt checksum separately protect
identity and relationship metadata.
For a closed journal it is the canonical immutable journal content from its
body boundary. Mutable end hints are excluded according to the journal's
format contract. Root/publication files remain written.

For a segment the coordinated producer sequence is:

1. Precreate the whole successor file with fixed prefix, lengths, capacity and
   initial dependency receipt while its predecessor may still be written.
   No predecessor digest is fabricated, and the successor is not yet closed.
2. The owning writer records conservative dependencies as it builds the body.
   A reference to its predecessor is permitted while that predecessor's final
   closed digest is still pending; later finalization does not resize a header.
3. Once the body is frozen, the sealer obtains seal-job exclusion without a
   writer lock, verifies that the final dependency graph is valid and its
   targets are closed and trusted, and asks catalog to finalize the dependency
   receipt. Closure waits for dependency closure; ordinary commits do not
   wait on the seal job.
4. Durably sync the frozen body and finalized dependency receipt. Write the
   kind seal and matching common closure receipt, including the exact finalized
   dependency sequence/digest, then sync the file again. No body, dependency
   or identity bytes change after closure.

A power loss can persist only some of these bytes. Catalog reports the receipt
claim; mapped trusts a closed body only when kind seal, common closure record,
finalized dependency receipt, extent and actual body digest agree. An invalid
or mismatching dependency receipt makes the closure untrusted; fallback to an
older written-state receipt cannot certify the closed body. Catalog does not
certify durability from a receipt alone. This distinction is necessary because
CAT-2 forbids it from reading bodies.

CAT-16 dependency checking compares the expected digest with the target's
advertised closed digest, and checks target identity and immutable header.
The kind owner verifies actual content. A different body accompanied by the
same forged or stale declared digest is not detectable by catalog alone;
it is a journal/mapped validation failure. A missing receipt, inconsistent
digest or damaged closure metadata prevents closed-file reuse.

Closing a file also requires every dependency retained by the closed header
to be closed and its final digest recorded. This
design constraint makes CAT-62 possible: an immutable header cannot retain
a dependency on a mutable file whose UUID must change in an independent copy.
If a proposed file relationship requires such an edge, closure/copy is refused
pending an explicit contract resolution; the catalog does not rewrite an
immutable file.

## Discovery, graph validation and cost

A `Catalog` borrows one `Folder` for its lifetime and owns no process-global
state. The folder is the `.gyldan` folder itself; any higher-level path-to-
folder convention belongs to shared. Folder identity plus database UUID is
the runtime database namespace. Identical UUIDs in another folder are never
joined, and two catalog instances on one folder remain independent observers.

Full discovery takes these steps:

1. Obtain published entries, excluding the provider's staging namespace and
   known operational lock/hint names. Open candidates without following links
   outside the folder; retain opened-handle physical identity and link count.
2. Read a fixed-size prefix. Ignore non-family files. An exact truncated
   family prefix is diagnosed as cut short; arbitrary nonmatching bytes are
   ignored under CAT-32. The signature's line-ending/control bytes make
   common text transformations visibly fail validation; catalog cannot infer
   a wholly destroyed signature belonged to Gyldan.
3. Read only the validated common envelope, bounded by its declared length;
   no body scan or kind-specific decoder runs. Group valid headers by database
   UUID. Record damaged/unknown files with their names; if identity cannot be
   trusted, keep the problem at folder level instead of inventing a database.
4. Build a map from file UUID to all observations, retaining duplicates rather
   than choosing one. Compare canonical name, physical identity, role/owner
   cardinality and mutable-file link count. Two paths to the same object are
   still two names; a copied object with a duplicated UUID is also a defect.
5. Resolve dependencies inside the same database and folder. Report absent
   targets, ambiguous targets, foreign-database targets and mismatching closed
   digests. Never search another folder to complete the set.
6. Use a three-color DFS, or an equivalent iterative algorithm, to report
   dependency cycles with the offending file IDs. Count incoming edges to
   report unreferenced files, excluding designated anchor/entry roles.
7. Return entries and problems in stable order by database ID, file ID, raw
   filename and problem code. Hash-container iteration never defines output.

Time is `O(F + E)` apart from stable output sorting, with `F` files and `E`
dependency edges; memory is `O(F + E)`. Bytes read are proportional to common
header bytes, not journal history or segment bodies. `databases()` may try
canonical names first, but it still inspects other published entries when
promising the same complete observation as `scan()`. Skipping arbitrary names
would miss a renamed family file and violate CAT-51/CAT-52.

The requirement's `orphan` is a graph fact, not permission to delete. Unit
entry files whose ownership is carried only by the model journal need an
explicit entry-role exemption; catalog cannot decode journal contents to
decide whether a unit really exists. Shared validates that semantic ownership
and diagnoses missing files that no common header names.

`Completeness` says whether named dependencies and required metadata roles
are present and unambiguous with valid headers. Orphan/name-mismatch warnings
may coexist with a structurally complete set. Unknown/damaged metadata or a
duplicate authority role makes usability indeterminate. Add named diagnostics
for cycle, duplicate role, foreign dependency and uncertain closure; the
requirements' illustrative enumeration is not exhaustive.

A duplicate unit-publication role is a reported fact, not an unconditional
instruction to refuse opening. Prepared, active and superseded control files
may coexist during replacement. Shared/mapped inspect their kind-owned
incarnation states and validated predecessor chain to select the unique
active incarnation, or report an unresolved replacement. Catalog retains all
observations and never chooses the highest UUID, trusts a locator hint as
authority, or interprets the control body. No recognized replacement chain
means no authorized selection from ambiguous roles.

### Concurrent folder changes

One scan is an observation, not an atomic transaction across all files.
Opened-handle identity prevents a path replacement from changing the bytes
already being inspected. If entries disappear or identity/role validation
changes, return `changed_during_scan` or retry under the caller's bounded
policy; never silently call a partial sample complete. Shared supplies any
administrative exclusion needed before repair/copy. Pure readers do not take
a database writer lock merely to list metadata.

### Exact lookup and the bounded-open seam

Canonical filenames use a lowercase ASCII kind encoding and lowercase UUID
hex, for example `g-<kind-as-16-hex>-<file-id-as-32-hex>.gyldan`. No two names
rely on case for distinction; raw names are still compared exactly. A filename
is a lookup hint. After opening it, its header and expected UUID/kind/owner
must match before use.

An expected family file with a damaged signature is reported as an invalid
expected file by exact lookup. It is not silently treated as an unrelated
file. A general folder scan cannot identify arbitrary destroyed magic without
such an expectation; the CAT-32 ignore rule still applies there.

An `OpenToken` produced by a successful observation contains folder identity,
database ID, root file ID and the expected role. It allows bounded exact root
lookup; callers then validate the root/header/current incarnation. A stale
token triggers rediscovery, never a silent switch to another file.

An optional catalog-owned `RootHint` can map a database UUID to that token's
root file ID. It is an acceleration hint outside authoritative membership,
checksummed and validated, never a manifest of database files. A damaged or
missing hint falls back to a scan. Adding its persistence is an explicit
design extension, not required for basic catalog conformance.

Neither a token nor a hint proves that an arbitrary folder contains only one
database, or discovers every newly renamed/orphaned file. Folder-only cold
discovery must enumerate entries. Thus CAT-35/CAT-52 full discovery does not
prove literal constant-time SHR-13 for every folder-only open. Shared's design
must distinguish known-database fast open from full discovery; that requirement
wording remains an integration gate rather than a claimed optimization.

A related gate applies to mapped segments: a stored pointer supplies a
unit-local segment number, whereas this naming rule requires a file UUID.
A warm mapping table can retain that association, but does not explain cold
lookup. The provider/consumer handshake must choose an explicit route, such
as validated nonauthoritative locators or a reproducible per-space identity
scheme. Neither a hidden complete membership manifest nor a directory scan
may be described as bounded number-to-file lookup. Catalog continues to own
the resulting name/identity codec; mapped may not invent an independent one.

## Creation, locks and independent copies

### Staged creation

Validate common identity, dependency encoding, kind-major support and canonical
name before acquiring resources. Call `Folder.create` with the canonical final
name and a callback. The callback appends catalog-encoded header bytes, then
calls the kind owner's initializer at the returned body offset. Nothing under
the final name is visible until the provider has completed content sync and
no-replace publication. The owner must not publish shared state pointing to
that filename until creation reports the required directory durability.

The catalog never replaces an existing final name. A losing concurrent
creator receives `name_taken`; it may open and compare the winner but does not
assume identical names mean identical contents. Callback exceptions or early
I/O failures leave only provider-recognized staging leftovers. If final-name
visibility occurred but directory sync failed, files reports namespace outcome
unknown; catalog must not delete the visible final file or claim no file was
created. Reinspection and recovery are caller responsibilities.

Catalog can list staging leftovers as observations. Removing them requires
proof of creator quiescence supplied by the owner; elapsed age alone is not
proof. CAT-4 does not authorize catalog to clean up another process's work.

### Lock naming

Use a deterministic lock basename derived from database UUID, `OwnerId` and
a named `LockPurpose` (writer, maintenance or seal job).
Administrative database operations use a separate named administrative owner.
Lock files are operational coordination artifacts outside family membership;
they never masquerade as journals, segments or root files. Physical folder
identity isolates equal lock basenames in independent copied folders.

Every purpose uses the same gyldan-files lock primitive. The purpose separates
activities, not OS mechanisms. Shared/mapped own a documented acquisition
order; the seal-job lock must not accidentally serialize all independent unit
writers or hold their writer locks during durable body sync.

The coordinated hierarchy is explicit: a copy, rebuild or activation first
obtains all affected writer locks in sorted `(database, owner)` order, then
obtains their seal-job/maintenance locks in that same order. Every acquisition
is nonwaiting; on any refusal the operation releases everything it acquired
and retries later or returns the named busy result. The activity holds seal
exclusion through inspection of closure metadata, copying and the final
activation boundary, so a background sealer cannot change the source or old
incarnation during those operations. A sealer takes only its seal-job lock
and never requests a writer lock. An ordinary commit takes its unit writer
lock and no seal-job lock. A maintenance purpose is not an alternative lock
that fails to exclude seal jobs: its protocol must also hold the affected
seal-job locks, or use the very same lock identity. This prevents a hidden
writer/sealer inversion while permitting normal commits during slow seals.

The extension from `lock_file_of(DatabaseId)` to owner/purpose arguments is
required by SHR-60/SHR-62. Shared obtains the actual gyldan-files lock and
orders multiple owner locks by UUID for merge. Catalog neither acquires these
locks implicitly nor defines model transaction scope.

### Independent copy

CAT-62 is satisfied through an identity transformation into an empty destination
`.gyldan` folder. The source must be quiescent or represented by a complete,
owner-provided immutable copy view. This route uses existing staged no-replace
creation; it does not require an unproved atomic-replacement primitive.

1. Validate the complete source metadata set and kind-owner content checks.
   Reject unknown lifetime, cycles or an immutable file depending on a mutable
   file. Require an empty destination namespace for the selected database.
   Shared establishes source quiescence with the writer-then-seal hierarchy;
   the copy view includes a stable owner set or is revalidated before use.
2. Retain database UUID: folders already define independent namespaces under
   CAT-34. Assign a fresh file UUID to every written file; keep closed-file
   UUIDs and bytes. A fresh database UUID would require changing immutable
   headers and defeat the allowed sharing. Lineage/family identity stays
   deferred.
3. Build a total old-to-new mutable file-ID map before writing anything.
   Rewrite dependencies and names in new mutable common headers. Retained
   closed files keep their headers and checksums unchanged.
4. Ask the journal/mapped/shared kind owners to initialize or copy opaque
   bodies with required embedded file-ID substitutions. Catalog never rewrites
   journal payloads or guesses root-control contents. Recreate process/boot/
   publication control state through its owner rather than trusting copied
   runtime state. In particular, retain journal-owned logical stream identity
   and exact committed frame bytes while changing the common physical file
   identity. The journal callback validates or regenerates its mutable end
   hints and any physical chain links.
5. Create dependency files first and the destination database anchor last,
   using staged creation for each. A filesystem capable of sharing an immutable
   file may use a supplied safe copy strategy; ordinary byte copying is the
   supported baseline, so no hard-link provider extension is a prerequisite.
6. Validate the destination before first use. A failure leaves source intact
   and a diagnosable partial destination; shared decides retry or cleanup.
   Catalog does not repair/delete partial files.

This is not an atomic transaction over all destination files. A crash during
construction can leave a visible incomplete set. In-place adoption of an
already populated copied folder needs an additional replacement/recovery
protocol and is not silently assumed by this implementation route. An old
`OpenToken`, physical file identity or runtime pointer from the source cannot
be used in the destination.

Persisted journal positions inside closed generation descriptors are never
rewritten during this copy. The coordinated journal contract identifies those
marks by stable logical stream identity and committed-prefix coordinates,
separately from the common header's replaceable `FileId`. Shared asks the
journal to bind each persisted mark to the destination's local file. That
provider validates local database/owner role, stream identity and the exact
committed prefix before accepting it. A matching stream UUID alone is not
permission to bind another folder's live cursor or prepared-commit ticket.
Runtime tickets retain their original open/folder/physical identity and are
invalid in the copy. This stream identity is an internal record identity,
not the deferred database-family lineage feature. It closes the case where
CAT-62 would otherwise invalidate marks embedded in immutable segment bytes.

Repair is distinct from independent copying. Rebuilding a damaged closed
segment preserves its original `FileId` and canonical content digest because
other immutable headers may name it. Shared owns the decision and protocol:
prepare a replacement, supersede the old control incarnation, remove the
damaged canonical entry, publish an exact replacement with no-replace create,
and activate a new root last. A crash in the gap leaves a missing segment that
remains rebuildable. Writer and seal-job/maintenance exclusion is held through
this protocol; a sealer cannot resume against the superseded physical file.
Catalog can mediate names and an explicitly authorized
owner-requested removal through its folder facade; it does not discover a
problem and autonomously delete a file. Existing readers retain their old
handles and receive the superseded signal rather than being silently remapped.

## Internal structure and failure behavior

| Header/module | Responsibility |
| --- | --- |
| `identity.h` | Semantic IDs, kind/role values, dependency and digest values. |
| `header_codec.h` | Bounds-checked canonical encoding/parsing and layout values. |
| `dependency_receipt.h` | Fixed-capacity receipt encoding, update validation and finalized dependency values. |
| `closure_codec.h` | Generic closure receipt codec and validation. |
| `names.h` | Exact canonical names, role names, optional root hint codec. |
| `observation.h` | Immutable file/database observations and named diagnostics. |
| `dependency_graph.h` | Duplicate detection, dependency resolution, cycles and completeness. |
| `catalog.h` | Folder-parametrized discovery, lookup and creation orchestration. |
| `copy_plan.h` | Pure identity mapping and generic copy execution callbacks. |

These are header templates or plain value headers, with substitutable folder,
UUID source, registry and copy collaborators. No platform source or OS call
belongs here. File/resource leases do not escape unfinished parsing. Runtime
observations own strings/bytes; returned views borrow only from those owning
observations and become invalid when the observation is destroyed.

Expected bad input produces named diagnostics with byte offset and file name,
not unchecked native reads. I/O failures remain distinct from file corruption.
Creation failures preserve provider outcome categories. Allocation failure
does not publish a partially built `DatabaseFiles`; callers receive either a
complete observation or a named operation failure. Catalog never translates
a body-validation failure into a common-header problem it did not observe.

## Requirement coverage and acceptance

| Requirements | Design and acceptance check |
| --- | --- |
| CAT-1, CAT-2, CAT-3, CAT-4 | Compile against MemoryFolder and minimal kind registry with no model/journal/mapped dependency; counted reads stop at common metadata; scanning never mutates. |
| CAT-10, CAT-11 | Golden byte fixtures for the single prefix/envelope codec, exact signature and offsets; consumers obtain layout rather than duplicate it. |
| CAT-12 | Future minor optional extensions survive parsing; unsupported major is named and never interpreted as usable. |
| CAT-13 | Round-trip database/file IDs, role/owner and fixed-capacity dependency receipts; mutate identity, receipt and closure checksums independently and diagnose precisely. |
| CAT-14 | Opaque kind header follows common boundary; changing kind seal/end hints cannot invalidate common identity checksum. |
| CAT-15 | Golden encoding independent of native endian/alignment; no raw struct serialization. |
| CAT-16 | Closed dependency digest matches/mismatches/missing receipt; precreate successor while predecessor written, finalize IDs/digests before closure; owner body validation remains separate. |
| CAT-20, CAT-21 | Three kinds plus registered unknown/future kind; self-edge and multi-file cycles reported with no infinite recursion. |
| CAT-30, CAT-31 | Multiple catalogs and databases in one MemoryFolder; no process-global cache contamination. |
| CAT-32, CAT-33 | Unrelated bytes ignored; truncated exact family prefix diagnosed; unsupported family files reported and unusable. |
| CAT-34 | Equal database/file IDs in two folders stay independent; tokens and physical identities cannot cross folders. |
| CAT-35, CAT-36 | Published family headers alone determine membership in `.gyldan`; hint/root contents cannot hide or add members. |
| CAT-40 | Role-filtered root/control/journal/segment lists; owner/lifetime/dependencies retained, ambiguous role rejected. |
| CAT-41 | Fixtures individually provoke missing dependency, duplicate UUID, cut/bad header, orphan, name mismatch, mutable extra hard link and digest mismatch, without unrelated false reports. |
| CAT-42 | Completeness matrix covers sound, missing, duplicate, unknown, cycle and warning-only sets. |
| CAT-50, CAT-51 | Exact kind/UUID lookup; renamed family file found by full scan; header wins while mismatch remains visible. |
| CAT-52 | Fast-name-first full discovery and scan yield the same canonical observation on a stable folder. |
| CAT-53 | Lowercase generated names; uppercase/Unicode/raw spelling never case-folded; case-insensitive filesystems cannot collapse two generated distinct names. |
| CAT-60 | Failure injected at every header/body/sync/install/directory-sync point; no half-written final, name race has one winner, late durability uncertainty is reported. |
| CAT-61 | Distinct owner lock names in one database; same names in copied folders do not share locks; actual lock behavior belongs to files tests. |
| CAT-62 | Copy mixed written/closed graph, verify new mutable IDs and dependency rewrites, immutable bytes/IDs retained, source unchanged, new control state, partial copy diagnosed. |
| CAT-63 | Names reject traversal and separators; no-follow opens cannot import out-of-folder data; all membership is local. |

Pure codec tests include every truncation boundary, length overflow,
misalignment, unknown extension, checksum fault and resource limit. Fuzzing is
useful for the bounded parser but does not replace golden-format tests. The
MemoryFolder suite injects partial writes, failed syncs and interrupted staged
creation. A smaller disk suite repeats naming, physical identity/link count,
no-follow containment and concurrent no-replace creation on all three target
systems. No runtime test has been executed by this documentation task.

The required producer integration fixture precreates segment `S+1` while `S`
is active, adds a reference from `S+1` to an object in `S`, freezes both, seals
`S`, finalizes `S+1`'s dependency receipt with `S`'s exact digest, then seals
`S+1`. It verifies unchanged prefix/header lengths, full graph discovery,
matching closure dependency hashes and no writes to `S` after its closure.
This fixture proves receipt timing for that acyclic graph, not a universal
capacity bound. Add the S-05 counterexample: after rollover, modify a
transaction-owned object in `S` to point to an allocation in `S+1`, while
`S+1` also retains its predecessor dependency on `S`. Catalog must report the
resulting `S -> S+1 -> S` cycle; the integration test records that the current
generation rules allow the originating references and cannot yet satisfy
CAT-21 together with that dependency scheme. It must not pass by dropping an
edge, rejecting an otherwise legal pointer or silently relocating an object.
Inject a crash
or partial write at each dependency-bank, body-sync, kind-seal, common-closure
and final-sync boundary. No torn bank may validate a closed file; retries may
finish a written file but may never patch a trusted closed header. A valid
newer dependency bank with a different digest must not satisfy an older closure
record. This fixture is shared by catalog and mapped, with shared exercising
the copy/rebuild exclusion protocol around it.

## Implementation sequence and completion

1. Agree common length/checksum domains, role owner, dependency kind, bounded
   receipt capacities and closure ordering with files, journal and mapped.
   Produce golden codec fixtures before any consumer persists the format.
2. Implement pure semantic values, names, bounded codec and closure tests.
3. Implement graph observations over MemoryFolder; test every named problem,
   output ordering and two-folder isolation.
4. Implement staged creation and copy planning against injected failures;
   integrate exact physical identity and link-count checks from files.
5. Add disk conformance cases and provider/consumer format round trips. Shared
   exercises unit locks, copy control regeneration and known-root open.
6. Add the optional root-hint optimization only after the basic scan/lookup
   route works and its performance need is measured. It cannot change the
   authoritative membership rule.

Completion requires all CAT requirements covered by tests, a shared golden
header fixture consumed by journal/mapped, real-platform identity/create
checks, and explicit dispositions for the integration gates below. Fast
syntax-aware source checks inspect every platform-independent source file for
braced control bodies, semantic public quantity types and prohibited
conditional compilation; generated bindings and external libraries are not
claimed as migrated by this repository.

## Rationale, interpretations and remaining decisions

Header role/owner, physical identity and link count answer different questions:
which database role a file declares, which underlying object an open handle
refers to, and whether other names can mutate that object. Catalog checks all
three; a path match or matching UUID alone is insufficient. RAII closes every
acquired handle on failure, while explicit late-sync uncertainty preserves the
distinction between a complete visible file and a durably published name.

Exact validated lookups avoid reading unrelated files when the caller already
knows an identity. Full discovery still has to inspect folder entries to find
renamed files, duplicate identities and additional databases. It cannot share
the bounded cost of that narrower operation. The
[shared design rationale](../../dev-docs/DESIGN_RATIONALE.md) relates these
identity and discovery guarantees to recovery.

| Item | Status, owner and closing check |
| --- | --- |
| Common lifetime and owner fields absent from illustrative API | Proposed additions required by CAT-2/CAT-40/JRN-5; catalog owns format, journal/mapped consume golden fixtures. |
| Dependencies discovered after precreation | Preallocated checksummed receipt banks are mutable only before closure; producer finalizes IDs/digests and closure pins the exact receipt. The acyclic successor fixture proves no fixed-header mutation; the permitted forward-reference counterexample remains S-05. |
| S-05: forward references and dependency cycles | The current generation rules permit `S -> S+1`, conflicting with a predecessor dependency `S+1 -> S` and CAT-21. Reserved capacity does not solve cycles; no universal segment-capacity or acyclicity proof is claimed. |
| Closed digest versus header-only inspection | Explicit interpretation: compare declared digest here, verify bytes in kind owner; integration corruption tests must exercise both. |
| Bounded open versus exhaustive membership/sole-database discovery | Requirement wording gate for shared/catalog; exact supplied token fast path is bounded, arbitrary full scan is not. No claim that a hint proves uniqueness. |
| Cold segment-number lookup | Catalog/mapped must select an explicit validated locator or identity scheme; number-only pointers cannot derive a random file UUID. No hidden membership inventory is assumed. |
| Database UUID on independent copy | Retained within folder namespace to preserve immutable headers; source/copy isolation and regenerated mutable controls test CAT-34/CAT-62 together. |
| Closed-to-mutable dependency | Refused for closure/copy because immutable headers cannot follow reidentified mutable files; consumers must validate their graph shape. |
| Copy into empty destination versus in-place adoption | Supported baseline avoids replace APIs; a desired in-place operation needs separate authorized protocol work, not a hidden prerequisite. |
| Per-unit locks and root roles | Provider-owned proposed API additions reconcile older singleton signatures with independent-unit requirements; shared owns integration tests. |

Database-family lineage and spanning folders remain deferred exactly as in
the requirements. Catalog does not add reclamation, automatic repair,
body-format interpretation or a hidden authoritative manifest.
