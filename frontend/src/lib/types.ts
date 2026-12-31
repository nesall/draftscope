export interface TextSpan {
  byte_start: number;
  byte_end: number;
  char_start: number;
  char_end: number;
  utf16_start: number;
  utf16_end: number;
}

export interface Warning {
  code: string;
  message: string;
  span: TextSpan | null;
}

export type ParagraphMode = 'auto' | 'blank_line' | 'single_newline';
export type QuoteStyle = 'double' | 'single';

export interface RepetitionConfig {
  enabled: boolean;
  proximity_window_words: number;
  min_word_length: number;
  ignore_stop_words: boolean;
  detect_phrases: boolean;
  phrase_min_n: number;
  phrase_max_n: number;
  phrase_window_words: number;
  excluded_words: string[];
}

export interface DialogueConfig {
  enabled: boolean;
  quote_style: QuoteStyle;
  rolling_window_words: number;
  rolling_step_words: number;
  detect_attribution_adverbs: boolean;
}

export interface ReadabilityConfig {
  enabled: boolean;
}

export interface AnalysisConfig {
  paragraph_mode: ParagraphMode;
  filter_stop_words_in_top_words: boolean;
  top_words_limit: number;
  include_tokens: boolean;
  manual_chapter_paragraph_indices: number[];
  repetition: RepetitionConfig;
  dialogue: DialogueConfig;
  readability: ReadabilityConfig;
}

export interface Chapter {
  id: number;
  title: string;
  auto_detected: boolean;
  span: TextSpan;
  paragraph_start: number;
  paragraph_end: number;
  sentence_start: number;
  sentence_end: number;
  word_count: number;
}

export interface Paragraph {
  id: number;
  span: TextSpan;
  chapter_idx: number;
  sentence_start: number;
  sentence_end: number;
  word_count: number;
  is_heading: boolean;
  is_scene_break: boolean;
}

export interface Sentence {
  id: number;
  span: TextSpan;
  chapter_idx: number;
  paragraph_idx: number;
  token_start: number;
  token_end: number;
  word_count: number;
}

export interface DocumentModel {
  source_name: string;
  source_format: string;
  text: string;
  chapters: Chapter[];
  paragraphs: Paragraph[];
  sentences: Sentence[];
  warnings: Warning[];
}

export interface LengthDistribution {
  count: number;
  min: number;
  max: number;
  mean: number;
  median: number;
  stddev: number;
  p10: number;
  p25: number;
  p75: number;
  p90: number;
  outlier_threshold_high: number;
  outlier_indices: number[];
}

export interface GlobalStats {
  word_count: number;
  unique_word_count: number;
  sentence_count: number;
  paragraph_count: number;
  chapter_count: number;
  char_count: number;
  byte_count: number;
  sentence_length: LengthDistribution;
  paragraph_length: LengthDistribution;
}

export interface ChapterStats {
  chapter_id: number;
  title: string;
  word_count: number;
  sentence_count: number;
  paragraph_count: number;
  mean_sentence_length: number;
  median_sentence_length: number;
  finding_count: number;
  findings_per_1000_words: number;
  dialogue_word_count: number;
  dialogue_word_percent: number;
  flesch_reading_ease: number;
  flesch_kincaid_grade: number;
}

export interface WordFrequency {
  word: string;
  count: number;
  per_1000_words: number;
}

export interface Finding {
  id: string;
  analyzer: 'repetition' | 'dialogue' | string;
  kind: 'word_echo' | 'phrase_echo' | 'dialogue_adverb' | 'dialogue_uncertain' | string;
  severity: 'notice' | 'warning' | string;
  uncertain: boolean;
  label: string;
  explanation: string;
  chapter_idx: number;
  paragraph_idx: number;
  sentence_idx: number;
  span: TextSpan;
  cluster_id: string;
  details: Record<string, unknown>;
}

export interface RepetitionCluster {
  cluster_id: string;
  kind: 'word_echo' | 'phrase_echo' | string;
  term: string;
  occurrence_count: number;
  global_count: number;
  min_distance_words: number;
  finding_ids: string[];
}

export interface DialogueSpan {
  id: string;
  chapter_idx: number;
  paragraph_idx: number;
  span: TextSpan;
  word_count: number;
  multi_paragraph_continuation: boolean;
  uncertain: boolean;
  attribution_verb: string | null;
  attribution_span: TextSpan | null;
  adverb: string | null;
  adverb_span: TextSpan | null;
}

export interface AttributionVerbCount {
  verb: string;
  count: number;
  per_1000_dialogue_words: number;
}

export interface DialogueWindow {
  window_index: number;
  start_word_idx: number;
  end_word_idx: number;
  chapter_idx: number;
  span: TextSpan;
  dialogue_word_count: number;
  total_word_count: number;
  dialogue_percent: number;
}

export interface DialogueReport {
  dialogue_span_count: number;
  uncertain_span_count: number;
  dialogue_word_count: number;
  narrative_word_count: number;
  dialogue_word_percent: number;
  dialogue_adverb_count: number;
  attribution_verbs: AttributionVerbCount[];
  rolling_windows: DialogueWindow[];
  spans: DialogueSpan[];
}

export interface ReadabilityMetrics {
  valid: boolean;
  word_count: number;
  sentence_count: number;
  syllable_count: number;
  avg_sentence_length: number;
  avg_syllables_per_word: number;
  flesch_reading_ease: number;
  flesch_kincaid_grade: number;
}

export interface ChapterReadability {
  chapter_id: number;
  title: string;
  metrics: ReadabilityMetrics;
}

export interface ReadabilityReport {
  global: ReadabilityMetrics;
  chapters: ChapterReadability[];
  disclaimer: string;
}

export interface ReportMeta {
  engine_version: string;
  schema_version: string;
  rules_hash: string;
  lexicon_version: string;
  config: AnalysisConfig;
}

export interface AnalysisReport {
  schema_version: string;
  meta: ReportMeta;
  document: DocumentModel;
  stats: {
    global: GlobalStats;
    chapters: ChapterStats[];
    top_words: WordFrequency[];
    readability: ReadabilityReport;
  };
  dialogue: DialogueReport;
  findings: Finding[];
  repetition_clusters: RepetitionCluster[];
}

export interface VersionInfo {
  version: string;
  schema_version?: string;
}

export interface FileDialogResult {
  cancelled: boolean;
  busy?: boolean;
  path?: string;
}

export function createDefaultConfig(): AnalysisConfig {
  return {
    paragraph_mode: 'auto',
    filter_stop_words_in_top_words: true,
    top_words_limit: 50,
    include_tokens: false,
    manual_chapter_paragraph_indices: [],
    repetition: {
      enabled: true,
      proximity_window_words: 50,
      min_word_length: 4,
      ignore_stop_words: true,
      detect_phrases: true,
      phrase_min_n: 2,
      phrase_max_n: 4,
      phrase_window_words: 150,
      excluded_words: [],
    },
    dialogue: {
      enabled: true,
      quote_style: 'double',
      rolling_window_words: 250,
      rolling_step_words: 100,
      detect_attribution_adverbs: true,
    },
    readability: {
      enabled: true,
    },
  };
}
