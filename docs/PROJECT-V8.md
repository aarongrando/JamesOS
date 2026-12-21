# Compact project backups

The default save format is FMP1 v7. Reading a project never opts in to v8.
The compact format removes a duplicate of the current pattern. The amount of
space saved depends on the pattern.

Keep an original backup before converting. Older firmware cannot read v8.
On an instrument with two generations of a slot it may select the older
readable copy. Back up the newest project before going back to older firmware.

## Offline conversion

With a version of the JamesOS CLI that supports project conversion, inspect
the original and write a separate file.

```sh
jamesos decode original.jproject
jamesos project convert original.jproject --to v7 --out copy.jproject
```

Use `--to v8` to request compact output. For raw PSC3 input supply a name
with `--name "MY SONG"`. A compressed payload must fit in 3,584 bytes and
inactive patterns must fit in 4,096 bytes. A compact project can exceed the
slot limit after expansion to v7. In that case keep the compact backup.
To make a smaller v7 copy, remove unwanted material from a separate copy.
Changing the envelope to v7 alone cannot make new instrument features
available in older firmware.

## Encoding

The outer PSC3 codec, 24-byte FMP1 header, 272-byte song arrangement and
pattern records use the same layout as v7. Set the envelope version to 8 and
the little-endian session length at offset 20 to 576. The session contains
the JSES prefix through its fifth section header, including the original
full session and section lengths. The five sections in order have lengths
20, 32, 448, 44 and 3,008. The arrangement starts at offset 600. The CRC
covers the stored envelope with the checksum field zeroed.

Decode the active pattern and reconstruct the omitted 3,008 bytes before
validating the complete session. Compact output requires canonical JSES
versions 17 through 23 and an exact match for every reconstructed byte.
A mismatch makes the original ineligible for compact conversion.

The C interface returns the input envelope version in
`fm1_project_work.decoded_version` after successful decode.
Use `fm1_project_source_init_version` with explicit version 7 or 8 and
`fm1_codec_source_encode` with the slot capacity to produce a backup.
Check the return value before writing a file. `FM1_CODEC_FULL` reports
the size required and leaves the destination untouched.

## Instrument writes

Compact writes and compact imports are disabled in normal firmware.
Enabling them requires both a build with `FM1_PROJECT_COMPACT_WRITES=1`
and an explicit `fm1_fixed_runtime_set_write_version(runtime, 8)`.
The preference applies to SAVE and working copies until changed or restarted.
A v8 project too large for v7 needs this preference for working saves.
Raw export preserves the original payload.
