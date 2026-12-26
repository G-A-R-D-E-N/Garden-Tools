using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record QuestStoredText(uint? StringId, byte[]? InlineBytes, byte[]? MalformedBytes = null);
public sealed record QuestStoredIdentity(string? EditorId, QuestStoredText? Name);
public sealed record QuestStoredLog(byte Flags, QuestStoredText? Text, byte[]? NoteBytes);
public sealed record QuestStoredStage(ushort Index, byte Flags, byte OpaqueByte,
                                      IReadOnlyList<QuestStoredLog> Logs, bool IsStartup = false);
public sealed record QuestStoredTarget(int Alias, uint Flags, FormKey? Keyword);
public sealed record QuestStoredObjective(ushort Index, uint Flags, QuestStoredText? Text,
                                          IReadOnlyList<QuestStoredTarget> Targets);
public sealed record QuestStoredFill(bool Supported, QuestFillType Type, FormKey? Target,
                                     FormKey? SecondaryTarget, int? Alias, ushort CreateMode,
                                     uint? Level, uint NearType, uint Event, uint EventData);
public sealed record QuestStoredCollectionEntry(uint Id, byte? MaxInitialFillCount);
public sealed record QuestStoredAlias(QuestAliasKind Kind, uint? Id, byte[]? NameBytes, uint? Flags,
                                      int? ForceIntoAlias, int? ClosestToAlias, QuestStoredFill Fill,
                                      IReadOnlyList<QuestStoredCollectionEntry> CollectionEntries,
                                      IReadOnlyList<FormKey> Packages, FormKey? DisplayName = null,
                                      IReadOnlyList<QuestStoredAliasLink>? Links = null);
public sealed record QuestStoredItemExtra(FormKey? Owner, FormKey? Global, int? RequiredRank, float Condition);
public sealed record QuestStoredAliasLink(QuestAliasLinkKind Kind, FormKey? Form, int Value,
                                          QuestStoredItemExtra? ItemExtra);
public sealed record QuestStoredCondition(byte FlagsByte, uint ComparisonRaw, ushort Function,
                                          ushort Unknown2, int Param1, int Param2, uint RunOn,
                                          uint Reference, int Unknown3,
                                          byte[]? Parameter1Bytes, byte[]? Parameter2Bytes);
public sealed record QuestStoredConditionList(QuestScope Scope, nuint Primary, nuint Secondary,
                                              bool Supported, IReadOnlyList<QuestStoredCondition> Conditions);
public sealed record QuestStoredUnsupported(QuestScope Scope, nuint Primary, nuint Secondary,
                                            nuint Member, string Signature, string Reason);
public sealed record QuestStoredStructure(string SourcePlugin, bool StagesSupported,
                                          bool ObjectivesSupported, bool AliasesSupported,
                                          IReadOnlyList<QuestStoredStage> Stages,
                                          IReadOnlyList<QuestStoredObjective> Objectives,
                                          IReadOnlyList<QuestStoredAlias> Aliases,
                                          IReadOnlyList<QuestStoredConditionList> ConditionLists,
                                          IReadOnlyList<QuestStoredUnsupported> Unsupported)
{
    public int StartStageCount => Stages.Count(stage => stage.IsStartup);

    public ushort? StartStage => StartStageCount == 1 ? Stages.Single(stage => stage.IsStartup).Index : null;
}

public sealed record QuestStartStageInfo(bool StagesSupported, ushort? Stage, int MarkedCount);
public sealed record QuestEnvRead(QuestStoredStructure Structure, QuestStartStageInfo StartStage);

public static class QuestStructure
{
    private static byte[]? Bytes(IntPtr pointer, nuint size) =>
        pointer == IntPtr.Zero ? null : Utf8.Raw(pointer, size);

    private static QuestStoredText? Text(QuestText text) => text.Kind switch
    {
        NameKind.Absent => null,
        NameKind.StringId => new QuestStoredText(text.StringId, null),
        NameKind.Inline => new QuestStoredText(null, Bytes(text.Bytes, text.Size)),
        NameKind.Malformed => new QuestStoredText(null, null, Bytes(text.Bytes, text.Size)),
        _ => throw new RadicleException(Status.ParseError, "Unsupported stored quest text kind")
    };

    private static T[] Range<T>(T[] items, nuint first, nuint count) =>
        items.AsSpan(checked((int)first), checked((int)count)).ToArray();

    public static unsafe QuestStoredStructure FromView(QuestStructureView view)
    {
        var logs = Call.Copy<QuestLog>(view.Logs, view.LogCount)
            .Select(row => new QuestStoredLog(row.Flags, Text(row.Text), Bytes(row.Note, row.NoteSize))).ToArray();
        var stages = Call.Copy<QuestStage>(view.Stages, view.StageCount)
            .Select(row => new QuestStoredStage(row.Index, row.Flags, row.OpaqueByte,
                                                Range(logs, row.FirstLog, row.LogCount), row.IsStartupStage != 0)).ToArray();
        var targets = Call.Copy<QuestTarget>(view.Targets, view.TargetCount)
            .Select(row => new QuestStoredTarget(row.Alias, row.Flags, FormKey.FromNative(row.Keyword))).ToArray();
        var objectives = Call.Copy<QuestObjective>(view.Objectives, view.ObjectiveCount)
            .Select(row => new QuestStoredObjective(row.Index, row.Flags, Text(row.Text),
                                                    Range(targets, row.FirstTarget, row.TargetCount))).ToArray();
        var entries = Call.Copy<QuestCollectionEntry>(view.CollectionEntries, view.CollectionEntryCount)
            .Select(row => new QuestStoredCollectionEntry(row.Id,
                row.HasMaxInitialFillCount != 0 ? row.MaxInitialFillCount : null)).ToArray();
        var packages = Call.Copy<Native.FormKey>(view.Packages, view.PackageCount)
            .Select(row => FormKey.Required(row, "quest alias package")).ToArray();
        var links = Call.Copy<QuestAliasLink>(view.AliasLinks, view.AliasLinkCount)
            .Select(row => new QuestStoredAliasLink(row.Kind,
                row.Kind == QuestAliasLinkKind.LinkedAlias ? FormKey.FromNative(row.Form) : FormKey.Required(row.Form, "quest alias link"), row.Value,
                row.HasExtra != 0 ? new QuestStoredItemExtra(FormKey.FromNative(row.Owner), FormKey.FromNative(row.Global),
                    row.HasRequiredRank != 0 ? row.RequiredRank : null, row.ItemCondition) : null)).ToArray();
        var aliases = Call.Copy<QuestAlias>(view.Aliases, view.AliasCount)
            .Select(row => new QuestStoredAlias(row.Kind,
                row.Kind == QuestAliasKind.Collection ? null : row.Id,
                Bytes(row.Name, row.NameSize), row.HasFlags != 0 ? row.Flags : null,
                row.HasForceIntoAlias != 0 ? row.ForceIntoAlias : null,
                row.HasClosestToAlias != 0 ? row.ClosestToAlias : null,
                new QuestStoredFill(row.FillSupported != 0, row.FillType,
                    FormKey.FromNative(row.Target), FormKey.FromNative(row.SecondaryTarget),
                    row.HasFillAlias != 0 ? row.FillAlias : null, row.CreateMode,
                    row.HasLevel != 0 ? row.Level : null, row.NearType, row.Event, row.EventData),
                Range(entries, row.FirstCollectionEntry, row.CollectionEntryCount),
                Range(packages, row.FirstPackage, row.PackageCount),
                FormKey.FromNative(row.DisplayName),
                Range(links, row.FirstLink, row.LinkCount))).ToArray();
        var conditions = Call.Copy<QuestCondition>(view.Conditions, view.ConditionCount)
            .Select(row => new QuestStoredCondition(row.FlagsByte, row.ComparisonRaw, row.Function,
                row.Unknown2, row.Param1, row.Param2, row.RunOn, row.Reference, row.Unknown3,
                Bytes(row.Parameter1String, row.Parameter1Size), Bytes(row.Parameter2String, row.Parameter2Size))).ToArray();
        var lists = Call.Copy<QuestConditionList>(view.ConditionLists, view.ConditionListCount)
            .Select(row => new QuestStoredConditionList(row.Scope, row.Primary, row.Secondary,
                row.Supported != 0, Range(conditions, row.FirstCondition, row.ConditionCount))).ToArray();
        var unsupported = new List<QuestStoredUnsupported>();
        foreach (var row in Call.Copy<QuestUnsupported>(view.Unsupported, view.UnsupportedCount))
        {
            var item = row;
            var signature = Encoding.ASCII.GetString(new ReadOnlySpan<byte>(item.Signature, 4)).TrimEnd('\0');
            unsupported.Add(new QuestStoredUnsupported(item.Scope, item.Primary, item.Secondary,
                item.Member, signature, Utf8.Read(item.Reason) ?? string.Empty));
        }

        return new QuestStoredStructure(Utf8.Read(view.SourcePlugin)!, view.StagesSupported != 0,
            view.ObjectivesSupported != 0, view.AliasesSupported != 0,
            stages, objectives, aliases, lists, unsupported);
    }

    public static unsafe QuestEnvRead? ReadEnv(RadicleEnvironment env, FormKey quest)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use();
        using var strings = new NativeStrings();
        var snapshot = IntPtr.Zero;
        if (!Call.Found(RadicleNative.QuestStructureReadEnv(use.Pointer, strings.Key(quest), &snapshot))) return null;
        try
        {
            QuestStructureView view = default;
            Call.Check(RadicleNative.QuestStructureGetView(snapshot, &view));
            QuestStartStage start = default;
            Call.Check(RadicleNative.QuestStructureStartStage(snapshot, &start));
            return new QuestEnvRead(FromView(view),
                new QuestStartStageInfo(start.StagesSupported != 0, start.Resolved != 0 ? start.Stage : null,
                    checked((int)start.MarkedCount)));
        }
        finally
        {
            RadicleNative.QuestStructureDestroy(snapshot);
        }
    }

    public static unsafe QuestStoredStructure Read(PluginFile plugin, FormKey quest)
    {
        var snapshot = IntPtr.Zero;
        using var use = plugin.Use();
        Call.Check(RadicleNative.QuestStructureRead(use.Pointer, quest.ToString(), &snapshot));
        try
        {
            QuestStructureView view = default;
            Call.Check(RadicleNative.QuestStructureGetView(snapshot, &view));
            return FromView(view);
        }
        finally
        {
            RadicleNative.QuestStructureDestroy(snapshot);
        }
    }

    public static unsafe QuestStoredIdentity ReadIdentity(PluginFile plugin, FormKey quest)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        var snapshot = IntPtr.Zero;
        using var use = plugin.Use();
        Call.Check(RadicleNative.QuestStructureRead(use.Pointer, quest.ToString(), &snapshot));
        try
        {
            IntPtr editorId = IntPtr.Zero;
            QuestText name = default;
            Call.Check(RadicleNative.QuestStructureIdentity(snapshot, &editorId, &name));
            return new QuestStoredIdentity(Utf8.Read(editorId), Text(name));
        }
        finally
        {
            RadicleNative.QuestStructureDestroy(snapshot);
        }
    }
}

public sealed record EnvQuestBulkRow(FormKey Key, bool StartGameEnabled, QuestStoredStructure Structure);

public static unsafe class EnvQuestBulk
{
    public static IReadOnlyList<EnvQuestBulkRow> Read(RadicleEnvironment env)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use();
        QuestBulkRow* rows;
        nuint count;
        Call.Check(RadicleNative.EnvQuestBulk(use.Pointer, &rows, &count));
        try
        {
            var winners = new EnvQuestBulkRow[checked((int)count)];
            for (var i = 0; i < winners.Length; ++i)
            {
                QuestStructureView view = default;
                Call.Check(RadicleNative.QuestStructureGetView(rows[i].Structure, &view));
                winners[i] = new EnvQuestBulkRow(FormKey.Required(rows[i].Key, "quest"), rows[i].StartGameEnabled != 0,
                    QuestStructure.FromView(view));
            }

            return winners;
        }
        finally
        {
            RadicleNative.EnvQuestBulkFree(rows, count);
        }
    }
}

public readonly record struct QuestRuntimeValue
{
    public int? Integer { get; init; }

    public float? Real { get; init; }

    public bool? Boolean { get; init; }

    public string? Text { get; init; }

    public byte[]? TextBytes => Text is null ? null : Encoding.UTF8.GetBytes(Text);

    public uint? ObjectFormId { get; init; }

    public short? Alias { get; init; }

    public uint? ElementCount { get; init; }

    public IReadOnlyList<ScriptElement>? Elements { get; init; }

    public IReadOnlyList<ScriptStruct>? Structs { get; init; }
}

public readonly record struct QuestRuntimeProperty(
    string Script,
    string Name,
    byte Type,
    byte Flags,
    QuestRuntimeValue Value);

public readonly record struct QuestRuntimeScript(int Alias, string Script);

public readonly record struct QuestRuntimeAliasScriptProperty(
    int Alias,
    string Script,
    string Name,
    byte Type,
    byte Flags,
    QuestRuntimeValue Value);

public readonly record struct QuestRuntimeFragment(ushort Stage, int StageIndex, string Script, string Function);

public readonly record struct QuestRuntimePropertyEntry(
    QuestPropertyOwner Owner,
    int Alias,
    string Script,
    string Name,
    byte Type,
    byte Flags,
    QuestRuntimeValue Value);

public sealed record QuestRuntimeData(
    FormKey Quest,
    bool StartGameEnabled,
    IReadOnlyList<QuestRuntimeScript> Scripts,
    IReadOnlyList<QuestRuntimeProperty> ScriptProperties,
    string FragmentScript,
    IReadOnlyList<QuestRuntimeProperty> FragmentProperties,
    IReadOnlyList<QuestRuntimeFragment> Fragments,
    IReadOnlyList<int> Aliases,
    IReadOnlyList<QuestRuntimeScript> AliasScripts,
    IReadOnlyList<QuestRuntimeAliasScriptProperty> AliasScriptProperties,
    IReadOnlyList<string> Unsupported);

public static class QuestRuntime
{
    public const int QuestOwnedAlias = -1;

    public static unsafe string[] Rows(PluginFile plugin, FormKey quest)
    {
        IntPtr* rows = null;
        nuint count = 0;
        using var use = plugin.Use();
        Call.Check(RadicleNative.QuestRuntimeRows(use.Pointer, quest.ToString(), &rows, &count));
        return Call.TakeStrings(rows, count);
    }

    public static unsafe string[] Rows(RadicleEnvironment env, FormKey quest)
    {
        IntPtr* rows = null;
        nuint count = 0;
        using var use = env.Use();
        using var strings = new NativeStrings();
        Call.Check(RadicleNative.QuestRuntimeRowsEnv(use.Pointer, strings.Key(quest), &rows, &count));
        return Call.TakeStrings(rows, count);
    }

    public static unsafe IReadOnlyList<QuestRuntimePropertyEntry> Properties(PluginFile plugin, FormKey quest)
    {
        nuint count = 0;
        using var use = plugin.Use();
        QuestProperty* properties = null;
        Call.Check(RadicleNative.QuestRuntimeProperties(use.Pointer, quest.ToString(), &properties, &count));
        return CopyProperties(properties, count);
    }

    public static unsafe IReadOnlyList<QuestRuntimePropertyEntry> Properties(RadicleEnvironment env, FormKey quest)
    {
        using var use = env.Use();
        using var strings = new NativeStrings();
        QuestProperty* properties = null;
        nuint count = 0;
        Call.Check(RadicleNative.QuestRuntimePropertiesEnv(use.Pointer, strings.Key(quest), &properties, &count));
        return CopyProperties(properties, count);
    }

    private static unsafe IReadOnlyList<QuestRuntimePropertyEntry> CopyProperties(QuestProperty* properties, nuint count)
    {
        try
        {
            var entries = new QuestRuntimePropertyEntry[checked((int)count)];
            for (var i = 0; i < entries.Length; ++i)
            {
                var property = properties[i];
                var text = property.Text == IntPtr.Zero ? null : Encoding.UTF8.GetString(Utf8.Raw(property.Text, property.TextSize));
                entries[i] = new QuestRuntimePropertyEntry(
                    property.Owner,
                    property.Alias,
                    Utf8.Read(property.Script) ?? string.Empty,
                    Utf8.Read(property.Name) ?? string.Empty,
                    property.Type,
                    property.Flags,
                    new QuestRuntimeValue
                    {
                        Integer = property.HasInteger != 0 ? property.Integer : null,
                        Real = property.HasReal != 0 ? property.Real : null,
                        Boolean = property.HasBoolean != 0 ? property.Boolean != 0 : null,
                        Text = text,
                        ObjectFormId = property.HasObject != 0 ? property.ObjectFormId : null,
                        Alias = property.HasPropertyAlias != 0 ? property.PropertyAlias : null,
                        ElementCount = property.HasElementCount != 0 ? property.ElementCount : null,
                        Elements = property.HasElements != 0
                            ? Call.Copy<Native.ScriptElement>(property.Elements, property.ElementValueCount)
                                .Select(e => new ScriptElement(FormKey.FromNative(e.Object), e.Alias, Utf8.Read(e.Text),
                                                               e.Integer, e.Real, e.Boolean != 0))
                                .ToArray()
                            : null,
                        Structs = property.HasStructs != 0
                            ? RadicleEnvironment.ScriptStructs(property.Structs, property.StructCount)
                            : null,
                    });
            }
            return entries;
        }
        finally
        {
            RadicleNative.FreeQuestProperties(properties, count);
        }
    }

    public static QuestRuntimeData Decode(PluginFile plugin, FormKey quest) =>
        DecodeRows(Rows(plugin, quest), Properties(plugin, quest), quest);

    public static QuestRuntimeData Decode(RadicleEnvironment env, FormKey quest) =>
        DecodeRows(Rows(env, quest), Properties(env, quest), quest);

    public static QuestRuntimeData DecodeRows(IReadOnlyList<string> rows,
                                              IReadOnlyList<QuestRuntimePropertyEntry> properties,
                                              FormKey quest)
    {
        var scripts = new List<QuestRuntimeScript>();
        var scriptProperties = new List<QuestRuntimeProperty>();
        var fragmentProperties = new List<QuestRuntimeProperty>();
        var fragments = new List<QuestRuntimeFragment>();
        var aliases = new List<int>();
        var aliasScripts = new List<QuestRuntimeScript>();
        var aliasProperties = new List<QuestRuntimeAliasScriptProperty>();
        var unsupported = new List<string>();
        var fragmentScript = string.Empty;
        var startGameEnabled = false;

        foreach (var row in rows)
        {
            var fields = row.Split('\t');
            switch (fields[0])
            {
                case "quest":
                    startGameEnabled = fields.Length > 2 && fields[2] == "1";
                    break;
                case "script":
                    scripts.Add(new QuestRuntimeScript(QuestOwnedAlias, fields[1]));
                    break;
                case "fragment-script":
                    fragmentScript = fields.Length > 1 ? fields[1] : string.Empty;
                    break;
                case "fragment":
                    fragments.Add(new QuestRuntimeFragment(
                        ushort.Parse(fields[1], CultureInfo.InvariantCulture),
                        int.Parse(fields[2], CultureInfo.InvariantCulture),
                        fields[3],
                        fields[4]));
                    break;
                case "alias":
                    aliases.Add(int.Parse(fields[1], CultureInfo.InvariantCulture));
                    break;
                case "alias-script":
                    aliasScripts.Add(new QuestRuntimeScript(
                        int.Parse(fields[1], CultureInfo.InvariantCulture), fields[2]));
                    break;
                case "unsupported":
                    unsupported.Add(fields.Length > 1 ? fields[1] : string.Empty);
                    break;
            }
        }

        foreach (var entry in properties)
        {
            switch (entry.Owner)
            {
                case QuestPropertyOwner.Script:
                    scriptProperties.Add(new QuestRuntimeProperty(
                        entry.Script, entry.Name, entry.Type, entry.Flags, entry.Value));
                    break;
                case QuestPropertyOwner.Fragment:
                    fragmentProperties.Add(new QuestRuntimeProperty(
                        entry.Script, entry.Name, entry.Type, entry.Flags, entry.Value));
                    break;
                case QuestPropertyOwner.AliasScript:
                    aliasProperties.Add(new QuestRuntimeAliasScriptProperty(
                        entry.Alias, entry.Script, entry.Name, entry.Type, entry.Flags, entry.Value));
                    break;
            }
        }

        return new QuestRuntimeData(quest, startGameEnabled, scripts, scriptProperties, fragmentScript,
            fragmentProperties, fragments, aliases, aliasScripts, aliasProperties, unsupported);
    }
}

public sealed record QuestAliasEdit(QuestAliasKind Kind, uint Id)
{
    public string? Name { get; init; }
    public uint Flags { get; init; }
    public int? ForceIntoAlias { get; init; }
    public int? ClosestToAlias { get; init; }
    public QuestFillType FillType { get; init; } = QuestFillType.None;
    public FormKey? Target { get; init; }
    public FormKey? SecondaryTarget { get; init; }
    public int? FillAlias { get; init; }
    public ushort CreateMode { get; init; }
    public uint Level { get; init; }
    public uint NearType { get; init; }
    public uint Event { get; init; }
    public uint EventData { get; init; }
    public IReadOnlyList<QuestStoredCollectionEntry>? CollectionEntries { get; init; }
}

public sealed unsafe partial class PluginFile
{
    public bool AddQuestStage(FormKey quest, ushort index, byte flags) =>
        Edit(quest, (plugin, s, key) => RadicleNative.PluginAddQuestStage(plugin, key, index, flags));

    public bool SetQuestStageFlags(FormKey quest, ushort index, byte flags) =>
        Edit(quest, (plugin, s, key) => RadicleNative.PluginSetQuestStageFlags(plugin, key, index, flags));

    public bool RemoveQuestStage(FormKey quest, ushort index) =>
        Edit(quest, (plugin, s, key) => RadicleNative.PluginRemoveQuestStage(plugin, key, index));

    public bool ReorderQuestStage(FormKey quest, ushort index, int to)
    {
        var destination = Index(to);
        return Edit(quest, (plugin, s, key) => RadicleNative.PluginReorderQuestStage(plugin, key, index, destination));
    }

    public bool SetQuestLogEntry(FormKey quest, ushort stageIndex, int logIndex, byte flags,
                                 string? inlineText = null, uint? textStringId = null, string? note = null)
    {
        var (kind, id) = ObjectiveText(inlineText, textStringId);
        var at = Index(logIndex);
        return Edit(quest, (plugin, s, key) => RadicleNative.PluginSetQuestLogEntry(
            plugin, key, stageIndex, at, flags, kind, inlineText, id, note));
    }

    public bool AddQuestLogEntry(FormKey quest, ushort stageIndex, byte flags,
                                 string? inlineText = null, uint? textStringId = null, string? note = null)
    {
        var (kind, id) = ObjectiveText(inlineText, textStringId);
        return Edit(quest, (plugin, s, key) => RadicleNative.PluginAddQuestLogEntry(
            plugin, key, stageIndex, flags, kind, inlineText, id, note));
    }

    public bool AddQuestObjective(FormKey quest, ushort index, uint flags, string? inlineText = null, uint? textStringId = null)
    {
        var (kind, id) = ObjectiveText(inlineText, textStringId);
        return Edit(quest, (plugin, s, key) =>
            RadicleNative.PluginAddQuestObjective(plugin, key, index, flags, kind, inlineText, id));
    }

    public bool SetQuestObjective(FormKey quest, ushort index, uint flags, string? inlineText = null, uint? textStringId = null)
    {
        var (kind, id) = ObjectiveText(inlineText, textStringId);
        return Edit(quest, (plugin, s, key) =>
            RadicleNative.PluginSetQuestObjective(plugin, key, index, flags, kind, inlineText, id));
    }

    public bool RemoveQuestObjective(FormKey quest, ushort index) =>
        Edit(quest, (plugin, s, key) => RadicleNative.PluginRemoveQuestObjective(plugin, key, index));

    public bool ReorderQuestObjective(FormKey quest, ushort index, int to)
    {
        var destination = Index(to);
        return Edit(quest, (plugin, s, key) => RadicleNative.PluginReorderQuestObjective(plugin, key, index, destination));
    }

    public bool AddQuestObjectiveTarget(FormKey quest, ushort objectiveIndex, int alias, uint flags, FormKey? keyword = null) =>
        Edit(quest, (plugin, s, key) =>
            RadicleNative.PluginAddQuestObjectiveTarget(plugin, key, objectiveIndex, alias, flags, s.Key(keyword)));

    public bool SetQuestObjectiveTarget(FormKey quest, ushort objectiveIndex, int targetIndex, int alias, uint flags,
                                        FormKey? keyword = null)
    {
        var at = Index(targetIndex);
        return Edit(quest, (plugin, s, key) =>
            RadicleNative.PluginSetQuestObjectiveTarget(plugin, key, objectiveIndex, at, alias, flags, s.Key(keyword)));
    }

    public bool RemoveQuestObjectiveTarget(FormKey quest, ushort objectiveIndex, int targetIndex)
    {
        var at = Index(targetIndex);
        return Edit(quest, (plugin, s, key) =>
            RadicleNative.PluginRemoveQuestObjectiveTarget(plugin, key, objectiveIndex, at));
    }

    public bool AddQuestAlias(FormKey quest, QuestAliasEdit alias)
    {
        ArgumentNullException.ThrowIfNull(alias);
        return Edit(quest, (plugin, s, key) =>
        {
            var input = AliasInput(alias, s);
            return RadicleNative.PluginAddQuestAlias(plugin, key, &input);
        });
    }

    public bool ReplaceQuestAlias(FormKey quest, uint aliasId, QuestAliasEdit alias)
    {
        ArgumentNullException.ThrowIfNull(alias);
        return Edit(quest, (plugin, s, key) =>
        {
            var input = AliasInput(alias, s);
            return RadicleNative.PluginReplaceQuestAlias(plugin, key, aliasId, &input);
        });
    }

    public bool RemoveQuestAlias(FormKey quest, uint aliasId) =>
        Edit(quest, (plugin, s, key) => RadicleNative.PluginRemoveQuestAlias(plugin, key, aliasId));

    public bool ReorderQuestAlias(FormKey quest, uint aliasId, int to)
    {
        var destination = Index(to);
        return Edit(quest, (plugin, s, key) => RadicleNative.PluginReorderQuestAlias(plugin, key, aliasId, destination));
    }

    public bool SetQuestAliasPackages(FormKey quest, uint aliasId, IReadOnlyList<FormKey>? packages)
    {
        return Edit(quest, (plugin, s, key) =>
        {
            var count = packages?.Count ?? 0;
            if (count == 0)
                return RadicleNative.PluginSetQuestAliasPackages(plugin, key, aliasId, null, 0);
            var native = new Native.FormKey[count];
            for (var i = 0; i < count; i++)
                native[i] = s.Key(packages![i]);
            return RadicleNative.PluginSetQuestAliasPackages(plugin, key, aliasId, (Native.FormKey*)s.AddArray(native), (nuint)count);
        });
    }

    private static (NameKind Kind, uint StringId) ObjectiveText(string? inlineText, uint? textStringId)
    {
        if (inlineText is not null && textStringId is not null)
            throw new ArgumentException("Objective text is either inline or a string id, not both.");
        if (inlineText is not null) return (NameKind.Inline, 0);
        return textStringId is { } id ? (NameKind.StringId, id) : (NameKind.Absent, 0);
    }

    private static QuestAliasInput AliasInput(QuestAliasEdit alias, NativeStrings s)
    {
        var entries = new List<QuestCollectionEntry>();
        foreach (var entry in alias.CollectionEntries ?? Array.Empty<QuestStoredCollectionEntry>())
        {
            entries.Add(new QuestCollectionEntry
            {
                Id = entry.Id,
                HasMaxInitialFillCount = (byte)(entry.MaxInitialFillCount.HasValue ? 1 : 0),
                MaxInitialFillCount = entry.MaxInitialFillCount ?? 0
            });
        }

        return new QuestAliasInput
        {
            Kind = alias.Kind,
            Id = alias.Id,
            Name = s.Add(alias.Name),
            Flags = alias.Flags,
            HasForceIntoAlias = (byte)(alias.ForceIntoAlias.HasValue ? 1 : 0),
            ForceIntoAlias = alias.ForceIntoAlias ?? 0,
            HasClosestToAlias = (byte)(alias.ClosestToAlias.HasValue ? 1 : 0),
            ClosestToAlias = alias.ClosestToAlias ?? 0,
            FillType = alias.FillType,
            Target = s.Key(alias.Target),
            SecondaryTarget = s.Key(alias.SecondaryTarget),
            HasFillAlias = (byte)(alias.FillAlias.HasValue ? 1 : 0),
            FillAlias = alias.FillAlias ?? 0,
            CreateMode = alias.CreateMode,
            Level = alias.Level,
            NearType = alias.NearType,
            Event = alias.Event,
            EventData = alias.EventData,
            CollectionEntries = s.AddArray(entries.ToArray()),
            CollectionEntryCount = (nuint)entries.Count
        };
    }
}

[Flags]
public enum StoryManagerNodeFlags : uint
{
    None = 0u,
    Random = 0x00000001u,
    WarnIfNoChildQuestStarted = 0x00000002u,
    DoAllBeforeRepeating = 0x00010000u,
    SharesEvent = 0x00020000u,
    NumQuestsToRun = 0x00040000u
}

public sealed record StoryManagerStoredQuestEntry(FormKey Quest, float? HoursUntilReset);

public sealed record StoryManagerStoredNode(
    FormKey Key,
    StoryManagerNodeKind Kind,
    string SourcePlugin,
    string EditorId,
    FormKey? ParentNode,
    FormKey? PreviousNode,
    StoryManagerNodeFlags Flags,
    uint? MaxConcurrentQuests,
    uint? EventType,
    uint? NumQuestsToRun,
    float? HoursUntilReset,
    int? ParentIndex,
    IReadOnlyList<int> Children,
    IReadOnlyList<QuestStoredCondition> Conditions,
    IReadOnlyList<StoryManagerStoredQuestEntry> Quests,
    int UnresolvedLinkCount);

public sealed record StoryManagerStoredTree(
    IReadOnlyList<StoryManagerStoredNode> Nodes,
    IReadOnlyList<int> Roots);

public static class StoryManager
{
    private static byte[]? Bytes(IntPtr pointer, nuint size) =>
        pointer == IntPtr.Zero ? null : Utf8.Raw(pointer, size);

    private static T[] Range<T>(T[] items, nuint first, nuint count) =>
        items.AsSpan(checked((int)first), checked((int)count)).ToArray();

    public static unsafe StoryManagerStoredTree FromView(StoryManagerTreeView view)
    {
        var roots = Call.Copy<nuint>(view.Roots, view.RootCount)
            .Select(index => checked((int)index)).ToArray();
        var children = Call.Copy<nuint>(view.Children, view.ChildCount)
            .Select(index => checked((int)index)).ToArray();
        var conditions = Call.Copy<QuestCondition>(view.Conditions, view.ConditionCount)
            .Select(row => new QuestStoredCondition(row.FlagsByte, row.ComparisonRaw, row.Function,
                row.Unknown2, row.Param1, row.Param2, row.RunOn, row.Reference, row.Unknown3,
                Bytes(row.Parameter1String, row.Parameter1Size), Bytes(row.Parameter2String, row.Parameter2Size))).ToArray();
        var quests = Call.Copy<StoryManagerQuestEntry>(view.Quests, view.QuestCount)
            .Select(row => new StoryManagerStoredQuestEntry(
                FormKey.Required(row.Quest, "story manager quest"),
                row.HasHoursUntilReset != 0 ? row.HoursUntilReset : null)).ToArray();
        var nodes = Call.Copy<StoryManagerNode>(view.Nodes, view.NodeCount)
            .Select(row => new StoryManagerStoredNode(
                FormKey.Required(row.Key, "story manager node"),
                row.Kind,
                Utf8.Read(row.SourcePlugin) ?? string.Empty,
                Utf8.Read(row.EditorId) ?? string.Empty,
                FormKey.FromNative(row.ParentNode),
                FormKey.FromNative(row.PreviousNode),
                (StoryManagerNodeFlags)row.Flags,
                row.HasMaxConcurrentQuests != 0 ? row.MaxConcurrentQuests : null,
                row.HasEventType != 0 ? row.EventType : null,
                row.HasNumQuestsToRun != 0 ? row.NumQuestsToRun : null,
                row.HasHoursUntilReset != 0 ? row.HoursUntilReset : null,
                row.HasParentIndex != 0 ? checked((int)row.ParentIndex) : null,
                Range(children, row.FirstChild, row.ChildCount),
                Range(conditions, row.FirstCondition, row.ConditionCount),
                Range(quests, row.FirstQuest, row.QuestCount),
                checked((int)row.UnresolvedLinkCount))).ToArray();
        return new StoryManagerStoredTree(nodes, roots);
    }

    public static unsafe StoryManagerStoredNode ReadNode(PluginFile plugin, FormKey node)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        var handle = IntPtr.Zero;
        using var use = plugin.Use();
        Call.Check(RadicleNative.StoryManagerNodeRead(use.Pointer, node.ToString(), &handle));
        try
        {
            StoryManagerTreeView view = default;
            Call.Check(RadicleNative.StoryManagerTreeGetView(handle, &view));
            var tree = FromView(view);
            if (tree.Nodes.Count != 1)
            {
                throw new RadicleException(Status.InternalError, "Expected single Story Manager node");
            }
            return tree.Nodes[0];
        }
        finally
        {
            RadicleNative.StoryManagerTreeDestroy(handle);
        }
    }

    public static unsafe StoryManagerStoredNode? ReadNodeEnv(RadicleEnvironment env, FormKey node)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use();
        using var strings = new NativeStrings();
        var handle = IntPtr.Zero;
        if (!Call.Found(RadicleNative.StoryManagerNodeReadEnv(use.Pointer, strings.Key(node), &handle))) return null;
        try
        {
            StoryManagerTreeView view = default;
            Call.Check(RadicleNative.StoryManagerTreeGetView(handle, &view));
            var tree = FromView(view);
            if (tree.Nodes.Count != 1)
            {
                throw new RadicleException(Status.InternalError, "Expected single Story Manager node");
            }
            return tree.Nodes[0];
        }
        finally
        {
            RadicleNative.StoryManagerTreeDestroy(handle);
        }
    }

    public static unsafe StoryManagerStoredTree ReadTree(PluginFile plugin)
    {
        ArgumentNullException.ThrowIfNull(plugin);
        var handle = IntPtr.Zero;
        using var use = plugin.Use();
        Call.Check(RadicleNative.StoryManagerTreeRead(use.Pointer, &handle));
        try
        {
            StoryManagerTreeView view = default;
            Call.Check(RadicleNative.StoryManagerTreeGetView(handle, &view));
            return FromView(view);
        }
        finally
        {
            RadicleNative.StoryManagerTreeDestroy(handle);
        }
    }

    public static unsafe StoryManagerStoredTree ReadTreeEnv(RadicleEnvironment env)
    {
        ArgumentNullException.ThrowIfNull(env);
        using var use = env.Use();
        var handle = IntPtr.Zero;
        Call.Check(RadicleNative.StoryManagerTreeReadEnv(use.Pointer, &handle));
        try
        {
            StoryManagerTreeView view = default;
            Call.Check(RadicleNative.StoryManagerTreeGetView(handle, &view));
            return FromView(view);
        }
        finally
        {
            RadicleNative.StoryManagerTreeDestroy(handle);
        }
    }
}
