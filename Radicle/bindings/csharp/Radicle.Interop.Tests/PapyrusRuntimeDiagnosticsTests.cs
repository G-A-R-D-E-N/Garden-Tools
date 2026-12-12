using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class PapyrusRuntimeDiagnosticsTests
{
    [Fact]
    public void NativeBindingReportsBuiltInHostAndNone()
    {
        using var runtime = PapyrusProbe.Create();
        Assert.Equal(PapyrusNativeBinding.BuiltIn, runtime.NativeBinding("Math", "abs"));
        Assert.Equal(PapyrusNativeBinding.None, runtime.NativeBinding("Probe", "Hit"));
        Assert.Equal(PapyrusNativeBinding.None, runtime.NativeBinding("Form", "GetFormID"));
        runtime.RegisterNative("Math", "abs");
        Assert.Equal(PapyrusNativeBinding.Host, runtime.NativeBinding("Math", "abs"));
    }

    [Fact]
    public void AnUnboundNativeCallReachesTheHandlerUntilItIsRemoved()
    {
        var seen = new List<PapyrusUnboundNative>();
        using var runtime = PapyrusProbe.Create();
        runtime.SetDiagnostics(seen.Add);
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        runtime.SendEvent(instance, "Ping");
        runtime.Step(512);
        var hit = Assert.Single(seen);
        Assert.Equal("Probe", hit.Script, ignoreCase: true);
        Assert.Equal("Hit", hit.Function, ignoreCase: true);
        Assert.Equal("Ping", hit.CallerFunction, ignoreCase: true);
        Assert.True(hit.Declared);

        runtime.SetDiagnostics(null);
        runtime.SendEvent(instance, "Ping");
        runtime.Step(512);
        Assert.Single(seen);
    }

    [Fact]
    public void UnboundNativeHitsCountEachScriptAndFunctionOnceAndResetClearsThem()
    {
        using var runtime = PapyrusProbe.Create();
        var instance = PapyrusProbe.Ready(runtime, PapyrusProbe.Actor);
        Assert.Empty(runtime.UnboundNativeHits());
        for (var call = 0; call < 3; ++call)
        {
            runtime.SendEvent(instance, "Ping");
            runtime.Step(512);
        }

        var hit = Assert.Single(runtime.UnboundNativeHits());
        Assert.Equal("Probe", hit.Script, ignoreCase: true);
        Assert.Equal("Hit", hit.Function, ignoreCase: true);
        Assert.Equal(3UL, hit.Count);
        Assert.Equal(hit, Assert.Single(runtime.UnboundNativeHits()));

        runtime.ResetUnboundNativeHits();
        Assert.Empty(runtime.UnboundNativeHits());
        runtime.SendEvent(instance, "Ping");
        runtime.Step(512);
        Assert.Equal(1UL, Assert.Single(runtime.UnboundNativeHits()).Count);
    }

    private const string ListenerSource =
        "Scriptname Listener\nInt hits\n" +
        "Event OnTimer(Int aiTimerID)\n  hits = hits + 1\nEndEvent\n" +
        "Event OnStageSet(Int auiStageID, Int auiItemID)\n  hits = hits + 1\nEndEvent\n" +
        "Function Helper()\nEndFunction\n";

    private static string[] Pending(PapyrusRuntime runtime, ulong instance) =>
        runtime.UndispatchedEvents().Where(entry => entry.Instance == instance)
            .Select(entry => entry.Event).OrderBy(name => name, StringComparer.Ordinal).ToArray();

    [Fact]
    public void UndispatchedEventsListsHandlersNoEventReachedAndDropsDispatchedOnes()
    {
        using var compiled = PapyrusCompiler.CompileSource(Encoding.UTF8.GetBytes(ListenerSource), "Listener.psc").Pex;
        Assert.NotNull(compiled);
        using var runtime = new PapyrusRuntime();
        runtime.AddPex(compiled!.ToBytes());
        var first = runtime.Attach("Listener", PapyrusProbe.Actor);
        var second = runtime.Attach("Listener", PapyrusProbe.Other);
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(first));
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(second));

        var both = new[] { "OnStageSet", "OnTimer" };
        Assert.Equal(both, Pending(runtime, first));
        Assert.Equal(both, Pending(runtime, second));
        Assert.All(runtime.UndispatchedEvents(), entry => Assert.False(string.IsNullOrEmpty(entry.Event)));

        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(first, "ontimer", 1));
        runtime.Step(512);
        Assert.True(runtime.TryGetVariable(first, "hits", out var hits));
        Assert.Equal(1L, System.Convert.ToInt64(hits));
        Assert.Equal(new[] { "OnStageSet" }, Pending(runtime, first));
        Assert.Equal(both, Pending(runtime, second));

        runtime.SetDiagnosticsEnabled(false);
        Assert.Empty(runtime.UndispatchedEvents());
        runtime.SetDiagnosticsEnabled(true);
        Assert.Equal(new[] { "OnStageSet" }, Pending(runtime, first));
        Assert.Equal(both, Pending(runtime, second));
    }
}

public class PapyrusRuntimeFormDataTests
{
    private static void AddScripts(PapyrusRuntime runtime, string directory, params (string Name, string Source)[] scripts)
    {
        foreach (var (name, source) in scripts)
        {
            System.IO.File.WriteAllText(System.IO.Path.Combine(directory, name + ".psc"), source);
            var result = PapyrusCompiler.CompileSource(System.Text.Encoding.UTF8.GetBytes(source), name + ".psc", imports: directory);
            using var compiled = result.Pex;
            Assert.True(compiled is not null, string.Join("; ", result.Diagnostics));
            runtime.AddPex(compiled!.ToBytes());
        }
    }

    [Fact]
    public void FormDataInstallsTheRecordBuiltInsAndAnswersThroughTheResolver()
    {
        using var temp = new TempDirectory();
        FormKey word;
        using (var plugin = PluginFile.Create("FormProbe.esp"))
        {
            word = plugin.CreateRecord("KYWD", "ProbeWord");
            temp.Write("FormProbe.esp", plugin.ToBytes());
        }
        using var env = RadicleEnvironment.Load(new[] { System.IO.Path.Combine(temp.Path, "FormProbe.esp") });
        using var runtime = new PapyrusRuntime();
        AddScripts(runtime, temp.Path,
            ("Form", "Scriptname Form\nInt Function GetFormID() native\n"),
            ("IdProbe", "Scriptname IdProbe extends Form\nInt total\nFunction Ping()\n  total = GetFormID()\nEndFunction\n"));
        Assert.Equal(PapyrusNativeBinding.None, runtime.NativeBinding("IdProbe", "GetFormID"));

        var instance = runtime.Attach("IdProbe", new PapyrusOwner(PapyrusOwnerKind.Form, word.ToString()));
        runtime.SetFormData(env, self => self.Handle == instance ? word : null, _ => null);
        Assert.Equal(PapyrusNativeBinding.BuiltIn, runtime.NativeBinding("IdProbe", "GetFormID"));
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(instance));
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Ping"));
        runtime.Step(512);
        Assert.True(runtime.TryGetVariable(instance, "total", out var total));
        Assert.Equal(word.LocalId, (uint)System.Convert.ToInt64(total) & 0x00FFFFFFu);

        runtime.SetFormData(null);
        Assert.Equal(PapyrusNativeBinding.None, runtime.NativeBinding("IdProbe", "GetFormID"));
    }

    [Fact]
    public void FormDataAnswersAParentLocationThroughTheObjectForCallback()
    {
        using var temp = new TempDirectory();
        FormKey parent;
        FormKey child;
        using (var plugin = PluginFile.Create("LocProbe.esp"))
        {
            parent = plugin.CreateRawRecord("LCTN");
            child = plugin.CreateRawRecord("LCTN");
            Assert.True(plugin.SetSubrecordBytes(child, "PNAM", System.BitConverter.GetBytes(parent.LocalId)));
            temp.Write("LocProbe.esp", plugin.ToBytes());
        }
        using var env = RadicleEnvironment.Load(new[] { System.IO.Path.Combine(temp.Path, "LocProbe.esp") });
        using var runtime = new PapyrusRuntime();
        AddScripts(runtime, temp.Path,
            ("Form", "Scriptname Form\nInt Function GetFormID() native\n"),
            ("Location", "Scriptname Location extends Form\nLocation Function GetParent() native\n"),
            ("ParentProbe", "Scriptname ParentProbe extends Location\nLocation held\nFunction Ping()\n  held = GetParent()\nEndFunction\n"));
        Assert.Equal(PapyrusNativeBinding.None, runtime.NativeBinding("ParentProbe", "GetParent"));

        var parentHandle = PapyrusRuntime.EngineHandleBit | 0x77;
        var instance = runtime.Attach("ParentProbe", new PapyrusOwner(PapyrusOwnerKind.Form, child.ToString()));
        var asked = new List<FormKey>();
        runtime.SetFormData(env,
            self => self.Handle == instance ? child : self.Handle == parentHandle ? parent : null,
            key =>
            {
                asked.Add(key);
                return key == parent ? parentHandle : null;
            });
        Assert.Equal(PapyrusNativeBinding.BuiltIn, runtime.NativeBinding("ParentProbe", "GetParent"));
        Assert.Equal(PapyrusStatus.Ok, runtime.Initialize(instance));
        Assert.Equal(PapyrusStatus.Ok, runtime.SendEvent(instance, "Ping"));
        runtime.Step(512);

        Assert.Equal(new[] { parent }, asked);
        Assert.True(runtime.TryGetVariable(instance, "held", out var held));
        var location = Assert.IsType<PapyrusObjectRef>(held);
        Assert.Equal(parentHandle, location.Handle);
        Assert.Equal("Location", location.Type, ignoreCase: true);
    }
}
