using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class PapyrusQuestLifecycleTests
{
    private static PexFile Script(bool withoutParent = true) =>
        PexFile.FromBytes(PexModelTests.SyntheticPex(withoutParent: withoutParent));

    private static QuestStartupInput Quest(string quest, int fragments = 0) =>
        new(quest, true, new[] { "SyntheticObject" }, fragments);

    [Fact]
    public void UnknownQuestGettersReportAbsentWithoutThrowing()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });

        Assert.False(lifecycle.IsStarted("Nope"));
        Assert.Empty(lifecycle.InstancesFor("Nope"));
        Assert.Null(lifecycle.AliasInstance("Nope", 1));
        Assert.Equal(-1, lifecycle.ObjectiveOf("Nope", 1, 0));
    }

    [Fact]
    public void AQuestStartsItsScriptsAndStopsCleanly()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });

        var started = lifecycle.Start(new[] { Quest("Q1") });

        Assert.True(started.Applied);
        Assert.Equal(1, started.Started);
        Assert.Equal(1, started.AttachedScripts);
        Assert.True(lifecycle.IsStarted("Q1"));
        Assert.Single(lifecycle.InstancesFor("Q1"));
        Assert.Equal(1, lifecycle.Counters().Started);

        Assert.True(lifecycle.Stop("Q1"));
        Assert.False(lifecycle.IsStarted("Q1"));
        Assert.Empty(lifecycle.InstancesFor("Q1"));
        Assert.True(lifecycle.Start(new[] { Quest("Q1") }).Applied);
    }

    [Fact]
    public void AnUnprovenGateBlocksTheWholeBatchBeforeAnyAttach()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex }, key => key != "quest.runtime.fragment_dispatch_timing");

        var plan = lifecycle.Preflight(new[] { Quest("QA"), Quest("QB", fragments: 2) });
        var result = lifecycle.Start(new[] { Quest("QA"), Quest("QB", fragments: 2) });

        Assert.Equal(1, plan.Ready);
        Assert.Equal(1, plan.Blocked);
        Assert.False(result.Applied);
        Assert.Contains(result.Reasons, reason => reason.StartsWith("QB: the dispatch timing"));
        Assert.Empty(lifecycle.InstancesFor("QA"));
        Assert.False(lifecycle.IsStarted("QA"));
    }

    [Fact]
    public void AScriptWhoseParentIsNotLoadedIsRefusedByName()
    {
        using var pex = Script(withoutParent: false);
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });

        var result = lifecycle.Start(new[] { Quest("Q1") });

        Assert.False(result.Applied);
        Assert.Equal("Q1: missing or cyclic parent chain in a quest script", Assert.Single(result.Reasons));
        Assert.Empty(lifecycle.InstancesFor("Q1"));
    }

    [Fact]
    public void AliasScriptsAttachWithObjectivesAndClearOnRequest()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });
        var aliases = new[]
        {
            new AliasScriptInput("Q1", 2, "SyntheticObject", Objectives: new[] { 3, 1 }),
            new AliasScriptInput("Q1", 3, null),
        };

        var report = lifecycle.AttachAliases(aliases);

        Assert.Equal(1, report.Attached);
        Assert.Equal(1, report.Skipped);
        Assert.Equal(0, report.Refused);
        Assert.Equal(1, report.Natives);
        Assert.Equal(2, report.Objectives);
        Assert.Equal(1, lifecycle.ObjectiveOf("Q1", 2, 3));
        Assert.Equal(-1, lifecycle.ObjectiveOf("Q1", 2, 2));
        Assert.NotNull(lifecycle.AliasInstance("Q1", 2));
        Assert.Null(lifecycle.AliasInstance("Q1", 3));

        Assert.True(lifecycle.ClearAlias("Q1", 2));
        Assert.Null(lifecycle.AliasInstance("Q1", 2));
        Assert.Equal(-1, lifecycle.ObjectiveOf("Q1", 2, 3));
    }

    [Fact]
    public void ActorAliasesStayUnboundUntilTheTargetIsProven()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });
        var inputs = new[]
        {
            new ActorAliasInput(new AliasScriptInput("Q1", 1, "SyntheticObject"), true, "Actor:0A"),
            new ActorAliasInput(new AliasScriptInput("Q1", 2, "SyntheticObject"), false, null),
        };

        var report = lifecycle.BindActors(inputs);

        Assert.Equal(1, report.Bound);
        Assert.Equal(1, report.Unbound);
        Assert.Equal(1, report.Attached);
        Assert.NotNull(lifecycle.AliasInstance("Q1", 1));
        Assert.Null(lifecycle.AliasInstance("Q1", 2));
    }

    [Fact]
    public void FanOutReportsEachOwnerAndScriptWithItsOwnOutcome()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex });
        lifecycle.Start(new[] { Quest("QB"), Quest("QA") });

        var broadcast = lifecycle.Broadcast("Actor.OnDeath", 7, "text", true, null);

        Assert.Equal("::remote_Actor_OnDeath", broadcast.Handler);
        Assert.Equal(2, broadcast.NoHandler);
        Assert.Equal(0, broadcast.Delivered);
        Assert.Equal(2, broadcast.Outcomes.Count);
        Assert.Contains("QA", broadcast.Outcomes[0].OwnerKey);
        Assert.Contains("QB", broadcast.Outcomes[1].OwnerKey);

        lifecycle.ParkOwner(EventOwner.Form("QA"), true);
        var parked = lifecycle.FanOut(EventOwner.Form("QA"), "OnHit");
        Assert.Equal(1, parked.SkippedParked);

        lifecycle.ParkOwner(EventOwner.Form("QA"), false);
        Assert.Equal(1, lifecycle.FanOut(EventOwner.Form("QA"), "OnHit").NoHandler);
        Assert.Equal(1, lifecycle.FanOut(EventOwner.Form("Nobody"), "OnHit").UnknownOwner);
    }

    [Fact]
    public void AnEventTheGateRefusesIsRefusedForEveryOwner()
    {
        using var pex = Script();
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex }, key => key != "event.OnHit");
        lifecycle.Start(new[] { Quest("QA") });

        var report = lifecycle.Broadcast("OnHit");

        Assert.Equal(1, report.Refused);
        Assert.Equal(0, report.NoHandler);
    }

    [Fact]
    public void ALifecycleOverASharedRuntimeAttachesIntoThatRuntimeAndLeavesItAlive()
    {
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(PexModelTests.SyntheticPex(withoutParent: true));
        var lifecycle = new PapyrusQuestLifecycle(runtime);

        Assert.True(lifecycle.Start(new[] { Quest("Q1") }).Applied);
        var instance = Assert.Single(lifecycle.InstancesFor("Q1"));
        Assert.Contains(instance, runtime.ListInstances());
        Assert.Equal("SyntheticObject", runtime.InstanceScript(instance));
        Assert.Equal(0, lifecycle.Broadcast("Actor.OnDeath").Delivered);
        _ = lifecycle.Step(10);

        lifecycle.Dispose();

        Assert.Contains(instance, runtime.ListInstances());
        Assert.True(runtime.Detach(instance));
    }

    [Fact]
    public void ASharedLifecycleUsesTheRuntimeHostGate()
    {
        using var runtime = new PapyrusRuntime(new PapyrusHostCallbacks(Gate: key => key != "quest.runtime.fragment_dispatch_timing"));
        runtime.AddPex(PexModelTests.SyntheticPex(withoutParent: true));
        using var lifecycle = new PapyrusQuestLifecycle(runtime);

        var result = lifecycle.Start(new[] { Quest("QB", fragments: 2) });

        Assert.False(result.Applied);
        Assert.Contains(result.Reasons, reason => reason.StartsWith("QB: the dispatch timing"));
        Assert.Empty(runtime.ListInstances());
    }

    [Fact]
    public void ASharedLifecycleRefusesCallsOnceItsRuntimeIsDisposed()
    {
        var runtime = new PapyrusRuntime();
        var lifecycle = new PapyrusQuestLifecycle(runtime);
        runtime.Dispose();

        Assert.Throws<ObjectDisposedException>(() => lifecycle.IsStarted("Q1"));
        Assert.Throws<ObjectDisposedException>(() => lifecycle.Broadcast("OnHit"));
        Assert.Throws<ObjectDisposedException>(() => lifecycle.Step(1));
        lifecycle.Dispose();
    }

    [Fact]
    public void ASharedLifecycleNeedsARuntime()
    {
        Assert.Throws<ArgumentNullException>(() => new PapyrusQuestLifecycle((PapyrusRuntime)null!));
    }

    [Fact]
    public void StartupStagesAreIdentifiedOnlyWhenExactlyOneIsMarked()
    {
        var report = PapyrusQuestLifecycle.IdentifyStartupStages(new[]
        {
            new QuestStageSet("Two", new[] { new QuestStageInput(1, true), new QuestStageInput(2, true) }),
            new QuestStageSet("Q1", new[] { new QuestStageInput(0, false), new QuestStageInput(5, true, 2), new QuestStageInput(6, false) }),
            new QuestStageSet("None", new[] { new QuestStageInput(1, false) }),
        });

        Assert.Equal(new[] { "None", "Q1", "Two" }, report.Outcomes.Select(o => o.Quest));
        Assert.Equal(1, report.Identified);
        Assert.Equal(2, report.Unresolved);
        Assert.Equal(0, report.Refused);
        var q1 = report.Outcomes.Single(o => o.Quest == "Q1");
        Assert.Equal(StartupStageState.Identified, q1.State);
        Assert.Equal(5, q1.Stage);
        Assert.Equal(StartupStageState.Unidentified, report.Outcomes.Single(o => o.Quest == "None").State);
        Assert.Null(report.Outcomes.Single(o => o.Quest == "None").Stage);
        Assert.Equal(StartupStageState.Ambiguous, report.Outcomes.Single(o => o.Quest == "Two").State);
        Assert.Contains("identified=1", report.Report);
        Assert.NotEmpty(report.Digest);
    }

    [Fact]
    public void NoQuestsGiveAnEmptyStageReport()
    {
        var report = PapyrusQuestLifecycle.IdentifyStartupStages(Array.Empty<QuestStageSet>());

        Assert.Empty(report.Outcomes);
        Assert.Equal(0, report.Identified);
        Assert.Throws<ArgumentNullException>(() => PapyrusQuestLifecycle.IdentifyStartupStages(null!));
    }

    [Fact]
    public void AHostGateFaultSurfacesOnTheLifecycleCallThatRanIt()
    {
        using var runtime = new PapyrusRuntime(new PapyrusHostCallbacks(Gate: _ => throw new InvalidOperationException("gate boom")));
        runtime.AddPex(PexModelTests.SyntheticPex(withoutParent: true));
        using var lifecycle = new PapyrusQuestLifecycle(runtime);

        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.Start(new[] { Quest("Q1") })).Message);
        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.Preflight(new[] { Quest("Q1") })).Message);
    }

    [Fact]
    public void AnOwnedLifecycleGateFaultSurfacesOnTheCallThatRanIt()
    {
        using var pex = PexFile.FromBytes(PexModelTests.SyntheticPex(withoutParent: true));
        using var lifecycle = new PapyrusQuestLifecycle(new[] { pex }, gate: _ => throw new InvalidOperationException("gate boom"));

        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.Start(new[] { Quest("Q1") })).Message);
        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.Preflight(new[] { Quest("Q1") })).Message);
    }

    [Fact]
    public void AHostGateFaultSurfacesOnAttachAliasesAndBroadcast()
    {
        var armed = false;
        using var runtime = new PapyrusRuntime(new PapyrusHostCallbacks(Gate: _ => armed ? throw new InvalidOperationException("gate boom") : true));
        runtime.AddPex(PexModelTests.SyntheticPex(withoutParent: true));
        using var lifecycle = new PapyrusQuestLifecycle(runtime);
        Assert.True(lifecycle.Start(new[] { Quest("Q1") }).Applied);
        armed = true;

        var alias = new[] { new AliasScriptInput("Q1", 2, "SyntheticObject") };
        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.AttachAliases(alias)).Message);
        Assert.Equal("gate boom", Assert.Throws<InvalidOperationException>(() => lifecycle.Broadcast("Actor.OnDeath", 7)).Message);

        armed = false;
        Assert.Equal(1, lifecycle.AttachAliases(alias).Attached);
        Assert.Equal(2, lifecycle.Broadcast("Actor.OnDeath", 7).Outcomes.Count);
    }

    [Fact]
    public void ASharedLifecycleStepRunsWorkQueuedOnTheRuntime()
    {
        const string source = "Scriptname Give\nInt Function Value()\n  Return 41\nEndFunction\n";
        using var compiled = PapyrusCompiler.CompileSource(System.Text.Encoding.UTF8.GetBytes(source), "Give.psc").Pex;
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(compiled!.ToBytes());
        using var lifecycle = new PapyrusQuestLifecycle(runtime);
        var instance = runtime.Attach("Give", new PapyrusOwner(Native.PapyrusOwnerKind.Form, "000800:Give.esp"));
        Assert.Equal(Native.PapyrusStatus.Ok, runtime.Initialize(instance));
        var (ticket, status) = runtime.CallFunction(instance, "Value");
        Assert.Equal(Native.PapyrusStatus.Ok, status);

        var stepped = lifecycle.Step(1000);

        Assert.True(stepped.Spent > 0);
        Assert.Equal(41L, Convert.ToInt64(runtime.CallResult(ticket, consume: true).Value));
    }
}

public class PapyrusSaveTests
{
    private const string Source = "Scriptname Give\nInt Property Count Auto\nInt Function Value()\n  Return 41\nEndFunction\n";
    private static readonly PapyrusOwner Owner = new(PapyrusOwnerKind.Form, "000800:Give.esp");

    private static PexFile Compile()
    {
        var pex = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(Source), "Give.psc").Pex;
        Assert.NotNull(pex);
        return pex!;
    }

    [Fact]
    public void FingerprintIsAStableSha256TextAndNullForAnUnknownScript()
    {
        using var pex = Compile();
        var fingerprint = PapyrusSave.ScriptFingerprint(pex, "Give");
        Assert.NotNull(fingerprint);
        Assert.Equal(64, fingerprint!.Length);
        Assert.Equal(fingerprint, PapyrusSave.ScriptFingerprint(pex, "Give"));
        Assert.Null(PapyrusSave.ScriptFingerprint(pex, "Missing"));
    }

    [Fact]
    public void CaptureIsStableForTheSameStateAndRestoreReportsCounts()
    {
        using var pex = Compile();
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(pex);
        var instance = runtime.Attach("Give", Owner);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(instance));

        var first = runtime.CaptureSave();
        Assert.NotEmpty(first.Json);
        Assert.Equal(64, first.Digest.Length);
        Assert.Equal(first, runtime.CaptureSave());

        var report = PapyrusSave.Restore(first.Json, new Dictionary<string, string> { ["Give"] = PapyrusSave.ScriptFingerprint(pex, "Give")! });
        Assert.NotNull(report.Report);
        Assert.Equal((0, 0), (report.Resumed, report.Rejected));
        Assert.Contains("threads=0 resumed=0 rejected=0", report.Report);
    }

    [Fact]
    public void RestoreWithNoFingerprintsPassesNullArraysAndReportsZeroThreads()
    {
        using var pex = Compile();
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(pex);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(runtime.Attach("Give", Owner)));

        var report = PapyrusSave.Restore(runtime.CaptureSave().Json, new Dictionary<string, string>());
        Assert.Equal((0, 0), (report.Resumed, report.Rejected));
        Assert.Contains("threads=0 resumed=0 rejected=0", report.Report);
    }

    [Fact]
    public void RestoreOfMalformedJsonIsAParseError()
    {
        var thrown = Assert.Throws<RadicleException>(() => PapyrusSave.Restore("{ not json", new Dictionary<string, string>()));
        Assert.Equal(Status.ParseError, thrown.Status);
    }

    [Fact]
    public void CaptureOnADisposedRuntimeThrowsObjectDisposed()
    {
        var runtime = new PapyrusRuntime();
        runtime.Dispose();
        Assert.Throws<ObjectDisposedException>(() => runtime.CaptureSave());
    }

    private const string StateSource = "Scriptname Box\nInt Property Count Auto\nString Property Label Auto\nInt[] Property Items Auto\nBox Property Other Auto\n";
    private static readonly PapyrusOwner First = new(PapyrusOwnerKind.Form, "000801:Box.esp");
    private static readonly PapyrusOwner Second = new(PapyrusOwnerKind.Form, "000802:Box.esp");

    private static PexFile CompileState()
    {
        var pex = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(StateSource), "Box.psc").Pex;
        Assert.NotNull(pex);
        return pex!;
    }

    [Fact]
    public void InstanceStateRoundTripsPropertiesArraysAndObjectReferencesIntoARuntimeWithDifferentIds()
    {
        using var pex = CompileState();
        using var source = new PapyrusRuntime();
        source.AddPex(pex);
        var firstSource = source.Attach("Box", First);
        var secondSource = source.Attach("Box", Second);
        source.SetVariable(firstSource, "::Count_var", 42);
        source.SetVariable(firstSource, "::Label_var", "café \"q\"");
        source.SetVariable(firstSource, "::Items_var", new object?[] { 3, 4, 5 });
        source.SetVariable(firstSource, "::Other_var", new PapyrusObjectRef(secondSource, "Box", ""));
        var capture = source.CaptureState();
        Assert.Equal(64, capture.Digest.Length);
        Assert.Empty(capture.EngineHandles);
        Assert.All(capture.Blob, ch => Assert.True(ch == '\n' || (ch >= ' ' && ch < 0x7F)));

        using var target = new PapyrusRuntime();
        target.AddPex(pex);
        var secondTarget = target.Attach("Box", Second);
        var firstTarget = target.Attach("Box", First);
        Assert.NotEqual(firstSource, firstTarget);
        var report = target.RestoreState(capture.Blob);
        Assert.Equal((2, 0, 0), (report.Instances, report.SkippedInstances, report.UnboundReferences));
        Assert.True(target.TryGetProperty(firstTarget, "Count", out var count));
        Assert.Equal(42, count);
        Assert.True(target.TryGetProperty(firstTarget, "Label", out var label));
        Assert.Equal("café \"q\"", label);
        Assert.True(target.TryGetProperty(firstTarget, "Items", out var items));
        Assert.Equal(new object?[] { 3, 4, 5 }, ((IEnumerable<object?>)items!).ToArray());
        Assert.True(target.TryGetProperty(firstTarget, "Other", out var other));
        Assert.Equal(secondTarget, ((PapyrusObjectRef)other!).Handle);
        var settled = target.CaptureState();
        Assert.Contains("\"etn\":\"Int\"", settled.Blob);
        target.RestoreState(settled.Blob);
        Assert.Equal(settled.Digest, target.CaptureState().Digest);
    }

    [Fact]
    public void InstanceStateRefusalsMapToStatusesAndLeaveTheRuntimeUntouched()
    {
        using var pex = CompileState();
        using var source = new PapyrusRuntime();
        source.AddPex(pex);
        var saved = source.Attach("Box", First);
        source.SetVariable(saved, "::Count_var", 7);
        source.Attach("Box", Second);
        var blob = source.CaptureState().Blob;

        using var target = new PapyrusRuntime();
        target.AddPex(pex);
        var live = target.Attach("Box", First);
        target.SetVariable(live, "::Count_var", 1);

        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => target.RestoreState(blob[..^1])).Status);
        Assert.Equal(Status.ParseError, Assert.Throws<RadicleException>(() => target.RestoreState(blob.Replace("\"version\":1", "\"version\":9"))).Status);
        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() => target.RestoreState(blob)).Status);
        Assert.True(target.TryGetProperty(live, "Count", out var untouched));
        Assert.Equal(1, untouched);

        var report = target.RestoreState(blob, skipUnknown: true);
        Assert.Equal((1, 1), (report.Instances, report.SkippedInstances));
        Assert.True(target.TryGetProperty(live, "Count", out var restored));
        Assert.Equal(7, restored);
    }

    [Fact]
    public void RestoreInstancesAppliesOnlyTheChosenIdentities()
    {
        using var pex = CompileState();
        using var source = new PapyrusRuntime();
        source.AddPex(pex);
        source.SetVariable(source.Attach("Box", First), "::Count_var", 7);
        source.SetVariable(source.Attach("Box", Second), "::Count_var", 8);
        var blob = source.CaptureState().Blob;

        using var target = new PapyrusRuntime();
        target.AddPex(pex);
        var restoredOnce = target.Attach("Box", First);
        target.SetVariable(restoredOnce, "::Count_var", 99);
        var late = target.Attach("Box", Second);

        var report = target.RestoreInstances(blob, new[] { new PapyrusInstanceIdentity(Second, "Box") });
        Assert.Equal((1, 0), (report.Instances, report.SkippedInstances));
        Assert.True(target.TryGetProperty(late, "Count", out var lateCount));
        Assert.Equal(8, lateCount);
        Assert.True(target.TryGetProperty(restoredOnce, "Count", out var kept));
        Assert.Equal(99, kept);

        Assert.Equal(0, target.RestoreInstances(blob, Array.Empty<PapyrusInstanceIdentity>()).Instances);
        Assert.Equal(0, target.RestoreInstances(blob, new[] { new PapyrusInstanceIdentity(new PapyrusOwner(PapyrusOwnerKind.Form, "000999:Box.esp"), "Box") }).Instances);
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => target.RestoreInstances(blob, new[] { new PapyrusInstanceIdentity(new PapyrusOwner(PapyrusOwnerKind.PlacedReference, "000999:Box.esp"), "Box") })).Status);
        Assert.Throws<ArgumentNullException>(() => target.RestoreInstances(blob, new PapyrusInstanceIdentity[] { null! }));
        Assert.Throws<ArgumentNullException>(() => target.RestoreInstances(blob, new[] { new PapyrusInstanceIdentity(null!, "Box") }));
    }

    [Fact]
    public void InstanceStateOnADisposedRuntimeThrowsObjectDisposed()
    {
        var runtime = new PapyrusRuntime();
        runtime.Dispose();
        Assert.Throws<ObjectDisposedException>(() => runtime.CaptureState());
        Assert.Throws<ObjectDisposedException>(() => runtime.RestoreState("{}"));
    }

    private const string EngineSource = "Scriptname Holder\nVar Property First Auto\nVar Property Second Auto\n";
    private static readonly PapyrusOwner HolderOwner = new(PapyrusOwnerKind.Form, "000803:Holder.esp");

    [Fact]
    public void EngineHandlesAreReadFromTheCaptureAndRemappedByRestore()
    {
        const ulong bit = 0x8000000000000000UL;
        var pex = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(EngineSource), "Holder.psc").Pex;
        Assert.NotNull(pex);
        using var owned = pex!;
        using var source = new PapyrusRuntime();
        source.AddPex(owned);
        var holder = source.Attach("Holder", HolderOwner);
        source.SetVariable(holder, "::First_var", new PapyrusObjectRef(bit | 0x2A, "", ""));
        source.SetVariable(holder, "::Second_var", new PapyrusObjectRef(bit | 5, "", ""));
        var capture = source.CaptureState();
        Assert.Equal(new[] { bit | 5, bit | 0x2A }, capture.EngineHandles.ToArray());

        using var target = new PapyrusRuntime();
        target.AddPex(owned);
        var live = target.Attach("Holder", HolderOwner);
        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() => target.RestoreState(capture.Blob)).Status);
        Assert.Equal(Status.NotFound, Assert.Throws<RadicleException>(() => target.RestoreState(capture.Blob, engineHandles: new Dictionary<ulong, ulong> { [bit | 5] = bit | 105 })).Status);

        var report = target.RestoreState(capture.Blob, engineHandles: new Dictionary<ulong, ulong> { [bit | 0x2A] = bit | 7, [bit | 5] = bit | 9 });
        Assert.Equal((1, 0), (report.Instances, report.UnboundReferences));
        Assert.True(target.TryGetProperty(live, "First", out var first));
        Assert.Equal(bit | 7, ((PapyrusObjectRef)first!).Handle);
        Assert.True(target.TryGetProperty(live, "Second", out var second));
        Assert.Equal(bit | 9, ((PapyrusObjectRef)second!).Handle);

        var skipped = target.RestoreState(capture.Blob, skipUnknown: true);
        Assert.Equal(2, skipped.UnboundReferences);
    }
}
