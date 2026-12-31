# DraftScope *(Working Title)*

> **Status:** Milestone 2 Complete — TXT/MD/DOCX ingestion, core stats, close-proximity repetition (`repetition-v2`), dialogue span state machine (`dialogue-v1`), readability metrics (`readability-v1`), headless CLI, Svelte 5 desktop inspector, and 4-fixture golden-output CTest suite. Milestone 3 upcoming.

A locally deployed, privacy-preserving manuscript analytics application for fiction writers. It measures objective properties of prose, surfaces reproducible linguistic patterns, and lets writers inspect every finding in its original context—without cloud services, accounts, or LLM-based counting.

---

## Non-Negotiable Principles

* **Local-First & Offline-Capable:** All ingestion, analysis, storage, and export run strictly on the user's machine. Zero network calls, telemetry, accounts, or subscriptions.
* **Deterministic by Default:** Identical text, configuration, rules, and software version always produce identical outputs. Statistical counting and linguistic detection are never delegated to an LLM.
* **Non-Destructive:** Source manuscripts are read-only and never modified.
* **Explainable & Transparent:** Every flagged item shows how it was detected, exposes its underlying inputs, and labels ambiguous cases as uncertain rather than guessing silently.

---

## Intended Users & Core Workflows

Designed for individual fiction writers revising short stories or novels on a personal computer:

1. Inspect manuscript-wide and chapter-level statistical profiles.
2. Separate globally frequent words from close-proximity echoes and repeated phrases.
3. Track sentence length, paragraph rhythm, and dialogue distribution across the draft.
4. Locate style patterns (adverbs, filler words, dialogue tags, repeated openers, passive-voice indicators) in their original passages.
5. Compare chapters and spot structural drift across rolling windows.
6. Export machine-readable JSON reports for personal tracking or optional external analysis.

---

## Architecture & Tech Stack

The project is split into a **headless C++ core engine** and thin presentation layers:

* **Core Engine (`src/core`):** C++20 with minimal, vendored header-only / single-file dependencies. Includes a custom lightweight Averaged Perceptron POS tagger backed by compiled local lexicon weights (`assets/`).
* **CLI (`src/cli`):** Headless batch runner for automated analysis, CI golden-output regression testing, and JSON export.
* **Desktop UI (`src/app` + `frontend`):** Native desktop wrapper via `webview::webview` hosting a Svelte frontend for fast prose inspection, overlapping inline highlights, and charts.
* **Offline Assets (`assets/`):** Version-locked SQLite lexicon database and binary perceptron weights bundled locally.

### Repository Layout

```text
.
├── AGENTS.md             # Engineering invariants & contributor/agent guide
├── CMakeLists.txt
├── assets/               # Planned (M3): compiled SQLite lexicon DB + perceptron weights
├── frontend/             # Svelte 5 + Vite + Tailwind v4 app (built into frontend/dist/index.html)
├── include/
│   ├── 3rdparty/         # Vendored single-file / header-only deps (CLI11, fmt, json, utf8, PFD, etc.)
│   └── core/             # Public C++20 data model & Engine API
├── src/
│   ├── core/             # Ingestion, structure, tokenizer, stats, analyzers, JSON export
│   ├── cli/              # Headless CLI entry point (draftscope_cli)
│   └── app/              # webview::webview bridge, PFD file dialog wrapper, UI host (draftscope_app)
└── tests/
    ├── unit_tests.cpp    # Deterministic core unit tests
    ├── golden_test.cpp   # Byte-identical CLI golden-output regression test
    ├── fixtures/         # Fixed sample manuscripts
    └── golden/           # Committed .golden.json snapshots
```

### Building, Running & Testing

**1. Frontend (check & single-file bundle)**

```powershell
cd frontend
npm install
npm run check
npm run build
```

This produces `frontend/dist/index.html`, which CMake copies to `ui/index.html` alongside `draftscope_app`.

**2. C++ Core, CLI, Desktop App & Tests**

```powershell
cmake -B build
cmake --build build --config Debug
```

**3. Automated Tests**

```powershell
ctest --test-dir build -C Debug --output-on-failure
```

Runs `draftscope_unit_tests` and `draftscope_golden_tests` (asserting byte-identical JSON output across all fixtures plus CRLF-vs-LF invariance).

**4. Running**

```powershell
# Headless CLI
.\build\Debug\draftscope_cli.exe version
.\build\Debug\draftscope_cli.exe analyze tests\fixtures\01_plain_prose.txt --pretty

# Desktop app (bundled single-file UI)
.\build\Debug\draftscope_app.exe

# Desktop app (dev mode with Vite HMR)
# In terminal 1: cd frontend; npm run dev
# In terminal 2:
.\build\Debug\draftscope_app.exe --dev
```

---

## MVP Functional Specifications

### 1. Document Ingestion & Structure
* Import **TXT, Markdown, and DOCX** while leaving source files untouched.
* Produce an immutable internal representation with stable **chapter, paragraph, sentence, and character-offset** references.
* Auto-detect chapter boundaries with manual override controls for ambiguous manuscripts.
* Robustly handle Unicode, curly/straight quotation marks, ellipses, em-dashes, and standard manuscript formatting.
* Surface warnings for unsupported or ambiguous constructs rather than silently dropping text.

### 2. Core Statistics
* Total word, sentence, paragraph, and chapter counts.
* Case-normalized word frequencies with configurable stop-word filtering.
* Unique-word counts alongside length-normalized vocabulary diversity metrics (e.g., MATTR / MTLD).
* Sentence and paragraph length distributions: mean, median, standard deviation, percentiles, and outliers.
* Chapter-level breakdowns, normalized rates (occurrences per 1,000 words), and configurable rolling-window metrics.

### 3. Repetition Analysis
* Explicitly distinguish **global high frequency** from **close-proximity repetition**.
* Detect repeated words within configurable proximity windows.
* Detect repeated phrases via configurable n-grams (initially 2–6 words).
* Identify adjacent-sentence and nearby-paragraph echoes.
* Highlight all occurrences in context with exclusion lists and intentional-repetition overrides.

### 4. Dialogue Analysis
* Identify quoted dialogue spans and compute dialogue word counts and percentages (overall, per chapter, and rolling window).
* Detect common dialogue attribution verbs and report frequency distributions.
* Flag adverbs associated with dialogue attribution where detectable.
* Explicitly mark unconventional or ambiguous dialogue formatting (e.g., unclosed quotes, multi-paragraph speech edge cases) as uncertain.

### 5. Linguistic & Style Indicators
* Detect adverbs via the local Averaged Perceptron POS tagger (with documented accuracy boundaries).
* Flag configurable filler words and redundant phrase lists.
* Analyze sentence starters, including repeated opening words and pronouns.
* Provide passive-voice **indicators** (explicitly distinguished from verified grammatical parsing).
* All rule sets are configurable, inspectable, and independently unit-tested.

### 6. Readability
* Compute established readability formulas, starting with **Flesch Reading Ease** and **Flesch-Kincaid Grade Level** (manuscript-wide and per chapter).
* Report raw underlying inputs (average sentence length, syllable counts).
* Clearly frame readability scores as proxies for textual complexity, not literary quality.

### 7. Export
* Export full metrics, span annotations, rule versions, and configuration metadata as deterministic, machine-readable **JSON**.

---

## Testing & Determinism Guarantees

* **Golden-Output Tests (`tests/`):** Fixed fixture manuscripts assert byte-identical JSON output across platforms and compiler versions.
* **Pinned Rules & Models:** Exported reports stamp the engine version, rule set hash, and lexicon/perceptron weight version used to produce them.

---

## Planned & Exploratory Features (Post-MVP)

* **Local Lexicon & Reference:** Embedded SQLite **WordNet + Wiktionary** database for offline definitions, synonyms, and lemma-aware repetition detection.
* **Writer-Assisting Linguistic Checks:** Verb conjugation lookup and narrative tense-drift detection (automatically exempting quoted dialogue).
* **Semantic Similarity (Opt-In):** Small local quantized embedding model (deterministic CPU inference) to catch semantic repetition missed by exact n-grams.
* **Editor Integration:** Optional thin VS Code extension consuming the headless core engine's diagnostics.