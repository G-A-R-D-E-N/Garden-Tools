/**
 * Compatibility layer mapping classic pre-Rust frontend RPC calls onto the
 * targets and method signatures exposed by `crates/fo4ide-host`.
 */
export { adaptQuestStructureFallback } from './rpcCompatQuest';
export { mergeWorkspacePlugins } from './rpcCompatRecords';
export { normalizeRpcResult } from './rpcCompatResults';
export { resolveCompatCall, UNPORTED_TARGETS, type CompatResolution } from './rpcCompatRoutes';
