# 0014 · TOML preferences and themes, SQLite playback state

Accepted 2026-12-30

People edit colors and shortcuts by hand. A film path, on the other hand,
can contain bytes that TOML cannot represent. Bobine keeps preferences and
themes in UTF-8 TOML and stores paths as SQLite blobs.

One scoped `PoolTasks` worker opens and owns the `BobineStore` before the
first probe. It also writes preferences. The UI captures edits in input
order, including the folder selected when the command ran. It submits
batches without waiting for disk I/O. The request and reply channels each
hold eight batches. While all eight are outstanding the UI retains new
edits for the next submission. Only startup, file opens and shutdown wait
for storage. Shutdown finishes pending edits, closes the request channel
and joins the worker. A slow disk can therefore delay reopening or exit.

On Linux we obtain the opened parent directory's path from `/proc/self/fd`
and append the original filename bytes. This keeps relative paths unique
even under a non-UTF-8 working directory and lets the kernel resolve
symlinks before `..`. An unresolved path cannot become a persistent key.

Profile directories use `0700`, including existing directories. Files use
`0600` from creation. A filesystem layer narrows the staging file mode
requested by Blood's `write_atomic_os`. We create or tighten the database
before opening it because `bsqlite` derives sidecar modes from that file.
An insecure data directory that cannot be tightened forces an in-memory
store. Private playback skips both profile files and uses the same schema
in memory. Storage failures reach stderr, a visible banner and the live
region without disclosing media paths.

File choices take precedence over the nearest marked series folder, then
global preferences. A missing track falls back for that open. Only an
explicit choice changes the stored language. A subtitle delay belongs to
a file and a track key.

Command-line appearance overrides last for one run. The player keeps the
saved values separately so rebinding a key cannot make a temporary theme
permanent. Preference edits preserve comments and replace the file
atomically. Malformed input stays available for repair.
