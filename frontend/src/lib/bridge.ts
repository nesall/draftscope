import type {
  AnalysisConfig,
  AnalysisReport,
  FileDialogResult,
  VersionInfo,
} from './types';

declare global {
  interface Window {
    invoke?: (cmd: string, payload?: unknown) => Promise<unknown>;
  }
}

export function isNativeBridge(): boolean {
  return typeof window.invoke === 'function';
}

function normalizeError(err: unknown): Error {
  if (err instanceof Error) return err;
  if (err && typeof err === 'object' && 'error' in err) {
    return new Error(String((err as { error: unknown }).error));
  }
  return new Error(String(err));
}

export async function invoke<T>(
  cmd: string,
  payload: Record<string, unknown> = {},
): Promise<T> {
  if (typeof window.invoke === 'function') {
    try {
      return (await window.invoke(cmd, payload)) as T;
    } catch (err) {
      throw normalizeError(err);
    }
  }

  // Standalone browser fallback for UI-only iteration (npm run dev without webview)
  if (cmd === 'get_version') {
    return { version: 'dev-mock', schema_version: '1.0.0' } as T;
  }
  if (cmd === 'open_file_dialog') {
    return { cancelled: true } as T;
  }
  throw new Error(`No native webview bridge available for command: ${cmd}`);
}

export function getVersion(): Promise<VersionInfo> {
  return invoke<VersionInfo>('get_version');
}

export function openFileDialog(): Promise<FileDialogResult> {
  return invoke<FileDialogResult>('open_file_dialog');
}

export function analyzeFile(
  path: string,
  config: AnalysisConfig,
): Promise<AnalysisReport> {
  return invoke<AnalysisReport>('analyze_file', { path, config });
}

export function analyzeText(
  text: string,
  sourceName: string,
  sourceFormat: string,
  config: AnalysisConfig,
): Promise<AnalysisReport> {
  return invoke<AnalysisReport>('analyze_text', {
    text,
    source_name: sourceName,
    source_format: sourceFormat,
    config,
  });
}
