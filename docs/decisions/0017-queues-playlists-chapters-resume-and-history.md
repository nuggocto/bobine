# 0017: Queues, playlists, chapters, resume prompts, and history

## Context

Bobine already opened single local Matroska and MP4 files, tracked per-series language preferences and per-track subtitle delays in SQLite (`bobine.sqlite`), and supported dialogue study loops. Users still needed multi-file queues, natural episode ordering, versioned playlists with lossless raw path bytes, container chapter navigation, resume prompts guarded by file identity, history controls, and strict in-memory private playback.

## Decision

### Queue state and versioned playlists

- `queue/natural.blood` provides `natural_cmp_bytes`, comparing ASCII digit runs numerically and deferring leading-zero padding until all numeric components match.
- `queue/queue.blood` holds `QueueState` in memory with a ceiling of `10_000` items. Marking a folder as a series populates sibling media files via `DirReader` in natural order unless `manual_override` is set.
- `queue/playlist.blood` reads and writes versioned TOML playlists (`format = "bobine-playlist"`, `version = 1`) storing raw `path_hex` bytes alongside display text, enforcing `MAX_PLAYLIST_ENTRIES = 10_000`, `MAX_PLAYLIST_DEPTH = 8`, `MAX_PLAYLIST_BYTES = 4_194_304`, regular-file checks, and cycle detection by resolved `FileId`.
- Multi-operand CLI playback populates `QueueState` and starts at item 0. `--playlist <path>` loads a playlist upfront and fails with exit code 1 on invalid, cyclic, oversized, or non-regular inputs. `--no-resume` skips the resume prompt; `--auto-advance` enables natural-EOF advancement on startup.

### Chapters

- `demux/mkv/chapters.blood` parses Matroska `Chapters` / `EditionEntry` / `ChapterAtom` elements, suppressing hidden editions and atoms while keeping source order for ties.
- `demux/mp4/chapters.blood` parses MP4 `udta`/`chpl` chapter lists.
- `ContainerInfo.chapters` carries sorted chapters onto `PlayerFilm` and `PlayerState`, backing `NextChapter`, `PrevChapter`, and the `ChaptersPanel` modal.

### File identity, resume prompts, and history

- `storage/store.blood` defines `FileIdentity { dev, ino, size, mtime_ns }`. `player_probe_film` calls `FileIdentity.from_opened(file)` before moving the descriptor into `MediaReader`; `player_read_film_settings` falls back to `file_identity_os(path)` when no pre-captured identity is present.
- `storage/sqlite_store.blood` upgrades `bobine.sqlite` to `user_version = 2`, adding `series.auto_advance`, `resume_points`, `history`, and `recent_searches`. Resume lookups match `(file_key, dev, ino, size, mtime_ns)` and return `.None` on any mismatch.
- `player_storage_worker` owns all writes off the UI thread and stamps records with `std.time.wall_ns() / 1_000_000_000` via `std.sys.Clock` when the edit leaves `now_unix_s` unset.
- Reopening a file with a matching non-zero resume point (not right at EOF, and not under `--private` or `--no-resume`) presents `ResumePrompt` ("Resume at HH:MM:SS" / "Start over"). Natural EOF resets the resume point to `0` so finished films do not prompt at the credits.
- `ForgetCurrentFile` and `ClearHistory` both require `ConfirmDialog` confirmation. `forget_file` removes resume, history, bookmarks, delays, and per-file languages without touching media on disk. `clear_history` clears history, resume points, and recent searches while preserving bookmarks and saved playlists.
- Under `--private`, the worker opens an in-memory SQLite database before any file is opened, skips resume prompts, leaves existing on-disk records untouched, and requires an explicit destination plus confirmation before writing a playlist file.

### Auto-advance, UI, and focus priority

- Queue auto-advance triggers exclusively on natural EOF (`finish_drain` transitioning to `.Ended`), never on seek, cancel, probe failure, or close. Opening failures during auto-advance consume the failing item via `mark_deleted_skip` and continue to the next valid entry.
- `SeriesPrefs.auto_advance` is preserved when saving language choices, and language choices are preserved when toggling `auto_advance`.
- `OverlayStack` orders `Esc` dismissal as: `ShortcutCapture -> ConfirmDialog -> ResumePrompt -> Menu -> Palette -> FileBrowser -> QueuePanel -> ChaptersPanel -> HistoryPanel -> DialoguePanel -> Fullscreen`.
- All new modals (`ResumePrompt`, `ConfirmDialog`, `QueuePanel`, `ChaptersPanel`, `HistoryPanel`) reuse the flat `ThemeSpec` tokens, respect `player_modal_vp_h(state)` for `storage-notice` top padding, suppress key repeats on modal action buttons, and carry `Scene.a11y` labels.

## Trade-offs

- Adding `std.sys.Clock` to `player_storage_worker` and `run_player_fake_headless` required adding `std.sys.Clock.Live` to headless test `provide` blocks, but keeps wall-clock stamping explicit and deterministic-simulation friendly rather than ambiently reaching the host clock.
- Existing `PLAYER_COMMAND_STRIDE = 64` accommodates all 51 commands (`0..=50`) with room to spare without changing palette row-key encoding.
- Saving a cleared resume point as `position_ns = 0` on natural EOF reuses the existing `save_resume_point` API and is uniformly ignored by `player_should_offer_resume`.

## Consequences

- `blood lint` reports 0 findings and `blood lint --dead` reports 0 dead definitions across the package.
- End-to-end coverage in `pipeline/player/player_queue_tests.blood` exercises natural series ordering, subtitle delay isolation across episodes, resume accept vs. start-over, file-identity mismatch, non-UTF-8 playlists, `--private` confirmation and zero disk writes, missing-item skipping, chapters, `ForgetCurrentFile`, `ClearHistory`, `Esc` priority, and responsive layout/contrast across `320×180`, `640×360`, and `960×540` in Dark, Light, and High Contrast themes.
