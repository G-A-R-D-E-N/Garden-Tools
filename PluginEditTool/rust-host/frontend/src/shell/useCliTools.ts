import { useEffect, useState } from 'react';
import { errorText } from '../core/errors';
import type { SettingsHost } from '../core/hosts/settings';
import { host, type Settings } from './settingsModel';

type OpenCodeAuth = { loggedIn: boolean; summary: string };

async function readOpenCodeInfo(
  h: SettingsHost,
  cliPath: string,
  { auth, models, error }: {
    auth: (value: OpenCodeAuth) => void;
    models: (value: string[]) => void;
    error: (text: string) => void;
  },
  alive: () => boolean = () => true,
) {
  if (h.OpenCodeAuthStatus) {
    const status = JSON.parse(await h.OpenCodeAuthStatus(cliPath)) as { loggedIn?: boolean; summary?: string };
    if (alive()) auth({ loggedIn: !!status.loggedIn, summary: status.summary || '' });
  }
  if (h.ListOpenCodeModels) {
    const res = JSON.parse(await h.ListOpenCodeModels(cliPath)) as { ok?: boolean; models?: string[]; error?: string };
    if (!alive()) return;
    if (res.ok && Array.isArray(res.models)) models(res.models);
    else if (res.error) error(res.error);
  }
}

function useOpenCodeModels(s: Settings | null, setOpenCodeTest: (text: string) => void) {
  const [openCodeAuth, setOpenCodeAuth] = useState<OpenCodeAuth | null>(null);
  const [openCodeModels, setOpenCodeModels] = useState<string[]>([]);
  const [openCodeLoading, setOpenCodeLoading] = useState(false);

  const refreshOpenCode = async (pathOverride?: string) => {
    const h = host();
    if (!h) return;
    const cliPath = pathOverride ?? s?.OpenCodePath ?? '';
    setOpenCodeLoading(true);
    try {
      await readOpenCodeInfo(h, cliPath, { auth: setOpenCodeAuth, models: setOpenCodeModels, error: setOpenCodeTest });
    } catch (e) {
      setOpenCodeTest('✗ ' + errorText(e));
    } finally {
      setOpenCodeLoading(false);
    }
  };

  useEffect(() => {
    if (s?.AiProvider !== 'opencode') return;
    const h = host();
    if (!h) return;
    let cancelled = false;
    const cliPath = s.OpenCodePath || '';
    (async () => {
      try {
        const sink = { auth: setOpenCodeAuth, models: setOpenCodeModels, error: setOpenCodeTest };
        await readOpenCodeInfo(h, cliPath, sink, () => !cancelled);
      } catch (e) {
        if (!cancelled) setOpenCodeTest('✗ ' + errorText(e));
      }
    })();
    return () => { cancelled = true; };
  }, [s?.AiProvider, s?.OpenCodePath, setOpenCodeTest]);

  return { openCodeAuth, openCodeModels, openCodeLoading, refreshOpenCode };
}

function useOpenCodeActions(s: Settings | null, setOpenCodeTest: (text: string) => void) {
  const [openCodeInstalling, setOpenCodeInstalling] = useState(false);

  const testOpenCode = async () => {
    const h = host();
    if (!h || !s || !h.TestOpenCode) return;
    setOpenCodeTest('Testing…');
    try { setOpenCodeTest(await h.TestOpenCode(s.OpenCodePath || '')); }
    catch (e) { setOpenCodeTest('✗ ' + errorText(e)); }
  };

  const loginOpenCode = async () => {
    const h = host();
    if (!h || !s || !h.LoginOpenCode) return;
    setOpenCodeTest('Opening login terminal…');
    try {
      const res = JSON.parse(await h.LoginOpenCode(s.OpenCodePath || '')) as { message?: string };
      setOpenCodeTest(res.message || 'Launched OpenCode login.');
    } catch (e) {
      setOpenCodeTest('✗ ' + errorText(e));
    }
  };

  const installOpenCodeMcp = async () => {
    const h = host();
    if (!h || !s || !h.InstallOpenCodeMcp || openCodeInstalling) return;
    setOpenCodeInstalling(true);
    setOpenCodeTest('Installing MCP in OpenCode…');
    try {
      const res = JSON.parse(await h.InstallOpenCodeMcp(s.OpenCodeModel || '', 'attach')) as { message?: string };
      setOpenCodeTest(res.message || 'Installed fo4editor MCP in OpenCode.');
    } catch (e) {
      setOpenCodeTest('✗ ' + errorText(e));
    } finally {
      setOpenCodeInstalling(false);
    }
  };

  return { openCodeInstalling, testOpenCode, loginOpenCode, installOpenCodeMcp };
}

export function useCliTools(s: Settings | null) {
  const [claudeTest, setClaudeTest] = useState('');
  const [openCodeTest, setOpenCodeTest] = useState('');
  const models = useOpenCodeModels(s, setOpenCodeTest);
  const actions = useOpenCodeActions(s, setOpenCodeTest);

  const testClaude = async () => {
    const h = host();
    if (!h || !s) return;
    setClaudeTest('Testing…');
    try { setClaudeTest(await h.TestClaude(s.ClaudeCodePath || '')); }
    catch (e) { setClaudeTest('✗ ' + errorText(e)); }
  };

  return { ...models, ...actions, claudeTest, openCodeTest, testClaude };
}

export type CliTools = ReturnType<typeof useCliTools>;
