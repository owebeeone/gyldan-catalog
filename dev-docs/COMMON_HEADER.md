# Catalog common header: version 1

Selected 16 November 2026 for the first implementation. This document fixes
the wire layout; [API.md](API.md) fixes its public C++ boundary. Requirements
remain authoritative. No implementation or interoperability test is claimed.
Changes to these selected bytes must be explicit format amendments.

## Ownership and limits

Catalog owns the common envelope. Journal/mapped own their following kind
headers and bodies. Every integer here is unsigned, big-endian; UUIDs are
base::Uuid's 16 canonical bytes. Never serialize a native C++ struct.

The total header includes the common envelope and kind header, and ends at
the body. Its maximum is **65,536 bytes**. Both common and total lengths are
multiples of eight. The minimum common envelope is **104 bytes**. Kind owners
supply their complete header, including their padding, in a multiple of eight
bytes; catalog copies those bytes unchanged. No byte-order marker is stored.

The first 24 bytes preserve the probe's discriminator offsets and family
signature. The additional envelope, role codes, kind spelling and checksum
domain are a new selected format, not binary compatibility with prop4/prop8.

## Fixed prefix and identity area

| Offset | Bytes | Meaning |
| --- | --- | --- |
| 0 | 8 | Family signature: `89 47 59 4c 0d 0a 1a 0a` |
| 8 | 8 | File kind, exact bytes; no native string termination |
| 16 | 2 | Kind major version |
| 18 | 2 | Kind minor version |
| 20 | 4 | Total header length; body starts here |
| 24 | 4 | Common-envelope length; kind header starts here |
| 28 | 2 | Common-envelope major; initially 1 |
| 30 | 2 | Common-envelope minor; initially 0 |
| 32 | 16 | Logical database UUID |
| 48 | 16 | File UUID |
| 64 | 16 | Owning handle/unit UUID |
| 80 | 2 | Role code |
| 82 | 2 | Role-payload byte length R |
| 84 | 4 | Direct-parent handle count P |
| 88 | 4 | Extension-area byte length E |
| 92 | 4 | Reserved; zero |
| 96 | R | Role payload |
| 96 + R | 16 × P | Direct-parent handle UUIDs |
| 96 + R + 16 × P | E | Extension records |
| after extensions | 0–7 | Zero padding, as defined below |
| common length − 4 | 4 | Common CRC-32C |

Let `U = 96 + R + 16*P + E`. The common length is exactly
`round_up_to_8(U + 4)`; the CRC is its last four bytes. The gap from U to
that CRC is zero padding. All sums/products are checked before allocation or
indexing. There is no unexplained gap between areas. Version 1.0 emits E=0.

CRC-32C is base's checksum of bytes `[0, common_length - 4)`, including the
fixed prefix, identities, ancestry and padding. It does not include the CRC
itself, kind header or body. It uses base's CRC-32C convention, with no second
catalog-specific initial/final transformation. Kind owners separately protect
their own headers and contents. A later seal/end-slot write cannot require a
common-envelope rewrite.

Database, file, unit, parent and working-set UUIDs are nonnil. Equality between
database and root-unit UUID is valid: their identity domains differ. Parent
entries identify units, never files or checksums. In version 1.0 they are
encoded in ascending canonical UUID-byte order, without duplicates. The wire
is a list; the first build supports zero parents for the root unit and one
for a child. A bounded, checksummed larger list is retained for a named
unsupported-parent-count relationship diagnostic, not truncated to one entry.

## Initial kinds and roles

Kind codes are eight ASCII bytes: `journal `, `segment ` and `root    `.
Spaces shown are significant; these differ from the probe's NUL-padded kinds.
The supplied kind registry defines supported kind majors and readable minors;
catalog does not invent a kind's private format version. New kinds can be
registered by a future catalog addition without changing this fixed prefix.

| Role code | Public role | Kind | Payload | Cardinality |
| --- | --- | --- | --- | --- |
| 1 | root_journal | journal | none, R=0 | one per database |
| 2 | unit_journal | journal | none, R=0 | one per unit in the first build |
| 3 | unit_root | root | working-set UUID, R=16 | one per unit |
| 4 | unit_segment | segment | working-set UUID then segment number, R=24 | several per unit |

The segment number is an eight-byte unsigned value accessed through a catalog
semantic type; its meaning is supplied by mapped. Catalog never derives these
coordinates from a random file UUID. A working-set UUID is agreed by all
creators of that set before creation; a rebuild chooses a different set.

The root-journal role determines which unit is the root; that unit has no
parents and uses no unit_journal role in this first build. Other journal
owners are child units. Root-journal uniqueness is database-wide; journal
ownership conflicts within a unit are also reported. Later journal rotation
needs a separate explicit role/naming amendment; the first journal retains
its owner's private chain metadata under JRN-11.

All files of one unit repeat the same ancestry, regardless of role or working
set. Competing unit roots remain a role conflict even if set UUIDs differ;
catalog never selects a newer-looking set. Shared/mapped own publication and
activation exclusion. Repeated segment coordinates `(unit,set,number)` are
reported as coordinate conflicts, with neither selected for that coordinate.

## Extension shape and evolution

An extension record consists of type:u16, flags:u16, value_length:u32, value,
then zero padding to eight bytes. Records are strictly ascending by nonzero
type, without duplicates. Version 1 defines flags as zero; minor versions
may add optional records, not a mandatory interpretation or a changed field.
The area ends exactly at its declared length.

Version 1.0 defines no extension types and emits an empty area. For an envelope
minor at or below the reader's own, an undefined extension or nonzero reserved
byte is refused as unused_not_zero. For a higher minor, bounded unknown
optional extension values are retained/skipped; known framing, ordering,
flags and padding rules still apply. Unknown bytes remain CRC-covered.
An incompatible interpretation requires an envelope-major change. A kind's
minor evolution is separately checked by its owner reader.

## Validation order and results

`HeaderRead` carries one first-failing check plus an optional detail. Only
good produces a trusted CommonHeader. Unknown/damaged envelopes stay at folder
level; untrusted identity bytes are never used to assign them to a database.

1. **Signature.** A mismatch is not_ours. A nonempty exact prefix of the
   signature with fewer than eight bytes is cut_short; an empty input is
   not_ours during discovery. A complete signature identifies a family
   candidate. Exact expected-file lookup treats not_ours as an invalid
   expected file, not absence.
2. **Fixed prefix availability.** Fewer than 32 bytes is cut_short, before
   classifying kind/version or using any declared length.
3. **Kind.** An unregistered kind is unknown_kind.
4. **Major versions.** Unsupported kind major or common major is unknown_major;
   detail identifies which. This wins over length/checksum/identity failures.
5. **Declared lengths.** Require `104 <= common <= total <= 65536`, eight-byte
   alignment, then consistency of R/P/E and the exact common-length formula.
   Availability permitting, check declared kind-header bounds against its
   registry descriptor. A contradiction is bad_length. Never allocate an
   unchecked length or calculate a wrapping parent extent.
6. **Declared bytes available.** A bounded declaration exceeding the bytes
   actually available is cut_short. In a streaming read, fixed-prefix length
   checks happen before requesting the remainder. Reading stops at total;
   bytes beyond it are body bytes, not trailing-header damage.
7. **Common checksum.** Mismatch is bad_checksum. Private kind-header CRCs do
   not participate here.
8. **Semantic common fields.** In order: nil identities (database, file, unit,
   parents, mapped set); reserved/padding/undefined-current-version bytes;
   extension framing; known role and kind/role/payload agreement. Results are
   nil_identity, unused_not_zero, bad_extension, unknown_role or bad_role.
   Each category uses wire order to select its detail.
9. **Relationships.** Repeated/noncanonical parent entries, unsupported parent
   counts, self/foreign/missing parents, disagreements, role/coordinate conflicts
   and cycles are catalog observation problems, not private body reads.
   Parent order is normalized in the value used for comparison; the original
   list and its noncanonical-order problem remain available.

Where the input cannot contain R/P/E fields because it ends before byte 96,
step 5 checks the prefix lengths and step 6 reports cut_short. Do not read
past the available fixed identity area to manufacture a length error.
The pure encoder refuses noncanonical input before emitting bytes, including
nil identities, duplicate/unsorted parents, unsupported
kind/role combinations, invalid lengths and nonempty version-1.0 extensions.
It can encode a bounded canonical parent list longer than one for wire
round-trip/forward-format tests; Catalog::create_file separately enforces the
first-build zero/one-parent policy.

## Fixed layout examples for fixtures

| Envelope | R | P | E | Common bytes | CRC offset |
| --- | --- | --- | --- | --- | --- |
| Root-unit root journal | 0 | 0 | 0 | 104 | 100 |
| Child journal | 0 | 1 | 0 | 120 | 116 |
| Root-unit mapped root | 16 | 0 | 0 | 120 | 116 |
| Child mapped segment | 24 | 1 | 0 | 144 | 140 |

Add the supplied kind-header byte count to obtain total/body offset. Golden
fixtures must include at least one fixed nonnil UUID per identity domain,
the same UUID in database/root-unit domains, and independently checked
CRC-32C bytes. These are required implementation tests, not existing results.
See [HEADER_EXAMPLES.md](HEADER_EXAMPLES.md) for independently calculated
codec-only root-journal and child-segment examples, including explicit bytes.
