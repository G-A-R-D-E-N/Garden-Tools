import type { CrashAnalysis, CrashFinding } from './backend';

/** The part of the Rust `CrashAnalysisResult` the crash log panel can show. */
interface HostCrashReport {
  format?: string;
  exceptionCode?: string | null;
  faultingModule?: string | null;
  verdicts?: {
    kind: string; title: string; summary: string; confidence: CrashFinding['severity'];
    suspects: { name: string }[]; evidence: string[]; advice: string[];
  }[];
}

const LOGGERS: Record<string, string> = {
  buffout4_log: 'Buffout 4',
  crash_logger_log: 'Crash Logger',
  dump_diver_json: 'Dump Diver',
};

const REDUCED_NOTE = 'This version reads less of a crash log: the call stack, records, meshes, '
  + 'plugin comparison and system details are not analyzed.';

export function adaptCrashReport(value: unknown): CrashAnalysis {
  const { format = '', exceptionCode, faultingModule, verdicts = [] } = value as HostCrashReport;
  return {
    reduced: true,
    recognized: format in LOGGERS,
    logger: LOGGERS[format] ?? '',
    loggerVersion: '',
    gameVersion: '',
    exception: exceptionCode ?? '',
    accessDetail: '',
    crashAddress: '',
    crashModule: faultingModule ?? '',
    crashOffset: '',
    findings: verdicts.map(v => ({
      heuristic: v.kind,
      severity: v.confidence,
      title: v.title,
      subject: v.suspects.map(s => s.name).join(', ') || 'no single suspect',
      explanation: [v.summary, ...v.evidence, ...v.advice].join(' '),
    })),
    warnings: [REDUCED_NOTE],
    callStack: [],
    logPlugins: [],
    f4sePlugins: [],
    formIds: [],
    assets: [],
    assetsChecked: false,
    modules: [],
    pluginDiff: { missingNow: [], addedSince: [], reordered: [] },
  };
}
