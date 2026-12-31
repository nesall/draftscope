import type { DialogueSpan, Finding } from './types';

export interface HighlightSegment {
  text: string;
  findingIds: string[];
  hasWordEcho: boolean;
  hasPhraseEcho: boolean;
  hasDialogueAdverb: boolean;
  hasDialogueUncertain: boolean;
  inDialogue: boolean;
  hasOverlap: boolean;
  isSelected: boolean;
  isClusterPeer: boolean;
}

/**
 * Splits a paragraph string into non-overlapping atomic slices across arbitrary
 * overlapping Finding UTF-16 spans and optional dialogue spans. Pure and deterministic.
 */
export function buildHighlightedSegments(
  paragraphText: string,
  paragraphUtf16Start: number,
  findings: Finding[],
  selectedFindingId: string | null,
  selectedClusterId: string | null,
  dialogueSpans: DialogueSpan[] = [],
  showDialogueOverlay = false,
): HighlightSegment[] {
  const len = paragraphText.length;
  if (len === 0) return [];

  const paragraphUtf16End = paragraphUtf16Start + len;
  const relevant = findings.filter(
    (f) =>
      f.span.utf16_end > paragraphUtf16Start &&
      f.span.utf16_start < paragraphUtf16End,
  );
  const relevantDialogue = showDialogueOverlay
    ? dialogueSpans.filter(
        (d) =>
          d.span.utf16_end > paragraphUtf16Start &&
          d.span.utf16_start < paragraphUtf16End,
      )
    : [];

  if (relevant.length === 0 && relevantDialogue.length === 0) {
    return [
      {
        text: paragraphText,
        findingIds: [],
        hasWordEcho: false,
        hasPhraseEcho: false,
        hasDialogueAdverb: false,
        hasDialogueUncertain: false,
        inDialogue: false,
        hasOverlap: false,
        isSelected: false,
        isClusterPeer: false,
      },
    ];
  }

  const boundarySet = new Set<number>([0, len]);
  for (const f of relevant) {
    const ls = Math.max(0, f.span.utf16_start - paragraphUtf16Start);
    const le = Math.min(len, f.span.utf16_end - paragraphUtf16Start);
    if (ls < le) {
      boundarySet.add(ls);
      boundarySet.add(le);
    }
  }
  for (const d of relevantDialogue) {
    const ls = Math.max(0, d.span.utf16_start - paragraphUtf16Start);
    const le = Math.min(len, d.span.utf16_end - paragraphUtf16Start);
    if (ls < le) {
      boundarySet.add(ls);
      boundarySet.add(le);
    }
  }

  const boundaries = Array.from(boundarySet).sort((a, b) => a - b);
  const segments: HighlightSegment[] = [];

  for (let i = 0; i + 1 < boundaries.length; i++) {
    const s = boundaries[i];
    const e = boundaries[i + 1];
    if (s >= e) continue;

    const absS = paragraphUtf16Start + s;
    const absE = paragraphUtf16Start + e;
    const active = relevant.filter(
      (f) => f.span.utf16_start < absE && f.span.utf16_end > absS,
    );
    const inDialogue = relevantDialogue.some(
      (d) => d.span.utf16_start < absE && d.span.utf16_end > absS,
    );

    let hasWordEcho = false;
    let hasPhraseEcho = false;
    let hasDialogueAdverb = false;
    let hasDialogueUncertain = false;
    let isSelected = false;
    let isClusterPeer = false;

    for (const f of active) {
      if (f.kind === 'word_echo') hasWordEcho = true;
      else if (f.kind === 'phrase_echo') hasPhraseEcho = true;
      else if (f.kind === 'dialogue_adverb') hasDialogueAdverb = true;
      else if (f.kind === 'dialogue_uncertain') hasDialogueUncertain = true;
      if (selectedFindingId && f.id === selectedFindingId) isSelected = true;
      if (selectedClusterId && f.cluster_id && f.cluster_id === selectedClusterId) {
        isClusterPeer = true;
      }
    }

    segments.push({
      text: paragraphText.slice(s, e),
      findingIds: active.map((f) => f.id),
      hasWordEcho,
      hasPhraseEcho,
      hasDialogueAdverb,
      hasDialogueUncertain,
      inDialogue,
      hasOverlap: active.length > 1,
      isSelected,
      isClusterPeer: isClusterPeer && !isSelected,
    });
  }

  return segments;
}
