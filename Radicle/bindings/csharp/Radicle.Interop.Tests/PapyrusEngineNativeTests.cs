using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class PapyrusEngineNativeTests
{
    private static PapyrusRuntime Create(Func<PapyrusNativeCall, bool> handler, PapyrusNativeFlags flags = 0)
    {
        var runtime = PapyrusProbe.Create();
        try
        {
            runtime.RegisterNativeEx("Probe", "Hit", PapyrusNativeKind.Static, string.Empty, (uint)flags);
            runtime.RegisterNativeEx("Probe", "Wait", PapyrusNativeKind.Static, string.Empty, (uint)flags);
            runtime.SetEngineCallbacks(new PapyrusEngineHandlers(handler));
        }
        catch
        {
            runtime.Dispose();
            throw;
        }
        return runtime;
    }

    [Fact]
    public void CompilePathReportsTheFailedScriptCount()
    {
        using var temp = new TempDirectory();
        temp.Write("Src/Good.psc", Encoding.UTF8.GetBytes("ScriptName Good\nFunction F()\nEndFunction\n"));
        temp.Write("Src/Bad.psc", Encoding.UTF8.GetBytes("ScriptName Bad\nFunction F(\nEndFunction\n"));
        var result = PapyrusCompiler.CompilePath(Path.Combine(temp.Path, "Src"), Path.Combine(temp.Path, "Out"));
        Assert.Equal(1, result.Failed);
        Assert.StartsWith("RESULT: 1 succeeded, 1 failed", result.Output);
        Assert.Equal(-1, PapyrusCompiler.CompilePath(Path.Combine(temp.Path, "Nowhere")).Failed);
    }

    [Fact]
    public void SetResultStoresTheValueAndTheViewDescribesTheCall()
    {
        string? script = null;
        string? function = null;
        PapyrusObjectRef? self = null;
        var args = -1;
        var accepted = false;
        using var runtime = Create(call =>
        {
            script = call.Script;
            function = call.Function;
            self = call.SelfRef;
            args = call.Args.Count;
            accepted = call.SetResult(42);
            return true;
        });
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Ping"));
        Assert.Equal(1, runtime.Step(512).Completed);
        Assert.True(accepted);
        Assert.Equal("Probe", script, ignoreCase: true);
        Assert.Equal("Hit", function, ignoreCase: true);
        Assert.Null(self);
        Assert.Equal(0, args);
        Assert.True(runtime.TryGetVariable(instance, "total", out var total));
        Assert.Equal(42L, Convert.ToInt64(total));
    }

    [Fact]
    public void TheCallViewNamesTheCallingInstanceAndDetachDiscardsIt()
    {
        const string source = "Scriptname Caller\nFunction Mark() global native\nFunction Tag() native\n" +
            "Function OnInit()\n Mark()\nEndFunction\nFunction Relay() global\n Mark()\nEndFunction\n" +
            "Function ViaGlobal()\n Relay()\nEndFunction\nFunction Poke(Caller other)\n other.Tag()\nEndFunction\n";
        using var imports = new TempDirectory();
        imports.Write("Caller.psc", Encoding.UTF8.GetBytes(source));
        var compilation = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(source), "Caller.psc", imports: imports.Path);
        using var compiled = compilation.Pex;
        Assert.True(compiled is not null, string.Join("; ", compilation.Diagnostics));
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(compiled!.ToBytes());
        runtime.RegisterNativeEx("Caller", "Mark", PapyrusNativeKind.Static, string.Empty, 0);
        runtime.RegisterNativeEx("Caller", "Tag", PapyrusNativeKind.ScriptInstance, string.Empty, 0);
        var seen = new List<(ulong Caller, ulong? Self)>();
        runtime.SetEngineCallbacks(new PapyrusEngineHandlers(call =>
        {
            seen.Add((call.CallerInstance, call.SelfRef?.Handle));
            return true;
        }));
        var first = runtime.Attach("Caller", PapyrusProbe.Actor);
        var second = runtime.Attach("Caller", PapyrusProbe.Other);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(first));
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(second));
        Assert.Equal(new (ulong, ulong?)[] { (first, null), (second, null) }, seen);

        seen.Clear();
        runtime.CallFunction(first, "Poke", new PapyrusObjectRef(second, "Caller", string.Empty));
        runtime.CallFunction(first, "ViaGlobal");
        runtime.CallFunction(first, "Tag");
        runtime.CallFunction(first, "Relay");
        Assert.Equal(4, runtime.Step(512).Completed);
        Assert.Equal(new (ulong, ulong?)[] { (first, second), (0, null), (0, first), (0, null) }, seen);

        Assert.True(runtime.Detach(first));
        Assert.False(runtime.InstanceAttached(first));
        Assert.True(runtime.InstanceAttached(second));
        Assert.False(runtime.InstanceAttached(0));
    }

    [Fact]
    public void TheCallViewIsClosedOnceTheCallbackReturns()
    {
        PapyrusNativeCall? kept = null;
        using var runtime = Create(call =>
        {
            kept = call;
            return call.SetResult(1);
        });
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Ping"));
        Assert.Equal(1, runtime.Step(512).Completed);
        var view = kept!;
        Assert.Equal("Hit", view.Function, ignoreCase: true);
        Assert.Throws<InvalidOperationException>(() => { _ = view.Args; });
        Assert.Throws<InvalidOperationException>(() => { _ = view.SetResult(2); });
        Assert.Throws<InvalidOperationException>(() => { _ = view.TryBeginWait(out _); });
        Assert.Throws<InvalidOperationException>(() => view.Fail(PapyrusStatus.HostError));
    }

    [Fact]
    public void BeginWaitParksTheRunUntilCompleteLatentAndRefusesASecondWait()
    {
        var first = false;
        var second = true;
        ulong token = 0;
        using var runtime = Create(call =>
        {
            first = call.TryBeginWait(out token);
            second = call.TryBeginWait(out _);
            return true;
        }, PapyrusNativeFlags.MayWait);
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Run"));
        Assert.Equal(1, runtime.Step(512).Waiting);
        Assert.True(first);
        Assert.False(second);
        Assert.NotEqual(0UL, token);
        Assert.True(runtime.CompleteLatent(token, 3));
        Assert.Equal(1, runtime.Step(512).Completed);
        Assert.True(runtime.TryGetVariable(instance, "total", out var total));
        Assert.Equal(3L, Convert.ToInt64(total));
        Assert.False(runtime.CompleteLatent(token, 4));
    }

    [Fact]
    public void BeginWaitIsRefusedWhenTheNativeWasNotRegisteredToWait()
    {
        var began = true;
        using var runtime = Create(call =>
        {
            began = call.TryBeginWait(out _);
            return call.SetResult(1);
        });
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Run"));
        Assert.Equal(1, runtime.Step(512).Completed);
        Assert.False(began);
        Assert.True(runtime.TryGetVariable(instance, "total", out var total));
        Assert.Equal(1L, Convert.ToInt64(total));
    }

    [Fact]
    public void FailRefusesTheCallAndTheTrackedCallEndsFailed()
    {
        using var runtime = Create(call =>
        {
            call.Fail(PapyrusStatus.HostError);
            return false;
        });
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        var (ticket, status) = runtime.CallFunction(instance, "Ping");
        Assert.Equal(PapyrusStatus.Ok, status);
        Assert.Equal(1, runtime.Step(512).Refused);
        var result = runtime.CallResult(ticket, consume: false);
        Assert.True(result.Found);
        Assert.Equal(PapyrusCallState.Failed, result.State);
    }

    [Fact]
    public void AThrowingEngineNativeSurfacesFromTheStepThatRanIt()
    {
        using var runtime = Create(call => throw new InvalidOperationException("engine native failed"));
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Ping"));
        var thrown = Assert.Throws<InvalidOperationException>(() => runtime.Step(512));
        Assert.Equal("engine native failed", thrown.Message);
        Assert.Null(Xunit.Record.Exception(() => runtime.Step(512)));
    }

    [Fact]
    public void ClearingTheEngineCallbacksFailsTheNativeAndReinstallingRestoresIt()
    {
        using var runtime = Create(call => call.SetResult(1));
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        runtime.SetEngineCallbacks(null);
        var (cleared, clearedStatus) = runtime.CallFunction(instance, "Ping");
        Assert.Equal(PapyrusStatus.Ok, clearedStatus);
        Assert.Equal(1, runtime.Step(512).Refused);
        Assert.Equal(PapyrusCallState.Failed, runtime.CallResult(cleared, consume: true).State);

        runtime.SetEngineCallbacks(new PapyrusEngineHandlers(call => call.SetResult(2)));
        var (restored, restoredStatus) = runtime.CallFunction(instance, "Ping");
        Assert.Equal(PapyrusStatus.Ok, restoredStatus);
        Assert.Equal(1, runtime.Step(512).Completed);
        Assert.Equal(PapyrusCallState.Done, runtime.CallResult(restored, consume: true).State);
    }

    [Fact]
    public void RegisterNativeExRefusesInvalidFlagCombinations()
    {
        using var runtime = PapyrusProbe.Create();
        var scriptInstance = Assert.Throws<RadicleException>(() => runtime.RegisterNativeEx(
            "Probe", "Hit", PapyrusNativeKind.Static, string.Empty, (uint)PapyrusNativeFlags.AcceptScriptInstance));
        Assert.Equal(Status.InvalidArgument, scriptInstance.Status);
        var unknown = Assert.Throws<RadicleException>(() => runtime.RegisterNativeEx(
            "Probe", "Hit", PapyrusNativeKind.Static, string.Empty, 0x80));
        Assert.Equal(Status.InvalidArgument, unknown.Status);
    }

    [Fact]
    public void StructArgumentsAreBuiltMemberByMemberAndBadMembersAreRefused()
    {
        const string source = "Scriptname StructProbe\nStruct Point\n Int X\n String Label\nEndStruct\n" +
            "Int Function ReadX(Point value)\n Return value.X\nEndFunction\n" +
            "String Function ReadLabel(Point value)\n Return value.Label\nEndFunction\n";
        using var compiled = PapyrusCompiler.CompileSource(System.Text.Encoding.UTF8.GetBytes(source), "StructProbe.psc").Pex;
        Assert.NotNull(compiled);
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(compiled!.ToBytes());
        var instance = runtime.Attach("StructProbe", PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(instance));
        var point = new PapyrusStructValue("StructProbe#Point", new System.Collections.Generic.Dictionary<string, object?>
        {
            ["X"] = 41, ["Label"] = "lbl",
        });
        var (ticket, status) = runtime.CallFunction(instance, "ReadX", point);
        Assert.Equal(PapyrusStatus.Ok, status);
        runtime.Step(512);
        Assert.Equal(41, Convert.ToInt32(runtime.CallResult(ticket, consume: true).Value));
        (ticket, status) = runtime.CallFunction(instance, "ReadLabel", point);
        Assert.Equal(PapyrusStatus.Ok, status);
        runtime.Step(512);
        Assert.Equal("lbl", runtime.CallResult(ticket, consume: true).Value);
        var duplicates = new PapyrusStructValue("StructProbe#Point", new System.Collections.Generic.Dictionary<string, object?> { ["X"] = 1, ["x"] = 2 });
        Assert.Throws<ArgumentException>(() => runtime.CallFunction(instance, "ReadX", duplicates));
        var bad = new PapyrusStructValue("Point", new System.Collections.Generic.Dictionary<string, object?> { ["X"] = DateTime.UnixEpoch });
        Assert.Throws<ArgumentException>(() => runtime.SendEvent(instance, "Ping", bad));
    }

    private static PapyrusRuntime CastRuntime(Func<PapyrusObjectRef, string, ulong?> castHandle)
    {
        var runtime = new PapyrusRuntime();
        try
        {
            var imports = Path.Combine(Path.GetTempPath(), "radicle-cast-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(imports);
            try
            {
                File.WriteAllText(Path.Combine(imports, "ScriptObject.psc"), "Scriptname ScriptObject\n");
                File.WriteAllText(Path.Combine(imports, "Form.psc"), "Scriptname Form extends ScriptObject\n");
                File.WriteAllText(Path.Combine(imports, "Counter.psc"), "Scriptname Counter extends Form\nInt total\nInt Function Bump()\n  total = total + 1\n  return total\nEndFunction\n");
                foreach (var (name, source) in new[] { ("Counter", File.ReadAllText(Path.Combine(imports, "Counter.psc"))), ("Caller", "Scriptname Caller\nInt Function Run(Form target)\n  Counter held = target as Counter\n  return held.Bump()\nEndFunction\n") })
                {
                    var result = PapyrusCompiler.CompileSource(System.Text.Encoding.UTF8.GetBytes(source), name + ".psc", imports: imports);
                    using var compiled = result.Pex;
                    Assert.True(compiled is not null, string.Join("; ", result.Diagnostics));
                    runtime.AddPex(compiled!.ToBytes());
                }
            }
            finally { Directory.Delete(imports, recursive: true); }
            runtime.SetEngineCallbacks(new PapyrusEngineHandlers(call => false));
            runtime.SetCastHandler(castHandle);
        }
        catch
        {
            runtime.Dispose();
            throw;
        }
        return runtime;
    }

    private static object? RunCaller(PapyrusRuntime runtime, ulong caller, PapyrusObjectRef target)
    {
        var (ticket, status) = runtime.CallFunction(caller, "Run", target);
        Assert.Equal(PapyrusStatus.Ok, status);
        runtime.Step(512);
        var result = runtime.CallResult(ticket, consume: true);
        Assert.Equal(PapyrusCallState.Done, result.State);
        return result.Value;
    }

    [Fact]
    public void ACastHandlerLetsAnEngineHandleRunTheScriptInstanceItNames()
    {
        PapyrusObjectRef? seen = null;
        string? asked = null;
        ulong counter = 0;
        using var runtime = CastRuntime((target, type) =>
        {
            seen = target;
            asked = type;
            return counter;
        });
        counter = runtime.Attach("Counter", PapyrusProbe.Quest);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(counter));
        var caller = runtime.Attach("Caller", PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(caller));
        var quest = new PapyrusObjectRef(PapyrusRuntime.EngineHandleBit | 0x2A, "", "");
        Assert.Equal(1L, Convert.ToInt64(RunCaller(runtime, caller, quest)));
        Assert.Equal(2L, Convert.ToInt64(RunCaller(runtime, caller, quest)));
        Assert.True(runtime.TryGetVariable(counter, "total", out var total));
        Assert.Equal(2L, Convert.ToInt64(total));
        Assert.Equal(quest, seen);
        Assert.Equal("Counter", asked, ignoreCase: true);
    }

    [Fact]
    public void ACastHandlerThatDeclinesLeavesTheEngineHandleUntyped()
    {
        using var runtime = CastRuntime((_, _) => null);
        var caller = runtime.Attach("Caller", PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(caller));
        var quest = new PapyrusObjectRef(PapyrusRuntime.EngineHandleBit | 0x2A, "", "");
        var (ticket, status) = runtime.CallFunction(caller, "Run", quest);
        Assert.Equal(PapyrusStatus.Ok, status);
        runtime.Step(512);
        var failed = runtime.CallResult(ticket, consume: true);
        Assert.Equal(PapyrusCallState.Failed, failed.State);
        Assert.Equal(PapyrusStatus.FunctionNotFound, failed.Status);
        Assert.Contains("Bump", failed.Detail);
    }

    [Fact]
    public void AThrowingCastHandlerSurfacesFromTheStepThatRanIt()
    {
        using var runtime = CastRuntime((_, _) => throw new InvalidOperationException("cast failed"));
        var caller = runtime.Attach("Caller", PapyrusProbe.Actor);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(caller));
        runtime.CallFunction(caller, "Run", new PapyrusObjectRef(PapyrusRuntime.EngineHandleBit | 0x2A, "", ""));
        var thrown = Assert.Throws<InvalidOperationException>(() => runtime.Step(512));
        Assert.Equal("cast failed", thrown.Message);
    }

    [Fact]
    public void SetEngineCallbacksOnADisposedRuntimeThrowsObjectDisposed()
    {
        var runtime = PapyrusProbe.Create();
        runtime.Dispose();
        Assert.Throws<ObjectDisposedException>(() => runtime.SetEngineCallbacks(new PapyrusEngineHandlers(call => true)));
        Assert.Throws<ObjectDisposedException>(() => runtime.SetEngineCallbacks(null));
    }
}

internal static class PapyrusProbe
{
    public const string Source =
        "Scriptname Probe\nInt total\nInt Property Count Auto\n" +
        "Int Function Hit() global native\nInt Function Wait() global native\n" +
        "Function Ping()\n  total = Hit()\nEndFunction\n" +
        "Function Run()\n  total = Wait()\nEndFunction\n";

    public static readonly PapyrusOwner Actor = new(PapyrusOwnerKind.Form, "000800:Probe.esp");
    public static readonly PapyrusOwner Other = new(PapyrusOwnerKind.Form, "000900:Probe.esp");
    public static readonly PapyrusOwner Quest = new(PapyrusOwnerKind.Form, "000801:Quests.esp");

    public static byte[] Compile()
    {
        using var compiled = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(Source), "Probe.psc").Pex;
        Assert.NotNull(compiled);
        return compiled!.ToBytes();
    }

    public static byte[] Patch(byte[] bytes, string from, string to)
    {
        var source = Encoding.Latin1.GetBytes(from);
        var target = Encoding.Latin1.GetBytes(to);
        Assert.Equal(source.Length, target.Length);
        var copy = (byte[])bytes.Clone();
        var found = 0;
        for (var i = 0; i + source.Length <= copy.Length; ++i)
        {
            if (!copy.AsSpan(i, source.Length).SequenceEqual(source.AsSpan())) continue;
            target.CopyTo(copy, i);
            found++;
        }
        Assert.NotEqual(0, found);
        return copy;
    }

    public static PapyrusRuntime Create(PapyrusHostCallbacks? host = null)
    {
        var runtime = new PapyrusRuntime(host);
        try { runtime.AddPex(Compile()); }
        catch
        {
            runtime.Dispose();
            throw;
        }
        return runtime;
    }

    public static ulong Ready(PapyrusRuntime runtime, PapyrusOwner owner)
    {
        var instance = runtime.Attach("Probe", owner);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(instance));
        return instance;
    }
}

public unsafe class PapyrusAttachRemoteTests : IDisposable
{
    private const string Source = "Scriptname Actor\nInt Property Count Auto\n";
    private const string Quest = "000801:Quests.esp";
    private const string Event = "Quest.OnStageSet";

    private readonly IntPtr _runtime;
    private readonly IntPtr _pex;

    public PapyrusAttachRemoteTests()
    {
        using var compiled = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(Source), "Actor.psc").Pex;
        Assert.NotNull(compiled);
        var bytes = compiled!.ToBytes();
        IntPtr pex;
        fixed (byte* data = bytes) Assert.Equal(Status.Ok, RadicleNative.PexParse(data, (nuint)bytes.Length, &pex));
        _pex = pex;
        IntPtr runtime;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeCreate(null, &runtime));
        _runtime = runtime;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeAddPex(_runtime, _pex));
    }

    public void Dispose()
    {
        RadicleNative.PapyrusRuntimeDestroy(_runtime);
        RadicleNative.PexDestroy(_pex);
    }

    private static IntPtr Utf8(string text) => Marshal.StringToCoTaskMemUTF8(text);

    private Status AttachWith(string[] names, IntPtr[] values, out ulong instance)
    {
        var raw = new IntPtr[names.Length];
        for (var i = 0; i < names.Length; i++) raw[i] = names[i] is null ? IntPtr.Zero : Utf8(names[i]);
        try
        {
            ulong id;
            Status status;
            fixed (IntPtr* n = raw)
            fixed (IntPtr* v = values)
                status = RadicleNative.PapyrusRuntimeAttachWithProperties(_runtime, "Actor", PapyrusOwnerKind.Form,
                    "000800:Actor.esp", "", n, v, (nuint)names.Length, &id);
            instance = id;
            return status;
        }
        finally
        {
            foreach (var pointer in raw) if (pointer != IntPtr.Zero) Marshal.FreeCoTaskMem(pointer);
        }
    }

    private static IntPtr Int(int number)
    {
        IntPtr value;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusValueInt(number, &value));
        return value;
    }

    private ulong Plain(string baseKey)
    {
        ulong instance;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeAttach(_runtime, "Actor", PapyrusOwnerKind.Form, baseKey, "", &instance));
        return instance;
    }

    private long Register(ulong instance, PapyrusOwnerKind kind, string source, string discriminator, string name)
    {
        long handle;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeRegisterRemoteEvent(_runtime, instance, kind, source, discriminator, name, &handle));
        return handle;
    }

    private nuint Match(string name, long[]? handles = null, ulong[]? instances = null)
    {
        nuint count;
        var capacity = (nuint)(handles?.Length ?? 0);
        fixed (long* h = handles)
        fixed (ulong* i = instances)
            Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeMatchRemoteEvent(_runtime, PapyrusOwnerKind.Form, Quest, "", name, h, i, capacity, &count));
        return count;
    }

    [Fact]
    public void AttachWithPropertiesStoresTheValuesAndReadsThemBackWithoutCase()
    {
        var count = Int(5);
        ulong instance;
        Assert.Equal(Status.Ok, AttachWith(new[] { "Count" }, new[] { count }, out instance));
        RadicleNative.PapyrusValueDestroy(count);
        IntPtr read;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeGetProperty(_runtime, instance, "COUNT", &read));
        Assert.Equal(5, RadicleNative.PapyrusValueIntOf(read));
        RadicleNative.PapyrusValueDestroy(read);
        Assert.Equal(Status.NotFound, RadicleNative.PapyrusRuntimeGetProperty(_runtime, instance, "Missing", &read));
    }

    [Fact]
    public void ABadPropertyRefusesTheWholeAttachAndConsumesNoInstance()
    {
        var one = Int(1);
        Assert.Equal(Status.InvalidArgument, AttachWith(new[] { "Count", "COUNT" }, new[] { one, one }, out var instance));
        Assert.Equal(0ul, instance);
        Assert.Equal(Status.InvalidArgument, AttachWith(new[] { "Count", " " }, new[] { one, one }, out _));
        Assert.Equal(Status.InvalidArgument, AttachWith(new[] { "Count", null! }, new[] { one, one }, out _));
        RadicleNative.PapyrusValueDestroy(one);
        Assert.Equal(1ul, Plain("000800:Actor.esp"));
    }

    [Fact]
    public void RemoteEventsRegisterMatchAndListTheirTargetsInHandleOrder()
    {
        var first = Plain("000800:Actor.esp");
        var second = Plain("000900:Actor.esp");
        var firstHandle = Register(first, PapyrusOwnerKind.Form, Quest, "", Event);
        var secondHandle = Register(second, PapyrusOwnerKind.Form, Quest, "", Event.ToLowerInvariant());
        Register(first, PapyrusOwnerKind.DynamicReference, Quest, "token", Event);

        var handles = new long[2];
        var instances = new ulong[2];
        Assert.Equal((nuint)2, Match(Event.ToUpperInvariant(), handles, instances));
        Assert.Equal(new[] { firstHandle, secondHandle }, handles);
        Assert.Equal(new[] { first, second }, instances);

        int removed;
        Assert.Equal(Status.Ok, RadicleNative.PapyrusRuntimeUnregister(_runtime, firstHandle, &removed));
        Assert.Equal(1, removed);
        Assert.Equal((nuint)1, Match(Event));
        Assert.Equal(1, RadicleNative.PapyrusRuntimeDetach(_runtime, second));
        Assert.Equal((nuint)0, Match(Event));
    }

    [Fact]
    public void ABlankRemoteSourceOrNameIsRefusedAndRegistersNothing()
    {
        var instance = Plain("000800:Actor.esp");
        long handle;
        Assert.Equal(Status.InvalidArgument, RadicleNative.PapyrusRuntimeRegisterRemoteEvent(_runtime, instance, PapyrusOwnerKind.Form, "", "", Event, &handle));
        Assert.Equal(Status.InvalidArgument, RadicleNative.PapyrusRuntimeRegisterRemoteEvent(_runtime, instance, PapyrusOwnerKind.Form, Quest, "", " ", &handle));
        Assert.Equal((nuint)0, Match(Event));
    }
}
