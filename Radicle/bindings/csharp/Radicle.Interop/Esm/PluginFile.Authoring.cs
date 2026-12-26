using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.Json;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record DialogueBranchDraft(string? EditorId, uint Category = 0, uint Flags = 0);

public sealed record DialogueTopicDraft(string? EditorId, string? Name, float Priority, FormKey? Branch = null,
    FormKey? Keyword = null, byte TopicFlags = 0, byte Category = 0, ushort Subtype = 0, string? SubtypeName = null);

public sealed record DialogueResponseDraft(string? Text, string? ScriptNotes = null, FormKey? Emotion = null,
    FormKey? Sound = null, byte Number = 1, ushort InterruptPercent = 0, int CameraTargetAlias = -1,
    int CameraLocationAlias = -1);

public sealed record DialogueInfoDraft(ushort Flags, ushort ResetTimeEncoded, IReadOnlyList<DialogueResponseDraft> Responses,
    IReadOnlyList<DialogueCondition>? Conditions = null);

public sealed record SceneDraft(string? EditorId, uint Flags = 0, uint Index = 0);

public sealed record PlaceAssetDraft(FormKey Base, (float X, float Y, float Z) Position)
{
    public (float X, float Y, float Z) Rotation { get; init; }
    public FormKey? Cell { get; init; }
    public FormKey? Worldspace { get; init; }
    public int GridX { get; init; }
    public int GridY { get; init; }
    public float? Scale { get; init; }
    public bool Persistent { get; init; }
}

public sealed record FactionRankDraft(DialogueText? MaleTitle, DialogueText? FemaleTitle, byte[]? Insignia = null);

public readonly record struct RecordComponent(FormKey Component, uint Count);

public sealed unsafe partial class PluginFile
{
    public RecordCopyStatus CopyRecordOverride(PluginFile source, FormKey record, bool overwrite = false)
    {
        ArgumentNullException.ThrowIfNull(source);
        using var use = Use();
        using var sourceUse = source.Use();
        using var strings = new NativeStrings();
        RecordCopyStatus status;
        Call.Check(RadicleNative.PluginCopyRecordOverride(use.Pointer, sourceUse.Pointer, strings.Key(record), overwrite ? 1 : 0, &status));
        return status;
    }

    public string[] DeepCopyLinks(FormKey record)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr* keys;
        nuint count;
        Call.Check(RadicleNative.PluginDeepCopyLinks(use.Pointer, strings.Key(record), &keys, &count));
        return Call.TakeStrings(keys, count);
    }

    public FormKey CopyRecordAsNew(PluginFile source, FormKey record, string? editorId = null, string? removePrefix = null,
        string? removeSuffix = null, string? prefix = null, string? suffix = null)
    {
        ArgumentNullException.ThrowIfNull(source);
        using var use = Use();
        using var sourceUse = source.Use();
        using var strings = new NativeStrings();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCopyRecordAsNew(use.Pointer, sourceUse.Pointer, strings.Key(record), editorId,
            removePrefix, removeSuffix, prefix, suffix, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public bool SetGroupMember(FormKey record, string groupPath, int index, string member, bool present)
    {
        var at = Index(index);
        return Edit(record, (plugin, s, key) =>
            RadicleNative.PluginSubrecordGroupMemberSet(plugin, key, groupPath, at, member, present ? 1 : 0));
    }

    public bool InsertScenePhase(FormKey scene, int index, string name)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginInsertScenePhase(plugin, key, at, name));
    }

    public bool RemoveScenePhase(FormKey scene, int index)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginRemoveScenePhase(plugin, key, at));
    }

    public bool SetScenePhaseName(FormKey scene, int index, string name)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginSetScenePhaseName(plugin, key, at, name));
    }

    public bool InsertSceneActor(FormKey scene, int index)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginInsertSceneActor(plugin, key, at));
    }

    public bool RemoveSceneActor(FormKey scene, int index)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginRemoveSceneActor(plugin, key, at));
    }

    public bool InsertSceneAction(FormKey scene, int index, ushort type)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginInsertSceneAction(plugin, key, at, type));
    }

    public bool RemoveSceneAction(FormKey scene, int index)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginRemoveSceneAction(plugin, key, at));
    }

    public bool ApplySceneSpec(FormKey scene, string part, int index, string specJson)
    {
        ArgumentNullException.ThrowIfNull(part);
        ArgumentNullException.ThrowIfNull(specJson);
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginApplySceneSpec(plugin, key, part, at, specJson));
    }

    public bool SetSceneActionName(FormKey scene, int index, string name)
    {
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginSetSceneActionName(plugin, key, at, name));
    }

    public bool SetSceneScalar(FormKey scene, string path, string value, int index = 0)
    {
        ArgumentNullException.ThrowIfNull(path);
        ArgumentNullException.ThrowIfNull(value);
        var at = Index(index);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginSetSceneScalar(plugin, key, path, at, value));
    }

    // Constraint: a put creates the scalar in the addressed scene group when it is absent, where a set only rewrites a stored one.
    public bool PutSceneScalar(FormKey scene, string path, string value, int groupIndex = 0)
    {
        ArgumentNullException.ThrowIfNull(path);
        ArgumentNullException.ThrowIfNull(value);
        var at = Index(groupIndex);
        return Edit(scene, (plugin, s, key) => RadicleNative.PluginPutSceneScalar(plugin, key, path, at, value));
    }

    public bool SetSceneFormLink(FormKey scene, string path, FormKey target)
    {
        ArgumentNullException.ThrowIfNull(path);
        return Edit(scene, (plugin, s, key) =>
        {
            var native = s.Key(target);
            return RadicleNative.PluginSetSceneFormlink(plugin, key, path, &native);
        });
    }

    // Constraint: a put creates the form link in the addressed scene group when it is absent, where a set only rewrites a stored one.
    public bool PutSceneFormLink(FormKey scene, string path, int groupIndex, FormKey target)
    {
        ArgumentNullException.ThrowIfNull(path);
        var at = Index(groupIndex);
        return Edit(scene, (plugin, s, key) =>
        {
            var native = s.Key(target);
            return RadicleNative.PluginPutSceneFormlink(plugin, key, path, at, &native);
        });
    }

    public bool SetSceneActionFormLink(FormKey scene, int index, string path, FormKey target)
    {
        ArgumentNullException.ThrowIfNull(path);
        var at = Index(index);
        return Edit(scene, (plugin, s, key) =>
        {
            var native = s.Key(target);
            return RadicleNative.PluginSetSceneActionFormlink(plugin, key, at, path, &native);
        });
    }

    public bool SetSceneActionHeadtracking(FormKey scene, int index, int[] aliases)
    {
        ArgumentNullException.ThrowIfNull(aliases);
        var at = Index(index);
        return Edit(scene, (plugin, s, key) =>
        {
            fixed (int* values = aliases)
                return RadicleNative.PluginSetSceneActionHeadtracking(plugin, key, at, values, (nuint)aliases.Length);
        });
    }

    public int SceneGroupCount(FormKey scene, ScenePart part)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        nuint count;
        return Call.Found(RadicleNative.PluginSceneGroupCount(use.Pointer, strings.Key(scene), part, &count))
            ? checked((int)count)
            : throw new KeyNotFoundException($"Record not found: {scene}");
    }

    // Constraint: a type-4 Start Scene entry is a repeated LCEP/INTT/SSPN/CITC/CTDA run inside one action, so it is addressed by action index and entry index instead of a subrecord path.
    public IReadOnlyList<SceneStartSceneEntry> SceneStartScenes(FormKey scene, int actionIndex)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.SceneStartEntries* view;
        Call.Check(RadicleNative.PluginSceneStartScenes(use.Pointer, strings.Key(scene), Index(actionIndex), &view));
        try
        {
            return Call.Copy<Native.SceneStartEntry>(view->Entries, view->Count).Select(e =>
                new SceneStartSceneEntry(FormKey.FromNative(e.Scene), e.PhaseIndex,
                    e.HasPhaseName == 0 ? null : Utf8.Read(e.PhaseName),
                    Call.Copy<Native.DialogueCondition>(e.Conditions, e.ConditionCount).Select(c =>
                        new DialogueCondition(c.FlagsByte, c.ComparisonRaw, c.Function, c.Unknown2, c.Param1,
                            c.Param2, c.RunOn, c.Reference, c.Unknown3, Utf8.Read(c.Parameter1String),
                            Utf8.Read(c.Parameter2String))).ToArray())).ToArray();
        }
        finally { RadicleNative.SceneStartEntriesFree(view); }
    }

    public bool InsertSceneStartScene(FormKey scene, int actionIndex, int index, SceneStartSceneEntry entry) =>
        WriteSceneStartScene(scene, actionIndex, index, entry, insert: true);

    public bool UpdateSceneStartScene(FormKey scene, int actionIndex, int index, SceneStartSceneEntry entry) =>
        WriteSceneStartScene(scene, actionIndex, index, entry, insert: false);

    public bool RemoveSceneStartScene(FormKey scene, int actionIndex, int index) =>
        Edit(scene, (plugin, s, key) =>
            RadicleNative.PluginRemoveSceneStartScene(plugin, key, Index(actionIndex), Index(index)));

    private bool WriteSceneStartScene(FormKey scene, int actionIndex, int index, SceneStartSceneEntry entry,
        bool insert)
    {
        ArgumentNullException.ThrowIfNull(entry);
        using var use = Use();
        using var strings = new NativeStrings();
        var rows = entry.Conditions.Select(c => new Native.DialogueCondition
        {
            FlagsByte = c.FlagsByte, ComparisonRaw = c.ComparisonRaw, Function = c.Function, Unknown2 = c.Unknown2,
            Param1 = c.Param1, Param2 = c.Param2, RunOn = c.RunOn, Reference = c.Reference, Unknown3 = c.Unknown3,
            Parameter1String = strings.Add(c.Parameter1String),
            Parameter2String = strings.Add(c.Parameter2String),
        }).ToArray();
        var spec = new Native.SceneStartEntrySpec
        {
            Scene = strings.Key(entry.Scene),
            PhaseIndex = entry.PhaseIndex,
            HasPhaseName = entry.PhaseName is null ? 0 : 1,
            PhaseName = strings.Add(entry.PhaseName),
            ConditionCount = (nuint)rows.Length,
        };
        fixed (Native.DialogueCondition* conditions = rows)
        {
            spec.Conditions = (nint)conditions;
            var at = Index(actionIndex);
            var position = Index(index);
            return insert
                ? Call.Found(RadicleNative.PluginInsertSceneStartScene(use.Pointer, strings.Key(scene), at, position, &spec))
                : Call.Found(RadicleNative.PluginUpdateSceneStartScene(use.Pointer, strings.Key(scene), at, position, &spec));
        }
    }

    public FormKey CreateScene(FormKey quest, SceneDraft draft)
    {
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = new Native.SceneSpec { EditorId = strings.Add(draft.EditorId), Flags = draft.Flags, Index = draft.Index };
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateScene(use.Pointer, strings.Key(quest), &spec, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public FormKey PlaceAsset(RadicleEnvironment environment, PlaceAssetDraft draft)
    {
        ArgumentNullException.ThrowIfNull(environment);
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var environmentUse = environment.Use();
        using var strings = new NativeStrings();
        var request = new Native.PlaceAssetRequest
        {
            Base = strings.Key(draft.Base), Cell = strings.Key(draft.Cell), Worldspace = strings.Key(draft.Worldspace),
            GridX = draft.GridX, GridY = draft.GridY, HasScale = draft.Scale is null ? 0 : 1, Scale = draft.Scale ?? 0f,
            Persistent = draft.Persistent ? 1 : 0,
        };
        (request.Position[0], request.Position[1], request.Position[2]) = draft.Position;
        (request.Rotation[0], request.Rotation[1], request.Rotation[2]) = draft.Rotation;
        Native.FormKey key;
        Call.Check(RadicleNative.PluginPlaceAsset(use.Pointer, environmentUse.Pointer, &request, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public FormKey CreateDialogueBranch(FormKey quest, DialogueBranchDraft draft)
    {
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = new Native.DialogueBranchSpec { EditorId = strings.Add(draft.EditorId), Category = draft.Category, Flags = draft.Flags };
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateDialogueBranch(use.Pointer, strings.Key(quest), &spec, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public FormKey CreateDialogueTopic(FormKey quest, DialogueTopicDraft draft)
    {
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = TopicSpec(draft, strings);
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateDialogueTopic(use.Pointer, strings.Key(quest), &spec, &key));
        return FormKey.FromNative(key)!.Value;
    }

    private static Native.DialogueTopicSpec TopicSpec(DialogueTopicDraft draft, NativeStrings strings) => new()
    {
        EditorId = strings.Add(draft.EditorId), Name = strings.Add(draft.Name), Priority = draft.Priority,
        HasBranch = draft.Branch is null ? 0 : 1, Branch = strings.Key(draft.Branch),
        HasKeyword = draft.Keyword is null ? 0 : 1, Keyword = strings.Key(draft.Keyword),
        TopicFlags = draft.TopicFlags, Category = draft.Category, Subtype = draft.Subtype,
        SubtypeName = strings.Add(draft.SubtypeName),
    };

    /// <summary>One INFO per line, all or nothing. maxChars 0 means the native default.</summary>
    public string CreateDialogueTopicBulkJson(FormKey quest, DialogueTopicDraft draft, IReadOnlyList<string> lines, int maxChars = 0)
    {
        ArgumentNullException.ThrowIfNull(draft);
        ArgumentNullException.ThrowIfNull(lines);
        ArgumentOutOfRangeException.ThrowIfNegative(maxChars);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = TopicSpec(draft, strings);
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.PluginCreateDialogueTopicBulk(use.Pointer, strings.Key(quest), &spec,
            JsonSerializer.Serialize(lines), (nuint)maxChars, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    /// <summary>With apply false the report only previews.</summary>
    public string ImportDialogueJson(string text, bool apply)
    {
        ArgumentNullException.ThrowIfNull(text);
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.PluginImportDialogue(use.Pointer, text, apply ? 1 : 0, &bytes, &size));
        return Call.TakeText(bytes, size);
    }

    public bool MoveScenePhase(FormKey scene, int from, int to)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(from);
        ArgumentOutOfRangeException.ThrowIfNegative(to);
        using var use = Use();
        using var strings = new NativeStrings();
        return Call.Found(RadicleNative.PluginMoveScenePhase(use.Pointer, strings.Key(scene), (nuint)from, (nuint)to));
    }

    public bool MoveSceneAction(FormKey scene, int from, int to)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(from);
        ArgumentOutOfRangeException.ThrowIfNegative(to);
        using var use = Use();
        using var strings = new NativeStrings();
        return Call.Found(RadicleNative.PluginMoveSceneAction(use.Pointer, strings.Key(scene), (nuint)from, (nuint)to));
    }

    public bool SetDialogueBranchStart(FormKey branch, FormKey topic)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        return Call.Found(RadicleNative.PluginSetDialogueBranchStart(use.Pointer, strings.Key(branch), strings.Key(topic)));
    }

    public FormKey CreateDialogueInfo(FormKey topic, DialogueInfoDraft draft)
    {
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = InfoSpec(draft, strings);
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateDialogueInfo(use.Pointer, strings.Key(topic), &spec, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public bool UpdateDialogueInfo(FormKey info, DialogueInfoDraft draft)
    {
        ArgumentNullException.ThrowIfNull(draft);
        using var use = Use();
        using var strings = new NativeStrings();
        var spec = InfoSpec(draft, strings);
        return Call.Found(RadicleNative.PluginUpdateDialogueInfo(use.Pointer, strings.Key(info), &spec));
    }

    public bool PatchDialogueInfo(FormKey info, DialogueInfoPatchDraft patch)
    {
        ArgumentNullException.ThrowIfNull(patch);
        using var use = Use();
        using var strings = new NativeStrings();
        var native = InfoPatch(patch, strings);
        return Call.Found(RadicleNative.PluginPatchDialogueInfo(use.Pointer, strings.Key(info), &native));
    }

    public bool RemoveDialogueInfo(FormKey info) =>
        Edit(info, (plugin, s, key) => RadicleNative.PluginRemoveDialogueInfo(plugin, key));

    public FormKey CreateFaction(string? editorId, string? fullName, uint flags = 0)
    {
        using var use = Use();
        Native.FormKey key;
        Call.Check(RadicleNative.PluginCreateFaction(use.Pointer, editorId, fullName, flags, &key));
        return FormKey.FromNative(key)!.Value;
    }

    public bool AddFactionRelation(FormKey faction, FormKey other, int modifier, uint reaction)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        return Call.Found(RadicleNative.PluginAddFactionRelation(use.Pointer, strings.Key(faction), strings.Key(other), modifier, reaction));
    }

    public bool SetFactionRelation(FormKey faction, int index, FormKey other, int modifier, uint reaction)
    {
        var at = Index(index);
        using var use = Use();
        using var strings = new NativeStrings();
        return Call.Found(RadicleNative.PluginSetFactionRelation(use.Pointer, strings.Key(faction), at, strings.Key(other), modifier, reaction));
    }

    public bool RemoveFactionRelation(FormKey faction, int index)
    {
        var at = Index(index);
        return Edit(faction, (plugin, s, key) => RadicleNative.PluginRemoveFactionRelation(plugin, key, at));
    }

    public bool AddFactionRank(FormKey faction, uint number, FactionRankDraft titles)
    {
        ArgumentNullException.ThrowIfNull(titles);
        return Edit(faction, (plugin, s, key) =>
        {
            var input = RankInput(titles, s);
            return RadicleNative.PluginAddFactionRank(plugin, key, number, &input);
        });
    }

    public bool SetFactionRank(FormKey faction, int index, uint number, FactionRankDraft titles)
    {
        ArgumentNullException.ThrowIfNull(titles);
        var at = Index(index);
        return Edit(faction, (plugin, s, key) =>
        {
            var input = RankInput(titles, s);
            return RadicleNative.PluginSetFactionRank(plugin, key, at, number, &input);
        });
    }

    public bool RemoveFactionRank(FormKey faction, int index)
    {
        var at = Index(index);
        return Edit(faction, (plugin, s, key) => RadicleNative.PluginRemoveFactionRank(plugin, key, at));
    }

    public bool SetComponents(FormKey record, IReadOnlyList<RecordComponent> components)
    {
        ArgumentNullException.ThrowIfNull(components);
        return Edit(record, (plugin, s, key) =>
        {
            var native = components.Select(c => new ComponentEntry { Component = s.Key(c.Component), Count = c.Count }).ToArray();
            fixed (ComponentEntry* p = native)
                return RadicleNative.PluginSetRecordComponents(plugin, key, p, (nuint)native.Length);
        });
    }

    private static FactionRankInput RankInput(FactionRankDraft draft, NativeStrings s)
    {
        var insignia = draft.Insignia ?? Array.Empty<byte>();
        return new FactionRankInput
        {
            MaleTitleKind = draft.MaleTitle?.Kind ?? NameKind.Absent, MaleTitleText = s.Add(draft.MaleTitle?.Text),
            MaleTitleStringId = draft.MaleTitle?.StringId ?? 0,
            FemaleTitleKind = draft.FemaleTitle?.Kind ?? NameKind.Absent, FemaleTitleText = s.Add(draft.FemaleTitle?.Text),
            FemaleTitleStringId = draft.FemaleTitle?.StringId ?? 0,
            Insignia = s.AddArray(insignia), InsigniaSize = (nuint)insignia.Length,
        };
    }

    private static Native.DialogueInfoSpec InfoSpec(DialogueInfoDraft draft, NativeStrings s)
    {
        var responses = draft.Responses.Select(r => new Native.DialogueResponseSpec
        {
            Text = s.Add(r.Text), ScriptNotes = s.Add(r.ScriptNotes),
            HasEmotion = r.Emotion is null ? 0 : 1, Emotion = s.Key(r.Emotion),
            HasSound = r.Sound is null ? 0 : 1, Sound = s.Key(r.Sound),
            Number = r.Number, InterruptPercent = r.InterruptPercent,
            CameraTargetAlias = r.CameraTargetAlias, CameraLocationAlias = r.CameraLocationAlias,
        }).ToArray();
        var conditions = (draft.Conditions ?? Array.Empty<DialogueCondition>()).Select(c => new Native.DialogueCondition
        {
            FlagsByte = c.FlagsByte, ComparisonRaw = c.ComparisonRaw, Function = c.Function, Unknown2 = c.Unknown2,
            Param1 = c.Param1, Param2 = c.Param2, RunOn = c.RunOn, Reference = c.Reference, Unknown3 = c.Unknown3,
            Parameter1String = s.Add(c.Parameter1String), Parameter2String = s.Add(c.Parameter2String),
        }).ToArray();
        return new Native.DialogueInfoSpec
        {
            Flags = draft.Flags, ResetTimeEncoded = draft.ResetTimeEncoded,
            Responses = s.AddArray(responses), ResponseCount = (nuint)responses.Length,
            Conditions = s.AddArray(conditions), ConditionCount = (nuint)conditions.Length,
        };
    }

    private static Native.DialogueInfoPatch InfoPatch(DialogueInfoPatchDraft patch, NativeStrings s)
    {
        var responses = (patch.Responses ?? Array.Empty<DialogueResponseDraft>()).Select(r => new Native.DialogueResponseSpec
        {
            Text = s.Add(r.Text), ScriptNotes = s.Add(r.ScriptNotes),
            HasEmotion = r.Emotion is null ? 0 : 1, Emotion = s.Key(r.Emotion),
            HasSound = r.Sound is null ? 0 : 1, Sound = s.Key(r.Sound),
            Number = r.Number, InterruptPercent = r.InterruptPercent,
            CameraTargetAlias = r.CameraTargetAlias, CameraLocationAlias = r.CameraLocationAlias,
        }).ToArray();
        var conditions = (patch.Conditions ?? Array.Empty<DialogueCondition>()).Select(c => new Native.DialogueCondition
        {
            FlagsByte = c.FlagsByte, ComparisonRaw = c.ComparisonRaw, Function = c.Function, Unknown2 = c.Unknown2,
            Param1 = c.Param1, Param2 = c.Param2, RunOn = c.RunOn, Reference = c.Reference, Unknown3 = c.Unknown3,
            Parameter1String = s.Add(c.Parameter1String), Parameter2String = s.Add(c.Parameter2String),
        }).ToArray();
        return new Native.DialogueInfoPatch
        {
            HasFlags = patch.Flags.HasValue ? 1 : 0, Flags = patch.Flags ?? 0,
            HasResetTime = patch.ResetTimeEncoded.HasValue ? 1 : 0, ResetTimeEncoded = patch.ResetTimeEncoded ?? 0,
            HasResponses = patch.Responses is not null ? 1 : 0,
            Responses = s.AddArray(responses), ResponseCount = (nuint)responses.Length,
            HasConditions = patch.Conditions is not null ? 1 : 0,
            Conditions = s.AddArray(conditions), ConditionCount = (nuint)conditions.Length,
            HasStageOnBegin = patch.StageOnBegin.HasValue ? 1 : 0, StageOnBegin = patch.StageOnBegin ?? 0,
            HasStageOnEnd = patch.StageOnEnd.HasValue ? 1 : 0, StageOnEnd = patch.StageOnEnd ?? 0,
        };
    }
}

public sealed record DialogueInfoPatchDraft(
    ushort? Flags = null,
    ushort? ResetTimeEncoded = null,
    IReadOnlyList<DialogueResponseDraft>? Responses = null,
    IReadOnlyList<DialogueCondition>? Conditions = null,
    ushort? StageOnBegin = null,
    ushort? StageOnEnd = null);
