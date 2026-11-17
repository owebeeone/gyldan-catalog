# Catalog implementation validation

17 November 2026. The generic catalog implementation passes all 37 checks in
Debug and Release across eleven environments, plus WSL Clang ASan/UBSan.
The required Files portability fixes are included and regression-tested.

## Implemented surface

Public headers are under include/gyldan/catalog:

| Header | Responsibility |
| --- | --- |
| types.h | Semantic identities, typed numbers, layouts and named errors |
| kind_readers.h | Per-instance registry, bounded callbacks, lifetime contracts |
| header.h | Common envelope codec, bounds, ordered validation, CRC-32C |
| names.h | Portable stems, role coordinates and deterministic lock names |
| file_access.h | Substitutable forwarding to public Files operations |
| inventory.h | Owning observations, selectors and relationship diagnostics |
| catalog.h | Scan, selection, creation, lookup and leftover administration |

No production catalog source calls OS APIs, Files private APIs, or filesystem
operations. Path value construction/comparison occurs only in the name adapter.
No preprocessor conditionals appear in catalog C++. The target is header-only,
requires C++23 and exports as gyldan::catalog.

## Test coverage

The same typed conformance suite runs over the public Files memory and native
bindings. It includes golden CRC/header fixtures, truncation and first-fault
precedence, hostile lengths, future-minor fields, randomized round trips and
byte mutations, callback contracts, renamed members, multi-database selection,
ancestry disagreement/cycles/missing/foreign parents, duplicate IDs, unique roles,
working-set coordinate conflicts, mutable private metadata, immutable inventory
copies, same-catalog scope checks and replacement detection.

Creation tests check exact bytes, no replacement, pre-I/O rejection and intact
primary/compound provider exceptions. Temporary-entry tests use public Files
operations. External native test fixtures use filesystem operations solely to
construct interrupted-creation and alias cases; they do not use Files private
name encoders. No symlink-specific checks or fixtures are introduced by catalog.

An audited public Files collaborator records requested ranges: normal scan
stops at total-header length, temporary scan handling performs metadata queries
only, and explicit leftover administration reads only the common envelope.
Permission errors and unexpected callback exceptions propagate; only genuinely
disappearing names are omitted. Unknown ownership remains unclaimed.

CMake checks include isolated public headers, the shared source-rule checker,
a multi-translation-unit consumer, and both subdirectory and installed-package
consumers. No test is disabled or skipped.

## Integration status and limits

The original temporary inspection gap is resolved by public
physical(TemporaryName) and forced-read-only open(TemporaryName). Catalog uses
both directly, with ordinary Files filename resolution and no symlink checks.

Catalog work also fixed the provider staging-name expansion, Windows full-path
limit and already-present hard-link publication outcome. The original failing
catalog regression cases pass unchanged; no canonical filename was shortened.
The Files changes and old staging-form compatibility are documented in
FILES_INTEGRATION.md.

Actual journal/mapped private-format readers and their interoperability fixtures
remain those owners' responsibility. Catalog tests register synthetic private
headers explicitly; they do not claim to implement those formats. Device
power-loss guarantees and other existing Files acceptance limits remain in
that provider's validation report. These are functional conformance results.

## Final parallel GCI matrix

| Environments | Compiler | Debug | Release |
| --- | --- | --- | --- |
| Pi ext4, XFS, Btrfs | GCC 14.2 | 37/37 each | 37/37 each |
| macOS ARM and x86 under Rosetta | AppleClang 21 | 37/37 each | 37/37 each |
| Windows 11 NTFS/ReFS | MSVC 19.44 | 37/37 each | 37/37 each |
| Windows 10 NTFS/ReFS | MSVC 19.33 | 37/37 each | 37/37 each |
| WSL ext4 | GCC 14.3 and Clang 18.1 | 37/37 each | 37/37 each |
| WSL Clang ASan/UBSan | Clang 18.1 | 37/37 sanitize | n/a |

The provider regression matrix independently passes all 47 Files checks in
Debug and Release across the same eleven environments, plus its 47-check
sanitizer run. No check is skipped in either project. Warnings are errors;
public headers compile independently; package and subdirectory consumers pass.
GitHub Actions were neither triggered nor checked.

Private controller evidence under ~/.gci/runs:

- Catalog eight non-Pi environments: 20261117-101719-6ug8u19v, source 5de22b91cdb9.
- Catalog Pi ext4/XFS/Btrfs: 20261117-101842-_bbs8q54, source 992e72f5e67d.
- Catalog sanitizers: 20261117-101842-z2fagawf, source 992e72f5e67d.
- Files eleven-environment matrix: 20261117-101508-ypox19k5, source fddf803ef574.
- Files sanitizers: 20261117-101719-ci20j2ef, source fddf803ef574.

C++, Python-test and CMake input hashes match across each project's final
matrix/sanitizer snapshots. The Files build inputs bundled into Catalog match
the independently tested Files source. Snapshot differences are documentation.
The Pi targets ran after the Files Pi builds to avoid oversubscribing one Pi;
independent targets were dispatched in parallel through GCI throughout.

## Before-fix evidence

Earlier Debug and Release runs reproduced the staging expansion bug on every
native platform: 36/37 on Pi/macOS/WSL and 34/37 on Windows. Those red results
were not waived. The corresponding private reports are
20261117-093632-ybl9_08c and 20261117-094019-iq676v_0; the original sanitizer
report is 20261117-094131-1tza4d3i. The final green runs above supersede them.

## Shared integration extensions, 17 November 2026

The explicit same-physical alias lookup policy, typed-header stem inference,
and `(UnitId, WorkingSetId)` root-role scope pass all **46/46** Catalog checks
on MSVC 19.44 Debug in `build/alias-agent`. This includes native hard links and
Memory bindings, distinct physical duplicate refusal, replaced-alias/common
header checks, original-observation scope, within-set root conflicts, isolated
public headers, source rules, and source/install consumers.

Run native long-name fixtures with the ordinary temporary-directory prefix.
The Windows sandbox's much longer redirected prefix exceeded the native
fixture path limit in two existing staging-name cases; both pass with standard
native paths, as does the complete 46-check run. These local extension results
do not replace the earlier, separately identified cross-platform matrix above.

The subsequent scoped staged-replacement extension passes the complete
**51/51** checks on MSVC 19.44 Debug in `build/alias-agent`. It validates exact
common identity and layout, retained old physical pins, fresh alias refusal,
and owner-kind admission before atomic installation. The underlying Files
replacement route additionally passes its complete 56-check suite on this
Windows NTFS host and WSL GCC 14.3 Debug; the new route still needs GCI evidence
on the other native environments.

The private temporary-file naming wrapper subsequently passes the complete
**53/53** checks on Windows MSVC 19.44 Debug (`build/alias-agent`) and WSL
GCC 14.3 Debug (`build/temporary-agent-wsl`). Memory/native cases derive the
private target hint through Catalog, return moved file ownership after unlink,
retain the published target's physical identity, and reject mismatched naming
identity before invoking the callback. Source rules, isolated headers and
source/install consumers pass. The underlying Files 63-check suite proves
actual writable mapped pins survive unlink on these Windows NTFS and WSL
native bindings; the remaining native matrix is still pending.
