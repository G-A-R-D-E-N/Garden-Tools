using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.ExceptionServices;
using System.Runtime.InteropServices;
using System.Threading;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record IdenticalToMasterRow(string Key, string Signature, string? PreviousFilename);

public readonly record struct DeletedRecordCounts(int Records, int References, int Navmeshes);

public sealed record UnusedMasterList(IReadOnlyList<string> Names, bool Complete);

public readonly record struct EslEligibilityCounts(int NativeRecords, int OutOfRange, int Capacity);

public sealed record PluginValidationOptions(string? ContractJson = null, string? MinimumSeverity = null,
    IReadOnlyList<string>? ScriptDirectories = null);

public sealed record AssetSearchRequest(string? Text = null, string? Group = null, string? Folder = null,
    string? Plugin = null, string? Match = null, string? Field = null, bool? HasModel = null, string? Sort = null,
    int Limit = 0, int Offset = 0);

public sealed unsafe partial class RadicleEnvironment
{
    public string ValidatePlugin(string plugin, PluginValidationOptions? options = null)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        using var s = new NativeStrings();
        var directories = s.AddAll(options?.ScriptDirectories);
        byte* text = null;
        nuint size = 0;
        fixed (IntPtr* scripts = directories)
        {
            var native = new ValidateOptions
            {
                ContractJson = s.Add(options?.ContractJson),
                MinimumSeverity = s.Add(options?.MinimumSeverity),
                ScriptDirs = (IntPtr)scripts,
                ScriptDirCount = (nuint)directories.Length,
            };
            Call.Check(RadicleNative.EnvValidatePlugin(use.Pointer, plugin, &native, &text, &size));
        }
        return Call.TakeText(text, size);
    }

    public string? CheckQuest(string plugin, FormKey quest, int limit = 0)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        if (limit < 0) throw new ArgumentOutOfRangeException(nameof(limit));
        using var use = Use();
        using var s = new NativeStrings();
        byte* text = null;
        nuint size = 0;
        return Call.Found(RadicleNative.EnvCheckQuest(use.Pointer, plugin, s.Key(quest), (nuint)limit, &text, &size))
            ? Call.TakeText(text, size)
            : null;
    }

    public string FindUnreachable(string plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        byte* text = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvFindUnreachable(use.Pointer, plugin, &text, &size));
        return Call.TakeText(text, size);
    }

    public string FindLeveledListCycles()
    {
        using var use = Use();
        byte* text = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvLeveledListCycles(use.Pointer, &text, &size));
        return Call.TakeText(text, size);
    }

    public string MergedPatch(PluginFile patch, IReadOnlyList<string>? sources = null, bool apply = false)
    {
        ArgumentNullException.ThrowIfNull(patch);
        using var use = Use();
        using var patchUse = patch.Use();
        using var s = new NativeStrings();
        var names = s.AddAll(sources);
        byte* text = null;
        nuint size = 0;
        fixed (IntPtr* list = names)
        {
            Call.Check(RadicleNative.EnvMergedPatch(use.Pointer, patchUse.Pointer, list, (nuint)names.Length, apply ? 1 : 0,
                &text, &size));
        }
        return Call.TakeText(text, size);
    }

    public string FullMergedPatch(PluginFile patch, IReadOnlyList<string>? sources = null, bool apply = false)
    {
        ArgumentNullException.ThrowIfNull(patch);
        using var use = Use();
        using var patchUse = patch.Use();
        using var s = new NativeStrings();
        var names = s.AddAll(sources);
        byte* text = null;
        nuint size = 0;
        fixed (IntPtr* list = names)
        {
            Call.Check(RadicleNative.EnvFullMergedPatch(use.Pointer, patchUse.Pointer, list, (nuint)names.Length,
                apply ? 1 : 0, &text, &size));
        }
        return Call.TakeText(text, size);
    }

    /// <summary>patch is required when apply is true.</summary>
    public string RevertOverrides(string badPlugin, PluginFile? patch = null, string? signature = null,
        FormKey? component = null, bool apply = false)
    {
        ArgumentNullException.ThrowIfNull(badPlugin);
        if (apply) ArgumentNullException.ThrowIfNull(patch);
        using var use = Use();
        using var patchUse = patch?.Use();
        using var s = new NativeStrings();
        var key = s.Key(component);
        var filter = new RevertFilter
        {
            Signature = s.Add(signature),
            Component = component.HasValue ? (IntPtr)(&key) : IntPtr.Zero,
        };
        byte* text = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvRevertOverrides(use.Pointer, patchUse?.Pointer ?? IntPtr.Zero, badPlugin, &filter,
            apply ? 1 : 0, &text, &size));
        return Call.TakeText(text, size);
    }

    public IReadOnlyList<IdenticalToMasterRow> GetIdenticalToMaster(string plugin, int limit = 0)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        if (limit < 0) throw new ArgumentOutOfRangeException(nameof(limit));
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvIdenticalToMaster(use.Pointer, plugin, (nuint)limit, &items, &count));
        return Call.TakeStrings(items, count).Select(ParseIdenticalRow).ToArray();
    }

    public DeletedRecordCounts GetDeletedCounts(string plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        nuint records = 0;
        nuint references = 0;
        nuint navmeshes = 0;
        Call.Check(RadicleNative.EnvDeletedCounts(use.Pointer, plugin, &records, &references, &navmeshes));
        return new DeletedRecordCounts(checked((int)records), checked((int)references), checked((int)navmeshes));
    }

    public UnusedMasterList GetUnusedMasters(string plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        int complete = 0;
        Call.Check(RadicleNative.EnvUnusedMasters(use.Pointer, plugin, &items, &count, &complete));
        return new UnusedMasterList(Call.TakeStrings(items, count), complete != 0);
    }

    public EslEligibilityCounts GetEslEligibility(string plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        nuint nativeRecords = 0;
        nuint outOfRange = 0;
        nuint capacity = 0;
        Call.Check(RadicleNative.EnvEslEligibility(use.Pointer, plugin, &nativeRecords, &outOfRange, &capacity));
        return new EslEligibilityCounts(checked((int)nativeRecords), checked((int)outOfRange), checked((int)capacity));
    }

    private static IdenticalToMasterRow ParseIdenticalRow(string row)
    {
        var parts = row.Split('\t');
        if (parts.Length != 3) throw new InvalidDataException("Identical-to-master row must hold three tab-separated fields.");
        return new IdenticalToMasterRow(parts[0], parts[1], parts[2].Length == 0 ? null : parts[2]);
    }
}

public sealed record CheckFinding
{
    public required string Code { get; init; }
    public required string Severity { get; init; }
    public required string Plugin { get; init; }
    public required string Record { get; init; }
    public required string Subrecord { get; init; }
    public required string Offset { get; init; }
    public required string Target { get; init; }
    public required string Message { get; init; }

    internal static CheckFinding Parse(string row)
    {
        var parts = row.Split('\t', 8);
        if (parts.Length != 8) throw new InvalidDataException("A check finding must hold eight tab-separated fields.");
        return new CheckFinding
        {
            Code = parts[0], Severity = parts[1], Plugin = parts[2], Record = parts[3],
            Subrecord = parts[4], Offset = parts[5], Target = parts[6], Message = parts[7],
        };
    }
}

public sealed record MissingAssetRow(string Plugin, string Record, string Path);

public sealed record RecordSearchQuery(string? Text = null, string? FormId = null, IReadOnlyList<string>? Signatures = null,
    string? EditorId = null, string? EditorIdPattern = null, string? DisplayName = null, string? FieldValue = null,
    uint ConflictCategoryMask = 0, int Limit = 0);

public sealed record RecordSearchResult(IReadOnlyList<string> Rows, bool Truncated);

public sealed record PrevisIssue(int Code, string Name, string Detail);

public sealed record PrevisCellReport(FormKey Cell, int PluginIndex, bool Broken, bool Outdated, bool SkipUnsupported,
    IReadOnlyList<PrevisIssue> Issues, IReadOnlyList<PrevisIssue> OutdatedIssues, IReadOnlyList<string> Skips);

public sealed record PrevisReport(int Cells, int Broken, int Outdated, int Skipped, int CdxFiles, int CdxRows, int CsgFiles,
    int CsgRows, int CsgChunks, int TomeFiles, int OcNifFiles, IReadOnlyList<string> Problems,
    IReadOnlyList<PrevisCellReport> CellReports);

public sealed unsafe partial class RadicleEnvironment
{
    public IReadOnlyList<CheckFinding> CheckErrors(string? plugin = null, int limit = 0)
    {
        if (limit < 0) throw new ArgumentOutOfRangeException(nameof(limit));
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvCheckErrors(use.Pointer, plugin, (nuint)limit, &items, &count));
        return Call.TakeStrings(items, count).Select(CheckFinding.Parse).ToArray();
    }

    public IReadOnlyList<MissingAssetRow> MissingAssets(AssetResolver assets, string? plugin = null)
    {
        ArgumentNullException.ThrowIfNull(assets);
        using var use = Use();
        using var assetUse = assets.Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvMissingAssets(use.Pointer, assetUse.Pointer, plugin, &items, &count));
        return Call.TakeStrings(items, count).Select(row =>
        {
            var parts = row.Split('\t', 3);
            if (parts.Length != 3) throw new InvalidDataException("A missing-asset row must hold three tab-separated fields.");
            return new MissingAssetRow(parts[0], parts[1], parts[2]);
        }).ToArray();
    }

    public IReadOnlyList<string> RecordJson(string plugin, string formKey, bool includeRaw = false)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        ArgumentNullException.ThrowIfNull(formKey);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvRecordJson(use.Pointer, plugin, formKey, includeRaw ? 1 : 0, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public RecordSearchResult SearchRecords(RecordSearchQuery query, StringTables? strings = null)
    {
        ArgumentNullException.ThrowIfNull(query);
        if (query.Limit < 0) throw new ArgumentOutOfRangeException(nameof(query));
        if (strings is not null && strings.Owner != this)
            throw new ArgumentException("The string tables do not belong to this environment.", nameof(strings));
        using var use = Use();
        using var stringsUse = strings is null ? default : strings.Borrow();
        using var s = new NativeStrings();
        var signatures = s.AddAll(query.Signatures);
        IntPtr* items = null;
        nuint count = 0;
        int truncated = 0;
        fixed (IntPtr* signaturePointer = signatures)
        {
            var native = new Native.RecordSearch
            {
                Text = s.Add(query.Text), FormId = s.Add(query.FormId),
                Signatures = (IntPtr)signaturePointer, SignatureCount = (nuint)signatures.Length,
                EditorId = s.Add(query.EditorId), EditorIdPattern = s.Add(query.EditorIdPattern),
                DisplayName = s.Add(query.DisplayName), FieldValue = s.Add(query.FieldValue),
                ConflictCategoryMask = query.ConflictCategoryMask, Limit = (nuint)query.Limit,
            };
            Call.Check(strings is null
                ? RadicleNative.EnvSearchRecords(use.Pointer, &native, &items, &count, &truncated)
                : RadicleNative.EnvSearchRecordsWithStrings(use.Pointer, &native, stringsUse.Pointer, &items, &count, &truncated));
        }
        return new RecordSearchResult(Call.TakeStrings(items, count), truncated != 0);
    }

    public IReadOnlyList<string> DiffPlugins(string beforePlugin, string afterPlugin)
    {
        ArgumentNullException.ThrowIfNull(beforePlugin);
        ArgumentNullException.ThrowIfNull(afterPlugin);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvDiffPlugins(use.Pointer, beforePlugin, afterPlugin, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public PrevisReport PrevisScan(string dataDirectory)
    {
        ArgumentNullException.ThrowIfNull(dataDirectory);
        using var use = Use();
        IntPtr report;
        Call.Check(RadicleNative.PrevisScan(use.Pointer, dataDirectory, &report));
        return ReadPrevisReport(report);
    }

    public PrevisReport PrevisScanRoots(IReadOnlyList<string> roots)
    {
        ArgumentNullException.ThrowIfNull(roots);
        using var use = Use();
        using var strings = new NativeStrings();
        var pointers = strings.AddAll(roots);
        IntPtr report;
        fixed (IntPtr* items = pointers)
            Call.Check(RadicleNative.PrevisScanRoots(use.Pointer, items, (nuint)pointers.Length, &report));
        return ReadPrevisReport(report);
    }

    private static PrevisReport ReadPrevisReport(IntPtr report)
    {
        try
        {
            Native.PrevisSummary summary;
            Call.Check(RadicleNative.PrevisReportSummary(report, &summary));
            var problems = new List<string>();
            for (nuint i = 0; i < summary.ProblemCount; ++i)
            {
                IntPtr detail;
                Call.Check(RadicleNative.PrevisReportProblem(report, i, &detail));
                problems.Add(Utf8.Read(detail) ?? string.Empty);
            }
            var cells = new List<PrevisCellReport>();
            var cellCount = RadicleNative.PrevisReportCellCount(report);
            for (nuint i = 0; i < cellCount; ++i)
            {
                Native.PrevisCell cell;
                Call.Check(RadicleNative.PrevisReportCell(report, i, &cell));
                var issues = new List<PrevisIssue>();
                for (nuint j = 0; j < cell.IssueCount; ++j)
                {
                    int code;
                    IntPtr detail;
                    Call.Check(RadicleNative.PrevisReportIssue(report, i, j, &code, &detail));
                    issues.Add(new PrevisIssue(code, Utf8.Read(RadicleNative.PrevisIssueName(code)) ?? "unknown", Utf8.Read(detail) ?? string.Empty));
                }
                var outdated = new List<PrevisIssue>();
                for (nuint j = 0; j < cell.OutdatedIssueCount; ++j)
                {
                    int code;
                    IntPtr detail;
                    Call.Check(RadicleNative.PrevisReportOutdatedIssue(report, i, j, &code, &detail));
                    outdated.Add(new PrevisIssue(code, Utf8.Read(RadicleNative.PrevisIssueName(code)) ?? "unknown", Utf8.Read(detail) ?? string.Empty));
                }
                var skips = new List<string>();
                for (nuint j = 0; j < cell.SkipCount; ++j)
                {
                    IntPtr detail;
                    Call.Check(RadicleNative.PrevisReportSkip(report, i, j, &detail));
                    skips.Add(Utf8.Read(detail) ?? string.Empty);
                }
                cells.Add(new PrevisCellReport(FormKey.Required(cell.Cell, "previs cell"), checked((int)cell.PluginIndex),
                    cell.Broken != 0, cell.Outdated != 0, cell.SkipUnsupported != 0, issues, outdated, skips));
            }
            return new PrevisReport(checked((int)summary.Cells), checked((int)summary.Broken), checked((int)summary.Outdated),
                checked((int)summary.Skipped), checked((int)summary.CdxFiles), checked((int)summary.CdxRows),
                checked((int)summary.CsgFiles), checked((int)summary.CsgRows), checked((int)summary.CsgChunks),
                checked((int)summary.TomeFiles), checked((int)summary.OcNifFiles), problems, cells);
        }
        finally { RadicleNative.PrevisReportDestroy(report); }
    }

    public IReadOnlyList<string> GetPluginSignatureCounts(string plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvPluginSignatureCounts(use.Pointer, plugin, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> GetPluginRecordKeys(string plugin, string signature)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        ArgumentNullException.ThrowIfNull(signature);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvPluginRecordKeys(use.Pointer, plugin, signature, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> ClassifyConflictsWithOwner(string? modGroups = null)
    {
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvClassifyConflictsWithOwner(use.Pointer, modGroups, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public (bool Loses, IReadOnlyList<string> OverriddenBy) CheckOverride(string targetPlugin, FormKey key)
    {
        ArgumentNullException.ThrowIfNull(targetPlugin);
        using var use = Use();
        using var s = new NativeStrings();
        int loses = 0;
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvOverrideCheck(use.Pointer, targetPlugin, s.Key(key), &loses, &items, &count));
        return (loses != 0, Call.TakeStrings(items, count));
    }

    public IReadOnlyList<string> GetVersionStack(FormKey key)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvVersionStack(use.Pointer, s.Key(key), &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> GetRecordDiff(FormKey key, bool includeRaw = false)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvRecordDiff(use.Pointer, s.Key(key), includeRaw ? 1 : 0, &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> GetRecordUseInfo(FormKey key)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvRecordUseInfo(use.Pointer, s.Key(key), &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> GetRecordDependencies(FormKey key)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvRecordDependencies(use.Pointer, s.Key(key), &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> GetRecordHistory(FormKey key)
    {
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvRecordHistory(use.Pointer, s.Key(key), &items, &count));
        return Call.TakeStrings(items, count);
    }

    public IReadOnlyList<string> DiffPluginFile(string loadedPlugin, string path)
    {
        ArgumentNullException.ThrowIfNull(loadedPlugin);
        ArgumentNullException.ThrowIfNull(path);
        using var use = Use();
        IntPtr* items = null;
        nuint count = 0;
        Call.Check(RadicleNative.EnvDiffPluginFile(use.Pointer, loadedPlugin, path, &items, &count));
        return Call.TakeStrings(items, count);
    }
}

public sealed unsafe partial class RadicleEnvironment
{
    public string DescribeModGroupsJson(string? storedJson = null)
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvDescribeModGroups(use.Pointer, storedJson, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static string ModGroupsStoredFromRows(string rowsJson)
    {
        ArgumentNullException.ThrowIfNull(rowsJson);
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.ModGroupsStoredFromRows(rowsJson, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public static (string StoredJson, int Imported) ImportModGroups(string text, bool replace, string? storedJson = null)
    {
        ArgumentNullException.ThrowIfNull(text);
        byte* bytes = null;
        nuint size = 0;
        nuint imported = 0;
        Call.Check(RadicleNative.ModGroupsImport(text, replace ? 1 : 0, storedJson, &bytes, &size, &imported));
        return (Call.TakeText(bytes, size), checked((int)imported));
    }

    public (string StoredJson, int Changed) UpdateModGroupCrcs(string? storedJson, ModGroupCrcMode mode, string? name = null)
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        nuint changed = 0;
        Call.Check(RadicleNative.EnvUpdateModGroupCrcs(use.Pointer, storedJson, name, (uint)mode, &bytes, &size, &changed));
        return (Call.TakeText(bytes, size), checked((int)changed));
    }

    public string LoadOrderHealthJson(IReadOnlyList<bool>? writable = null)
    {
        using var use = Use();
        var count = (int)RadicleNative.EnvPluginCount(use.Pointer);
        if (writable is not null && writable.Count != count)
            throw new ArgumentException("writable needs one flag per loaded plugin.", nameof(writable));
        var flags = writable?.Select(flag => flag ? 1 : 0).ToArray();
        byte* bytes = null;
        nuint size = 0;
        fixed (int* mask = flags) Call.Check(RadicleNative.EnvLoadOrderHealth(use.Pointer, mask, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public string PluginWorklistJson(int pluginIndex, string? kind = null, string? signature = null, int limit = 0, int offset = 0)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(pluginIndex);
        ArgumentOutOfRangeException.ThrowIfNegative(limit);
        ArgumentOutOfRangeException.ThrowIfNegative(offset);
        using var use = Use();
        using var strings = new NativeStrings();
        var query = new WorklistQuery { Kind = strings.Add(kind), Signature = strings.Add(signature), Limit = (nuint)limit, Offset = (nuint)offset };
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvPluginWorklist(use.Pointer, (nuint)pluginIndex, &query, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public string BrowseAssetCategoriesJson(string? plugin = null)
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvBrowseAssetCategories(use.Pointer, plugin, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public string BrowseAssetFolderJson(string? path = null, string? group = null, int depth = 0)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(depth);
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvBrowseAssetFolder(use.Pointer, path, group, (nuint)depth, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public string SearchAssetsJson(AssetSearchRequest request, StringTables? strings = null)
    {
        ArgumentNullException.ThrowIfNull(request);
        ArgumentOutOfRangeException.ThrowIfNegative(request.Limit);
        ArgumentOutOfRangeException.ThrowIfNegative(request.Offset);
        using var use = Use();
        using var tables = strings is null ? default : strings.Borrow();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvSearchAssets(use.Pointer, strings is null ? IntPtr.Zero : tables.Pointer, request.Text,
            request.Group, request.Folder, request.Plugin, request.Match, request.Field,
            request.HasModel is { } hasModel ? (hasModel ? 1 : 0) : -1, request.Sort, (nuint)request.Limit,
            (nuint)request.Offset, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public string ExportDialogueJson(int pluginIndex, FormKey? quest = null, AssetResolver? assets = null, string? language = null)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(pluginIndex);
        using var use = Use();
        using var assetUse = assets is null ? default : assets.Use();
        using var strings = new NativeStrings();
        var key = strings.Key(quest);
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.EnvExportDialogue(use.Pointer, (nuint)pluginIndex, quest is null ? null : &key,
            assets is null ? IntPtr.Zero : assetUse.Pointer, language, &bytes, &size));
        return Call.TakeText(bytes, size);
    }
}

public sealed unsafe partial class PluginFile
{
    /// <summary>Invariant: the result rows must be freed whatever the status.</summary>
    public IReadOnlyList<string> ApplyRecordJson(FormKey record, string json, uint options = 0)
    {
        ArgumentNullException.ThrowIfNull(json);
        using var use = Use();
        using var s = new NativeStrings();
        IntPtr* items = null;
        nuint count = 0;
        var status = RadicleNative.PluginApplyRecordJson(use.Pointer, s.Key(record), json, options, &items, &count);
        var message = status == Status.Ok ? null : Utf8.Read(RadicleNative.LastError());
        var rows = Call.TakeStrings(items, count);
        if (status != Status.Ok)
            throw new RadicleException(status, (message ?? status.ToString()) + (rows.Length == 0 ? "" : ": " + string.Join("; ", rows)));
        return rows;
    }
}
