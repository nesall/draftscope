<script lang="ts">
  import type {
    AnalysisReport,
    Finding,
    RepetitionCluster,
  } from '../types';

  interface Props {
    report: AnalysisReport;
    activeTab: 'stats' | 'repetition' | 'dialogue';
    selectedFindingId: string | null;
    selectedClusterId: string | null;
    onTabChange: (tab: 'stats' | 'repetition' | 'dialogue') => void;
    onSelectFinding: (findingId: string) => void;
    onJumpChapter: (chapterId: number) => void;
    onExcludeWord: (word: string) => void;
  }

  let {
    report,
    activeTab,
    selectedFindingId,
    selectedClusterId,
    onTabChange,
    onSelectFinding,
    onJumpChapter,
    onExcludeWord,
  }: Props = $props();

  let repFilter: 'all' | 'word_echo' | 'phrase_echo' = $state('all');
  let dlgFilter: 'all' | 'dialogue_adverb' | 'dialogue_uncertain' = $state('all');

  const findingsById = $derived.by(() => {
    const map = new Map<string, Finding>();
    for (const f of report.findings) map.set(f.id, f);
    return map;
  });

  const selectedFinding = $derived(
    selectedFindingId ? findingsById.get(selectedFindingId) ?? null : null,
  );

  const filteredClusters = $derived.by(() => {
    const base =
      repFilter === 'all'
        ? report.repetition_clusters
        : report.repetition_clusters.filter((c) => c.kind === repFilter);
    return base.map((cluster) => ({
      ...cluster,
      isActive: selectedClusterId === cluster.cluster_id,
      occurrences: cluster.finding_ids
        .map((fid, idx) => {
          const finding = findingsById.get(fid);
          return finding ? { fid, idx, finding } : null;
        })
        .filter((x): x is { fid: string; idx: number; finding: Finding } => x !== null),
    }));
  });

  const wordClusterCount = $derived(
    report.repetition_clusters.filter((c) => c.kind === 'word_echo').length,
  );
  const phraseClusterCount = $derived(
    report.repetition_clusters.filter((c) => c.kind === 'phrase_echo').length,
  );

  const dialogueFindings = $derived(
    report.findings.filter((f) => f.analyzer === 'dialogue'),
  );
  const dialogueAdverbFindingsCount = $derived(
    dialogueFindings.filter((f) => f.kind === 'dialogue_adverb').length,
  );
  const dialogueUncertainFindingsCount = $derived(
    dialogueFindings.filter((f) => f.kind === 'dialogue_uncertain').length,
  );
  const filteredDialogueFindings = $derived.by(() => {
    if (dlgFilter === 'all') return dialogueFindings;
    return dialogueFindings.filter((f) => f.kind === dlgFilter);
  });

  const globalStats = $derived(report.stats.global);
  const sentDist = $derived(globalStats.sentence_length);
  const readability = $derived(report.stats.readability);
  const dialogue = $derived(report.dialogue);

  function fmtNum(v: number): string {
    return Number.isInteger(v) ? String(v) : v.toFixed(2).replace(/\.?0+$/, '');
  }

  function snippetFor(f: Finding): string {
    const raw = report.document.text.slice(f.span.utf16_start, f.span.utf16_end);
    return raw.length > 48 ? `${raw.slice(0, 48)}…` : raw;
  }

  function canExclude(c: RepetitionCluster): boolean {
    return c.kind === 'word_echo';
  }

  function freBand(score: number): string {
    if (score >= 90) return 'Very Easy';
    if (score >= 80) return 'Easy';
    if (score >= 70) return 'Fairly Easy';
    if (score >= 60) return 'Standard';
    if (score >= 50) return 'Fairly Difficult';
    if (score >= 30) return 'Difficult';
    return 'Very Confusing';
  }

  function findingBadgeClass(kind: string): string {
    if (kind === 'phrase_echo') {
      return 'bg-indigo-100 text-indigo-700 dark:bg-indigo-900/50 dark:text-indigo-300';
    }
    if (kind === 'dialogue_adverb') {
      return 'bg-emerald-100 text-emerald-800 dark:bg-emerald-900/50 dark:text-emerald-300';
    }
    if (kind === 'dialogue_uncertain') {
      return 'bg-orange-100 text-orange-800 dark:bg-orange-900/50 dark:text-orange-300';
    }
    return 'bg-amber-100 text-amber-800 dark:bg-amber-900/50 dark:text-amber-300';
  }
</script>

<aside
  class="flex h-full min-h-0 flex-col border-l border-slate-200 bg-slate-50 dark:border-slate-800 dark:bg-slate-900"
>
  <!-- Tab header -->
  <div
    class="flex shrink-0 border-b border-slate-200 bg-white px-2 pt-2 dark:border-slate-800 dark:bg-slate-900"
  >
    <button
      type="button"
      class="flex-1 border-b-2 px-2 py-2 text-xs font-semibold tracking-wide uppercase transition-colors {activeTab ===
      'stats'
        ? 'border-indigo-500 text-indigo-600 dark:text-indigo-400'
        : 'border-transparent text-slate-500 hover:text-slate-800 dark:text-slate-400 dark:hover:text-slate-200'}"
      onclick={() => onTabChange('stats')}
    >
      Stats
    </button>
    <button
      type="button"
      class="flex-1 border-b-2 px-2 py-2 text-xs font-semibold tracking-wide uppercase transition-colors {activeTab ===
      'repetition'
        ? 'border-indigo-500 text-indigo-600 dark:text-indigo-400'
        : 'border-transparent text-slate-500 hover:text-slate-800 dark:text-slate-400 dark:hover:text-slate-200'}"
      onclick={() => onTabChange('repetition')}
    >
      Echoes
      <span
        class="ml-1 rounded-full bg-slate-100 px-1.5 py-0.5 text-[10px] font-medium text-slate-600 dark:bg-slate-800 dark:text-slate-300"
      >
        {report.repetition_clusters.length}
      </span>
    </button>
    <button
      type="button"
      class="flex-1 border-b-2 px-2 py-2 text-xs font-semibold tracking-wide uppercase transition-colors {activeTab ===
      'dialogue'
        ? 'border-indigo-500 text-indigo-600 dark:text-indigo-400'
        : 'border-transparent text-slate-500 hover:text-slate-800 dark:text-slate-400 dark:hover:text-slate-200'}"
      onclick={() => onTabChange('dialogue')}
    >
      Dialogue
      <span
        class="ml-1 rounded-full bg-slate-100 px-1.5 py-0.5 text-[10px] font-medium text-slate-600 dark:bg-slate-800 dark:text-slate-300"
      >
        {dialogue.dialogue_span_count}
      </span>
    </button>
  </div>

  <!-- Tab content -->
  <div class="min-h-0 flex-1 overflow-y-auto p-4">
    {#if activeTab === 'stats'}
      <div class="space-y-4">
        {#if report.document.warnings.length > 0}
          <div
            class="rounded-lg border border-amber-300/70 bg-amber-50 p-3 text-xs text-amber-900 dark:border-amber-500/30 dark:bg-amber-950/40 dark:text-amber-200"
          >
            <div class="mb-1 font-semibold">Ingestion Warnings</div>
            <ul class="space-y-1">
              {#each report.document.warnings as w, i (i)}
                <li class="flex items-start gap-2">
                  <span
                    class="shrink-0 rounded bg-amber-200/80 px-1 py-0.5 font-mono text-[10px] dark:bg-amber-900/60"
                  >
                    {w.code}
                  </span>
                  <span>{w.message}</span>
                </li>
              {/each}
            </ul>
          </div>
        {/if}

        <!-- Summary Cards -->
        <div class="grid grid-cols-2 gap-2.5 sm:grid-cols-3">
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">Words</div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {globalStats.word_count.toLocaleString()}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Unique Words
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {globalStats.unique_word_count.toLocaleString()}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Sentences
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {globalStats.sentence_count.toLocaleString()}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Paragraphs
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {globalStats.paragraph_count.toLocaleString()}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Chapters
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {globalStats.chapter_count}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Dialogue %
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {fmtNum(dialogue.dialogue_word_percent)}%
            </div>
          </div>
        </div>

        <!-- Readability Card -->
        {#if readability.global.valid}
          <section
            class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="mb-2.5 flex items-center justify-between">
              <h3
                class="text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
              >
                Readability
              </h3>
              <span
                class="rounded bg-slate-100 px-1.5 py-0.5 text-[10px] font-medium text-slate-600 dark:bg-slate-800 dark:text-slate-300"
              >
                {freBand(readability.global.flesch_reading_ease)}
              </span>
            </div>
            <div class="grid grid-cols-2 gap-2.5">
              <div class="rounded bg-slate-50 p-2.5 dark:bg-slate-900">
                <div class="text-[10px] text-slate-500 dark:text-slate-400">
                  Flesch Reading Ease
                </div>
                <div class="font-mono text-lg font-semibold text-slate-900 dark:text-slate-100">
                  {fmtNum(readability.global.flesch_reading_ease)}
                </div>
              </div>
              <div class="rounded bg-slate-50 p-2.5 dark:bg-slate-900">
                <div class="text-[10px] text-slate-500 dark:text-slate-400">
                  Flesch-Kincaid Grade
                </div>
                <div class="font-mono text-lg font-semibold text-slate-900 dark:text-slate-100">
                  {fmtNum(readability.global.flesch_kincaid_grade)}
                </div>
              </div>
            </div>
            <div
              class="mt-2.5 flex flex-wrap justify-between gap-2 font-mono text-[11px] text-slate-500 dark:text-slate-400"
            >
              <span>Syllables: {readability.global.syllable_count.toLocaleString()}</span>
              <span>Avg syl/word: {fmtNum(readability.global.avg_syllables_per_word)}</span>
              <span>Avg w/sent: {fmtNum(readability.global.avg_sentence_length)}</span>
            </div>
            <p class="mt-2 text-[10px] leading-snug text-slate-400 dark:text-slate-500">
              {readability.disclaimer}
            </p>
          </section>
        {/if}

        <!-- Sentence Length Distribution -->
        <section
          class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
        >
          <div class="mb-2.5 flex items-center justify-between">
            <h3
              class="text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
            >
              Sentence Length (Words)
            </h3>
            <span class="text-[11px] text-slate-500 dark:text-slate-400">
              {sentDist.outlier_indices.length} outlier{sentDist.outlier_indices
                .length === 1
                ? ''
                : 's'}
            </span>
          </div>
          <div class="grid grid-cols-4 gap-2 text-center text-xs">
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">Min</div>
              <div class="font-mono font-medium">{sentDist.min}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">Median</div>
              <div class="font-mono font-medium">{fmtNum(sentDist.median)}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">Mean</div>
              <div class="font-mono font-medium">{fmtNum(sentDist.mean)}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">Max</div>
              <div class="font-mono font-medium">{sentDist.max}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">P10</div>
              <div class="font-mono">{fmtNum(sentDist.p10)}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">P25</div>
              <div class="font-mono">{fmtNum(sentDist.p25)}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">P75</div>
              <div class="font-mono">{fmtNum(sentDist.p75)}</div>
            </div>
            <div class="rounded bg-slate-50 p-1.5 dark:bg-slate-900">
              <div class="text-[10px] text-slate-400">P90</div>
              <div class="font-mono">{fmtNum(sentDist.p90)}</div>
            </div>
          </div>
          <div class="mt-2 flex justify-between text-[11px] text-slate-500 dark:text-slate-400">
            <span>Std Dev: <span class="font-mono">{fmtNum(sentDist.stddev)}</span></span>
            {#if sentDist.outlier_threshold_high > 0}
              <span>
                Upper fence: <span class="font-mono">{fmtNum(sentDist.outlier_threshold_high)}</span>
              </span>
            {/if}
          </div>
        </section>

        <!-- Chapter Breakdown -->
        <section
          class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
        >
          <h3
            class="mb-2 text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
          >
            Chapters
          </h3>
          <div class="overflow-x-auto">
            <table class="w-full text-left text-xs">
              <thead
                class="border-b border-slate-200 text-[10px] text-slate-500 uppercase dark:border-slate-800 dark:text-slate-400"
              >
                <tr>
                  <th class="pb-1.5 pr-2 font-medium">Chapter</th>
                  <th class="pb-1.5 pr-2 text-right font-medium">Words</th>
                  <th class="pb-1.5 pr-2 text-right font-medium">Dlg%</th>
                  <th class="pb-1.5 pr-2 text-right font-medium">FK</th>
                  <th class="pb-1.5 text-right font-medium">Flags</th>
                </tr>
              </thead>
              <tbody class="divide-y divide-slate-100 dark:divide-slate-800/70">
                {#each report.stats.chapters as ch (ch.chapter_id)}
                  <tr
                    class="cursor-pointer hover:bg-slate-50 dark:hover:bg-slate-900/70"
                    onclick={() => onJumpChapter(ch.chapter_id)}
                  >
                    <td class="py-1.5 pr-2 font-medium text-indigo-600 dark:text-indigo-400">
                      {ch.title}
                    </td>
                    <td class="py-1.5 pr-2 text-right font-mono">{ch.word_count}</td>
                    <td class="py-1.5 pr-2 text-right font-mono">
                      {fmtNum(ch.dialogue_word_percent)}
                    </td>
                    <td class="py-1.5 pr-2 text-right font-mono">
                      {fmtNum(ch.flesch_kincaid_grade)}
                    </td>
                    <td class="py-1.5 text-right font-mono">{ch.finding_count}</td>
                  </tr>
                {/each}
              </tbody>
            </table>
          </div>
        </section>

        <!-- Global Top Words -->
        <section
          class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
        >
          <div class="mb-2 flex items-center justify-between">
            <h3
              class="text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
            >
              Global Word Frequency
            </h3>
            <span class="text-[10px] text-slate-400">Stop words filtered</span>
          </div>
          <div class="max-h-60 space-y-1 overflow-y-auto pr-1 text-xs">
            {#each report.stats.top_words.slice(0, 20) as wf (wf.word)}
              <div class="flex items-center justify-between gap-2">
                <span class="truncate font-medium text-slate-700 dark:text-slate-200">
                  {wf.word}
                </span>
                <span class="shrink-0 font-mono text-[11px] text-slate-500 dark:text-slate-400">
                  {wf.count} ({fmtNum(wf.per_1000_words)}/1k)
                </span>
              </div>
            {/each}
          </div>
        </section>

        <!-- Determinism Metadata -->
        <div
          class="rounded-lg border border-slate-200/80 bg-white/60 p-3 font-mono text-[10px] text-slate-500 dark:border-slate-800 dark:bg-slate-950/60 dark:text-slate-400"
        >
          <div>schema: {report.meta.schema_version} · engine: {report.meta.engine_version}</div>
          <div class="truncate" title={report.meta.rules_hash}>
            rules: {report.meta.rules_hash.slice(0, 16)}…
          </div>
        </div>
      </div>
    {:else if activeTab === 'repetition'}
      <div class="space-y-3">
        <!-- Filter Pills -->
        <div class="flex flex-wrap gap-1.5 text-xs">
          <button
            type="button"
            class="rounded-full px-2.5 py-1 font-medium transition-colors {repFilter ===
            'all'
              ? 'bg-slate-800 text-white dark:bg-slate-200 dark:text-slate-900'
              : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
            onclick={() => (repFilter = 'all')}
          >
            All ({report.repetition_clusters.length})
          </button>
          <button
            type="button"
            class="rounded-full px-2.5 py-1 font-medium transition-colors {repFilter ===
            'word_echo'
              ? 'bg-amber-600 text-white'
              : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
            onclick={() => (repFilter = 'word_echo')}
          >
            Word ({wordClusterCount})
          </button>
          <button
            type="button"
            class="rounded-full px-2.5 py-1 font-medium transition-colors {repFilter ===
            'phrase_echo'
              ? 'bg-indigo-600 text-white'
              : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
            onclick={() => (repFilter = 'phrase_echo')}
          >
            Phrase ({phraseClusterCount})
          </button>
        </div>

        <!-- Selected Finding Explainability Card -->
        {#if selectedFinding}
          <section
            class="rounded-lg border border-rose-300/80 bg-white p-3 text-xs shadow-xs dark:border-rose-500/40 dark:bg-slate-950"
          >
            <div class="mb-1 flex items-center justify-between gap-2">
              <span class="font-semibold text-slate-900 dark:text-slate-100">
                {selectedFinding.label}
              </span>
              <span
                class="shrink-0 rounded px-1.5 py-0.5 font-mono text-[10px] {findingBadgeClass(
                  selectedFinding.kind,
                )}"
              >
                {selectedFinding.kind}
              </span>
            </div>
            <p class="leading-relaxed text-slate-600 dark:text-slate-300">
              {selectedFinding.explanation}
            </p>
            <div
              class="mt-2 grid grid-cols-2 gap-1.5 border-t border-slate-100 pt-2 font-mono text-[10px] text-slate-500 dark:border-slate-800 dark:text-slate-400"
            >
              <div>id: {selectedFinding.id}</div>
              <div>
                ch {selectedFinding.chapter_idx + 1} · p {selectedFinding.paragraph_idx +
                  1} · s {selectedFinding.sentence_idx + 1}
              </div>
              <div>
                byte: [{selectedFinding.span.byte_start}, {selectedFinding.span
                  .byte_end})
              </div>
              <div>
                char: [{selectedFinding.span.char_start}, {selectedFinding.span
                  .char_end})
              </div>
              <div class="col-span-2">
                utf16: [{selectedFinding.span.utf16_start}, {selectedFinding.span
                  .utf16_end}) · “{snippetFor(selectedFinding)}”
              </div>
            </div>
          </section>
        {/if}

        <!-- Cluster List -->
        {#if filteredClusters.length === 0}
          <div
            class="rounded-lg border border-dashed border-slate-300 p-6 text-center text-xs text-slate-500 dark:border-slate-700 dark:text-slate-400"
          >
            No repetition echoes found under the current settings.
          </div>
        {:else}
          <div class="space-y-2.5">
            {#each filteredClusters as cluster (cluster.cluster_id)}
              <div
                class="rounded-lg border bg-white p-3 transition-colors dark:bg-slate-950 {cluster.isActive
                  ? 'border-indigo-400 ring-1 ring-indigo-300 dark:border-indigo-500 dark:ring-indigo-500/40'
                  : 'border-slate-200 dark:border-slate-800'}"
              >
                <div class="flex items-start justify-between gap-2">
                  <div class="min-w-0">
                    <div class="flex items-center gap-1.5">
                      <span
                        class="rounded px-1.5 py-0.5 text-[10px] font-semibold uppercase {findingBadgeClass(
                          cluster.kind,
                        )}"
                      >
                        {cluster.kind === 'phrase_echo' ? 'phrase' : 'word'}
                      </span>
                      <span
                        class="truncate text-sm font-semibold text-slate-900 dark:text-slate-100"
                      >
                        {cluster.term}
                      </span>
                    </div>
                    <div class="mt-1 text-[11px] text-slate-500 dark:text-slate-400">
                      {cluster.occurrence_count}× in window · min gap
                      <span class="font-mono">{cluster.min_distance_words}</span>
                      w · global
                      <span class="font-mono">{cluster.global_count}</span>
                    </div>
                  </div>
                  {#if canExclude(cluster)}
                    <button
                      type="button"
                      class="shrink-0 rounded border border-slate-200 px-2 py-0.5 text-[10px] font-medium text-slate-600 hover:bg-slate-100 dark:border-slate-700 dark:text-slate-300 dark:hover:bg-slate-800"
                      title="Exclude '{cluster.term}' from repetition checks"
                      onclick={() => onExcludeWord(cluster.term)}
                    >
                      Exclude
                    </button>
                  {/if}
                </div>

                <div class="mt-2 flex flex-wrap gap-1.5">
                  {#each cluster.occurrences as occ (occ.fid)}
                    <button
                      type="button"
                      class="rounded px-2 py-0.5 font-mono text-[10px] transition-colors {selectedFindingId ===
                      occ.fid
                        ? 'bg-rose-600 text-white'
                        : 'bg-slate-100 text-slate-700 hover:bg-slate-200 dark:bg-slate-800 dark:text-slate-300 dark:hover:bg-slate-700'}"
                      onclick={() => onSelectFinding(occ.fid)}
                    >
                      #{occ.idx + 1} (ch {occ.finding.chapter_idx + 1}, p {occ.finding.paragraph_idx + 1})
                    </button>
                  {/each}
                </div>
              </div>
            {/each}
          </div>
        {/if}
      </div>
    {:else}
      <!-- Dialogue Tab -->
      <div class="space-y-4">
        <div class="grid grid-cols-2 gap-2.5 sm:grid-cols-3">
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Dialogue %
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {fmtNum(dialogue.dialogue_word_percent)}%
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Dlg / Narr Words
            </div>
            <div class="font-mono text-sm font-semibold text-slate-900 dark:text-slate-100">
              {dialogue.dialogue_word_count} / {dialogue.narrative_word_count}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Quoted Spans
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {dialogue.dialogue_span_count}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Adverbs
            </div>
            <div class="text-lg font-semibold text-emerald-700 dark:text-emerald-400">
              {dialogue.dialogue_adverb_count}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Uncertain
            </div>
            <div class="text-lg font-semibold text-orange-600 dark:text-orange-400">
              {dialogue.uncertain_span_count}
            </div>
          </div>
          <div
            class="rounded-lg border border-slate-200 bg-white p-3 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="text-[11px] text-slate-500 dark:text-slate-400">
              Unique Verbs
            </div>
            <div class="text-lg font-semibold text-slate-900 dark:text-slate-100">
              {dialogue.attribution_verbs.length}
            </div>
          </div>
        </div>

        <!-- Rolling Window Strip -->
        {#if dialogue.rolling_windows.length > 0}
          <section
            class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
          >
            <div class="mb-2 flex items-center justify-between">
              <h3
                class="text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
              >
                Rolling Window Dialogue %
              </h3>
              <span class="font-mono text-[10px] text-slate-400">
                {dialogue.rolling_windows.length} window{dialogue.rolling_windows
                  .length === 1
                  ? ''
                  : 's'}
              </span>
            </div>
            <div class="flex h-16 items-end gap-1 rounded bg-slate-50 p-2 dark:bg-slate-900">
              {#each dialogue.rolling_windows as win (win.window_index)}
                <button
                  type="button"
                  class="flex-1 rounded-t bg-sky-500/80 transition-colors hover:bg-sky-600 dark:bg-sky-400/75 dark:hover:bg-sky-300"
                  style="height: {Math.max(4, Math.min(100, win.dialogue_percent))}%;"
                  title="Window {win.window_index + 1}: words {win.start_word_idx + 1}–{win.end_word_idx} ({fmtNum(win.dialogue_percent)}% dialogue, ch {win.chapter_idx + 1})"
                  aria-label="Jump to window {win.window_index + 1}"
                  onclick={() => onJumpChapter(win.chapter_idx)}
                ></button>
              {/each}
            </div>
          </section>
        {/if}

        <!-- Attribution Verbs -->
        {#if dialogue.attribution_verbs.length > 0}
          <section
            class="rounded-lg border border-slate-200 bg-white p-3.5 dark:border-slate-800 dark:bg-slate-950"
          >
            <h3
              class="mb-2 text-xs font-semibold tracking-wide text-slate-700 uppercase dark:text-slate-300"
            >
              Attribution Verbs
            </h3>
            <div class="space-y-1 text-xs">
              {#each dialogue.attribution_verbs as v (v.verb)}
                <div class="flex items-center justify-between">
                  <span class="font-medium text-slate-700 dark:text-slate-200">
                    {v.verb}
                  </span>
                  <span class="font-mono text-[11px] text-slate-500 dark:text-slate-400">
                    {v.count} ({fmtNum(v.per_1000_dialogue_words)}/1k dlg)
                  </span>
                </div>
              {/each}
            </div>
          </section>
        {/if}

        <!-- Selected Finding Explainability Card -->
        {#if selectedFinding}
          <section
            class="rounded-lg border border-rose-300/80 bg-white p-3 text-xs shadow-xs dark:border-rose-500/40 dark:bg-slate-950"
          >
            <div class="mb-1 flex items-center justify-between gap-2">
              <span class="font-semibold text-slate-900 dark:text-slate-100">
                {selectedFinding.label}
              </span>
              <span
                class="shrink-0 rounded px-1.5 py-0.5 font-mono text-[10px] {findingBadgeClass(
                  selectedFinding.kind,
                )}"
              >
                {selectedFinding.kind}
              </span>
            </div>
            <p class="leading-relaxed text-slate-600 dark:text-slate-300">
              {selectedFinding.explanation}
            </p>
            <div
              class="mt-2 grid grid-cols-2 gap-1.5 border-t border-slate-100 pt-2 font-mono text-[10px] text-slate-500 dark:border-slate-800 dark:text-slate-400"
            >
              <div>id: {selectedFinding.id}</div>
              <div>
                ch {selectedFinding.chapter_idx + 1} · p {selectedFinding.paragraph_idx +
                  1} · s {selectedFinding.sentence_idx + 1}
              </div>
              <div class="col-span-2">
                utf16: [{selectedFinding.span.utf16_start}, {selectedFinding.span
                  .utf16_end}) · “{snippetFor(selectedFinding)}”
              </div>
            </div>
          </section>
        {/if}

        <!-- Dialogue Findings Filter + List -->
        <section class="space-y-2">
          <div class="flex flex-wrap gap-1.5 text-xs">
            <button
              type="button"
              class="rounded-full px-2.5 py-1 font-medium transition-colors {dlgFilter ===
              'all'
                ? 'bg-slate-800 text-white dark:bg-slate-200 dark:text-slate-900'
                : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
              onclick={() => (dlgFilter = 'all')}
            >
              All ({dialogueFindings.length})
            </button>
            <button
              type="button"
              class="rounded-full px-2.5 py-1 font-medium transition-colors {dlgFilter ===
              'dialogue_adverb'
                ? 'bg-emerald-600 text-white'
                : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
              onclick={() => (dlgFilter = 'dialogue_adverb')}
            >
              Adverbs ({dialogueAdverbFindingsCount})
            </button>
            <button
              type="button"
              class="rounded-full px-2.5 py-1 font-medium transition-colors {dlgFilter ===
              'dialogue_uncertain'
                ? 'bg-orange-600 text-white'
                : 'bg-white text-slate-600 ring-1 ring-slate-200 hover:bg-slate-100 dark:bg-slate-950 dark:text-slate-300 dark:ring-slate-800'}"
              onclick={() => (dlgFilter = 'dialogue_uncertain')}
            >
              Uncertain ({dialogueUncertainFindingsCount})
            </button>
          </div>

          {#if filteredDialogueFindings.length === 0}
            <div
              class="rounded-lg border border-dashed border-slate-300 p-5 text-center text-xs text-slate-500 dark:border-slate-700 dark:text-slate-400"
            >
              No dialogue findings flagged.
            </div>
          {:else}
            <div class="space-y-2">
              {#each filteredDialogueFindings as f (f.id)}
                <button
                  type="button"
                  class="w-full rounded-lg border bg-white p-2.5 text-left text-xs transition-colors dark:bg-slate-950 {selectedFindingId ===
                  f.id
                    ? 'border-rose-400 ring-1 ring-rose-300 dark:border-rose-500 dark:ring-rose-500/40'
                    : 'border-slate-200 hover:bg-slate-50 dark:border-slate-800 dark:hover:bg-slate-900/70'}"
                  onclick={() => onSelectFinding(f.id)}
                >
                  <div class="flex items-center justify-between gap-2">
                    <span class="font-medium text-slate-900 dark:text-slate-100">
                      {f.label}
                    </span>
                    <span
                      class="shrink-0 rounded px-1.5 py-0.5 font-mono text-[10px] {findingBadgeClass(
                        f.kind,
                      )}"
                    >
                      {f.kind === 'dialogue_adverb' ? 'adverb' : 'uncertain'}
                    </span>
                  </div>
                  <div class="mt-1 font-mono text-[10px] text-slate-500 dark:text-slate-400">
                    ch {f.chapter_idx + 1} · p {f.paragraph_idx + 1} · “{snippetFor(f)}”
                  </div>
                </button>
              {/each}
            </div>
          {/if}
        </section>
      </div>
    {/if}
  </div>
</aside>
