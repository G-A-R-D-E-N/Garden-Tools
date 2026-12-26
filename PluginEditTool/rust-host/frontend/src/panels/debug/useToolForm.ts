import { useMemo, useState } from 'react';
import { mergeDefaultValues, outputDirProblem, type DiagContext, type ToolInfo } from './debugTools';
import { getArchive } from '../../core/backend';
import { errorText } from '../../core/errors';

export function useToolForm(tools: ToolInfo[], context: DiagContext | null, setError: (message: string) => void) {
  const [values, setValues] = useState<Record<string, string>>({});
  const [outDirs, setOutDirs] = useState<Record<string, string>>({});
  const effectiveValues = useMemo(
    () => mergeDefaultValues(values, tools, context),
    [values, tools, context],
  );

  const valueOf = (tool: ToolInfo, name: string, sourceValues: Record<string, string> = effectiveValues) =>
    (sourceValues[`${tool.id}|${name}`] ?? '').trim();
  const outDirOf = (tool: ToolInfo) => (outDirs[tool.id] ?? '').trim();

  const blockReason = (
    tool: ToolInfo,
    sourceValues: Record<string, string> = effectiveValues,
    sourceContext: DiagContext | null = context,
  ): string => {
    if (!tool.available) return tool.unavailableReason || 'unavailable';
    const missing = tool.params.find(param => param.required && !valueOf(tool, param.name, sourceValues));
    if (missing) return `required: ${missing.label}`;
    if (tool.writes && !tool.needsOutputDir) return 'this writing tool offers no output folder';
    if (tool.needsOutputDir) {
      if (!outDirOf(tool)) return 'type an output folder';
      return outputDirProblem(outDirOf(tool), sourceContext?.dataDir ?? '');
    }
    return '';
  };

  const paramsOf = (tool: ToolInfo, sourceValues: Record<string, string> = effectiveValues) => {
    const params: Record<string, string> = {};
    for (const param of tool.params) {
      const value = valueOf(tool, param.name, sourceValues);
      if (value) params[param.name] = value;
    }
    if (tool.needsOutputDir) params.outputDir = outDirOf(tool);
    return params;
  };

  const setValue = (key: string, value: string) => setValues(prev => ({ ...prev, [key]: value }));
  const setOutDir = (toolId: string, dir: string) => setOutDirs(prev => ({ ...prev, [toolId]: dir }));

  const browseOutputDir = async (tool: ToolInfo) => {
    try {
      const dir = await getArchive()?.BrowseForFolder('Choose an output folder');
      if (dir) setOutDir(tool.id, dir);
    } catch (e) {
      setError(errorText(e));
    }
  };

  return { values, effectiveValues, outDirs, outDirOf, blockReason, paramsOf, setValue, setOutDir, browseOutputDir };
}

export type ToolForm = ReturnType<typeof useToolForm>;
