# Recovery

Neatpad checkpoints unsaved documents under
`%LOCALAPPDATA%\Neatpad\Recovery\{document-guid}`. It waits about 1.5 seconds
after editing, or checkpoints after 10 seconds of continuous typing. The
one-second application timer makes these intervals approximate. A crash can
lose edits made since the last completed checkpoint.

An ordinary launch without a filename restores the newest abandoned dirty
document. A filename on the command line takes precedence; existing recovery
stores remain for a later ordinary launch. Each running instance holds an
exclusive `lock` file, so another instance skips its store. Other abandoned
documents remain available for subsequent launches.

The notification bar says that unsaved changes were recovered. Named files
offer **Revert to saved**, through the existing discard confirmation. Untitled
documents offer **Discard recovered document**, through New's Save/Discard/Cancel
prompt. Dismissing the bar keeps the recovered document. If the saved file is
missing or cannot be opened, the recovered text stays open.

Closing with unsaved work checkpoints the final edit immediately and keeps the
session, without prompting. A flushed `session` marker distinguishes this from
an abandoned crash checkpoint; reopening shows **Previous session restored**.
The marker is removed when a session is adopted. Exit waits for both checkpoint
and marker success. On failure, the existing Save/Discard/Cancel prompt is used;
Cancel keeps the document open.

Saving marks the store clean. Opening another document, choosing New or reverting
still uses the existing save/discard confirmation. Those actions, or closing a
saved document, retire its store. Blob files stay alive until their restored
document releases them. Corrupt stores are left in place;
Neatpad reports that recovery failed. Checkpoint write failures are reported and
retried, with a five-second backoff. Referenced originals must still match their
recorded length, creation time, last-write time, volume and file ID. Access time
is deliberately ignored. A mismatch leaves the store untouched.

## Application boundary

`src/Neatpad/Recovery.c` is compiled as C. Its only storage calls use the public
TextView messages; `TEXTVIEWRECOVERY.preserveSources` requests save-time base
retention. C++ codec types are confined to TextView. Controller tests compile the
same C source against a minimal hidden-window host, with a temporary root in
place of the user's actual recovery directory.

## Sequence boundary

Only two public methods were added to `sequence`:

```cpp
bool save_state(state_writer &out) const;
bool load_state(state_reader &in);
```

Their definitions, format and I/O live in `sequence_state.cpp`. Existing editing,
indexing, grouping, undo and redo implementations are unchanged. No persistent
members were added to `sequence`. Call between completed groups, on the owning
thread. A failed sequence load leaves the destination unchanged.

Reader/writer objects name a private directory belonging to one document
incarnation or its restored continuation. Start a new directory after init,
open or clear. Keep it until all restored sequences have been destroyed. The
codec assumes a single writer; the application supplies the exclusive lease.

Document encoding/BOM metadata and view filename, line format, caret, selection
anchor and top-line byte positions form an opaque context committed in the same
manifest. Filtered views checkpoint their whole source document; recovery opens
the whole document at the beginning. Transient highlighting/filtering and edit
coalescing are reset. Existing undo groups and redo records are retained.

Derived line/character indexes, prefix caches and layout buffers are rebuilt.
The restored view validates a new document before adopting it. Ordinary file
opening also now validates the new document before replacing the current one,
so a failed revert cannot clear the recovered text.

## Binary format, version 1

No native structures, pointers, `size_t` or JSON are written. Integers are
unsigned little-endian. IDs and offsets are 64-bit; IDs are checked against the
host's representable limits. Unknown versions or flags are rejected.

Each directory contains `state.bin`, raw `buffer-N.bin` modify-buffer blobs,
optional retained `base-N.bin` files, and the application's `lock`, optional
`clean` marker and optional `session` marker. Original files are referenced by absolute UTF-8 path; their
contents are not copied by a checkpoint. Small originals read into memory are
matched to their source once before publishing their reference.

`state.bin` begins with this 32-byte header:

| Field | Bytes |
| --- | ---: |
| Magic `NPSEQST\0` | 8 |
| Version, currently 1 | 4 |
| Header size, currently 32 | 4 |
| Payload byte length | 8 |
| CRC-32 of the payload | 4 |
| Reserved flags, zero | 4 |

The payload contains these records, in order:

| Record | Fields | Bytes each |
| --- | --- | ---: |
| Sequence | scan mode u32; flags u32; text length, current group, saved group, buffer/span/undo/redo counts u64 | 64 |
| Buffers | zero-based ID/committed length u64; read-only flag/source kind u32; creation time/write time/volume ID/file ID/path length u64; UTF-8 path bytes | 64 + path |
| Spans | ID, buffer ID, offset, length, previous ID, next ID, all u64 | 48 |
| Undo, then redo | first/last span ID, previous sequence length, change index/length, group ID u64; action/flags u32 | 56 |
| Context | byte length u64, followed by opaque bytes | variable |

Span ID zero means null; head and tail have IDs 1 and 2. Their buffer ID is
`UINT64_MAX`. History stacks run bottom to top. History flags encode boundary
anchors (bit 0) and quick-save eligibility (bit 1). Sequence flag bit 0 is
quick-save eligibility. Context is limited to 64 KiB; metadata to 256 MiB.

Loading validates lengths, enums, counts, ranges, span ownership and reciprocal
links. It simulates both history directions before constructing the owning
pointer graph. CRC covers metadata/context. Raw blob contents are checked for
required length, not checksummed.

## Commit sequence

1. Record and validate original-file references. Persist only in-memory modify
   buffers, appending bytes beyond their previously committed prefixes.
2. Flush and commit changed blob files.
3. Write and flush a temporary manifest through `SaveFile`, then replace
   `state.bin` atomically.
4. Remove the application's clean marker after successful publication.

An interrupted append leaves an unused suffix. The old manifest still names
only its committed prefixes; the next writer overwrites that suffix. Committed
prefixes are never rewritten. Restored buffers remain file-backed, with a fresh
modify buffer for further edits. Metadata is rewritten each checkpoint.

Before an ordinary Save replaces the original file, `preserve_sources()`
retains any referenced bases so undo can still recover deleted original bytes.
It creates a hard link under the recovery directory where supported. Across
volumes or without hard-link support, it copies that base at save time. It then
publishes the retained file reference atomically. Later checkpoints keep using
that stable base. Encoding/line-format conversions already clear history and
start a new recovery store.

Checkpointing is synchronous because `sequence` is not thread-safe. Its cost
scales with new modify-buffer data and span/history metadata, rather than the
original file's size. Large pastes and very long histories can still take time.
Save-time base preservation can require a full copy when hard links cannot be
used. This is process-crash recovery using the existing atomic-file writer; it
does not promise protection against storage corruption or every power-loss case.
On non-Windows builds the available file metadata is platform-specific; the
Windows implementation records creation time and last-write time explicitly.
