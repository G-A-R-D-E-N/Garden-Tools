using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum RuleVerdict { False, True, Unevaluable }

public enum SelectionState { Selected, NoneEligible, Undecided }

public enum CandidateOutcome
{
    Selected,
    Forced,
    Overridden,
    NotReached,
    ScheduleOutsideWindow,
    ScheduleUnevaluable,
    ConditionFalse,
    ConditionUnevaluable,
}

public readonly record struct ScheduleClockTime(int MinuteOfDay, sbyte Month, sbyte Weekday, sbyte Date,
    sbyte PreviousMonth, sbyte PreviousWeekday, sbyte PreviousDate);

public readonly record struct ScheduleWindowInfo(bool Evaluable, bool InWindow, int StartMinute, int EndMinute,
    int MinutesRemaining);

public readonly record struct ConditionRule(byte FlagsByte, uint ComparisonRaw, ushort Function, uint RunOn,
    uint Reference);

public readonly record struct ConditionInput(bool Known, double Value, bool GlobalKnown, double GlobalValue,
    uint ResolvedRunOn, uint ResolvedReference);

public readonly record struct ConditionOutcome(RuleVerdict Verdict, ulong FirstUnevaluableRow,
    ushort FirstUnevaluableFunction, ulong RowsEvaluated);

public sealed record PackageCandidateInput(PackageSchedule Schedule, IReadOnlyList<ConditionRule> Conditions,
    IReadOnlyList<ConditionInput> Values);

public sealed record PackageChoice(SelectionState State, int SelectedIndex, int BlockingIndex,
    IReadOnlyList<CandidateOutcome> Reasons);

public static unsafe class PackageRules
{
    public static PackageSchedule NoSchedule => new(-1, -1, -1, -1, -1, 0);

    public static ScheduleWindowInfo ScheduleWindow(PackageSchedule schedule, ScheduleClockTime clock)
    {
        var nativeSchedule = ToNative(schedule);
        var nativeClock = ToNative(clock);
        var result = default(Native.ScheduleWindowResult);
        Call.Check(RadicleNative.ScheduleWindow(&nativeSchedule, &nativeClock, &result));
        return new ScheduleWindowInfo(result.Evaluable != 0, result.InWindow != 0, result.StartMinute,
            result.EndMinute, result.MinutesRemaining);
    }

    public static ConditionOutcome EvaluateConditions(IReadOnlyList<ConditionRule> rules,
        IReadOnlyList<ConditionInput> values)
    {
        if (rules.Count != values.Count) throw new ArgumentException("Each condition row needs exactly one value.");
        var nativeRules = new Native.Condition[rules.Count];
        for (var i = 0; i < nativeRules.Length; ++i) nativeRules[i] = ToNative(rules[i]);
        var nativeValues = new Native.ConditionValue[values.Count];
        for (var i = 0; i < nativeValues.Length; ++i) nativeValues[i] = ToNative(values[i]);
        var result = default(Native.ConditionResult);
        fixed (Native.Condition* rulePointer = nativeRules)
        fixed (Native.ConditionValue* valuePointer = nativeValues)
            Call.Check(RadicleNative.ConditionsEvaluate(rulePointer, valuePointer, (nuint)nativeRules.Length, &result));
        return new ConditionOutcome((RuleVerdict)(int)result.Verdict, (ulong)result.FirstUnevaluableRow,
            result.FirstUnevaluableFunction, (ulong)result.RowsEvaluated);
    }

    public static PackageChoice SelectPackage(IReadOnlyList<PackageCandidateInput> candidates, ScheduleClockTime clock,
        int forcedIndex = -1)
    {
        var pins = new List<GCHandle>();
        try
        {
            var natives = new Native.PackageCandidate[candidates.Count];
            for (var i = 0; i < natives.Length; ++i)
            {
                var candidate = candidates[i];
                var rules = new Native.Condition[candidate.Conditions.Count];
                for (var j = 0; j < rules.Length; ++j) rules[j] = ToNative(candidate.Conditions[j]);
                var values = new Native.ConditionValue[candidate.Values.Count];
                for (var j = 0; j < values.Length; ++j) values[j] = ToNative(candidate.Values[j]);
                natives[i] = new Native.PackageCandidate
                {
                    Schedule = ToNative(candidate.Schedule),
                    Conditions = Pin(rules, pins),
                    ConditionCount = (nuint)rules.Length,
                    ConditionValues = Pin(values, pins),
                    ConditionValueCount = (nuint)values.Length,
                };
            }
            var reasons = new Native.PackageCandidateReason[natives.Length];
            var nativeClock = ToNative(clock);
            var selection = default(Native.PackageSelection);
            fixed (Native.PackageCandidate* candidatePointer = natives)
            fixed (Native.PackageCandidateReason* reasonPointer = reasons)
                Call.Check(RadicleNative.PackageSelect(candidatePointer, (nuint)natives.Length, &nativeClock,
                    forcedIndex, reasonPointer, &selection));
            var outcomes = new CandidateOutcome[reasons.Length];
            for (var i = 0; i < outcomes.Length; ++i) outcomes[i] = (CandidateOutcome)(int)reasons[i];
            return new PackageChoice((SelectionState)(int)selection.Status, selection.SelectedIndex,
                selection.BlockingIndex, outcomes);
        }
        finally
        {
            foreach (var pin in pins) pin.Free();
        }
    }

    private static IntPtr Pin<T>(T[] items, List<GCHandle> pins) where T : unmanaged
    {
        if (items.Length == 0) return IntPtr.Zero;
        var handle = GCHandle.Alloc(items, GCHandleType.Pinned);
        pins.Add(handle);
        return handle.AddrOfPinnedObject();
    }

    private static Native.PackageScheduleFields ToNative(PackageSchedule schedule)
    {
        if (schedule is null) throw new ArgumentNullException(nameof(schedule));
        return new Native.PackageScheduleFields
        {
            Month = schedule.Month,
            Weekday = schedule.Weekday,
            Date = schedule.Date,
            Hour = schedule.Hour,
            Minute = schedule.Minute,
            DurationMinutes = schedule.DurationMinutes,
        };
    }

    private static Native.ScheduleClock ToNative(ScheduleClockTime clock) => new()
    {
        MinuteOfDay = clock.MinuteOfDay,
        Month = clock.Month,
        Weekday = clock.Weekday,
        Date = clock.Date,
        PreviousMonth = clock.PreviousMonth,
        PreviousWeekday = clock.PreviousWeekday,
        PreviousDate = clock.PreviousDate,
    };

    private static Native.Condition ToNative(ConditionRule rule) => new()
    {
        FlagsByte = rule.FlagsByte,
        ComparisonRaw = rule.ComparisonRaw,
        Function = rule.Function,
        RunOn = rule.RunOn,
        Reference = rule.Reference,
    };

    private static Native.ConditionValue ToNative(ConditionInput input) => new()
    {
        Known = input.Known ? 1 : 0,
        Value = input.Value,
        GlobalKnown = input.GlobalKnown ? 1 : 0,
        GlobalValue = input.GlobalValue,
        ResolvedRunOn = input.ResolvedRunOn,
        ResolvedReference = input.ResolvedReference,
    };
}

// Constraint: bits other than these are carried as written.
[Flags]
public enum ActorStateFlags : uint
{
    None = 0,
    Enabled = 1,
    Deleted = 2,
    Dead = 4,
}

public sealed record ActorReference(ActorRefKind Kind, FormKey? Form, uint CreatedId, FormKey? Base, ulong SpawnSeed);

public sealed record ActorInventoryEntry(FormKey? Item, int Count);

public sealed record ActorValueModifierEntry(string ActorValue, float Value);

public sealed record ActorFactionEntry(FormKey? Faction, int Rank);

public sealed record ActorStateRecord(ActorReference Ref, ActorStateFlags Flags, FormKey? Cell,
    (float X, float Y, float Z) Position, (float X, float Y, float Z) Rotation, float Scale,
    IReadOnlyList<ActorInventoryEntry> Inventory, IReadOnlyList<ActorValueModifierEntry> ActorValues,
    IReadOnlyList<ActorFactionEntry> Factions, FormKey? ForcedPackage, FormKey? CurrentPackage,
    ActorReference? CombatTarget, int Bounty, ushort SpawnLevel, byte[] UnknownTail);

public static unsafe class ActorStateCodec
{
    // Invariant: these mirror RADICLE_ACTOR_STATE_FORMAT_VERSION, _MAX_STRING_BYTES and _MAX_LIST_ENTRIES.
    public const uint FormatVersion = 1;
    public const int MaxStringBytes = 512;
    public const int MaxListEntries = 4096;

    static ActorStateCodec() => RadicleLibrary.Register();

    public static byte[] Encode(ActorStateRecord record)
    {
        using var strings = new NativeStrings();
        var inventory = record.Inventory.Select(entry => new Native.ActorInventoryDelta { Item = ToNative(strings, entry.Item), Count = entry.Count }).ToArray();
        var values = record.ActorValues.Select(entry => ToNativeValue(strings, entry)).ToArray();
        var factions = record.Factions.Select(entry => new Native.ActorFactionRank { Faction = ToNative(strings, entry.Faction), Rank = entry.Rank }).ToArray();
        var state = new Native.ActorState
        {
            Ref = ToNative(strings, record.Ref),
            Flags = (uint)record.Flags,
            Cell = ToNative(strings, record.Cell),
            Scale = record.Scale,
            Inventory = strings.AddArray(inventory),
            InventoryCount = (nuint)inventory.Length,
            ActorValues = strings.AddArray(values),
            ActorValueCount = (nuint)values.Length,
            Factions = strings.AddArray(factions),
            FactionCount = (nuint)factions.Length,
            ForcedPackage = ToNative(strings, record.ForcedPackage),
            CurrentPackage = ToNative(strings, record.CurrentPackage),
            HasCombatTarget = record.CombatTarget is null ? 0 : 1,
            Bounty = record.Bounty,
            SpawnLevel = record.SpawnLevel,
            UnknownTail = strings.AddArray(record.UnknownTail),
            UnknownTailSize = (nuint)record.UnknownTail.Length,
        };
        state.Position[0] = record.Position.X;
        state.Position[1] = record.Position.Y;
        state.Position[2] = record.Position.Z;
        state.Rotation[0] = record.Rotation.X;
        state.Rotation[1] = record.Rotation.Y;
        state.Rotation[2] = record.Rotation.Z;
        if (record.CombatTarget is { } target) state.CombatTarget = ToNative(strings, target);
        byte* bytes;
        nuint size;
        Call.Check(RadicleNative.ActorStateEncode(&state, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public static ActorStateRecord Decode(ReadOnlySpan<byte> blob)
    {
        IntPtr decoded;
        fixed (byte* pointer = blob)
            Call.Check(RadicleNative.ActorStateDecode(pointer, (nuint)blob.Length, &decoded));
        try
        {
            Native.ActorState state;
            Call.Check(RadicleNative.ActorStateView(decoded, &state));
            return new(FromNative(state.Ref), (ActorStateFlags)state.Flags, FromNative(state.Cell),
                (state.Position[0], state.Position[1], state.Position[2]),
                (state.Rotation[0], state.Rotation[1], state.Rotation[2]), state.Scale,
                Call.Copy<Native.ActorInventoryDelta>(state.Inventory, state.InventoryCount)
                    .Select(entry => new ActorInventoryEntry(FromNative(entry.Item), entry.Count)).ToArray(),
                Call.Copy<Native.ActorValueModifier>(state.ActorValues, state.ActorValueCount)
                    .Select(entry => new ActorValueModifierEntry(Text(entry.ActorValue, entry.ActorValueSize), entry.Value)).ToArray(),
                Call.Copy<Native.ActorFactionRank>(state.Factions, state.FactionCount)
                    .Select(entry => new ActorFactionEntry(FromNative(entry.Faction), entry.Rank)).ToArray(),
                FromNative(state.ForcedPackage), FromNative(state.CurrentPackage),
                state.HasCombatTarget == 0 ? null : FromNative(state.CombatTarget), state.Bounty, state.SpawnLevel,
                Utf8.Raw(state.UnknownTail, state.UnknownTailSize));
        }
        finally { RadicleNative.ActorStateFree(decoded); }
    }

    private static string Text(IntPtr text, nuint size) => Encoding.UTF8.GetString(Utf8.Raw(text, size));

    private static FormKey? FromNative(Native.ActorFormKey key) =>
        key.PluginSize == 0 ? null : new FormKey(Text(key.Plugin, key.PluginSize), key.LocalId);

    private static ActorReference FromNative(Native.ActorRef reference) =>
        new(reference.Kind, FromNative(reference.Form), reference.CreatedId, FromNative(reference.Base), reference.SpawnSeed);

    private static Native.ActorFormKey ToNative(NativeStrings strings, FormKey? key)
    {
        if (key is not { } value) return default;
        var bytes = Encoding.UTF8.GetBytes(value.Plugin);
        return new Native.ActorFormKey { Plugin = strings.AddArray(bytes), PluginSize = (nuint)bytes.Length, LocalId = value.LocalId };
    }

    private static Native.ActorValueModifier ToNativeValue(NativeStrings strings, ActorValueModifierEntry entry)
    {
        var bytes = Encoding.UTF8.GetBytes(entry.ActorValue);
        return new Native.ActorValueModifier { ActorValue = strings.AddArray(bytes), ActorValueSize = (nuint)bytes.Length, Value = entry.Value };
    }

    private static Native.ActorRef ToNative(NativeStrings strings, ActorReference reference) => new()
    {
        Kind = reference.Kind,
        Form = ToNative(strings, reference.Form),
        CreatedId = reference.CreatedId,
        Base = ToNative(strings, reference.Base),
        SpawnSeed = reference.SpawnSeed,
    };
}

// Constraint: <summary>One subrecord of a destructible stage, copied out of the plugin.</summary>
public sealed record DestructibleGroupMember(string Signature, byte[] Data);

// Constraint: <summary>One DSTD..DSTF run, in record order.</summary>
public sealed record DestructibleGroupStage(IReadOnlyList<DestructibleGroupMember> Members);

// Constraint: <summary>One DAMC entry: the damage-type link and its resistance value.</summary>
public readonly record struct DestructibleGroupResistance(FormKey? DamageType, uint Value);

// Constraint: <summary>The DEST header: health, the declared stage count and the flags byte.</summary>
public readonly record struct DestructibleGroupHeader(int Health, byte StageCount, byte Flags);

// Constraint: <summary>A whole DEST group whose payload bytes are managed copies, not plugin memory.</summary>
public sealed record DestructibleGroup(DestructibleGroupHeader Header,
    IReadOnlyList<DestructibleGroupResistance> Resistances, IReadOnlyList<DestructibleGroupStage> Stages);

// Constraint: <summary>A group read: <see cref="Group"/> is set only for <see cref="DestructibleStageStatus.Present"/>.</summary>
public sealed record DestructibleGroupRead(DestructibleStageStatus Status, DestructibleGroup? Group)
{
    public bool Present => Group is not null;
}

// Constraint: <summary>The destructible group read and stage mutators over <c>fo4/c_api_destructible.h</c>.</summary>
public sealed unsafe partial class PluginFile
{
// Constraint: <summary>Creates the whole DEST group; <see cref="DestructibleHeaderStatus.Present"/> when it is already there.</summary>
    public DestructibleHeaderStatus InsertDestructibleHeader(FormKey record)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleHeaderStatus status;
        Call.Check(RadicleNative.PluginInsertDestructibleHeader(use.Pointer, strings.Key(record), &status));
        return status;
    }

// Constraint: <summary>Drops the DEST group; <see cref="DestructibleHeaderStatus.Missing"/> when there is none.</summary>
    public DestructibleHeaderStatus RemoveDestructibleHeader(FormKey record)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleHeaderStatus status;
        Call.Check(RadicleNative.PluginRemoveDestructibleHeader(use.Pointer, strings.Key(record), &status));
        return status;
    }

    /// <summary>Adds one empty DSTD..DSTF run at <paramref name="index"/>; the header must exist.</summary>
    public DestructibleStageStatus InsertDestructibleStage(FormKey record, int index)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleStageStatus status;
        Call.Check(RadicleNative.PluginInsertDestructibleStage(use.Pointer, strings.Key(record), Index(index), &status));
        return status;
    }

// Constraint: <summary>Drops one stage run at <paramref name="index"/>.</summary>
    public DestructibleStageStatus RemoveDestructibleStage(FormKey record, int index)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleStageStatus status;
        Call.Check(RadicleNative.PluginRemoveDestructibleStage(use.Pointer, strings.Key(record), Index(index), &status));
        return status;
    }

// Constraint: <summary>Adds one optional stage member (<c>DSTA</c>/<c>DMDL</c>/<c>DMDT</c>/<c>DMDC</c>/<c>DMDS</c>).</summary>
    public DestructibleStageMemberStatus InsertDestructibleStageMember(FormKey record, int stageIndex, string member)
    {
        ArgumentNullException.ThrowIfNull(member);
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleStageMemberStatus status;
        Call.Check(RadicleNative.PluginInsertDestructibleStageMember(
            use.Pointer, strings.Key(record), Index(stageIndex), member, &status));
        return status;
    }

// Constraint: <summary> Reads the whole DEST group in one native call. The group arrays and payload bytes are copied out before the native owner is freed, and a refusal returns no partial group. </summary>
    public DestructibleGroupRead ReadDestructibleGroup(FormKey record)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.DestructibleGroup native;
        DestructibleStageStatus status;
        Call.Check(RadicleNative.PluginDestructibleGroupRead(
            use.Pointer, strings.Key(record), &native, &status));
        try
        {
            if (status != DestructibleStageStatus.Present) return new(status, null);

            var resistances = new DestructibleGroupResistance[checked((int)native.ResistanceCount)];
            var resistanceRows = (Native.DestructibleResistance*)native.Resistances;
            for (var i = 0; i < resistances.Length; ++i)
                resistances[i] = new(FormKey.FromNative(resistanceRows[i].DamageType), resistanceRows[i].Value);

            var stageRows = (Native.DestructibleStage*)native.Stages;
            var stages = new DestructibleGroupStage[checked((int)native.StageCount)];
            for (var stage = 0; stage < stages.Length; ++stage)
            {
                var memberRows = (Native.DestructibleMember*)stageRows[stage].Members;
                var members = new DestructibleGroupMember[checked((int)stageRows[stage].MemberCount)];
                for (var member = 0; member < members.Length; ++member)
                {
                    members[member] = new DestructibleGroupMember(
                        Encoding.Latin1.GetString(memberRows[member].Signature, 4),
                        Utf8.Raw(memberRows[member].Data, memberRows[member].Size));
                }
                stages[stage] = new DestructibleGroupStage(members);
            }

            var header = new DestructibleGroupHeader(native.Header.Health, native.Header.StageCount, native.Header.Flags);
            return new(DestructibleStageStatus.Present, new DestructibleGroup(header, resistances, stages));
        }
        finally
        {
            RadicleNative.FreeDestructibleGroup(&native);
        }
    }

// Constraint: <summary>Drops one optional stage member.</summary>
    public DestructibleStageMemberStatus RemoveDestructibleStageMember(FormKey record, int stageIndex, string member)
    {
        ArgumentNullException.ThrowIfNull(member);
        using var use = Use();
        using var strings = new NativeStrings();
        DestructibleStageMemberStatus status;
        Call.Check(RadicleNative.PluginRemoveDestructibleStageMember(
            use.Pointer, strings.Key(record), Index(stageIndex), member, &status));
        return status;
    }
}

/// <summary>Invariant: one 16-byte Fallout 4 lodsettings record; Read throws RadicleException for any other size or an unencodable stride or level range.</summary>
public readonly record struct LodSettings(int SouthwestX, int SouthwestY, int Stride, int LevelMin, int LevelMax)
{
    public static unsafe LodSettings Read(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a lodsettings record needs 16 bytes", nameof(bytes));
        int x = 0, y = 0, stride = 0, min = 0, max = 0;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.LodSettingsRead(pointer, (nuint)bytes.Length, &x, &y, &stride, &min, &max));
        }
        return new LodSettings(x, y, stride, min, max);
    }

    public static bool TryRead(ReadOnlySpan<byte> bytes, out LodSettings settings)
    {
        settings = default;
        if (bytes.IsEmpty) return false;
        try
        {
            settings = Read(bytes);
            return true;
        }
        catch (RadicleException)
        {
            return false;
        }
    }
}

public static class LodOptionsInterop
{
    public static unsafe LodOptions Defaults()
    {
        LodOptions options = default;
        Call.Check(RadicleNative.LodOptionsDefaults(&options));
        return options;
    }

    public static unsafe void SetOptions(IntPtr lodHandle, LodOptions options)
    {
        if (lodHandle == IntPtr.Zero)
        {
            throw new ArgumentException("LOD handle must not be null.", nameof(lodHandle));
        }

        Call.Check(RadicleNative.LodSetOptions(lodHandle, &options));
    }
}

public sealed record RecordReferenceHit(FormKey Record, int PluginIndex, string Subrecord, ulong Offset);

public sealed unsafe partial class RadicleEnvironment
{
    // Invariant: hits are the records that link to key, in load order; PluginIndex is the version holding the link and an unknown key gives an empty list.
    public IReadOnlyList<RecordReferenceHit> ReferencedBy(FormKey key)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.ReferenceHit* hits;
        nuint count;
        Call.Check(RadicleNative.EnvReferencedBy(use.Pointer, strings.Key(key), &hits, &count));
        return TakeHits(hits, count);
    }

    private static RecordReferenceHit[] TakeHits(Native.ReferenceHit* hits, nuint count)
    {
        try
        {
            var result = new RecordReferenceHit[checked((int)count)];
            for (var i = 0; i < result.Length; ++i)
                result[i] = new RecordReferenceHit(FormKey.Required(hits[i].Record, "reference hit record"),
                    checked((int)hits[i].PluginIndex), Signature(hits[i].Subrecord), hits[i].Offset);
            return result;
        }
        finally { if (hits != null) RadicleNative.FreeReferenceHits(hits); }
    }
}

public readonly record struct SignatureTraits(bool Named, bool TrapLike);

// Constraint: these are Radicle's fixed identifier tables (not xEdit labels); a value with no row answers null so the caller keeps its numeric or signature fallback.
public static unsafe class Vocabulary
{
    public static string? Name(VocabTable table, uint value)
    {
        byte* text = null;
        nuint size = 0;
        return Call.Found(RadicleNative.VocabName((uint)table, value, &text, &size)) ? Call.TakeLatin1(text, size) : null;
    }

    // Invariant: a signature is exactly four ASCII bytes, packed little-endian, the key RECORD_CLASS and the traits export use.
    public static uint Pack(string signature)
    {
        ArgumentNullException.ThrowIfNull(signature);
        if (signature.Length != 4) throw new ArgumentException("a signature is four characters", nameof(signature));
        uint packed = 0;
        for (var i = 0; i < 4; i++)
        {
            if (signature[i] > 0x7F) throw new ArgumentException("a signature is ASCII", nameof(signature));
            packed |= (uint)signature[i] << (8 * i);
        }
        return packed;
    }

    public static string? ClassName(string signature) => Name(VocabTable.RecordClass, Pack(signature));

    public static SignatureTraits Traits(string signature)
    {
        uint bits;
        Call.Check(RadicleNative.VocabSignatureTraits(Pack(signature), &bits));
        return new SignatureTraits((bits & (uint)VocabTrait.Named) != 0, (bits & (uint)VocabTrait.TrapLike) != 0);
    }
}
