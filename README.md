# gyldan-catalog

Selected API and common header format, before implementation:

- [API contract](dev-docs/API.md): generic files binding, bounded kind readers,
  immutable inventory, selection/lookup, naming and staged creation.
- [Common header](dev-docs/COMMON_HEADER.md): exact version-one wire offsets,
  lengths, CRC-32C domain, roles, ancestry and validation precedence.
- [Byte examples](dev-docs/HEADER_EXAMPLES.md): independently calculated codec
  fixtures, with synthetic kind headers rather than private owner formats.
- [Requirements](dev-docs/REQUIREMENTS.md) and [design](dev-docs/DESIGN.md).

Production dependencies are gyldan-base and gyldan-files. No OS-specific code,
journal replay, mapping, repair or file deletion belongs here. The macOS
scratch probes supplied discriminator and staging/naming references; their
old layouts and side-file inventory are not a catalog implementation.

This member currently contains documentation, not a C++ library. No provider
changes or passing codec/consumer tests are claimed by API/layout selection.
