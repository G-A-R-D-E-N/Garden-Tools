using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Radicle.Interop.Native;
using Xunit;
using static Radicle.Interop.Tests.Bytes;
using static Radicle.Interop.Tests.PluginWriter;

namespace Radicle.Interop.Tests;

public class ConditionRowTests
{
    [Theory]
    [InlineData(0x00, ConditionCompare.EqualTo)]
    [InlineData(0x21, ConditionCompare.NotEqualTo)]
    [InlineData(0x44, ConditionCompare.GreaterThan)]
    [InlineData(0x60, ConditionCompare.GreaterThanOrEqualTo)]
    [InlineData(0x9F, ConditionCompare.LessThan)]
    [InlineData(0xA0, ConditionCompare.LessThanOrEqualTo)]
    public void TheCompareOperatorIsTheHighThreeBitsOfTheFlagsByte(int flags, ConditionCompare expected)
    {
        var row = new RadicleCondition((byte)flags, 0, 1, 0, 0, 0, 0, 0, -1, null, null);
        Assert.Equal(expected, row.CompareOperator);
    }

    [Fact]
    public void TheComparisonIsFloatBitsAndTheUseGlobalFlagIsBitTwo()
    {
        var row = new RadicleCondition(0x64, 0x3FC00000u, 1, 0, 0, 0, 0, 0, -1, null, null);
        Assert.Equal(1.5f, row.ComparisonFloat);
        Assert.True(row.UseGlobal);
        Assert.False((row with { FlagsByte = 0x60 }).UseGlobal);
    }
}

public class ConditionFunctionTests
{
    [Fact]
    public void NamesMapToTheCtdaFunctionIdsAndIgnoreAsciiCase()
    {
        Assert.Equal((ushort)58, ConditionFunctions.Id("GetStage"));
        Assert.Equal((ushort)59, ConditionFunctions.Id("GetStageDone"));
        Assert.Equal((ushort)69, ConditionFunctions.Id("GetIsRace"));
        Assert.Equal((ushort)72, ConditionFunctions.Id("getisid"));
    }

    [Fact]
    public void InfoReportsFormLinkAndQuestFirstParametersAndNullForAnUnknownId()
    {
        Assert.Equal(new ConditionFunctionInfo("GetStage", true, true), ConditionFunctions.Info(58));
        Assert.Equal(new ConditionFunctionInfo("GetIsRace", true, false), ConditionFunctions.Info(69));
        Assert.False(ConditionFunctions.Info(18)!.TakesFormParam);
        Assert.Null(ConditionFunctions.Info(65535));
    }

    [Fact]
    public void UnknownNamesAreNullAndBadArgumentsAreRefused()
    {
        Assert.Null(ConditionFunctions.Id("NoSuchFunction"));
        Assert.Throws<ArgumentNullException>(() => ConditionFunctions.Id(null!));
        Assert.Throws<ArgumentException>(() => ConditionFunctions.Id("Get\0Stage"));
    }
}

public class ConditionLiveStateTests
{
    private const uint Plain = 0xA10, Constant = 0xA11, NoValue = 0xA12, Race = 0xA20, Quest = 0xA30, Keyword = 0xA31,
        Faction = 0xA32, Reference = 0xA40, Item = 0xA50, Cell = 0xA60;
    private const uint ConstantFlag = 0x40;
    private const byte Equal = 0x00, GreaterEqual = 0x60, Or = 0x01, Aliases = 0x02;

    private static FormKey Key(uint local) => new("Base.esm", local);

    private static RadicleEnvironment Load(TempDirectory temp) =>
        RadicleEnvironment.Load(new[] { temp.Write("Base.esm", Build(0x1, Array.Empty<string>(),
            Top("RACE", new Rec("RACE", Race, new[] { ("EDID", Z("Race")) })),
            Top("QUST", new Rec("QUST", Quest, new[] { ("EDID", Z("Quest")) })),
            Top("GLOB",
                new Rec("GLOB", Plain, new[] { ("EDID", Z("Plain")), ("FNAM", new byte[] { (byte)'f' }), ("FLTV", BitConverter.GetBytes(3.0f)) }),
                new Rec("GLOB", Constant, new[] { ("EDID", Z("Const")), ("FNAM", new byte[] { (byte)'f' }), ("FLTV", BitConverter.GetBytes(0.5f)) }, ConstantFlag),
                new Rec("GLOB", NoValue, new[] { ("EDID", Z("NoValue")), ("FNAM", new byte[] { (byte)'f' }) })))) });

    private static RadicleCondition Row(string function, byte flags, float comparison, int param1 = 0, int param2 = 0,
        uint runOn = 0, uint reference = 0, int param3 = 0) =>
        new(flags, BitConverter.SingleToUInt32Bits(comparison), ConditionFunctions.Id(function)!.Value, 0, param1, param2,
            runOn, reference, param3, null, null);

    private sealed class Fake : IConditionLiveState
    {
        public double? LevelValue = null;
        public LiveSubject? LastSubject;
        public bool? InFactionValue = null;
        public bool? HasKeywordValue = null;
        public bool? StageDoneValue = null;
        public Func<FormKey, double?>? GlobalOf;
        public int? SexValue = null;
        public int? ItemCountValue = null;
        public bool? AliasValue = null;
        public FormKey? CurrentCell = null;
        public bool? SameSexAsPcValue = null;
        public bool? IsDeadValue = null;
        public readonly List<string> Seen = new();

        public double? Level(LiveSubject subject)
        {
            LastSubject = subject;
            Seen.Add($"level:{subject.RunOn}:{subject.Reference}");
            return LevelValue;
        }

        public bool? InFaction(LiveSubject subject, FormKey faction)
        {
            Seen.Add($"faction:{faction}");
            return InFactionValue;
        }

        public Func<int, LiveEventValue?>? EventOf;
        public LiveSubject? KeywordSubject;
        public LiveSubject? EventSubject;

        public LiveEventValue? EventMember(LiveSubject subject, int member)
        {
            EventSubject = subject;
            Seen.Add($"event:{member:X}");
            return subject.RunOn == 0 ? EventOf?.Invoke(member) : null;
        }

        public bool? HasKeyword(LiveSubject subject, FormKey keyword)
        {
            KeywordSubject = subject;
            Seen.Add($"keyword:{keyword}");
            return HasKeywordValue;
        }

        public bool? QuestStageDone(FormKey quest, int stage)
        {
            Seen.Add($"stagedone:{quest}:{stage}");
            return StageDoneValue;
        }

        public double? GlobalValue(FormKey global)
        {
            Seen.Add($"global:{global}");
            return GlobalOf?.Invoke(global);
        }

        public int? SexOf(LiveSubject subject)
        {
            LastSubject = subject;
            Seen.Add($"sex:{subject.RunOn}");
            return SexValue;
        }

        public int? ItemCount(LiveSubject subject, FormKey item)
        {
            Seen.Add($"count:{item}");
            return ItemCountValue;
        }

        public bool? IsAliasRef(LiveSubject subject, FormKey? quest, int alias)
        {
            Seen.Add($"alias:{quest}:{alias}");
            return AliasValue;
        }

        public bool? InCell(LiveSubject subject, FormKey cell)
        {
            LastSubject = subject;
            Seen.Add($"cell:{subject.RunOn}:{cell}");
            return CurrentCell is { } current ? current == cell : null;
        }

        public bool? SameSexAsPc(LiveSubject subject)
        {
            LastSubject = subject;
            Seen.Add($"samesex:{subject.RunOn}");
            return SameSexAsPcValue;
        }

        public bool? IsDead(LiveSubject subject)
        {
            Seen.Add($"dead:{subject.RunOn}");
            return IsDeadValue;
        }
    }

    private const int LocationMember = 0x314C, ValueMember = 0x3156, ReferenceMember = 0x3152;
    private const int GetIsId = 0, IsInList = 1, GetValue = 2, HasKeywordEvent = 3, GetItemValue = 4;

    private static RadicleCondition EventRow(int function, int member, byte flags, float comparison, uint data = 0) =>
        Row("GetEventData", flags, comparison, (member << 16) | function, (int)data);

    [Fact]
    public void EventDataAsksTheHostForTheMemberAndAppliesTheFunctionInRadicle()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var isKeyword = new Fake { EventOf = _ => LiveEventValue.OfForm(Key(Keyword)) };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, new[] { EventRow(GetIsId, LocationMember, Equal, 1f, Keyword) }, isKeyword).Verdict);
        Assert.Equal(new[] { "event:314C" }, isKeyword.Seen);
        Assert.Equal(RuleVerdict.False, env.EvaluateConditions(record, new[] { EventRow(GetIsId, LocationMember, Equal, 1f, Faction) }, isKeyword).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(IsInList, LocationMember, Equal, 1f, Quest) }, isKeyword).Verdict);
        var number = new Fake { EventOf = member => member == ValueMember ? LiveEventValue.OfNumber(7) : null };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, new[] { EventRow(GetValue, ValueMember, GreaterEqual, 5f) }, number).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(GetValue, LocationMember, GreaterEqual, 5f) }, number).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(GetIsId, ValueMember, Equal, 1f, Keyword) }, number).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(GetIsId, LocationMember, Equal, 1f, Keyword) }, new Fake()).Verdict);
        var item = new Fake { EventOf = _ => LiveEventValue.OfNumber(9) };
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(GetItemValue, ValueMember, GreaterEqual, 1f) }, item).Verdict);
        Assert.Empty(item.Seen);
    }

    [Fact]
    public void EventKeywordOnAReferenceMemberAsksTheHostWithTheReferenceKey()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var host = new Fake { EventOf = _ => LiveEventValue.OfForm(Key(Reference)), HasKeywordValue = true };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, new[] { EventRow(HasKeywordEvent, ReferenceMember, Equal, 1f, Keyword) }, host).Verdict);
        Assert.Equal(new[] { "event:3152", $"keyword:{Key(Keyword)}" }, host.Seen);
        Assert.Equal(new LiveSubject(2, Key(Reference), 0, 0), host.KeywordSubject!.Value);
    }

    [Fact]
    public void EventMemberReceivesTheRowsRunOnAndAnUnresolvedSelectorIsUnknown()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var row = Row("GetEventData", GreaterEqual, 5f, (ValueMember << 16) | GetValue, 0, runOn: 2, reference: Reference);
        var host = new Fake { EventOf = _ => LiveEventValue.OfNumber(7) };
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { row }, host).Verdict);
        Assert.Equal(new LiveSubject(2, Key(Reference), Reference, 0), host.EventSubject!.Value);
    }

    [Fact]
    public void EventFormAnswerWithANullPluginIsUnknownNotTheNumberOne()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var host = new Fake { EventOf = _ => LiveEventValue.OfForm(default) };
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { EventRow(GetValue, LocationMember, Equal, 1f) }, host).Verdict);
    }

    [Fact]
    public void HostLevelDecidesATrueAFalseAndAnUnknownRow()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var rows = new[] { Row("GetLevel", GreaterEqual, 10f) };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, rows, new Fake { LevelValue = 12 }).Verdict);
        Assert.Equal(RuleVerdict.False, env.EvaluateConditions(record, rows, new Fake { LevelValue = 5 }).Verdict);
        var unknown = env.EvaluateConditions(record, rows, new Fake());
        Assert.Equal(RuleVerdict.Unevaluable, unknown.Verdict);
        Assert.Equal(0UL, unknown.FirstUnevaluableRow);
    }

    [Fact]
    public void FormParametersReachTheHostAsKeysAndAnOrGroupIsTrueWhenOneMemberIsKnownTrue()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var rows = new[]
        {
            Row("HasKeyword", (byte)(Equal | Or), 1f, (int)Keyword),
            Row("GetInFaction", Equal, 1f, (int)Faction),
        };
        var fake = new Fake { InFactionValue = true };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, rows, fake).Verdict);
        Assert.Equal(new[] { $"keyword:{Key(Keyword)}", $"faction:{Key(Faction)}" }, fake.Seen);
    }

    [Fact]
    public void SexIsComparedWithTheRowsSexParameterAndAnUnknownSexIsUnevaluable()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var female = new Fake { SexValue = 1 };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, new[] { Row("GetIsSex", Equal, 1f, param1: 1) }, female).Verdict);
        Assert.Equal(RuleVerdict.False, env.EvaluateConditions(record, new[] { Row("GetIsSex", Equal, 1f, param1: 0) }, female).Verdict);
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, new[] { Row("GetIsSex", Equal, 0f, param1: 0) }, new Fake { SexValue = 1 }).Verdict);
        var unknown = new Fake();
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, new[] { Row("GetIsSex", Equal, 1f, param1: 1) }, unknown).Verdict);
        Assert.Equal(new[] { "sex:0" }, unknown.Seen);
    }

    [Fact]
    public void SexCarriesTheRunOnToTheHost()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { SexValue = 0 };
        var outcome = env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            new[] { Row("GetIsSex", Equal, 1f, param1: 0, runOn: 1) }, fake);
        Assert.Equal(RuleVerdict.True, outcome.Verdict);
        Assert.Equal(1u, fake.LastSubject!.Value.RunOn);
    }

    [Fact]
    public void ItemCountPassesTheItemKeyAndTheHostCountIsComparedAndNullIsUnevaluable()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var rows = new[] { Row("GetItemCount", GreaterEqual, 3f, (int)Item) };
        var many = new Fake { ItemCountValue = 5 };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, rows, many).Verdict);
        Assert.Equal(new[] { $"count:{Key(Item)}" }, many.Seen);
        Assert.Equal(RuleVerdict.False, env.EvaluateConditions(record, rows, new Fake { ItemCountValue = 2 }).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, rows, new Fake()).Verdict);
    }

    [Fact]
    public void ItemCountWithANullItemNeverReachesTheHost()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { ItemCountValue = 5 };
        var outcome = env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            new[] { Row("GetItemCount", GreaterEqual, 1f, 0) }, fake);
        Assert.Equal(RuleVerdict.Unevaluable, outcome.Verdict);
        Assert.Empty(fake.Seen);
    }

    [Fact]
    public void AliasRefPassesTheRawAliasAndTheQuestOfAQuestRowAndNullForOtherRecords()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var rows = new[] { Row("GetIsAliasRef", Equal, 1f, 7) };
        var onQuest = new Fake { AliasValue = true };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(env.Winner(Key(Quest))!.Value, rows, onQuest).Verdict);
        Assert.Equal(new[] { $"alias:{Key(Quest)}:7" }, onQuest.Seen);
        var onRace = new Fake { AliasValue = false };
        Assert.Equal(RuleVerdict.False, env.EvaluateConditions(env.Winner(Key(Race))!.Value, rows, onRace).Verdict);
        Assert.Equal(new[] { "alias::7" }, onRace.Seen);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(env.Winner(Key(Quest))!.Value, rows, new Fake()).Verdict);
    }

    [Fact]
    public void ARowThatSwitchesItsParametersToAnAliasIsStillRefusedForTheNewFacts()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { SexValue = 1, ItemCountValue = 1, AliasValue = true };
        var outcome = env.EvaluateConditions(env.Winner(Key(Quest))!.Value, new[]
        {
            Row("GetIsSex", (byte)(Equal | Aliases), 1f, 1),
            Row("GetItemCount", (byte)(Equal | Aliases), 1f, (int)Item),
            Row("GetIsAliasRef", (byte)(Equal | Aliases), 1f, 7),
            Row("GetInCell", (byte)(Equal | Aliases), 1f, (int)Cell),
            Row("SameSexAsPC", (byte)(Equal | Aliases), 1f),
        }, fake);
        Assert.Equal(RuleVerdict.Unevaluable, outcome.Verdict);
        Assert.Empty(fake.Seen);
    }

    [Fact]
    public void InCellAndSameSexAsPcEvaluateThroughNativeLiveStateAndAdvancePackageSelection()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;

        var inVault = new Fake { CurrentCell = Key(Cell), SameSexAsPcValue = true };
        Assert.Equal(RuleVerdict.True,
            env.EvaluateConditions(record, new[] { Row("GetInCell", Equal, 1f, (int)Cell) }, inVault).Verdict);
        Assert.Equal(RuleVerdict.True,
            env.EvaluateConditions(record, new[] { Row("SameSexAsPC", Equal, 1f) }, inVault).Verdict);
        Assert.Equal(new[] { $"cell:0:{Key(Cell)}", "samesex:0" }, inVault.Seen);

        var unknown = new Fake();
        Assert.Equal(RuleVerdict.Unevaluable,
            env.EvaluateConditions(record, new[] { Row("GetInCell", Equal, 1f, (int)Cell) }, unknown).Verdict);
        Assert.Equal(RuleVerdict.Unevaluable,
            env.EvaluateConditions(record, new[] { Row("SameSexAsPC", Equal, 1f) }, unknown).Verdict);

        var nullCellFake = new Fake { CurrentCell = Key(Cell) };
        Assert.Equal(RuleVerdict.Unevaluable,
            env.EvaluateConditions(record, new[] { Row("GetInCell", Equal, 1f, 0) }, nullCellFake).Verdict);
        Assert.Empty(nullCellFake.Seen);

        var sanctuary = new Fake { CurrentCell = Key(Reference), SameSexAsPcValue = false, IsDeadValue = false };
        var packageRows = new[]
        {
            new[] { Row("SameSexAsPC", Equal, 1f), Row("GetInCell", Equal, 1f, (int)Cell) },
            new[] { Row("GetInCell", Equal, 1f, (int)Cell) },
            new[] { Row("SameSexAsPC", Equal, 1f) },
            new[] { Row("GetDead", Equal, 0f) },
        };
        var candidates = packageRows.Select(rows => new PackageCandidateInput(
            PackageRules.NoSchedule,
            rows.Select(r => new ConditionRule(r.FlagsByte, r.ComparisonRaw, r.Function, r.RunOn, r.Reference)).ToArray(),
            env.ConditionInputs(record, rows, sanctuary))).ToArray();
        var choice = PackageRules.SelectPackage(candidates, new ScheduleClockTime(480, 3, 2, 14, 3, 1, 13));
        Assert.Equal(SelectionState.Selected, choice.State);
        Assert.Equal(3, choice.SelectedIndex);
        Assert.Equal(new[]
        {
            CandidateOutcome.ConditionFalse,
            CandidateOutcome.ConditionFalse,
            CandidateOutcome.ConditionFalse,
            CandidateOutcome.Selected,
        }, choice.Reasons);
    }

    [Fact]
    public void StageDonePassesTheQuestKeyAndTheStageNumber()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { StageDoneValue = true };
        var outcome = env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            new[] { Row("GetStageDone", Equal, 1f, (int)Quest, 10) }, fake);
        Assert.Equal(RuleVerdict.True, outcome.Verdict);
        Assert.Equal(new[] { $"stagedone:{Key(Quest)}:10" }, fake.Seen);
    }

    [Fact]
    public void UseGlobalComparisonIsReadFromTheHostAndAnUnknownGlobalIsUnevaluable()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var rows = new[] { new RadicleCondition(0x04 | 0x40, Plain, ConditionFunctions.Id("GetLevel")!.Value, 0, 0, 0, 0, 0, 0, null, null) };
        var known = new Fake { LevelValue = 7, GlobalOf = _ => 5 };
        Assert.Equal(RuleVerdict.True, env.EvaluateConditions(record, rows, known).Verdict);
        Assert.Contains($"global:{Key(Plain)}", known.Seen);
        Assert.Equal(RuleVerdict.Unevaluable, env.EvaluateConditions(record, rows, new Fake { LevelValue = 7 }).Verdict);
    }

    [Fact]
    public void RunOnAndTheResolvedReferenceReachTheHostAndFeedTheKernelUnchanged()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var rows = new[] { Row("GetLevel", GreaterEqual, 1f, runOn: 2, reference: Reference) };
        var fake = new Fake { LevelValue = 3 };
        var inputs = env.ConditionInputs(record, rows, fake);
        Assert.Equal(new[] { $"level:2:{Key(Reference)}" }, fake.Seen);
        var input = Assert.Single(inputs);
        Assert.True(input.Known);
        Assert.Equal(3.0, input.Value);
        Assert.Equal((2u, Reference), (input.ResolvedRunOn, input.ResolvedReference));
        var rules = rows.Select(r => new ConditionRule(r.FlagsByte, r.ComparisonRaw, r.Function, r.RunOn, r.Reference)).ToArray();
        Assert.Equal(RuleVerdict.True, PackageRules.EvaluateConditions(rules, inputs).Verdict);
    }

    [Fact]
    public void SelectorRunOnsCarryTheRawReferenceAndTheThirdParameterToTheHost()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { LevelValue = 3 };
        var outcome = env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            new[] { Row("GetLevel", GreaterEqual, 1f, runOn: 5, reference: 0x77, param3: 1234) }, fake);
        Assert.Equal(RuleVerdict.True, outcome.Verdict);
        var subject = fake.LastSubject!.Value;
        Assert.Equal((5u, 0x77u, 1234), (subject.RunOn, subject.ReferenceRaw, subject.Param3));
    }

    [Fact]
    public void UseGlobalComparisonFallsBackToAConstantGlobalsRecordValue()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var rows = new[] { new RadicleCondition(0x04 | 0x40, Constant, ConditionFunctions.Id("GetLevel")!.Value, 0, 0, 0, 0, 0, 0, null, null) };
        Assert.Equal(RuleVerdict.True,
            env.EvaluateConditions(env.Winner(Key(Race))!.Value, rows, new Fake { LevelValue = 1 }).Verdict);
    }

    [Fact]
    public void RowsThatNeedMoreContextAreUnknownAndNeverReachTheHost()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake { LevelValue = 99 };
        var outcome = env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            new[] { Row("GetLevel", (byte)(Equal | Aliases), 1f) }, fake);
        Assert.Equal(RuleVerdict.Unevaluable, outcome.Verdict);
        Assert.Empty(fake.Seen);
    }

    [Fact]
    public void ANullProviderIsRefusedBeforeTheNativeCall()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        Assert.Throws<ArgumentNullException>(() => env.EvaluateConditions(env.Winner(Key(Race))!.Value,
            Array.Empty<RadicleCondition>(), null!));
    }

    [Fact]
    public void AnEmptyListIsTrueWithoutAskingTheHost()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var fake = new Fake();
        Assert.Equal(RuleVerdict.True,
            env.EvaluateConditions(env.Winner(Key(Race))!.Value, Array.Empty<RadicleCondition>(), fake).Verdict);
        Assert.Empty(fake.Seen);
    }

    [Fact]
    public void AProviderExceptionIsRethrownToTheCallerAfterTheNativeCallReturns()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var record = env.Winner(Key(Race))!.Value;
        var host = new Throwing();
        var error = Assert.Throws<InvalidOperationException>(() => env.EvaluateConditions(record,
            new[] { Row("GetLevel", GreaterEqual, 1f), Row("GetLevel", GreaterEqual, 2f) }, host));
        Assert.Equal("host failed", error.Message);
        Assert.Equal(1, host.Calls);
    }

    [Fact]
    public void LiveGlobalAsksTheHostFirstAndOnlyAConstantFallsBackToTheRecord()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var plain = env.Winner(Key(Plain))!.Value;
        var constant = env.Winner(Key(Constant))!.Value;
        var empty = env.Winner(Key(NoValue))!.Value;

        var hosted = new Fake { GlobalOf = _ => 9.5 };
        Assert.Equal(new LiveGlobalValueResult(9.5, LiveGlobalSource.Host), env.LiveGlobalValue(plain, hosted));
        Assert.Equal(new LiveGlobalValueResult(9.5, LiveGlobalSource.Host), env.LiveGlobalValue(constant, hosted));

        var silent = new Fake();
        Assert.Equal(new LiveGlobalValueResult(null, LiveGlobalSource.NoValue), env.LiveGlobalValue(plain, silent));
        Assert.Equal(new LiveGlobalValueResult(0.5, LiveGlobalSource.RecordConstant), env.LiveGlobalValue(constant, silent));
        Assert.Equal(new LiveGlobalValueResult(null, LiveGlobalSource.NoValue), env.LiveGlobalValue(empty, silent));
        Assert.Equal(new LiveGlobalValueResult(null, LiveGlobalSource.NotGlob),
            env.LiveGlobalValue(env.Winner(Key(Race))!.Value, silent));
    }

    [Fact]
    public void LiveGlobalNarrowsTheHostValueToFloat()
    {
        using var temp = new TempDirectory();
        using var env = Load(temp);
        var result = env.LiveGlobalValue(env.Winner(Key(Plain))!.Value, new Fake { GlobalOf = _ => 0.1 });
        Assert.Equal((double)0.1f, result.Value);
    }

    [DataFileFact("Fallout4.esm")]
    public void VanillaPlacedDoorsExposeNamedLockLevelsAndTheLeveledFlag()
    {
        var master = Path.Combine(Environment.GetEnvironmentVariable("FO4_DATA_DIR")!, "Fallout4.esm");
        using var env = RadicleEnvironment.Load(new[] { master });
        var locked = 0;
        var requiresKey = 0;
        var undecodable = 0;
        foreach (var reference in env.WinnersOf("REFR"))
        {
            LockData lockData;
            try { lockData = env.Lock(reference); }
            catch (RadicleException)
            {
                ++undecodable;
                continue;
            }
            if (!lockData.HasLockData) continue;
            ++locked;
            Assert.Equal(NamedBand(lockData.Level), lockData.Kind);
            Assert.Equal((lockData.Flags & 0x04) != 0, lockData.LeveledLock);
            if (lockData.Level != 255) continue;
            ++requiresKey;
            Assert.Equal(LockKind.RequiresKey, lockData.Kind);
        }
        Assert.Equal(0, undecodable);
        Assert.True(locked > 0);
        Assert.True(requiresKey > 0);
    }

    private static LockKind NamedBand(byte level) =>
        level switch
        {
            0 => LockKind.None,
            < 50 => LockKind.Novice,
            < 75 => LockKind.Advanced,
            < 100 => LockKind.Expert,
            < 251 => LockKind.Master,
            251 => LockKind.Barred,
            252 => LockKind.Chained,
            253 => LockKind.RequiresTerminal,
            254 => LockKind.Inaccessible,
            _ => LockKind.RequiresKey,
        };

    private sealed class Throwing : IConditionLiveState
    {
        public int Calls;

        public double? Level(LiveSubject subject)
        {
            ++Calls;
            throw new InvalidOperationException("host failed");
        }
    }
}

public class PackageRulesTests
{
    private const byte Or = 0x01;
    private const byte Equal = 0x00;
    private const uint OneFloat = 0x3F800000u;

    [Fact]
    public void WildcardWindowReportsRemainingMinutesThroughTheNativeKernel()
    {
        var window = PackageRules.ScheduleWindow(new PackageSchedule(-1, -1, -1, 8, 0, 120), Clock(8 * 60 + 30));
        Assert.True(window.Evaluable);
        Assert.True(window.InWindow);
        Assert.Equal(90, window.MinutesRemaining);
        Assert.Equal(480, window.StartMinute);
        Assert.Equal(600, window.EndMinute);
    }

    [Fact]
    public void NoScheduleCandidateIsEligibleAndSelectedAsFirstCandidate()
    {
        var choice = PackageRules.SelectPackage(new[] { Candidate(PackageRules.NoSchedule) }, Clock(480));
        Assert.Equal(SelectionState.Selected, choice.State);
        Assert.Equal(0, choice.SelectedIndex);
        Assert.Equal(new[] { CandidateOutcome.Selected }, choice.Reasons);
    }

    [Fact]
    public void ZeroDurationScheduleIsSelectedOnlyAtItsStartMinute()
    {
        var candidates = new[] { Candidate(new PackageSchedule(-1, -1, -1, 8, 0, 0)), Candidate(PackageRules.NoSchedule) };
        var atStart = PackageRules.SelectPackage(candidates, Clock(480));
        Assert.Equal(SelectionState.Selected, atStart.State);
        Assert.Equal(0, atStart.SelectedIndex);
        var after = PackageRules.SelectPackage(candidates, Clock(481));
        Assert.Equal(1, after.SelectedIndex);
        Assert.Equal(new[] { CandidateOutcome.ScheduleOutsideWindow, CandidateOutcome.Selected }, after.Reasons);
    }

    [Fact]
    public void CalendarOnlyScheduleIsDecidedByTheCalendarWithoutBlocking()
    {
        var choice = PackageRules.SelectPackage(
            new[]
            {
                Candidate(new PackageSchedule(-1, 5, -1, -1, -1, 0)),
                Candidate(new PackageSchedule(-1, 2, -1, -1, -1, 0)),
                Candidate(PackageRules.NoSchedule),
            },
            Clock(480));
        Assert.Equal(SelectionState.Selected, choice.State);
        Assert.Equal(1, choice.SelectedIndex);
        Assert.Equal(
            new[] { CandidateOutcome.ScheduleOutsideWindow, CandidateOutcome.Selected, CandidateOutcome.NotReached },
            choice.Reasons);
    }

    [Fact]
    public void DateZeroAndMonthZeroAreAnyWildcards()
    {
        Assert.True(PackageRules.ScheduleWindow(new PackageSchedule(0, -1, 0, 8, 0, 120), Clock(490)).InWindow);
        var sentinel = PackageRules.ScheduleWindow(new PackageSchedule(0, -1, 0, -1, -1, 0), Clock(490));
        Assert.True(sentinel.Evaluable);
        Assert.True(sentinel.InWindow);
    }

    [Fact]
    public void MonthAndDateWildcardsMatchWhileFixedValuesMustEqualTheClock()
    {
        Assert.True(PackageRules.ScheduleWindow(new PackageSchedule(3, -1, 14, 8, 0, 120), Clock(490)).InWindow);
        Assert.False(PackageRules.ScheduleWindow(new PackageSchedule(4, -1, -1, 8, 0, 120), Clock(490)).InWindow);
        Assert.False(PackageRules.ScheduleWindow(new PackageSchedule(-1, -1, 15, 8, 0, 120), Clock(490)).InWindow);
    }

    [Theory]
    [InlineData(7, new[] { 1, 2, 3, 4, 5 })]
    [InlineData(8, new[] { 0, 6 })]
    [InlineData(9, new[] { 1, 3, 5 })]
    [InlineData(10, new[] { 2, 4 })]
    [InlineData(11, new int[0])]
    [InlineData(-2, new int[0])]
    public void DayGroupsAndUnknownDaysAreDecidedThroughTheNativeKernel(int stored, int[] days)
    {
        for (var day = 0; day < 7; day++)
        {
            var window = PackageRules.ScheduleWindow(
                new PackageSchedule(-1, (sbyte)stored, -1, 8, 0, 120),
                new ScheduleClockTime(490, 3, (sbyte)day, 14, 3, (sbyte)((day + 6) % 7), 13));
            Assert.True(window.Evaluable);
            Assert.Equal(days.Contains(day), window.InWindow);
        }
    }

    [Fact]
    public void WeekdayGroupPackageFallsThroughOnTheWeekend()
    {
        var candidates = new[] { Candidate(new PackageSchedule(-1, 7, -1, -1, -1, 0)), Candidate(PackageRules.NoSchedule) };
        var saturday = PackageRules.SelectPackage(candidates, new ScheduleClockTime(490, 3, 6, 14, 3, 5, 13));
        Assert.Equal(1, saturday.SelectedIndex);
        Assert.Equal(new[] { CandidateOutcome.ScheduleOutsideWindow, CandidateOutcome.Selected }, saturday.Reasons);
        var tuesday = PackageRules.SelectPackage(candidates, Clock(490));
        Assert.Equal(0, tuesday.SelectedIndex);
    }

    [Theory]
    [InlineData(1, 30, true)]
    [InlineData(1, 1410, true)]
    [InlineData(2, 30, true)]
    [InlineData(2, 1410, true)]
    [InlineData(3, 30, false)]
    public void WindowCrossingMidnightAcceptsTodayOrYesterdayThroughTheNativeKernel(int day, int minute, bool fits)
    {
        var window = PackageRules.ScheduleWindow(
            new PackageSchedule(-1, 1, -1, 23, 0, 120),
            new ScheduleClockTime(minute, 3, (sbyte)day, 14, 3, (sbyte)(day - 1), 13));
        Assert.True(window.Evaluable);
        Assert.Equal(fits, window.InWindow);
    }

    [Fact]
    public void ForcedIndexOutsideTheListSurfacesAsInvalidArgument()
    {
        var candidates = new[] { Candidate(PackageRules.NoSchedule) };
        foreach (var forced in new[] { 1, -2 })
        {
            var error = Assert.Throws<RadicleException>(() => PackageRules.SelectPackage(candidates, Clock(0), forced));
            Assert.Equal(Radicle.Interop.Native.Status.InvalidArgument, error.Status);
        }
    }

    [Fact]
    public void EmptyCandidateListReportsNoneEligibleWithoutReasons()
    {
        var choice = PackageRules.SelectPackage(Array.Empty<PackageCandidateInput>(), Clock(0));
        Assert.Equal(SelectionState.NoneEligible, choice.State);
        Assert.Equal(-1, choice.SelectedIndex);
        Assert.Empty(choice.Reasons);
    }

    [Fact]
    public void OrGroupsStayCombinedWithAndAcrossGroups()
    {
        var rules = new[] { Rule(Or | Equal, 1), Rule(Equal, 2), Rule(Equal, 3) };
        Assert.Equal(RuleVerdict.True, PackageRules.EvaluateConditions(rules, new[] { Known(0), Known(1), Known(1) }).Verdict);
        Assert.Equal(RuleVerdict.False, PackageRules.EvaluateConditions(rules, new[] { Known(0), Known(0), Known(1) }).Verdict);
        Assert.Equal(RuleVerdict.False, PackageRules.EvaluateConditions(rules, new[] { Unknown(), Known(1), Known(0) }).Verdict);

        var blocked = PackageRules.EvaluateConditions(rules, new[] { Unknown(), Known(0), Known(1) });
        Assert.Equal(RuleVerdict.Unevaluable, blocked.Verdict);
        Assert.Equal(0UL, blocked.FirstUnevaluableRow);
        Assert.Equal(1, blocked.FirstUnevaluableFunction);
    }

    [Fact]
    public void ThreeRowOrChainIsTrueWhenAnyRowIsTrue()
    {
        var rules = new[] { Rule(Or | Equal, 1), Rule(Or | Equal, 2), Rule(Equal, 3) };
        Assert.Equal(RuleVerdict.True, PackageRules.EvaluateConditions(rules, new[] { Known(0), Known(0), Known(1) }).Verdict);
        Assert.Equal(RuleVerdict.True, PackageRules.EvaluateConditions(rules, new[] { Known(1), Known(0), Known(0) }).Verdict);
        Assert.Equal(RuleVerdict.False, PackageRules.EvaluateConditions(rules, new[] { Known(0), Known(0), Known(0) }).Verdict);
    }

    [Fact]
    public void RunOnEchoMismatchMakesTheRowUnevaluable()
    {
        var rules = new[] { new ConditionRule(Equal, OneFloat, 7, 1, 0) };
        var wrong = new[] { new ConditionInput(true, 1.0, false, 0, 0, 0) };
        var right = new[] { new ConditionInput(true, 1.0, false, 0, 1, 0) };
        Assert.Equal(RuleVerdict.Unevaluable, PackageRules.EvaluateConditions(rules, wrong).Verdict);
        Assert.Equal(RuleVerdict.True, PackageRules.EvaluateConditions(rules, right).Verdict);
    }

    [Fact]
    public void EmptyConditionListPasses()
    {
        var outcome = PackageRules.EvaluateConditions(Array.Empty<ConditionRule>(), Array.Empty<ConditionInput>());
        Assert.Equal(RuleVerdict.True, outcome.Verdict);
        Assert.Equal(0UL, outcome.RowsEvaluated);
    }

    [Fact]
    public void MismatchedRuleAndValueCountsAreRefusedBeforeTheNativeCall()
    {
        Assert.Throws<ArgumentException>(() => PackageRules.EvaluateConditions(
            new[] { Rule(Equal, 9) }, Array.Empty<ConditionInput>()));
    }

    private static ScheduleClockTime Clock(int minuteOfDay) => new(minuteOfDay, 3, 2, 14, 3, 1, 13);

    private static ConditionRule Rule(byte flags, ushort function) => new(flags, OneFloat, function, 0, 0);

    private static ConditionInput Known(double value) => new(true, value, false, 0, 0, 0);

    private static ConditionInput Unknown() => new(false, 0, false, 0, 0, 0);

    private static PackageCandidateInput Candidate(PackageSchedule schedule) =>
        new(schedule, Array.Empty<ConditionRule>(), Array.Empty<ConditionInput>());
}

public class PackageTreeTests
{
    private const string Plugin = "Pack.esp";
    private static Radicle.Interop.FormKey K(uint id) => new(Plugin, id);

    private static byte[] B(params byte[][] parts) => parts.SelectMany(p => p).ToArray();

    private static byte[] Source()
    {
        return Build(0, Array.Empty<string>(),
            Top("PACK", new Rec("PACK", 0x800, new[]
            {
                ("PKCU", B(U32(0), U32(0), U32(1))),
                ("ANAM", Z("Sequence")),
                ("CITC", U32(0)),
                ("PRCB", B(U32(1), U32(0))),
                ("ANAM", Z("Procedure")),
                ("CITC", U32(0)),
                ("PNAM", Z("Activate")),
                ("POBA", Array.Empty<byte>()),
            })));
    }

    [Fact]
    public void AddAndRemoveProcedureNodesRecomputeTheBranchCount()
    {
        using var temp = new TempDirectory();
        using var plugin = PluginFile.Read(temp.Write("Pack.esp", Source()));
        var key = K(0x800);
        var added = plugin.AddPackageProcedure(key, 0, "Wander");
        Assert.True(added > 0);
        var path = Path.Combine(temp.Path, "Saved.esp");
        plugin.Write(path);
        using var env = RadicleEnvironment.Load(new[] { path });
        var record = env.Winner(new Radicle.Interop.FormKey("Saved.esp", 0x800))!.Value;
        var tree = env.PackageProcedure(record);
        Assert.True(tree.Decoded);
        Assert.Equal(3, tree.Nodes.Count);
        Assert.Equal(2u, tree.Nodes[0].ChildCount);
        Assert.Equal("Wander", tree.Nodes[added].Name);
        plugin.RemovePackageProcedure(key, added);
        var removedPath = Path.Combine(temp.Path, "Removed.esp");
        plugin.Write(removedPath);
        using var removedEnv = RadicleEnvironment.Load(new[] { removedPath });
        var removedRecord = removedEnv.Winner(new Radicle.Interop.FormKey("Removed.esp", 0x800))!.Value;
        var removedTree = removedEnv.PackageProcedure(removedRecord);
        Assert.True(removedTree.Decoded);
        Assert.Equal(2, removedTree.Nodes.Count);
        Assert.Equal(1u, removedTree.Nodes[0].ChildCount);
        Assert.Throws<RadicleException>(() => plugin.AddPackageProcedure(key, 0, "Fly"));
        Assert.Throws<RadicleException>(() => plugin.AddPackageProcedure(key, 1, "Activate"));
        Assert.Throws<RadicleException>(() => plugin.RemovePackageProcedure(key, 0));
        Assert.Throws<RadicleException>(() => plugin.RemovePackageProcedure(key, 9));
    }
}
