using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text;
using System;
using Radicle.Interop.Native;
using Xunit;

namespace Radicle.Interop.Tests;

public class PexModelTests
{
    private static readonly byte[] HighBytes = { 0x80, 0xA9, 0xFE, 0xFF };

    internal static byte[] SyntheticPex(bool withCode = false, bool withHandlers = false, bool duplicateStrings = false, bool withoutParent = false)
    {
        var bytes = new List<byte>();
        void U8(byte value) => bytes.Add(value);
        void U16(ushort value)
        {
            U8((byte)(value & 0xFF));
            U8((byte)(value >> 8));
        }
        void U32(uint value)
        {
            U16((ushort)(value & 0xFFFF));
            U16((ushort)(value >> 16));
        }
        void I64(long value)
        {
            U32((uint)((ulong)value & 0xFFFFFFFF));
            U32((uint)((ulong)value >> 32));
        }
        void Text(string text)
        {
            U16((ushort)text.Length);
            foreach (var character in text) U8((byte)character);
        }

        U32(0xFA57C0DEu);
        U8(3);
        U8(9);
        U16(2);
        I64(0x0102030405060708L);

        Text(string.Empty);
        Text(string.Empty);
        Text(string.Empty);

        U16(duplicateStrings ? (ushort)6 : (ushort)5);
        Text(string.Empty);
        Text("SyntheticObject");
        Text("ObjectReference");
        Text("Int");
        U16((ushort)HighBytes.Length);
        foreach (var value in HighBytes) U8(value);
        if (duplicateStrings)
        {
            U16((ushort)HighBytes.Length);
            foreach (var value in HighBytes) U8(value);
        }

        U8(0);
        U16(0);
        U16(1);

        U16(1);
        var declaredSize = bytes.Count;
        U32(0);

        var bodyStart = bytes.Count;
        U16(withoutParent ? (ushort)0 : (ushort)2);
        U16(0);
        U8(0);
        U32(0);
        U16(0);

        U16(0);

        U16(1);
        U16(0);
        U16(3);
        U32(0);
        U8(3);
        U32(42);
        U8(0);

        U16(withHandlers ? (ushort)1 : (ushort)0);
        if (withHandlers)
        {
            U16(1);
            U16(3);
            U16(0);
            U32(0);
            U8(3);
            for (var handler = 0; handler < 2; ++handler)
            {
                U16(3);
                U16(0);
                U32(0);
                U8(0);
                U16((ushort)handler);
                if (handler == 1)
                {
                    U16(3);
                    U16(3);
                }
                U16(0);
                U16(0);
            }
        }

        U16(1);
        U16(0);
        U16(1);
        U16(0);
        U16(0);
        U16(0);
        U32(0);
        U8(0);
        if (withCode)
        {
            U16(0);
            U16(1);
            U16(3);
            U16(3);
            U16(2);
            U8(13);
            U8(1);
            U16(3);
            U8(3);
            U32(unchecked((uint)-7));
            U8(25);
            U8(1);
            U16(2);
            U8(1);
            U16(1);
            U8(1);
            U16(3);
            U8(3);
            U32(1);
            U8(2);
            U16(duplicateStrings ? (ushort)5 : (ushort)4);
        }
        else
        {
            U16(0);
            U16(0);
            U16(0);
        }

        var body = bytes.Count - bodyStart;
        var size = (uint)(body + sizeof(uint));
        bytes[declaredSize] = (byte)(size & 0xFF);
        bytes[declaredSize + 1] = (byte)((size >> 8) & 0xFF);
        bytes[declaredSize + 2] = (byte)((size >> 16) & 0xFF);
        bytes[declaredSize + 3] = (byte)((size >> 24) & 0xFF);
        return bytes.ToArray();
    }

    [Fact]
    public void ParsesTheSyntheticFixture()
    {
        using var pex = PexFile.FromBytes(SyntheticPex());

        Assert.Equal(3, pex.Header.MajorVersion);
        Assert.Equal(9, pex.Header.MinorVersion);
        Assert.Equal(2, pex.Header.GameId);
        Assert.Equal(0x0102030405060708L, pex.Header.CompilationTime);
        Assert.Equal(5, pex.Header.StringCount);
        Assert.Equal(1, pex.Header.ObjectCount);
        Assert.Single(pex.Objects);
    }

    [Fact]
    public void ReportsObjectNamesAndCounts()
    {
        using var pex = PexFile.FromBytes(SyntheticPex());
        var info = pex.Objects[0];

        Assert.Equal("SyntheticObject", Encoding.Latin1.GetString(info.Name));
        Assert.Equal("ObjectReference", Encoding.Latin1.GetString(info.ParentClassName));
        Assert.Equal(new PexObjectCounts(0, 1, 0, 1, 1), info.Counts);
    }

    [Fact]
    public void StringTableEntriesAreReturnedVerbatim()
    {
        using var pex = PexFile.FromBytes(SyntheticPex());

        Assert.Equal(5, pex.StringTable.Count);
        Assert.Equal(HighBytes, pex.StringTable[4]);
        Assert.Empty(pex.StringTable[0]);
    }

    [Fact]
    public void RoundTripsThroughToBytes()
    {
        var bytes = SyntheticPex();
        using var pex = PexFile.FromBytes(bytes);

        Assert.Equal(bytes, pex.ToBytes());
    }

    [Fact]
    public void ReadsFromAFile()
    {
        using var temp = new TempDirectory();
        var path = temp.Write("fixture.pex", SyntheticPex());
        using var pex = PexFile.FromFile(path);
        Assert.Equal(1, pex.Header.ObjectCount);
        Assert.Equal(SyntheticPex(), pex.ToBytes());
    }

    [Fact]
    public void TheSnapshotSurvivesDispose()
    {
        var pex = PexFile.FromBytes(SyntheticPex());
        var name = pex.Objects[0].Name;
        var table = pex.StringTable[4];
        pex.Dispose();

        Assert.Equal("SyntheticObject", Encoding.Latin1.GetString(name));
        Assert.Equal(HighBytes, table);
        Assert.Throws<ObjectDisposedException>(() => pex.ToBytes());
    }

    [Fact]
    public void MalformedBytesThrowAParseError()
    {
        var error = Assert.Throws<RadicleException>(() => PexFile.FromBytes(new byte[] { 0x00, 0x01, 0x02, 0x03 }));
        Assert.Equal(Status.ParseError, error.Status);
        Assert.False(string.IsNullOrEmpty(error.Message));
    }

    [Fact]
    public void MissingFileThrowsAnIoError()
    {
        var error = Assert.Throws<RadicleException>(() =>
            PexFile.FromFile(Path.Combine(Path.GetTempPath(), "radicle_no_such_directory", "no_such_file.pex")));
        Assert.Equal(Status.IoError, error.Status);
    }

    [Fact]
    public void ReadsAnObjectsCodeAsStringTableIndexes()
    {
        using var pex = PexFile.FromBytes(SyntheticPex(withCode: true));
        var code = pex.ReadCode(0);

        var state = Assert.Single(code.States);
        Assert.Equal(0, state.Name);
        var function = code.Functions[Assert.Single(state.Functions)];
        Assert.Equal(0, function.State);
        Assert.Empty(function.Parameters);
        Assert.Equal(new PexTypedName(3, 3), Assert.Single(function.Locals));
        Assert.Equal(2, function.Instructions.Count);

        var assign = function.Instructions[0];
        Assert.Equal(13, assign.Opcode);
        Assert.Equal(new[] { new PexValue(PexValueType.Identifier, 3, 0, 0, false), new PexValue(PexValueType.Integer, -1, -7, 0, false) },
            assign.Arguments);

        var call = function.Instructions[1];
        Assert.Equal(25, call.Opcode);
        Assert.Equal(new[] { 2, 1, 3, 4 }, call.Arguments.Select(argument => argument.String));
        Assert.Equal(PexValueType.String, call.Arguments[3].Type);
        Assert.Equal(HighBytes, pex.StringTable[call.Arguments[3].String]);

        var variable = Assert.Single(code.Variables);
        Assert.Equal(new PexValue(PexValueType.Integer, -1, 42, 0, false), variable.DefaultValue);
        Assert.Empty(code.Properties);
        Assert.Empty(code.Structs);
    }

    [Fact]
    public void ReadCodeRefusesAnUnknownObjectAndADisposedFile()
    {
        var pex = PexFile.FromBytes(SyntheticPex());
        var error = Assert.Throws<RadicleException>(() => pex.ReadCode(1));
        Assert.Equal(Status.InvalidArgument, error.Status);
        pex.Dispose();
        Assert.Throws<ObjectDisposedException>(() => pex.ReadCode(0));
    }

    [Fact]
    public void SnapshotFunctionCountExcludesBothPropertyHandlers()
    {
        using var pex = PexFile.FromBytes(SyntheticPex(withHandlers: true));
        var code = pex.ReadCode(0);
        Assert.Equal(1, pex.Objects[0].Counts.FunctionCount);
        Assert.Single(Assert.Single(code.States).Functions);
        Assert.Equal(3, code.Functions.Count);
        var property = Assert.Single(code.Properties);
        Assert.Equal(1, property.ReadFunction);
        Assert.Equal(2, property.WriteFunction);
        Assert.Equal(-1, code.Functions[property.ReadFunction].State);
        Assert.Equal(-1, code.Functions[property.WriteFunction].State);
        Assert.Single(code.Functions[property.WriteFunction].Parameters);
    }

    [Fact]
    public void DuplicateStringIndexesCanonicalizeWithoutChangingTheirBytes()
    {
        using var pex = PexFile.FromBytes(SyntheticPex(withCode: true, duplicateStrings: true));
        Assert.Equal(HighBytes, pex.StringTable[4]);
        Assert.Equal(HighBytes, pex.StringTable[5]);
        var operand = pex.ReadCode(0).Functions[0].Instructions[1].Arguments[3];
        Assert.Equal(PexValueType.String, operand.Type);
        Assert.Equal(4, operand.String);
        Assert.Equal(HighBytes, pex.StringTable[operand.String]);
    }

    [Fact]
    public void OpcodeNameReadsTheNativeTableAndRefusesBytesPastIt()
    {
        Assert.Equal("nop", PexFile.OpcodeName(0));
        Assert.Equal("array_clear", PexFile.OpcodeName(46));
        Assert.Equal("array_getallmatchingstructs", PexFile.OpcodeName(47));
        Assert.Equal(Status.InvalidArgument, Assert.Throws<RadicleException>(() => PexFile.OpcodeName(48)).Status);
    }
}

public class PapyrusTests
{
    private const string Probe = "Scriptname Probe\nInt Property Count Auto\nFunction Go(int amount)\n" +
        "    int total = Count + amount\n    If total > 3\n        Count = total\n    EndIf\nEndFunction\n";

    private static byte[] Utf8(string text) => Encoding.UTF8.GetBytes(text);

    private static PexFile Compile(string source)
    {
        var pex = PapyrusCompiler.CompileSource(Utf8(source), "Probe.psc").Pex;
        Assert.NotNull(pex);
        return pex!;
    }

    [Fact]
    public void ALexerErrorIsReturnedAsADiagnosticRowWithoutAHandle()
    {
        var result = PapyrusCompiler.CompileSource(Utf8("Scriptname Probe\nInt a = 1 @ 2\n"), "Probe.psc");

        Assert.Null(result.Pex);
        Assert.Contains(new PapyrusDiagnostic(PapyrusDiagnosticSeverity.Error, "PAP0004", 2, 11, "Unexpected character '@'."),
            result.Diagnostics);
    }

    [Fact]
    public void ACleanCompileHandleReadsBackAsTheScriptAndDecompilesToSourceThatCompilesAgain()
    {
        using var pex = Compile(Probe);

        Assert.Equal("Probe", Encoding.ASCII.GetString(Assert.Single(pex.Objects).Name));
        Assert.StartsWith("; Disassembly of Probe.psc\n", PapyrusCompiler.Decompile(pex, assembly: true));
        using var recompiled = PapyrusCompiler.CompileSource(Utf8(PapyrusCompiler.Decompile(pex)), "Probe.psc").Pex;
        Assert.NotNull(recompiled);
    }

    [Fact]
    public void AnEmptySourceIsRefusedByItsOwnMessageNotByANullPointer()
    {
        var error = Assert.Throws<RadicleException>(() => PapyrusCompiler.CompileSource(ReadOnlySpan<byte>.Empty, "Probe.psc"));

        Assert.Equal(Status.InvalidArgument, error.Status);
        Assert.Contains("source must not be empty", error.Message);
    }
}

public class ScriptSelectionTests
{
    private static ScriptCandidateRow Row(string name, ScriptCandidateKind kind, string container, int loadIndex) =>
        new(name, kind, container, loadIndex, 10);

    [Fact]
    public void LooseBeatsArchiveThenTheHigherLoadIndexThenTheHigherContainer()
    {
        var winners = ScriptSelection.Resolve(new[]
        {
            Row("a", ScriptCandidateKind.Archive, "x.ba2", 5),
            Row("a", ScriptCandidateKind.Loose, string.Empty, 0),
            Row("b", ScriptCandidateKind.Archive, "one.ba2", 1),
            Row("b", ScriptCandidateKind.Archive, "two.ba2", 2),
            Row("c", ScriptCandidateKind.Archive, "a.ba2", 3),
            Row("c", ScriptCandidateKind.Archive, "b.ba2", 3),
        });
        Assert.Equal(new[] { new ScriptWinnerRow("a", 1, 1), new ScriptWinnerRow("b", 3, 1), new ScriptWinnerRow("c", 5, 1) }, winners);
    }

    [Fact]
    public void WinnersAreOrderedByNameWhateverTheCandidateOrder()
    {
        var winners = ScriptSelection.Resolve(new[]
        {
            Row("zeta", ScriptCandidateKind.Loose, string.Empty, 0),
            Row("alpha", ScriptCandidateKind.Loose, string.Empty, 0),
        });
        Assert.Equal(new[] { new ScriptWinnerRow("alpha", 1, 0), new ScriptWinnerRow("zeta", 0, 0) }, winners);
    }

    [Fact]
    public void NonAsciiNamesGroupByTheirUtf8Bytes()
    {
        var winners = ScriptSelection.Resolve(new[]
        {
            Row("café", ScriptCandidateKind.Archive, "x.ba2", 1),
            Row("café", ScriptCandidateKind.Loose, string.Empty, 0),
        });
        Assert.Equal(new[] { new ScriptWinnerRow("café", 1, 1) }, winners);
    }

    [Fact]
    public void ANullNameAndContainerAreTreatedAsEmpty()
    {
        var winners = ScriptSelection.Resolve(new[] { new ScriptCandidateRow(null!, ScriptCandidateKind.Loose, null!, 0, 1) });
        Assert.Equal(new[] { new ScriptWinnerRow(string.Empty, 0, 0) }, winners);
    }

    [Fact]
    public void NoCandidatesResolveToNoWinners()
    {
        Assert.Empty(ScriptSelection.Resolve(Array.Empty<ScriptCandidateRow>()));
    }

    [Fact]
    public void AnUnknownKindIsRefusedAndANullListThrows()
    {
        Assert.Throws<RadicleException>(() => ScriptSelection.Resolve(new[] { Row("a", (ScriptCandidateKind)7, string.Empty, 0) }));
        Assert.Throws<ArgumentNullException>(() => ScriptSelection.Resolve(null!));
    }
}

public class ScriptSetWrapperTests
{
    [Fact]
    public void ResolveReadsTheWinnersOfAnAssetHandle()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/SyntheticObject.pex", PexModelTests.SyntheticPex());
        using var assets = AssetResolver.Open(data, System.Array.Empty<string>());
        using var set = ScriptSet.Resolve(assets);
        Assert.Equal(new[] { "syntheticobject" }, set.Winners.Select(w => w.Name));
    }

    [Fact]
    public void AResolvedSetKeepsReadingAfterTheCallerDisposesItsAssetHandle()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        var pex = PexModelTests.SyntheticPex();
        temp.Write("Data/Scripts/SyntheticObject.pex", pex);
        var assets = AssetResolver.Open(data, System.Array.Empty<string>());
        using var set = ScriptSet.Resolve(assets);
        assets.Dispose();
        Assert.Equal(pex, set.Read(0));
        Assert.Equal(new[] { "syntheticobject" }, set.Winners.Select(w => w.Name));
    }

    [Fact]
    public void BuildNativeSurfaceSurvivesReentrantDisposeAfterAssetResolverIsDisposed()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/Probe.pex", PapyrusProbe.Compile());
        var assets = AssetResolver.Open(data, System.Array.Empty<string>());
        var set = ScriptSet.Resolve(assets);
        assets.Dispose();

        IEnumerable<string> DisposingScripts()
        {
            set.Dispose();
            yield return "Probe";
        }

        var surface = set.BuildNativeSurface(DisposingScripts(), new[] { "probe.hit" });
        Assert.Empty(surface.Unresolved);
        Assert.Equal(2, surface.Rows.Count);
        Assert.Throws<System.ObjectDisposedException>(() => set.Count);
    }

    [Fact]
    public void ResolveRefusesADisposedAssetHandle()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/SyntheticObject.pex", PexModelTests.SyntheticPex());
        var assets = AssetResolver.Open(data, System.Array.Empty<string>());
        assets.Dispose();
        Assert.Throws<System.ObjectDisposedException>(() => ScriptSet.Resolve(assets));
    }

    [Fact]
    public void BuildNativeSurfaceOfACodeFreeScriptHasNoRows()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/SyntheticObject.pex", PexModelTests.SyntheticPex());
        using var set = ScriptSet.Open(new[] { data }, System.Array.Empty<string>());
        var surface = set.BuildNativeSurface(new[] { "SyntheticObject", "Missing" }, new[] { "Game.GetPlayer" });
        Assert.Empty(surface.Rows);
    }

    [Fact]
    public void BuildNativeSurfaceListsEachCalledNativeAndMarksTheBoundOnes()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/Probe.pex", PapyrusProbe.Compile());
        using var set = ScriptSet.Open(new[] { data }, System.Array.Empty<string>());
        var surface = set.BuildNativeSurface(new[] { "Probe" }, new[] { "probe.hit" });
        Assert.Empty(surface.Unresolved);
        var rows = surface.Rows.OrderBy(row => row.Native.ToLowerInvariant()).ToArray();
        Assert.Equal(new[] { "hit", "wait" }, rows.Select(row => row.Native.ToLowerInvariant()));
        Assert.Equal(new[] { true, false }, rows.Select(row => row.BoundInHost));
        Assert.Equal(new[] { 1, 1 }, rows.Select(row => row.CallCount));
        Assert.All(rows, row => Assert.Equal("probe", row.DeclaringClass, ignoreCase: true));
        Assert.All(rows, row => Assert.Equal("probe", row.Script, ignoreCase: true));
    }

    [Fact]
    public void BuildNativeSurfaceReportsACallWithNoResolvedDeclaration()
    {
        using var temp = new TempDirectory();
        var data = System.IO.Path.Combine(temp.Path, "Data");
        temp.Write("Data/Scripts/SyntheticObject.pex", PexModelTests.SyntheticPex(withCode: true));
        using var set = ScriptSet.Open(new[] { data }, System.Array.Empty<string>());
        var surface = set.BuildNativeSurface(new[] { "SyntheticObject" }, System.Array.Empty<string>());
        Assert.Empty(surface.Rows);
        var text = Assert.Single(surface.Unresolved);
        Assert.Contains("no resolved declaration for ObjectReference.SyntheticObject", text);
    }

    [Fact]
    public void NormalizeIgnoresCaseAndSeparatorStyle()
    {
        Assert.Equal(ScriptNames.Normalize("Scripts/Foo.pex"), ScriptNames.Normalize("scripts\\FOO.PEX"));
    }
}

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
