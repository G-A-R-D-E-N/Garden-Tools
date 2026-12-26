using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed unsafe class StringTables : IDisposable
{
    private readonly StringsHandle _handle;
    private readonly RadicleEnvironment _env;

    static StringTables() => RadicleLibrary.Register();

    private StringTables(IntPtr handle, RadicleEnvironment env)
    {
        _handle = new StringsHandle(handle);
        _env = env;
    }

    internal RadicleEnvironment Owner => _env;

    private HandleUse Use() => new(_handle, nameof(StringTables));

    internal HandleUse Borrow() => Use();

    public string? RecordText(Record record, string path, int index = 0)
    {
        ArgumentNullException.ThrowIfNull(path);
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        if (record.Owner != _env)
            throw new ArgumentException("The record does not belong to this environment.", nameof(record));
        using var envUse = _env.Use();
        using var recordUse = _env.Use(record);
        using var stringsUse = Use();
        IntPtr text;
        if (!Call.Found(RadicleNative.RecordGetText(envUse.Pointer, stringsUse.Pointer, record.Handle, path, (nuint)index,
                &text)))
            return null;
        try
        {
            return Utf8.Read(text);
        }
        finally
        {
            RadicleNative.RecordScalarFree(text);
        }
    }

    /// <summary>Loose tables from stringsDirectory, then Strings/ inside assets' archives; env must outlive this.</summary>
    public static StringTables Load(RadicleEnvironment env, string stringsDirectory, string language = "en",
                                    AssetResolver? assets = null)
    {
        IntPtr handle;
        using var use = env.Use();
        using var assetUse = assets is null ? default : assets.Use();
        Call.Check(RadicleNative.StringsLoadWithAssets(use.Pointer, stringsDirectory, language,
                                                       assets is null ? IntPtr.Zero : assetUse.Pointer, &handle));
        return new StringTables(handle, env);
    }

    /// <summary>Strings/ tables found loose over assets' roots (first root wins), then in its archives; no directory is read; env must outlive this.</summary>
    public static StringTables Load(RadicleEnvironment env, AssetResolver assets, string language = "en")
    {
        ArgumentNullException.ThrowIfNull(assets);
        IntPtr handle;
        using var use = env.Use();
        using var assetUse = assets.Use();
        Call.Check(RadicleNative.StringsLoadFromAssets(use.Pointer, language, assetUse.Pointer, &handle));
        return new StringTables(handle, env);
    }

    public static StringSource SourceFor(string recordSignature, string subrecordSignature)
    {
        StringSource source;
        Call.Check(RadicleNative.StringSourceFor(recordSignature, subrecordSignature, &source));
        return source;
    }

    public string? TablePath(int pluginIndex, StringSource source)
    {
        using var env = _env.Use();
        using var use = Use();
        IntPtr path;
        return Call.Found(RadicleNative.StringsTablePath(use.Pointer, (nuint)pluginIndex, source, &path)) ? Utf8.Read(path) : null;
    }

    public byte[]? Lookup(int pluginIndex, StringSource source, uint stringId)
    {
        using var env = _env.Use();
        using var use = Use();
        IntPtr text;
        nuint size;
        return Call.Found(RadicleNative.StringsLookup(use.Pointer, (nuint)pluginIndex, source, stringId, &text, &size))
            ? Utf8.Raw(text, size)
            : null;
    }

    public byte[]? ResolveName(Record record)
    {
        using var env = _env.Use(record);
        using var use = Use();
        IntPtr text;
        nuint size;
        return Call.Found(RadicleNative.StringsResolveName(use.Pointer, record.Handle, &text, &size)) ? Utf8.Raw(text, size) : null;
    }

    public byte[]? ResolveDialogueText(Record record, string subrecordSignature, DialogueText value)
    {
        if (value.Kind == NameKind.Inline) return System.Text.Encoding.UTF8.GetBytes(value.Text ?? string.Empty);
        if (value.Kind != NameKind.StringId) return null;
        var info = _env.Info(record);
        return Lookup(info.PluginIndex, SourceFor(info.Signature, subrecordSignature), value.StringId);
    }

    public static string ReadEntriesJson(string path, StringSource source, string? filter = null, int offset = 0, int limit = 0)
    {
        ArgumentNullException.ThrowIfNull(path);
        if (offset < 0) throw new ArgumentOutOfRangeException(nameof(offset));
        if (limit < 0) throw new ArgumentOutOfRangeException(nameof(limit));
        IntPtr json;
        Call.Check(RadicleNative.StringTableEntriesJson(path, source, filter, (nuint)offset, (nuint)limit, &json));
        return TakeJson(json);
    }

    public static string ReadEntriesJson(ReadOnlySpan<byte> bytes, StringSource source, string? filter = null, int offset = 0, int limit = 0)
    {
        if (offset < 0) throw new ArgumentOutOfRangeException(nameof(offset));
        if (limit < 0) throw new ArgumentOutOfRangeException(nameof(limit));
        IntPtr json;
        fixed (byte* ptr = bytes)
        {
            Call.Check(RadicleNative.StringTableBytesEntriesJson(ptr, (nuint)bytes.Length, source, filter, (nuint)offset, (nuint)limit, &json));
        }
        return TakeJson(json);
    }

    private static string TakeJson(IntPtr text)
    {
        try { return Utf8.Read(text) ?? string.Empty; }
        finally { if (text != IntPtr.Zero) RadicleNative.FreeText(text); }
    }

    public void Dispose() => _handle.Dispose();
}

internal sealed class LocalizationTablesHandle : Microsoft.Win32.SafeHandles.SafeHandleZeroOrMinusOneIsInvalid
{
    public LocalizationTablesHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.LocalizationTablesDestroy(handle);
        return true;
    }
}

public sealed record PluginLocalizationOutcome(PluginLocalizationStatus Status, int Converted, int EmptyText);

public sealed unsafe class LocalizationTables : IDisposable
{
    private readonly LocalizationTablesHandle _handle;

    static LocalizationTables() => RadicleLibrary.Register();

    private LocalizationTables(IntPtr handle) => _handle = new LocalizationTablesHandle(handle);

    internal HandleUse Use() => new(_handle, nameof(LocalizationTables));

    public static LocalizationTables Create()
    {
        IntPtr handle;
        Call.Check(RadicleNative.LocalizationTablesCreate(&handle));
        return new LocalizationTables(handle);
    }

    public static LocalizationTables Load(string dataDirectory, string pluginFileName, string language = "en")
    {
        ArgumentNullException.ThrowIfNull(dataDirectory);
        ArgumentNullException.ThrowIfNull(pluginFileName);
        ArgumentNullException.ThrowIfNull(language);
        IntPtr handle;
        Call.Check(RadicleNative.LocalizationTablesLoad(dataDirectory, pluginFileName, language, &handle));
        return new LocalizationTables(handle);
    }

    public void Write(string dataDirectory, string pluginFileName, string language = "en")
    {
        ArgumentNullException.ThrowIfNull(dataDirectory);
        ArgumentNullException.ThrowIfNull(pluginFileName);
        ArgumentNullException.ThrowIfNull(language);
        using var use = Use();
        Call.Check(RadicleNative.LocalizationTablesWrite(use.Pointer, dataDirectory, pluginFileName, language));
    }

    public void Dispose() => _handle.Dispose();
}

public sealed unsafe partial class PluginFile
{
    public PluginLocalizationOutcome Localize(LocalizationTables tables) => ConvertLocalization(tables, localize: true);

    public PluginLocalizationOutcome Delocalize(LocalizationTables tables) => ConvertLocalization(tables, localize: false);

    public LocalizedValueStatus SetLocalizedString(FormKey record, string subrecordSignature, int index, string text,
        LocalizationTables tables)
    {
        ArgumentNullException.ThrowIfNull(subrecordSignature);
        ArgumentNullException.ThrowIfNull(text);
        ArgumentNullException.ThrowIfNull(tables);
        var at = Index(index);
        using var use = Use();
        using var tableUse = tables.Use();
        using var s = new NativeStrings();
        LocalizedValueStatus status;
        Call.Check(RadicleNative.PluginSetLocalizedString(use.Pointer, s.Key(record), subrecordSignature, at, text,
            tableUse.Pointer, &status));
        return status;
    }

    private PluginLocalizationOutcome ConvertLocalization(LocalizationTables tables, bool localize)
    {
        ArgumentNullException.ThrowIfNull(tables);
        using var use = Use();
        using var tableUse = tables.Use();
        PluginLocalizationResult result;
        Call.Check(localize
            ? RadicleNative.PluginLocalize(use.Pointer, tableUse.Pointer, &result)
            : RadicleNative.PluginDelocalize(use.Pointer, tableUse.Pointer, &result));
        return new PluginLocalizationOutcome(result.Status, checked((int)result.Converted), checked((int)result.EmptyText));
    }
}

public sealed record PluginListEntry(string Name, bool Active, int Line);

public sealed record LoadOrderEntry(string Name, bool Checked, bool MasterFlag, bool Light);

public sealed record LoadOrderFinding(string Code, string Plugin, string Detail);

public sealed record AssembledLoadOrder(IReadOnlyList<LoadOrderEntry> Entries, IReadOnlyList<LoadOrderFinding> Findings, bool Failed);

public sealed record Mo2Instance(string SelectedProfile, string GamePath, string DataDir, string BaseDir, string ModsDir, string OverwriteDir, string ProfilesDir);

public sealed record Mo2Mod(string Name, bool Enabled, bool IsSeparator);

public sealed record Mo2Profile(IReadOnlyList<Mo2Mod> ModsHighToLow, IReadOnlyList<PluginListEntry> Plugins);

public static unsafe class LoadOrderFiles
{
    static LoadOrderFiles() => RadicleLibrary.Register();

    public static IReadOnlyList<PluginListEntry> ReadPluginList(string path)
    {
        IntPtr* rows;
        nuint count;
        Call.Check(RadicleNative.PluginListRead(path, &rows, &count));
        return Call.TakeStrings(rows, count).Select(row =>
        {
            var fields = SplitTrailing(row, 2);
            return new PluginListEntry(fields[0], fields[1] == "1", int.Parse(fields[2], CultureInfo.InvariantCulture));
        }).ToArray();
    }

    public static IReadOnlyList<string> ReadCcc(string path)
    {
        IntPtr* names;
        nuint count;
        Call.Check(RadicleNative.CccRead(path, &names, &count));
        return Call.TakeStrings(names, count);
    }

    public static IReadOnlyList<string> DataPluginFiles(string dataDir)
    {
        IntPtr* names;
        nuint count;
        Call.Check(RadicleNative.DataPluginFiles(dataDir, &names, &count));
        return Call.TakeStrings(names, count);
    }

    public static IReadOnlyList<string> OfficialPlugins(OfficialTable table)
    {
        IntPtr* names;
        nuint count;
        Call.Check(RadicleNative.OfficialPlugins(table, &names, &count));
        return Call.TakeStrings(names, count);
    }

    public static AssembledLoadOrder Assemble(string dataDir, string? pluginListPath, string? cccPath, OfficialTable table)
    {
        IntPtr* rows;
        nuint rowCount;
        IntPtr* findings;
        nuint findingCount;
        int failed;
        Call.Check(RadicleNative.LoadOrderAssemble(dataDir, pluginListPath, cccPath, table, &rows, &rowCount, &findings, &findingCount, &failed));
        var entries = Call.TakeStrings(rows, rowCount).Select(row =>
        {
            var fields = SplitTrailing(row, 3);
            return new LoadOrderEntry(fields[0], fields[1] == "1", fields[2] == "1", fields[3] == "1");
        }).ToArray();
        var issues = Call.TakeStrings(findings, findingCount).Select(text =>
        {
            var fields = text.Split('\t', 3);
            return new LoadOrderFinding(fields[0], fields[1], fields[2]);
        }).ToArray();
        return new AssembledLoadOrder(entries, issues, failed != 0);
    }

    public static Mo2Instance ReadMo2Instance(string instanceDir)
    {
        IntPtr* fields;
        nuint count;
        Call.Check(RadicleNative.Mo2InstanceRead(instanceDir, &fields, &count));
        var values = Call.TakeStrings(fields, count);
        return new Mo2Instance(values[0], values[1], values[2], values[3], values[4], values[5], values[6]);
    }

    public static Mo2Profile ReadMo2Profile(string instanceDir, string? profile)
    {
        IntPtr* modRows;
        nuint modCount;
        IntPtr* pluginRows;
        nuint pluginCount;
        Call.Check(RadicleNative.Mo2ProfileRead(instanceDir, profile, &modRows, &modCount, &pluginRows, &pluginCount));
        var mods = Call.TakeStrings(modRows, modCount).Select(row =>
        {
            var fields = SplitTrailing(row, 2);
            return new Mo2Mod(fields[0], fields[1] == "1", fields[2] == "1");
        }).ToArray();
        var plugins = Call.TakeStrings(pluginRows, pluginCount).Select(row =>
        {
            var fields = SplitTrailing(row, 2);
            return new PluginListEntry(fields[0], fields[1] == "1", int.Parse(fields[2], CultureInfo.InvariantCulture));
        }).ToArray();
        return new Mo2Profile(mods, plugins);
    }

    public static IReadOnlyList<string> ReadMo2AssetRoots(string instanceDir, string? profile)
    {
        IntPtr* roots;
        nuint count;
        Call.Check(RadicleNative.Mo2AssetRoots(instanceDir, profile, &roots, &count));
        return Call.TakeStrings(roots, count);
    }

    public static IReadOnlyDictionary<string, string> ReadMo2PluginPaths(string instanceDir, string? profile)
    {
        IntPtr* rows;
        nuint count;
        Call.Check(RadicleNative.Mo2PluginPaths(instanceDir, profile, &rows, &count));
        return Call.TakeStrings(rows, count).Select(row => row.Split('\t', 2)).ToDictionary(fields => fields[0], fields => fields[1]);
    }

    public static IReadOnlyList<string> ReadMo2ActivePluginPaths(string instanceDir, string? profile, OfficialTable table)
    {
        IntPtr* paths;
        nuint count;
        Call.Check(RadicleNative.Mo2ActivePluginPaths(instanceDir, profile, table, &paths, &count));
        return Call.TakeStrings(paths, count);
    }

    private static string[] SplitTrailing(string row, int trailing)
    {
        var fields = new string[trailing + 1];
        var end = row.Length;
        for (var index = trailing; index > 0; index--)
        {
            var tab = row.LastIndexOf('\t', end - 1);
            fields[index] = row[(tab + 1)..end];
            end = tab;
        }
        fields[0] = row[..end];
        return fields;
    }
}
