import { useRef, useState } from 'react';
import {
  cancelRun, mergeDefaultValues, planSuite, runQueue, startRun,
  type DiagContext, type NotRun, type RunRecord, type ToolInfo,
} from './debugTools';
import { errorText } from '../../core/errors';
import type { useSuiteGate } from './useSuiteGate';
import type { useToolRuns } from './useToolRuns';
import type { ToolForm } from './useToolForm';

export interface SuiteRun {
  id: string;
  label: string;
  at: string;
  context: DiagContext | null;
  contextWarning: string;
  records: RunRecord[];
  notRun: NotRun[];
  stopped: boolean;
}

export interface SuiteLive {
  label: string;
  total: number;
  index: number;
  title: string;
  stopping: boolean;
}

type ContextRefresh = () => Promise<{ context: DiagContext | null; warning: string }>;

interface LauncherOptions {
  form: ToolForm;
  context: DiagContext | null;
  refreshContext: ContextRefresh;
  runs: ReturnType<typeof useToolRuns>;
  setError: (message: string) => void;
}

export function useToolLauncher({ form, context, refreshContext, runs, setError }: LauncherOptions) {
  const { setPolling, poll } = runs;

  const startTool = async (tool: ToolInfo, sourceValues?: Record<string, string>): Promise<string> => {
    const runId = await startRun(tool.id, form.paramsOf(tool, sourceValues));
    setPolling(true);
    void poll();
    return runId;
  };

  const start = async (tool: ToolInfo) => {
    setError('');
    if (!context || context.loadOrder.length === 0) void refreshContext();
    try {
      await startTool(tool);
    } catch (e) {
      setError(errorText(e));
    }
  };

  const cancel = async () => {
    try {
      await cancelRun();
      await poll();
    } catch (e) {
      setError(errorText(e));
    }
  };

  return { startTool, start, cancel };
}

interface SuiteOptions {
  gate: ReturnType<typeof useSuiteGate>;
  form: ToolForm;
  refreshContext: ContextRefresh;
  runs: ReturnType<typeof useToolRuns>;
  launcher: ReturnType<typeof useToolLauncher>;
  setError: (message: string) => void;
  onFinished: (suiteId: string) => void;
}

export function useSuiteRunner({ gate, form, refreshContext, runs, launcher, setError, onFinished }: SuiteOptions) {
  const [includeExpensive, setIncludeExpensive] = useState(false);
  const [suites, setSuites] = useState<SuiteRun[]>([]);
  const [suiteLive, setSuiteLive] = useState<SuiteLive | null>(null);
  const [suiteStarting, setSuiteStarting] = useState(false);
  const suiteStartingRef = useRef(false);
  const busy = runs.status?.active === true || suiteLive !== null || suiteStarting;

  const runSuite = async (label: string, groupTools: ToolInfo[]) => {
    if (busy || suiteStartingRef.current) return;
    const id = gate.begin();
    if (!id) return;
    suiteStartingRef.current = true;
    setSuiteStarting(true);
    setError('');
    try {
      const refreshed = await refreshContext();
      if (gate.stopped()) return;
      const freshContext = refreshed.context;
      const suiteValues = mergeDefaultValues(form.values, groupTools, freshContext);
      const plan = planSuite(
        groupTools,
        tool => form.blockReason(tool, suiteValues, freshContext),
        includeExpensive,
      );
      let index = 0;
      setSuiteLive({ label, total: plan.tools.length, index: 0, title: '', stopping: false });
      const outcome = await runQueue(plan.tools, {
        stopped: gate.stopped,
        start: async tool => {
          index += 1;
          setSuiteLive(prev => prev && { ...prev, index, title: tool.title });
          return runs.waitFor(await launcher.startTool(tool, suiteValues));
        },
      });
      setSuites(prev => [{
        id,
        label,
        at: new Date().toISOString(),
        context: freshContext,
        contextWarning: refreshed.warning,
        records: outcome.records,
        notRun: [...plan.notRun, ...outcome.notRun],
        stopped: outcome.stopped,
      }, ...prev]);
      onFinished(id);
    } finally {
      suiteStartingRef.current = false;
      setSuiteStarting(false);
      setSuiteLive(null);
      gate.end();
    }
  };

  const stopSuite = async (cancelCurrent: boolean) => {
    gate.requestStop();
    setSuiteLive(prev => prev && { ...prev, stopping: true });
    if (cancelCurrent) await launcher.cancel();
  };

  return { includeExpensive, setIncludeExpensive, suites, suiteLive, busy, runSuite, stopSuite };
}

export type SuiteRunner = ReturnType<typeof useSuiteRunner>;
