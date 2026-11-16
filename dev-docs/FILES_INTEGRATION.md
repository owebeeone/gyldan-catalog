# Files integration contract

17 November 2026. Required Files operations and the catalog-driven portability
fixes are implemented. Final matrix results are recorded in VALIDATION.md.

## Public provider operations

```cpp
file open(const FileName&, OpenOptions = {});
file open(const TemporaryName&);                    // forced read-only
PhysicalFile physical(const TemporaryName&) const; // metadata only
```

The opened File supplies bounded read(), physical() and names(), so identity
and name count describe the same object as reads. OpenOptions selects access
only. Ordinary filesystem filename resolution applies; catalog performs no
symlink checks or target-containment checks.

TemporaryName comes from leftovers(). FileName rejects recognized staging
forms. Temporary opens accept no write option; all mutation methods refuse
read-only access. Missing names raise files::NotFound. Other provider failures,
including compound creation errors, propagate unchanged. Catalog deletes nothing.

## Catalog use

- **CAT-41:** scan calls physical(TemporaryName) to recognize actual staging
  aliases. The intended final name alone never proves identity. Scan reads no
  temporary contents and admits no temporary entries as members.
- **CAT-65:** explicit leftovers_of administration opens temporary entries
  read-only and reads only their bounded common envelope to prove database,
  unit, ancestry and canonical target. The caller supplies writer exclusion
  and creator quiescence. Unknown, truncated or conflicting ownership remains
  unclaimed.

Catalog uses the public Files boundary throughout. Its tests do not use Files
private name encoders; native external-state fixtures use a temporary name
previously observed through the public API.

## Portability fixes completed as catalog work

The earlier hexadecimal temporary-name representation expanded a valid
98-character catalog segment name to 440 native characters on Windows.
A maximum 157-character catalog name expanded to 362 on POSIX. These exceed
ordinary filename-component limits independently of total path limits.

New attempts use Files' version-two staging spelling: a fixed prefix and
32-lowercase-hex-digit attempt token followed by the literal native target.
The overhead is 48 native characters on every platform. Catalog's maximum
157-character basename therefore stages in 205 characters. No catalog name
was shortened and no test was skipped. Native component limits still apply
for names outside catalog's selected domain. Version-one leftovers remain
recognized and decoded for compatibility.

Windows additionally uses extended-length absolute paths internally, preserving
native filename components while avoiding the legacy full-path limit. The
change is confined to its OS backend. An already present publication destination
is reported as name_taken even when it is a hard link of the candidate;
MoveFileEx without replacement remains the atomic guard against a different
file winning between the observation and publication.

## Validation responsibilities

Files fixtures cover native/memory long-name creation, temporary identity,
read-only inspection, literal/native Unicode round trips, old staging-form
recognition, malformed near matches and no-replace publication. Catalog's
unchanged regression cases cover ordinary and maximum canonical segment names,
staging aliases, unrelated leftovers, conservative ownership and byte-read bounds.

The earlier missing operations and staging expansion issue no longer need a
separate Files agent. Any subsequent integration fix remains part of catalog
work under the user's updated scope.
