<script lang="ts">
  import { buildHighlightedSegments, type HighlightSegment } from '../highlight';
  import type { DialogueSpan, DocumentModel, Finding } from '../types';

  interface Props {
    document: DocumentModel;
    findings: Finding[];
    dialogueSpans: DialogueSpan[];
    showDialogue: boolean;
    selectedFindingId: string | null;
    selectedClusterId: string | null;
    scrollToChapterId: number | null;
    onSelectFinding: (findingId: string) => void;
    onToggleDialogue: () => void;
    onScrollHandled: () => void;
  }

  let {
    document,
    findings,
    dialogueSpans,
    showDialogue,
    selectedFindingId,
    selectedClusterId,
    scrollToChapterId,
    onSelectFinding,
    onToggleDialogue,
    onScrollHandled,
  }: Props = $props();

  let containerEl: HTMLElement | null = $state(null);

  interface RenderedParagraph {
    id: number;
    isHeading: boolean;
    isSceneBreak: boolean;
    rawText: string;
    segments: HighlightSegment[];
  }

  interface RenderedChapter {
    id: number;
    title: string;
    showFallbackBanner: boolean;
    paragraphs: RenderedParagraph[];
  }

  const renderedChapters = $derived.by((): RenderedChapter[] => {
    const byPara = new Map<number, Finding[]>();
    for (const f of findings) {
      const list = byPara.get(f.paragraph_idx);
      if (list) list.push(f);
      else byPara.set(f.paragraph_idx, [f]);
    }

    const dlgByPara = new Map<number, DialogueSpan[]>();
    for (const d of dialogueSpans) {
      const list = dlgByPara.get(d.paragraph_idx);
      if (list) list.push(d);
      else dlgByPara.set(d.paragraph_idx, [d]);
    }

    return document.chapters.map((chapter) => {
      const firstPara = document.paragraphs[chapter.paragraph_start];
      const showFallbackBanner =
        !chapter.auto_detected && Boolean(firstPara && !firstPara.is_heading);
      const paras = document.paragraphs
        .slice(chapter.paragraph_start, chapter.paragraph_end)
        .map((para): RenderedParagraph => {
          const rawText = document.text.slice(
            para.span.utf16_start,
            para.span.utf16_end,
          );
          if (para.is_heading) {
            return {
              id: para.id,
              isHeading: true,
              isSceneBreak: false,
              rawText,
              segments: [],
            };
          }
          if (para.is_scene_break) {
            return {
              id: para.id,
              isHeading: false,
              isSceneBreak: true,
              rawText,
              segments: [],
            };
          }
          const paraFindings = byPara.get(para.id) ?? [];
          const paraDialogue = dlgByPara.get(para.id) ?? [];
          return {
            id: para.id,
            isHeading: false,
            isSceneBreak: false,
            rawText,
            segments: buildHighlightedSegments(
              rawText,
              para.span.utf16_start,
              paraFindings,
              selectedFindingId,
              selectedClusterId,
              paraDialogue,
              showDialogue,
            ),
          };
        });
      return {
        id: chapter.id,
        title: chapter.title,
        showFallbackBanner,
        paragraphs: paras,
      };
    });
  });

  // Scroll selected finding into view when changed.
  $effect(() => {
    const targetId = selectedFindingId;
    if (!targetId || !containerEl) return;
    const escaped = CSS.escape(targetId);
    const el = containerEl.querySelector<HTMLElement>(
      `[data-finding-ids~="${escaped}"]`,
    );
    if (el) {
      el.scrollIntoView({ behavior: 'smooth', block: 'center' });
    }
  });

  // Scroll chapter anchor into view when requested from toolbar or Inspector panel.
  $effect(() => {
    const chId = scrollToChapterId;
    if (chId === null || !containerEl) return;
    const el = containerEl.querySelector<HTMLElement>(
      `[data-chapter-id="${chId}"]`,
    );
    if (el) {
      el.scrollIntoView({ behavior: 'smooth', block: 'start' });
    }
    onScrollHandled();
  });

  function handleMarkClick(seg: HighlightSegment) {
    if (seg.findingIds.length === 0) return;
    if (seg.findingIds.length === 1 || !selectedFindingId) {
      onSelectFinding(seg.findingIds[0]);
      return;
    }
    const idx = seg.findingIds.indexOf(selectedFindingId);
    const nextIdx = idx === -1 ? 0 : (idx + 1) % seg.findingIds.length;
    onSelectFinding(seg.findingIds[nextIdx]);
  }

  function markClasses(seg: HighlightSegment): string {
    const parts = [
      'cursor-pointer rounded-sm px-0.5 transition-colors duration-100',
    ];
    if (seg.hasDialogueAdverb && (seg.hasWordEcho || seg.hasPhraseEcho)) {
      parts.push(
        'bg-emerald-200/75 dark:bg-emerald-500/30 underline decoration-2 decoration-indigo-500 dark:decoration-indigo-400 underline-offset-2 ring-1 ring-amber-500/70',
      );
    } else if (seg.hasDialogueAdverb) {
      parts.push('bg-emerald-200/75 dark:bg-emerald-500/30');
    } else if (seg.hasDialogueUncertain) {
      parts.push(
        'bg-orange-100/80 dark:bg-orange-500/25 underline decoration-wavy decoration-2 decoration-orange-500 dark:decoration-orange-400 underline-offset-2',
      );
    } else if (seg.hasWordEcho && seg.hasPhraseEcho) {
      parts.push(
        'bg-amber-200/80 dark:bg-amber-500/30 underline decoration-2 decoration-indigo-500 dark:decoration-indigo-400 underline-offset-2 ring-1 ring-indigo-400/50',
      );
    } else if (seg.hasWordEcho) {
      parts.push('bg-amber-200/70 dark:bg-amber-500/25');
    } else if (seg.hasPhraseEcho) {
      parts.push(
        'bg-indigo-100/60 dark:bg-indigo-500/20 underline decoration-2 decoration-indigo-500 dark:decoration-indigo-400 underline-offset-2',
      );
    } else {
      parts.push('bg-sky-200/60 dark:bg-sky-500/20');
    }

    if (seg.inDialogue && !seg.isSelected) {
      parts.push('border-b border-sky-400/70 dark:border-sky-500/60');
    }

    if (seg.isSelected) {
      parts.push(
        'ring-2 ring-rose-500 dark:ring-rose-400 bg-rose-100/90 dark:bg-rose-500/35 text-slate-950 dark:text-white',
      );
    } else if (seg.isClusterPeer) {
      parts.push('ring-1 ring-amber-600/80 dark:ring-amber-300/80');
    }
    return parts.join(' ');
  }

  function markTooltip(seg: HighlightSegment): string {
    if (seg.findingIds.length > 1) {
      return `${seg.findingIds.length} overlapping findings (click to cycle)`;
    }
    return `Finding ${seg.findingIds[0]} (click to inspect)`;
  }
</script>

<div class="flex h-full min-h-0 flex-col bg-white dark:bg-slate-950">
  <div
    class="flex shrink-0 flex-wrap items-center justify-between gap-2 border-b border-slate-200 px-5 py-2 text-xs text-slate-500 dark:border-slate-800 dark:text-slate-400"
  >
    <div class="flex items-center gap-2 truncate">
      <span class="font-medium text-slate-700 dark:text-slate-200">
        {document.source_name}
      </span>
      <span
        class="rounded bg-slate-100 px-1.5 py-0.5 font-mono text-[10px] uppercase dark:bg-slate-800"
      >
        {document.source_format}
      </span>
      <button
        type="button"
        class="ml-1 rounded border px-2 py-0.5 text-[11px] font-medium transition-colors {showDialogue
          ? 'border-sky-500 bg-sky-50 text-sky-700 dark:border-sky-400 dark:bg-sky-950/60 dark:text-sky-300'
          : 'border-slate-300 bg-white text-slate-600 hover:bg-slate-50 dark:border-slate-700 dark:bg-slate-900 dark:text-slate-300'}"
        onclick={onToggleDialogue}
      >
        {showDialogue ? 'Hide Dialogue' : 'Show Dialogue'}
      </button>
    </div>
    <div class="flex shrink-0 flex-wrap items-center gap-2.5 text-[11px]">
      <span class="inline-flex items-center gap-1">
        <span
          class="inline-block h-2.5 w-2.5 rounded-xs bg-amber-300/90 dark:bg-amber-500/50"
        ></span>
        Word
      </span>
      <span class="inline-flex items-center gap-1">
        <span
          class="inline-block h-2.5 w-2.5 rounded-xs border-b-2 border-indigo-500 bg-indigo-100 dark:bg-indigo-500/30"
        ></span>
        Phrase
      </span>
      <span class="inline-flex items-center gap-1">
        <span
          class="inline-block h-2.5 w-2.5 rounded-xs bg-emerald-300/90 dark:bg-emerald-500/50"
        ></span>
        Adv
      </span>
      <span class="inline-flex items-center gap-1">
        <span
          class="inline-block h-2.5 w-2.5 rounded-xs bg-orange-200 underline decoration-wavy decoration-orange-500 dark:bg-orange-500/40"
        ></span>
        Quote?
      </span>
    </div>
  </div>

  <div bind:this={containerEl} class="min-h-0 flex-1 overflow-y-auto px-8 py-7">
    <article class="prose-reader mx-auto max-w-2xl space-y-5">
      {#each renderedChapters as chapter (chapter.id)}
        <section data-chapter-id={chapter.id} class="scroll-mt-6 space-y-4">
          {#if chapter.showFallbackBanner}
            <div
              class="border-b border-slate-200 pb-1 text-[11px] font-semibold tracking-wider text-slate-400 uppercase dark:border-slate-800 dark:text-slate-500"
            >
              {chapter.title}
            </div>
          {/if}

          {#each chapter.paragraphs as para (para.id)}
            {#if para.isHeading}
              <h2
                class="mt-6 border-b border-slate-200 pb-2 font-sans text-xl font-semibold tracking-tight text-slate-900 first:mt-0 dark:border-slate-800 dark:text-slate-100"
              >
                {para.rawText}
              </h2>
            {:else if para.isSceneBreak}
              <div
                class="my-6 flex items-center justify-center gap-3 text-xs tracking-widest text-slate-400 dark:text-slate-600"
                aria-label="Scene break"
              >
                <span class="h-px w-12 bg-slate-200 dark:bg-slate-800"></span>
                <span>{para.rawText}</span>
                <span class="h-px w-12 bg-slate-200 dark:bg-slate-800"></span>
              </div>
            {:else}
              <p
                class="whitespace-pre-wrap text-[1.03rem] leading-[1.82] text-slate-800 dark:text-slate-200"
                data-paragraph-id={para.id}
              >
                {#each para.segments as seg, i (i)}
                  {#if seg.findingIds.length > 0}
                    <button
                      type="button"
                      data-finding-ids={seg.findingIds.join(' ')}
                      title={markTooltip(seg)}
                      class="inline border-0 bg-transparent p-0 text-left font-inherit leading-inherit text-inherit {markClasses(seg)}"
                      onclick={() => handleMarkClick(seg)}>{seg.text}</button
                    >{:else if seg.inDialogue}<span
                      class="rounded-xs bg-sky-100/75 text-slate-900 dark:bg-sky-900/35 dark:text-slate-100"
                      >{seg.text}</span
                    >{:else}{seg.text}{/if}
                {/each}
              </p>
            {/if}
          {/each}
        </section>
      {/each}
    </article>
  </div>
</div>
