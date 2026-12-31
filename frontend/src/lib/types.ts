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

export interface AnalysisConfig {
  paragraph_mode: ParagraphMode;
  filter_stop_words_in_top_words: boolean;
  top_words_limit: number;
  include_tokens: boolean;
  manual_chapter_paragraph_indices: number[];
  repetition: RepetitionConfig;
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
}

export interface WordFrequency {
  word: string;
  count: number;
  per_1000_words: number;
}

export interface Finding {
  id: string;
  analyzer: string;
  kind: 'word_echo' | 'phrase_echo' | string;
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
  };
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
  };
}
