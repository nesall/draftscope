# AGENTS.md

Engineering invariants, conventions, and verification commands for **DraftScope**. Keep changes minimal, deterministic, and aligned with the rules below.

---

## Non-Negotiable Principles

- **Local-First & Offline:** All ingestion, analysis, storage, and export run strictly on the user's machine. Zero network calls, telemetry, or accounts.
- **Deterministic by Default:** Identical text, config, rules, and engine version must produce **byte-identical** JSON output. Never delegate counting or linguistic detection to an LLM.
- **Non-Destructive:** Source manuscripts are read-only and never modified.
- **Explainable & Transparent:** Every finding exposes its underlying rule inputs and counts; ambiguous cases are flagged as uncertain rather than guessed silently.

---

## Architecture & Directory Ownership

- `include/core/` — Public C++20 headers (`types.h`, `document.h`, `analysis.h`, `engine.h`).
- `src/core/` — Headless engine implementation (`ingest.cpp`, `docx_ingest.cpp`, `structure.cpp`, `stats.cpp`, `utf8_utils.*`, `stopwords.h`, `engine.cpp`, `analyzers/`). No UI or platform-dialog dependencies.
- `src/cli/` — Headless CLI (`draftscope_cli`) using `CLI11.hpp`.
- `src/app/` — Desktop host (`draftscope_app`): `webview::webview` setup, `AppBridge` async worker queue, and thin `file_dialog.*` wrapper.
- `frontend/` — Svelte 5 + TypeScript + Vite 8 + Tailwind CSS v4 inspector built into a single file (`frontend/dist/index.html`).
- `include/3rdparty/` — Vendored headers (`CLI11.hpp`, `fmt/`, `nlohmann/json.hpp`, `utf8.h`, `portable-file-dialogs.h`, `subprocess.h`, `base64.h`). Leave vendored headers unmodified.
- `tests/` — `unit_tests.cpp`, `golden_test.cpp`, fixed `fixtures/`, and committed byte-exact `golden/*.golden.json` snapshots.

---

## Core Engine Invariants

1. **Canonical Normalized Text:** `Document::text` always uses `\n` line endings with any leading UTF-8 BOM stripped (`UTF8_BOM_STRIPPED` warning). Invalid UTF-8 byte sequences are replaced with `U+FFFD` and recorded as `INVALID_UTF8` warnings with spans — never silently dropped.
2. **Triple-Offset `TextSpan`:** Every span stores half-open `[start, end)` offsets in UTF-8 bytes, Unicode code points, **and** UTF-16 code units (`byte_*`, `char_*`, `utf16_*`). Always compute spans via `core::OffsetIndex::make_span(...)` so C++ byte slicing and JavaScript `String.prototype.slice()` never drift (including on curly quotes, em-dashes, accents, and supplementary-plane emoji).
3. **Headings & Scene Breaks Preserved, Excluded from Prose Metrics:** Detected chapter headings (`is_heading = true`) and punctuation-only scene-break dividers (`is_scene_break = true`, e.g., `---`, `* * *`, `___`) stay in `Document::text` and `Document::paragraphs` so offsets stay exact, but are excluded from prose paragraph counts, sentence splitting, and proximity windows (headings receive `word_index = UINT32_MAX`). Zero-word sentences are never emitted.
4. **Determinism & `rules_hash`:**
   - Use `core::round_dp(v, 4)` for all serialized statistical floats.
   - Tie-break sorts deterministically (e.g., `top_words` by `(count DESC, word ASC)`; findings by `(byte_start, byte_end, kind, cluster_id)`).
   - Never rely on locale-dependent character classification or `std::tolower`; use helpers in `src/core/utf8_utils.*`.
   - Bump the relevant analyzer/rule version string in `compute_rules_hash()` (`src/core/engine.cpp`) whenever detection behavior changes (currently `structure-v2`, `repetition-v2`, `dialogue-v1`, `readability-v1`, `syllables-en-v1`, `stopwords-en-v1`, schema `1.1.0`).
5. **Repetition Subsumption (`repetition-v2`):** Phrase echoes run before word echoes. Shorter n-grams fully covered by an accepted longer phrase are pruned, and `word_echo` clusters whose occurrences are all contained inside a single accepted `phrase_echo` cluster are suppressed (always-on). Words with extra standalone occurrences outside that phrase cluster are kept, preserving real overlap signal.
6. **JSON Payload Hygiene:** Omit `document.tokens` unless `config.include_tokens` is `true` so WebView bridge payloads remain compact.

---

## C++20 / Windows / MSVC Conventions

- Build targets compile with MSVC `/W4 /utf-8 /fp:precise`. Keep project code **warning-free**. (Vendored `include/3rdparty/fmt/format.h` emits `C4702` under `/W4`; do not patch vendored headers.)
- Avoid implicit narrowing conversions and deprecated `std::filesystem::u8path` — use `Engine::path_from_utf8()` and `Engine::utf8_from_path()`.
- Isolate `#include "3rdparty/portable-file-dialogs.h"` strictly inside `src/app/file_dialog.cpp` (pass `""` as `default_path` to avoid PFD's Win32 buffer-length quirk and let the OS remember the last folder). Guard concurrent dialog launches via `AppBridge::dialog_open_`.
- On Windows, include `<windows.h>` with `WIN32_LEAN_AND_MEAN` **before** `"3rdparty/subprocess.h"` (required for `DWORD` in the vendored copy).
- Always open fixtures, CLI output files, and golden JSON files with `std::ios::binary` so Windows CRLF translation never corrupts byte-exact snapshots.
- On PowerShell 5.1, chain commands with `;` and check `$LASTEXITCODE` (do not use `&&` / `||`).

---

## Frontend Conventions (`frontend/`)

- Use Svelte 5 runes (`$state`, `$derived`, `$effect`). Do **not** use deprecated `{@const}` tags.
- Use interactive `<button>` elements (not `<mark role="button">`) for clickable inline highlights so `svelte-check` stays at **0 errors and 0 warnings**.
- Keep all native IPC inside `frontend/src/lib/bridge.ts` (`getVersion`, `openFileDialog`, `analyzeFile`, `analyzeText`) with TypeScript interfaces mirroring `include/core/` in `frontend/src/lib/types.ts`.
- Slice `document.text` exclusively using `utf16_start` / `utf16_end`, and route overlapping inline spans through `buildHighlightedSegments()` in `frontend/src/lib/highlight.ts`.
- After editing `frontend/`, always run `npm run check` and `npm run build` so `frontend/dist/index.html` is updated for CMake to copy to `build/<Config>/ui/index.html`.

---

## Build, Test & Golden Snapshot Workflow

```powershell
# 1. Frontend check & single-file bundle
Set-Location frontend; npm run check; if ($LASTEXITCODE -eq 0) { npm run build }

# 2. C++ configure & build (Debug)
cmake -B build; if ($LASTEXITCODE -eq 0) { cmake --build build --config Debug }

# 3. Unit + golden-output tests
ctest --test-dir build -C Debug --output-on-failure
```

**Updating golden snapshots:** Only regenerate `tests/golden/*.golden.json` after an intentional behavior/rule change (and after bumping the rule version in `compute_rules_hash` if applicable). Always inspect the diff before keeping them:

```powershell
.\build\Debug\draftscope_cli.exe analyze tests\fixtures\01_plain_prose.txt --pretty -o tests\golden\01_plain_prose.txt.golden.json
.\build\Debug\draftscope_cli.exe analyze tests\fixtures\02_markdown_chapters.md --pretty -o tests\golden\02_markdown_chapters.md.golden.json
.\build\Debug\draftscope_cli.exe analyze tests\fixtures\03_unicode_edge_cases.txt --pretty -o tests\golden\03_unicode_edge_cases.txt.golden.json
.\build\Debug\draftscope_cli.exe analyze tests\fixtures\04_sample_manuscript.docx --pretty -o tests\golden\04_sample_manuscript.docx.golden.json
```

---

## Milestone Context

- **Milestone 1 (Complete):** Canonical `Document`/`Span` model, TXT/MD ingestion, tokenizer/sentence splitter/chapter detector, core stats, close-proximity word & phrase repetition (`repetition-v2`), `draftscope_cli`, `draftscope_app` + PFD file picker, Svelte 5 inspector, unit + golden CTest suite.
- **Milestone 2 (Complete):** DOCX ingestion (`miniz` + `pugixml`, Word heading styles, tracked changes/table/part warnings), dialogue span state machine (`dialogue-v1`, multi-paragraph continuation, uncertainty flags, attribution verbs/adverbs, rolling windows), and readability metrics (`readability-v1`, `syllables-en-v1`, Flesch Reading Ease / Flesch-Kincaid Grade Level).
- **Milestone 3 (Planned):** Averaged Perceptron POS tagger (adverbs, passive-voice indicators) and embedded WordNet/Wiktionary SQLite lexicon.
