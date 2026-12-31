# Two-week daily-driver dogfooding log

Use this log during the two-week run where Bobine is the only player for
supported local files. Do not reach for mpv or VLC on a supported format. If
you hit a failure, record the exact command, file properties, and symptom so
it turns into a regression test or a fix.

Start date: `YYYY-MM-DD`
End date: `YYYY-MM-DD`
Host: `Arch Linux 7.3.10-arch1-1 x86_64`, Intel Core Ultra 9 288V, Hyprland Wayland + PipeWire-ALSA
Build: `blood build --opt 3 --lto thin` with LGPL FFmpeg `8.0.1` (`--ffmpeg-lib-dir` prefix)

## Daily checklist

Check off each scenario at least once during the two weeks (repeat as needed):

- [ ] Watch a full multi-episode series session with auto-advance, per-series
      language defaults, and per-episode subtitle delays.
- [ ] Reopen a film via the resume prompt ("Resume at HH:MM:SS" and "Start over").
- [ ] Search dialogue (`D`), replay lines (`R`), and loop a cue (`Loop ×2` / `Loop ∞`).
- [ ] Listen to a full album or multi-hour FLAC recording in compact music mode
      with cover art, pausing and seeking across tracks.
- [ ] Switch audio tracks and primary/secondary subtitles mid-playback.
- [ ] Toggle fullscreen (`F`), take a PNG screenshot, and verify the saved toast.
- [ ] Trigger physical lid-close suspend and resume while playing and while paused.
- [ ] Unplug and replug headphones during video playback (silent fallback) and
      audio-only playback (clean recovery and resume point preserved).
- [ ] Open a film with `--private` and confirm no history or resume point appears.
- [ ] Open a file with non-UTF-8 bytes in its name and verify resume and queue work.
- [ ] Check MPRIS2 media keys (play/pause, seek, next/previous, redaction in `--private`).
- [ ] Run on XWayland (`WAYLAND_DISPLAY=""`) at least once.
- [ ] Resize across monitor scales or move the window between displays while playing.
- [ ] Note any awkward shortcuts, contrast issues, or missing error text.

## Issue log

Add one row per failure or annoyance. Keep fixed items in the table with the
commit SHA or regression test path.

| Date | Area | File / format | Steps to reproduce | Expected | Actual | Fix / test | Status |
| --- | --- | --- | --- | --- | --- | --- | --- |
| | | | | | | | |

## Daily notes

Copy this block for each day you use Bobine.

### Day 1 — `YYYY-MM-DD`

- Files watched/listened:
- Suspend/resume checked: yes / no
- Headphones unplugged: yes / no
- Issues logged: none / see table above
- Reached for mpv or VLC on a supported file? no / yes (why: )

## Exit criteria

- Two full weeks completed without reaching for mpv or VLC on any supported file.
- Every logged failure in the supported set is fixed and covered by a regression test.
- Any newly found platform or Blood host limits are recorded in `COMPATIBILITY.md`
  and `docs/linux-host-gaps.md`.
