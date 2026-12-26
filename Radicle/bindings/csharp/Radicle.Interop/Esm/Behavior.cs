using System;
using System.Collections.Generic;
using System.Linq;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record RaceSubgraphRow(IReadOnlyList<FormKey?> ActorKeywords, IReadOnlyList<FormKey?> TargetKeywords,
    string? BehaviorGraph, IReadOnlyList<string> PathPrefixes, ushort Role, ushort Perspective);

public sealed record RaceBehaviorGraphs(string? Male, string? Female);

public sealed record BehaviorCondition(byte FlagsByte, uint ComparisonRaw, ushort Function, ushort Unknown2,
    int Param1, int Param2, uint RunOn, uint Reference, int Unknown3, string? Parameter1String, string? Parameter2String);
public sealed record PackageData(uint Flags, byte Type, byte InterruptOverride, byte PreferredSpeed, byte Unknown, ushort InterruptFlags, ushort TrailingValue);
public sealed record PackageSchedule(sbyte Month, sbyte Weekday, sbyte Date, sbyte Hour, sbyte Minute, uint DurationMinutes);
public sealed record PackageCounter(uint InputCount, FormKey? TemplatePackage, uint Version);
public sealed record PackagePayload(string Signature, byte[] Bytes);
public sealed record PackageLocation(nuint SubrecordIndex, int Type, uint Value, int? Radius, uint? ItemIndex, FormKey? Form)
{
    public PackageLocationType Kind => (PackageLocationType)Type;
    public bool IsKnownKind => Enum.IsDefined(Kind);
}
public sealed record PackageTarget(nuint SubrecordIndex, int Type, uint Value, int CountOrDistance, FormKey? Form)
{
    public PackageTargetType Kind => (PackageTargetType)Type;
    public bool IsKnownKind => Enum.IsDefined(Kind);
}
public sealed record Package(PackageData? Data, PackageSchedule? Schedule, PackageCounter? Counter,
    FormKey? CombatStyle, FormKey? OwnerQuest, FormKey? BeginIdle, FormKey? EndIdle, FormKey? ChangeIdle,
    IReadOnlyList<BehaviorCondition> Conditions, IReadOnlyList<PackagePayload> Opaque,
    IReadOnlyList<PackageLocation> Locations, IReadOnlyList<PackageTarget> Targets, IReadOnlyList<FormKey?> IdleAnimations,
    IReadOnlyList<PackageEventTopic>? EventTopics = null);
public enum PackageEvent : uint { Begin = 0, End = 1, Change = 2 }
public sealed record PackageEventTopic(PackageEvent Event, PackageTopic Topic);
public sealed record CombatCloseRange(float[] Values, uint ThrowMaxTargets, float FlankVariance);
public sealed record CombatStyle(float[]? General, float[] Melee, float[] LongRange, CombatCloseRange? CloseRange,
    float[]? Flight, float? RangedAccuracy, float? CoverSearch, uint? Flags);
public sealed record IdleData(byte LoopMin, byte LoopMax, byte Flags, byte GroupSection, ushort ReplayDelay);
public sealed record Idle(IdleData? Data, FormKey? Parent, FormKey? Previous, string? BehaviorGraph,
    string? AnimationEvent, string? AnimationFile, IReadOnlyList<BehaviorCondition> Conditions);
public sealed record IdlePaired(IdleData? Data, bool IsParent, bool IsSequence, bool NoAttacking, bool IsBlocking,
    bool IsPaired, bool IsKillmove, bool HasTargetCondition, byte ActorCount, uint ActorSlotMask, FormKey? Parent,
    FormKey? Previous, string? BehaviorGraph, string? AnimationEvent, string? PairedClipPath,
    IReadOnlyList<BehaviorCondition> Conditions);
public sealed record PackageFlagOverride(uint SetFlags, uint ClearFlags, ushort SetInterruptFlags,
    ushort ClearInterruptFlags, byte PreferredSpeed);
public sealed record PackageTopic(uint Type, uint Value, FormKey? Form, string? Subtype);
public sealed record PackageProcedureInput(string TypeName, nuint SubrecordBegin, nuint SubrecordEnd, byte Index,
    string ValueTag, nuint ValueIndex, PackageInputValueKind Kind, bool Boolean, int Integer, uint IntegerRaw, float Real,
    string? DisplayName, uint? InputFlags, FormKey? Form, PackageLocation? Location, PackageTarget? Target,
    PackageTopic? Topic, bool FromTemplate);
public sealed record PackageProcedureNode(bool IsLeaf, string Name, uint ConditionCount, uint ChildCount, uint? Flags,
    nuint OpaqueBegin, nuint OpaqueEnd, IReadOnlyList<nuint> Children, PackageBranchType BranchType, uint? LeafFlags,
    PackageFlagOverride? FlagOverride, IReadOnlyList<byte> InputBindings, IReadOnlyList<BehaviorCondition> Conditions);
public sealed record PackageProcedureTree(bool Decoded, nuint RegionBegin, nuint RegionEnd, byte? NextInputId,
    IReadOnlyList<PackageProcedureInput> Inputs, IReadOnlyList<PackageProcedureNode> Nodes,
    uint Version, FormKey? TemplatePackage, bool ResolvedFromTemplate);
public sealed record PackageInputEdit(PackageInputValueKind Kind, bool Bool = false, int Integer = 0,
    float Real = 0f, byte[]? Payload = null)
{
    internal Native.PackageInputValue ToNative(IntPtr payload, int size)
    {
        return new Native.PackageInputValue
        {
            Kind = Kind, Boolean = Bool ? 1 : 0, Integer = Integer, Real = Real,
            Payload = payload, PayloadSize = (nuint)size,
        };
    }
}

public sealed unsafe partial class RadicleEnvironment
{
    public IReadOnlyList<RaceSubgraphRow> RaceSubgraphs(Record race)
    {
        using var use = Use(race);
        Native.RaceSubgraphs* s;
        Call.Check(RadicleNative.RaceSubgraphsDecode(use.Pointer, race.Handle, &s));
        try
        {
            return Call.Copy<Native.RaceSubgraph>(s->Rows, s->Count).Select(r => new RaceSubgraphRow(
                Call.Copy<Native.FormKey>(r.ActorKeywords, r.ActorKeywordCount).Select(FormKey.FromNative).ToArray(),
                Call.Copy<Native.FormKey>(r.TargetKeywords, r.TargetKeywordCount).Select(FormKey.FromNative).ToArray(),
                Utf8.Read(r.BehaviorGraph),
                Call.Copy<IntPtr>(r.PathPrefixes, r.PathPrefixCount).Select(p => Utf8.Read(p) ?? string.Empty).ToArray(),
                r.Role, r.Perspective)).ToArray();
        }
        finally { RadicleNative.RaceSubgraphsFree(s); }
    }

    public RaceBehaviorGraphs RaceBehaviorGraphs(Record race)
    {
        using var use = Use(race);
        Native.RaceBehaviorGraphs graphs;
        Call.Check(RadicleNative.RaceBehaviorGraphsGet(use.Pointer, race.Handle, &graphs));
        return new(Utf8.Read(graphs.Male), Utf8.Read(graphs.Female));
    }

    private static BehaviorCondition[] BehaviorConditions(IntPtr pointer, nuint count) =>
        Call.Copy<Native.BehaviorCondition>(pointer, count).Select(c => new BehaviorCondition(c.FlagsByte,
            c.ComparisonRaw, c.Function, c.Unknown2, c.Param1, c.Param2, c.RunOn, c.Reference, c.Unknown3,
            Utf8.Read(c.Parameter1String), Utf8.Read(c.Parameter2String))).ToArray();

    private static PackagePayload PackagePayloadValue(Native.PackagePayload p) => new(Signature(p.Signature), Utf8.Raw(p.Bytes, p.Size));

    public Package Package(Record record)
    {
        using var use = Use(record);
        Native.PackageInfo* p;
        Call.Check(RadicleNative.PackageDecode(use.Pointer, record.Handle, &p));
        try
        {
            PackageData? data = p->HasData == 0 ? null : new(p->Flags, p->Type, p->InterruptOverride, p->PreferredSpeed, p->Unknown, p->InterruptFlags, p->TrailingValue);
            PackageSchedule? schedule = p->HasSchedule == 0 ? null : new(p->Month, p->Weekday, p->Date, p->Hour, p->Minute, p->DurationMinutes);
            PackageCounter? counter = p->HasCounter == 0 ? null : new(p->InputCount, FormKey.FromNative(p->TemplatePackage), p->Version);
            return new(data, schedule, counter, FormKey.FromNative(p->CombatStyle), FormKey.FromNative(p->OwnerQuest),
                FormKey.FromNative(p->BeginIdle), FormKey.FromNative(p->EndIdle), FormKey.FromNative(p->ChangeIdle),
                BehaviorConditions(p->Conditions, p->ConditionCount),
                Call.Copy<Native.PackagePayload>(p->Opaque, p->OpaqueCount).Select(PackagePayloadValue).ToArray(),
                Call.Copy<Native.PackageLocation>(p->Locations, p->LocationCount).Select(l =>
                    new PackageLocation(l.SubrecordIndex, l.Type, l.Value, l.HasRadius == 0 ? null : l.Radius, l.HasItemIndex == 0 ? null : l.ItemIndex,
                        FormKey.FromNative(l.Form))).ToArray(),
                Call.Copy<Native.PackageTarget>(p->Targets, p->TargetCount).Select(t =>
                    new PackageTarget(t.SubrecordIndex, t.Type, t.Value, t.CountOrDistance, FormKey.FromNative(t.Form))).ToArray(),
                Call.Copy<Native.FormKey>(p->IdleAnimations, p->IdleAnimationCount).Select(FormKey.FromNative).ToArray(),
                Call.Copy<Native.PackageEventTopic>(p->EventTopics, p->EventTopicCount).Select(e =>
                    new PackageEventTopic((PackageEvent)e.Event, new PackageTopic(e.Type, e.Value, FormKey.FromNative(e.Form),
                        e.Type == 1 ? System.Text.Encoding.ASCII.GetString(BitConverter.GetBytes(e.Value)) : null))).ToArray());
        }
        finally { RadicleNative.PackageFree(p); }
    }

    private static float[] StyleFloats(float* values, int count) => new ReadOnlySpan<float>(values, count).ToArray();

    public CombatStyle CombatStyle(Record record)
    {
        using var use = Use(record);
        Native.CombatStyleInfo c;
        Call.Check(RadicleNative.CombatStyleGetInfo(use.Pointer, record.Handle, &c));
        return new(c.HasGeneral == 0 ? null : StyleFloats(c.General, 12), StyleFloats(c.Melee, checked((int)c.MeleeCount)),
            StyleFloats(c.LongRange, checked((int)c.LongRangeCount)),
            c.HasCloseRange == 0 ? null : new CombatCloseRange(StyleFloats(c.CloseRange, 9), c.ThrowMaxTargets, c.FlankVariance),
            c.HasFlight == 0 ? null : StyleFloats(c.Flight, 8), c.HasRangedAccuracy == 0 ? null : c.RangedAccuracy,
            c.HasCoverSearch == 0 ? null : c.CoverSearch, c.HasFlags == 0 ? null : c.Flags);
    }

    public Idle Idle(Record record)
    {
        using var use = Use(record);
        Native.IdleInfo* i;
        Call.Check(RadicleNative.IdleDecode(use.Pointer, record.Handle, &i));
        try
        {
            return new(i->HasData == 0 ? null : new IdleData(i->LoopMin, i->LoopMax, i->Flags, i->GroupSection, i->ReplayDelay),
                FormKey.FromNative(i->Parent), FormKey.FromNative(i->Previous), Utf8.Read(i->BehaviorGraph),
                Utf8.Read(i->AnimationEvent), Utf8.Read(i->AnimationFile), BehaviorConditions(i->Conditions, i->ConditionCount));
        }
        finally { RadicleNative.IdleFree(i); }
    }

    public IdlePaired IdlePaired(Record record)
    {
        using var use = Use(record);
        Native.IdlePairedInfo* i;
        Call.Check(RadicleNative.IdleDecodePaired(use.Pointer, record.Handle, &i));
        try
        {
            return new(i->HasData == 0 ? null : new IdleData(i->LoopMin, i->LoopMax, i->Flags, i->GroupSection, i->ReplayDelay),
                i->IsParent != 0, i->IsSequence != 0, i->NoAttacking != 0, i->IsBlocking != 0, i->IsPaired != 0,
                i->IsKillmove != 0, i->HasTargetCondition != 0, i->ActorCount, i->ActorSlotMask,
                FormKey.FromNative(i->Parent), FormKey.FromNative(i->Previous), Utf8.Read(i->BehaviorGraph),
                Utf8.Read(i->AnimationEvent), Utf8.Read(i->PairedClipPath), BehaviorConditions(i->Conditions, i->ConditionCount));
        }
        finally { RadicleNative.IdlePairedFree(i); }
    }

    private static PackageProcedureTree ReadPackageProcedureTree(Native.PackageProcedureTree* t)
    {
        Native.PackageProcedureTreeMeta meta;
        Call.Check(RadicleNative.PackageProcedureTreeGetMeta(t, &meta));
        var rawInputs = Call.Copy<Native.PackageProcedureInput>(t->Inputs, t->InputCount);
        var inputs = new PackageProcedureInput[rawInputs.Length];
        for (var idx = 0; idx < rawInputs.Length; ++idx)
        {
            var i = rawInputs[idx];
            Native.PackageProcedureInputDetail detail;
            Call.Check(RadicleNative.PackageProcedureInputGetDetail(t, (nuint)idx, &detail));
            inputs[idx] = new PackageProcedureInput(
                Utf8.Read(i.TypeName) ?? string.Empty, i.SubrecordBegin, i.SubrecordEnd, i.Index,
                Utf8.Read(i.ValueTag) ?? string.Empty, i.ValueIndex, i.Kind, i.Boolean != 0, i.Integer, i.IntegerRaw,
                i.Real, Utf8.Read(detail.DisplayName), detail.HasInputFlags == 0 ? null : detail.InputFlags,
                FormKey.FromNative(detail.Form),
                detail.HasLocation == 0 ? null : new PackageLocation(detail.Location.SubrecordIndex,
                    detail.Location.Type, detail.Location.Value,
                    detail.Location.HasRadius == 0 ? null : detail.Location.Radius,
                    detail.Location.HasItemIndex == 0 ? null : detail.Location.ItemIndex,
                    FormKey.FromNative(detail.Location.Form)),
                detail.HasTarget == 0 ? null : new PackageTarget(detail.Target.SubrecordIndex, detail.Target.Type,
                    detail.Target.Value, detail.Target.CountOrDistance, FormKey.FromNative(detail.Target.Form)),
                detail.HasTopic == 0 ? null : new PackageTopic(detail.Topic.Type, detail.Topic.Value,
                    FormKey.FromNative(detail.Topic.Form), Utf8.Read(detail.Topic.Subtype)),
                detail.FromTemplate != 0);
        }
        var rawNodes = Call.Copy<Native.PackageProcedureNode>(t->Nodes, t->NodeCount);
        var nodes = new PackageProcedureNode[rawNodes.Length];
        for (var idx = 0; idx < rawNodes.Length; ++idx)
        {
            var n = rawNodes[idx];
            Native.PackageProcedureNodeDetail detail;
            Call.Check(RadicleNative.PackageProcedureNodeGetDetail(t, (nuint)idx, &detail));
            nodes[idx] = new PackageProcedureNode(
                n.IsLeaf != 0, Utf8.Read(n.Name) ?? string.Empty, n.ConditionCount, n.ChildCount,
                n.HasFlags == 0 ? null : n.Flags, n.OpaqueBegin, n.OpaqueEnd,
                Call.Copy<nuint>(n.Children, n.ChildrenCount), detail.BranchType,
                detail.HasLeafFlags == 0 ? null : detail.LeafFlags,
                detail.HasFlagOverride == 0 ? null : new PackageFlagOverride(detail.FlagOverride.SetFlags,
                    detail.FlagOverride.ClearFlags, detail.FlagOverride.SetInterruptFlags,
                    detail.FlagOverride.ClearInterruptFlags, detail.FlagOverride.PreferredSpeed),
                Call.Copy<byte>(detail.InputBindings, detail.InputBindingCount),
                BehaviorConditions(detail.Conditions, detail.ConditionCount));
        }
        return new(t->Decoded != 0, t->RegionBegin, t->RegionEnd, t->HasNextInputId == 0 ? null : t->NextInputId,
            inputs, nodes, meta.Version, FormKey.FromNative(meta.TemplatePackage), meta.ResolvedFromTemplate != 0);
    }

    public PackageProcedureTree PackageProcedure(Record record)
    {
        using var use = Use(record);
        Native.PackageProcedureTree* t;
        Call.Check(RadicleNative.PackageProcedureDecode(use.Pointer, record.Handle, &t));
        try { return ReadPackageProcedureTree(t); }
        finally { RadicleNative.PackageProcedureFree(t); }
    }

    public PackageProcedureTree ResolvePackageProcedure(Record record)
    {
        using var use = Use(record);
        Native.PackageProcedureTree* t;
        Call.Check(RadicleNative.PackageProcedureResolve(use.Pointer, record.Handle, &t));
        try { return ReadPackageProcedureTree(t); }
        finally { RadicleNative.PackageProcedureFree(t); }
    }

    public static string? PackageLocationTypeName(int type) => Utf8.Read(RadicleNative.PackageLocationTypeName(type));

    public static string? PackageTargetTypeName(int type) => Utf8.Read(RadicleNative.PackageTargetTypeName(type));
}

// Invariant: values and order match fo4::env::PackageLocationType; PackageLocation.Type stays the raw int.
public enum PackageLocationType
{
    NearReference = 0,
    InCell = 1,
    NearPackageStart = 2,
    NearEditorLocation = 3,
    SearchResult4 = 4,
    SearchResult5 = 5,
    NearLinkedReference = 6,
    PackageLocation7 = 7,
    QuestAlias = 8,
    LocationHandle = 9,
    NamedSpecialReference = 10,
    DataInputIdMatch = 11,
    NearSelf = 12,
    EditorLocationCell = 13,
    AliasCollectionItem = 14,
}

// Invariant: values and order match fo4::env::PackageTargetType; PackageTarget.Type stays the raw int.
public enum PackageTargetType
{
    SpecificReference = 0,
    ObjectId = 1,
    ObjectType = 2,
    LinkedReference = 3,
    QuestReferenceAlias = 4,
    SpecialReference = 5,
    Self = 6,
    Keyword = 7,
    AliasCollectionItem = 8,
}

// Invariant: each value is the index of the procedure name in Radicle's table, and a test compares every member with PackageProcedureName.
public enum PackageProcedure
{
    Travel, Sandbox, Sit, Sleep, Follow, FollowTo, Patrol, UseWeapon, Headtrack, ForceGreet, Activate, HoldPosition,
    UnlockDoors, LockDoors, Range, Escort, Eat, Find, Flee, Guard, GuardArea, Hover, Orbit, KeepAnEyeOn, Acquire,
    UseIdleMarker, UseMagic, Wander, Wait, Say, UseItemAt, Dialogue,
}

public static unsafe class PackageProcedures
{
    static PackageProcedures() => RadicleLibrary.Register();

    private static readonly Lazy<string[]> Table = new(Load);

    public static IReadOnlyList<string> Names => Table.Value;

    // Constraint: the name matches ASCII case-insensitively; null means Radicle has no procedure of that name.
    public static PackageProcedure? Parse(string name)
    {
        ArgumentNullException.ThrowIfNull(name);
        var index = Array.FindIndex(Table.Value, n => string.Equals(n, name, StringComparison.OrdinalIgnoreCase));
        return index < 0 ? null : (PackageProcedure)index;
    }

    public static string Name(PackageProcedure procedure) => Table.Value[(int)procedure];

    private static string[] Load()
    {
        var names = new List<string>();
        for (uint i = 0; ; ++i)
        {
            var text = Utf8.Read(RadicleNative.PackageProcedureName(i));
            if (text is null) return names.ToArray();
            names.Add(text);
        }
    }
}
