# Common-header golden byte examples

16 November 2026. Codec-only examples for the selected version-one layout.
These bytes were calculated independently with a bitwise CRC-32C calculation
checked against the standard 123456789 checksum e3069283. They are data for
review and are now asserted by catalog's golden-vector tests. These synthetic
fixtures do not establish compatibility with actual journal/mapped private formats.

Both examples use kind version 1.0, envelope version 1.0, and eight zero
bytes as a **synthetic** kind header. A fixture registry/reader must explicitly
accept that synthetic header; it is not a valid journal or mapped private
format. Production owners supply their own actual header bytes and bounds.

- Database: 00112233-4455-6677-8899-aabbccddeeff.
- File: 10213243-5465-7687-98a9-bacbdcedfe0f (same value in independent examples).
- Root unit equals database, deliberately.
- Child unit: 11112222-3333-4444-5555-666677778888.
- Working set: fedcba98-7654-3210-ffff-eeeeccccaaaa; segment number 7.

## Root journal

Common bytes: 104; total/body offset: 112; CRC offset: 100;
CRC-32C: `84e81093`. Offsets below are hexadecimal.

```text
0000  89 47 59 4c 0d 0a 1a 0a 6a 6f 75 72 6e 61 6c 20
0010  00 01 00 00 00 00 00 70 00 00 00 68 00 01 00 00
0020  00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff
0030  10 21 32 43 54 65 76 87 98 a9 ba cb dc ed fe 0f
0040  00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff
0050  00 01 00 00 00 00 00 00 00 00 00 00 00 00 00 00
0060  00 00 00 00 84 e8 10 93 00 00 00 00 00 00 00 00
```

## Child segment

Common bytes: 144; total/body offset: 152; CRC offset: 140;
CRC-32C: `cfadaa09`. Offsets below are hexadecimal.

```text
0000  89 47 59 4c 0d 0a 1a 0a 73 65 67 6d 65 6e 74 20
0010  00 01 00 00 00 00 00 98 00 00 00 90 00 01 00 00
0020  00 11 22 33 44 55 66 77 88 99 aa bb cc dd ee ff
0030  10 21 32 43 54 65 76 87 98 a9 ba cb dc ed fe 0f
0040  11 11 22 22 33 33 44 44 55 55 66 66 77 77 88 88
0050  00 04 00 18 00 00 00 01 00 00 00 00 00 00 00 00
0060  fe dc ba 98 76 54 32 10 ff ff ee ee cc cc aa aa
0070  00 00 00 00 00 00 00 07 00 11 22 33 44 55 66 77
0080  88 99 aa bb cc dd ee ff 00 00 00 00 cf ad aa 09
0090  00 00 00 00 00 00 00 00
```

The final eight zero bytes belong to the synthetic kind header and are
outside the common CRC. Altering those bytes alone must not change the
common checksum result; the kind reader independently validates them.
Alter any common field without updating the common CRC to obtain a
bad_checksum fixture, unless an earlier validation stage wins. In
particular, an unsupported major wins over that checksum failure.
