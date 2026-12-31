<script lang="ts">
  import { onMount } from 'svelte';
  import {
    analyzeFile,
    analyzeText,
    getVersion,
    isNativeBridge,
    openFileDialog,
  } from './lib/bridge';
  import InspectorPanel from './lib/components/InspectorPanel.svelte';
  import PassageViewer from './lib/components/PassageViewer.svelte';
  import { SAMPLE_MANUSCRIPT, SAMPLE_TITLE } from './lib/sample';
  import { createDefaultConfig, type AnalysisConfig, type AnalysisReport } from './lib/types';

  type SourceMode =
    | { kind: 'none' }
    | { kind: 'file'; path: string }
    | { kind: 'text'; text: string; name: string; format: string };

  let engineVersion = $state('…');
  let config: AnalysisConfig = $state(createDefaultConfig());
  let source: SourceMode = $state({ kind: 'none' });
  let report: AnalysisReport | null = $state(null);

  let loading = $state(false);
  let dialogOpen = $state(false);
  let errorMsg: string | null = $state(null);

  let activeTab: 'stats' | 'repetition' | 'dialogue' = $state('repetition');
  let showDialogue = $state(false);
  let selectedFindingId: string | null = $state(null);
  let scrollToChapterId: number | null = $state(null);

  let showPasteModal = $state(false);
  let pasteBuffer = $state('');

  const nativeAvailable = $derived(isNativeBridge());

  const selectedClusterId = $derived.by(() => {
    if (!report || !selectedFindingId) return null;
    const found = report.findings.find((f) => f.id === selectedFindingId);
    return found ? found.cluster_id : null;
  });

  onMount(async () => {
    try {
      const info = await getVersion();
      engineVersion = info.version;
    } catch {
      engineVersion = 'unknown';
    }
  });

  async function runAnalysis(target: SourceMode, cfg: AnalysisConfig) {
    if (target.kind === 'none') return;
    loading = true;
    errorMsg = null;
    try {
      const res =
        target.kind === 'file'
          ? await analyzeFile(target.path, cfg)
          : await analyzeText(target.text, target.name, target.format, cfg);
      report = res;
      if (
        selectedFindingId &&
        !res.findings.some((f) => f.id === selectedFindingId)
      ) {
        selectedFindingId = null;
      }
    } catch (err) {
      errorMsg = err instanceof Error ? err.message : String(err);
    } finally {
      loading = false;
    }
  }

  async function handleOpenFile() {
    if (dialogOpen) return;
    dialogOpen = true;
    errorMsg = null;
    try {
      const picked = await openFileDialog();
      if (!picked.cancelled && picked.path) {
        const nextSource: SourceMode = { kind: 'file', path: picked.path };
        source = nextSource;
        selectedFindingId = null;
        await runAnalysis(nextSource, config);
      }
    } catch (err) {
      errorMsg = err instanceof Error ? err.message : String(err);
    } finally {
      dialogOpen = false;
    }
  }

  async function handleLoadSample() {
    const nextSource: SourceMode = {
      kind: 'text',
      text: SAMPLE_MANUSCRIPT,
      name: SAMPLE_TITLE,
      format: 'txt',
    };
    source = nextSource;
    selectedFindingId = null;
    await runAnalysis(nextSource, config);
  }

  async function handleAnalyzePaste() {
    if (!pasteBuffer.trim()) {
      showPasteModal = false;
      return;
    }
    const nextSource: SourceMode = {
      kind: 'text',
      text: pasteBuffer,
      name: '<pasted>',
      format: 'inline',
    };
    source = nextSource;
    selectedFindingId = null;
    showPasteModal = false;
    await runAnalysis(nextSource, config);
  }

  async function handleSelectFinding(findingId: string) {
    selectedFindingId = findingId;
    const found = report?.findings.find((f) => f.id === findingId);
    if (found?.analyzer === 'dialogue') {
      activeTab = 'dialogue';
    } else {
      activeTab = 'repetition';
    }
  }

  async function handleExcludeWord(word: string) {
    const normalized = word.toLowerCase();
    if (!config.repetition.excluded_words.includes(normalized)) {
      config.repetition.excluded_words = [
        ...config.repetition.excluded_words,
        normalized,
      ];
      await runAnalysis(source, config);
    }
  }

  async function handleRemoveExcluded(word: string) {
    config.repetition.excluded_words = config.repetition.excluded_words.filter(
      (w) => w !== word,
    );
    await runAnalysis(source, config);
  }

  async function handleConfigChange() {
    await runAnalysis(source, config);
  }
</script>

<div
  class="flex h-screen w-screen flex-col overflow-hidden bg-slate-100 text-slate-900 dark:bg-slate-950 dark:text-slate-100"
>
  <!-- Top Toolbar -->
  <header
    class="shrink-0 border-b border-slate-200 bg-white px-4 py-2.5 dark:border-slate-800 dark:bg-slate-900"
  >
    <div class="flex flex-wrap items-center justify-between gap-3">
      <!-- Brand + primary actions -->
      <div class="flex items-center gap-2.5">
        <div class="flex items-baseline gap-2 pr-2">
          <h1 class="text-base font-bold tracking-tight text-slate-900 dark:text-white">
            DraftScope
          </h1>
          <span
            class="rounded bg-slate-100 px-1.5 py-0.5 font-mono text-[10px] font-medium text-slate-600 dark:bg-slate-800 dark:text-slate-300"
            title="Core engine version via get_version bridge call"
          >
            v{engineVersion}
          </span>
        </div>

        <button
          type="button"
          disabled={dialogOpen || !nativeAvailable}
          class="rounded-md bg-indigo-600 px-3 py-1.5 text-xs font-medium text-white shadow-xs transition-colors hover:bg-indigo-700 disabled:cursor-not-allowed disabled:opacity-50"
          title={nativeAvailable
            ? 'Open a .txt, .md, or .docx manuscript file'
            : 'Native file dialog requires the DraftScope desktop app'}
          onclick={handleOpenFile}
        >
          {dialogOpen ? 'Opening…' : 'Open File…'}
        </button>

        <button
          type="button"
          class="rounded-md border border-slate-300 bg-white px-3 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50 dark:border-slate-700 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700"
          onclick={() => {
            pasteBuffer = '';
            showPasteModal = true;
          }}
        >
          Paste Text
        </button>

        <button
          type="button"
          class="rounded-md border border-slate-300 bg-white px-3 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50 dark:border-slate-700 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700"
          onclick={handleLoadSample}
        >
          Load Sample
        </button>

        {#if report && report.document.chapters.length > 0}
          <select
            aria-label="Jump to chapter"
            class="ml-1 max-w-52 rounded-md border border-slate-300 bg-white px-2 py-1.5 text-xs text-slate-700 dark:border-slate-700 dark:bg-slate-800 dark:text-slate-200"
            onchange={(e) => {
              const val = Number((e.currentTarget as HTMLSelectElement).value);
              if (!Number.isNaN(val)) scrollToChapterId = val;
            }}
          >
            {#each report.document.chapters as ch (ch.id)}
              <option value={ch.id}>{ch.title}</option>
            {/each}
          </select>
        {/if}
      </div>

      <!-- Compact repetition controls -->
      <div class="flex flex-wrap items-center gap-3 text-xs text-slate-600 dark:text-slate-300">
        <label class="flex items-center gap-1.5">
          <span class="text-[11px] text-slate-500 dark:text-slate-400">Window</span>
          <input
            type="number"
            min="5"
            max="500"
            step="5"
            bind:value={config.repetition.proximity_window_words}
            onchange={handleConfigChange}
            class="w-14 rounded border border-slate-300 bg-white px-1.5 py-1 font-mono text-xs dark:border-slate-700 dark:bg-slate-800"
          />
        </label>

        <label class="flex items-center gap-1.5">
          <span class="text-[11px] text-slate-500 dark:text-slate-400">Min Len</span>
          <input
            type="number"
            min="2"
            max="12"
            bind:value={config.repetition.min_word_length}
            onchange={handleConfigChange}
            class="w-12 rounded border border-slate-300 bg-white px-1.5 py-1 font-mono text-xs dark:border-slate-700 dark:bg-slate-800"
          />
        </label>

        <label class="flex cursor-pointer items-center gap-1.5">
          <input
            type="checkbox"
            bind:checked={config.repetition.detect_phrases}
            onchange={handleConfigChange}
            class="rounded border-slate-300 text-indigo-600"
          />
          <span class="text-[11px]">Phrases</span>
        </label>

        {#if loading}
          <span class="text-[11px] font-medium text-indigo-600 dark:text-indigo-400">
            Analyzing…
          </span>
        {/if}
      </div>
    </div>

    {#if config.repetition.excluded_words.length > 0}
      <div class="mt-2 flex flex-wrap items-center gap-1.5 text-[11px]">
        <span class="text-slate-400">Excluded:</span>
        {#each config.repetition.excluded_words as word (word)}
          <span
            class="inline-flex items-center gap-1 rounded-full bg-slate-100 px-2 py-0.5 font-mono text-slate-700 dark:bg-slate-800 dark:text-slate-200"
          >
            {word}
            <button
              type="button"
              class="text-slate-400 hover:text-rose-600 dark:hover:text-rose-400"
              aria-label="Remove excluded word {word}"
              onclick={() => handleRemoveExcluded(word)}
            >
              ×
            </button>
          </span>
        {/each}
      </div>
    {/if}
  </header>

  {#if errorMsg}
    <div
      class="shrink-0 border-b border-rose-300 bg-rose-50 px-4 py-2 text-xs text-rose-800 dark:border-rose-800 dark:bg-rose-950/60 dark:text-rose-200"
    >
      <div class="flex items-center justify-between gap-2">
        <span><strong>Error:</strong> {errorMsg}</span>
        <button
          type="button"
          class="text-rose-600 hover:underline dark:text-rose-300"
          onclick={() => (errorMsg = null)}
        >
          Dismiss
        </button>
      </div>
    </div>
  {/if}

  <!-- Main Workspace -->
  <main class="min-h-0 flex-1">
    {#if report}
      <div class="grid h-full min-h-0 grid-cols-1 lg:grid-cols-[minmax(0,62%)_minmax(0,38%)]">
        <PassageViewer
          document={report.document}
          findings={report.findings}
          dialogueSpans={report.dialogue.spans}
          {showDialogue}
          {selectedFindingId}
          {selectedClusterId}
          {scrollToChapterId}
          onSelectFinding={handleSelectFinding}
          onToggleDialogue={() => (showDialogue = !showDialogue)}
          onScrollHandled={() => (scrollToChapterId = null)}
        />
        <InspectorPanel
          {report}
          {activeTab}
          {selectedFindingId}
          {selectedClusterId}
          onTabChange={(t) => (activeTab = t)}
          onSelectFinding={handleSelectFinding}
          onJumpChapter={(id) => (scrollToChapterId = id)}
          onExcludeWord={handleExcludeWord}
        />
      </div>
    {:else}
      <div class="flex h-full items-center justify-center p-8">
        <div
          class="max-w-md rounded-xl border border-slate-200 bg-white p-8 text-center shadow-xs dark:border-slate-800 dark:bg-slate-900"
        >
          <h2 class="text-lg font-semibold text-slate-900 dark:text-white">
            Inspect a Manuscript
          </h2>
          <p class="mt-2 text-sm leading-relaxed text-slate-500 dark:text-slate-400">
            Local, offline, deterministic prose analytics. Open a
            <code class="font-mono">.txt</code>,
            <code class="font-mono">.md</code>, or
            <code class="font-mono">.docx</code> file, paste a passage, or load the
            built-in sample to inspect statistics, repetition echoes, dialogue, and readability.
          </p>
          <div class="mt-5 flex flex-wrap justify-center gap-2.5">
            <button
              type="button"
              disabled={dialogOpen || !nativeAvailable}
              class="rounded-md bg-indigo-600 px-4 py-2 text-xs font-medium text-white hover:bg-indigo-700 disabled:cursor-not-allowed disabled:opacity-50"
              onclick={handleOpenFile}
            >
              Open File…
            </button>
            <button
              type="button"
              class="rounded-md border border-slate-300 bg-white px-4 py-2 text-xs font-medium text-slate-700 hover:bg-slate-50 dark:border-slate-700 dark:bg-slate-800 dark:text-slate-200 dark:hover:bg-slate-700"
              onclick={handleLoadSample}
            >
              Load Sample
            </button>
          </div>
          {#if !nativeAvailable}
            <p class="mt-4 text-[11px] text-amber-600 dark:text-amber-400">
              Running in browser preview mode (no native WebView bridge detected). Launch
              via <code>draftscope_app</code> for full C++ analysis.
            </p>
          {/if}
        </div>
      </div>
    {/if}
  </main>
</div>

<!-- Paste Text Modal -->
{#if showPasteModal}
  <div
    class="fixed inset-0 z-50 flex items-center justify-center bg-slate-950/50 p-4 backdrop-blur-[1px]"
    role="dialog"
    aria-modal="true"
    aria-label="Paste manuscript text"
  >
    <div
      class="flex w-full max-w-2xl flex-col gap-3 rounded-xl border border-slate-200 bg-white p-5 shadow-xl dark:border-slate-700 dark:bg-slate-900"
    >
      <div class="flex items-center justify-between">
        <h2 class="text-sm font-semibold text-slate-900 dark:text-white">
          Paste Manuscript Text
        </h2>
        <button
          type="button"
          class="text-xs text-slate-500 hover:text-slate-800 dark:text-slate-400 dark:hover:text-slate-200"
          onclick={() => (showPasteModal = false)}
        >
          Cancel
        </button>
      </div>
      <textarea
        bind:value={pasteBuffer}
        rows="12"
        placeholder="Paste plain text or Markdown here…"
        class="w-full rounded-md border border-slate-300 bg-slate-50 p-3 font-serif text-sm leading-relaxed text-slate-900 focus:border-indigo-500 focus:outline-none dark:border-slate-700 dark:bg-slate-950 dark:text-slate-100"
      ></textarea>
      <div class="flex justify-end gap-2">
        <button
          type="button"
          class="rounded-md border border-slate-300 px-3 py-1.5 text-xs font-medium text-slate-700 hover:bg-slate-50 dark:border-slate-700 dark:text-slate-200 dark:hover:bg-slate-800"
          onclick={() => (showPasteModal = false)}
        >
          Cancel
        </button>
        <button
          type="button"
          class="rounded-md bg-indigo-600 px-3.5 py-1.5 text-xs font-medium text-white hover:bg-indigo-700"
          onclick={handleAnalyzePaste}
        >
          Analyze
        </button>
      </div>
    </div>
  </div>
{/if}
