using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum ArchiveFailurePolicy
{
    Fail = 0,
    Skip = 1,
}

public sealed record ScriptArchiveFailure(int ArchiveIndex, string Path, string Message);

public sealed record ScriptSetEntry(string Name, string Path, AssetOrigin Origin, string Container, int LoadIndex,
                                  ulong Size, int Replaced);

public sealed record NativeCallSite(string Script, string Function, int Instruction, bool IsStatic, string Target,
                                    string CalledFunction);

public sealed record NativeSurfaceRow(string Script, string DeclaringClass, string Native, int CallCount, bool BoundInHost);

public sealed record NativeSurface(IReadOnlyList<NativeSurfaceRow> Rows, IReadOnlyList<string> Unresolved);

public sealed record ScriptCensus(int Objects, IReadOnlyList<string> Unreadable, IReadOnlyList<NativeCallSite> Sites,
                                  int ScriptCalls, IReadOnlyList<string> Unresolved);

internal sealed class ScriptSetHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    private HandleUse? _assetsHold;

    public ScriptSetHandle(IntPtr handle, HandleUse? assetsHold = null) : base(ownsHandle: true)
    {
        _assetsHold = assetsHold;
        SetHandle(handle);
    }

    protected override bool ReleaseHandle()
    {
        try
        {
            RadicleNative.ScriptSetDestroy(handle);
        }
        finally
        {
            if (_assetsHold is { } hold)
            {
                _assetsHold = null;
                hold.Dispose();
            }
        }
        return true;
    }
}

internal sealed class NativeSurfaceHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public NativeSurfaceHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.NativeSurfaceDestroy(handle);
        return true;
    }
}

internal sealed class ScriptCensusHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public ScriptCensusHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.ScriptCensusDestroy(handle);
        return true;
    }
}

public sealed unsafe class ScriptSet : IDisposable
{
    private readonly ScriptSetHandle _handle;

    static ScriptSet() => RadicleLibrary.Register();

    private ScriptSet(IntPtr handle, HandleUse? assetsHold = null)
    {
        _handle = new ScriptSetHandle(handle, assetsHold);
        try
        {
            Failures = ReadFailures(_handle);
        }
        catch
        {
            Dispose();
            throw;
        }
    }

    public static ScriptSet Open(IEnumerable<string> roots, IEnumerable<string> archives,
                                 ArchiveFailurePolicy policy = ArchiveFailurePolicy.Fail)
    {
        ArgumentNullException.ThrowIfNull(roots);
        ArgumentNullException.ThrowIfNull(archives);
        if (policy != ArchiveFailurePolicy.Fail && policy != ArchiveFailurePolicy.Skip)
            throw new ArgumentOutOfRangeException(nameof(policy));
        using var strings = new NativeStrings();
        var rootPaths = roots.Select(strings.Add).ToArray();
        var archivePaths = archives.Select(strings.Add).ToArray();
        IntPtr handle;
        fixed (IntPtr* r = rootPaths)
        fixed (IntPtr* a = archivePaths)
            Call.Check(RadicleNative.ScriptSetOpen(r, (nuint)rootPaths.Length, a, (nuint)archivePaths.Length,
                                                   (ArchivePolicy)(int)policy, &handle));
        return new ScriptSet(handle);
    }

    public static ScriptSet Resolve(AssetResolver assets, IReadOnlyList<int>? rootLoadIndexes = null)
    {
        ArgumentNullException.ThrowIfNull(assets);
        var indexes = rootLoadIndexes?.ToArray() ?? Array.Empty<int>();
        var hold = assets.Use();
        IntPtr handle = IntPtr.Zero;
        try
        {
            fixed (int* i = indexes)
                Call.Check(RadicleNative.ScriptSetResolve(hold.Pointer, indexes.Length == 0 ? null : i, (nuint)indexes.Length, &handle));
        }
        catch
        {
            hold.Dispose();
            throw;
        }
        return new ScriptSet(handle, hold);
    }

    public IReadOnlyList<ScriptArchiveFailure> Failures { get; }

    public int Count
    {
        get
        {
            using var use = Use();
            return checked((int)RadicleNative.ScriptSetCount(use.Pointer));
        }
    }

    public ScriptSetEntry Winner(int index)
    {
        using var use = Use();
        ScriptSetWinner winner;
        Call.Check(RadicleNative.ScriptSetGet(use.Pointer, (nuint)index, &winner));
        var candidate = winner.Winner;
        return new ScriptSetEntry(Utf8.Read(winner.Name) ?? string.Empty, Utf8.Read(candidate.Path) ?? string.Empty,
                                candidate.Origin, Utf8.Read(candidate.Container) ?? string.Empty,
                                candidate.LoadIndex, candidate.Size, checked((int)winner.Replaced));
    }

    public IEnumerable<ScriptSetEntry> Winners => Enumerable.Range(0, Count).Select(Winner);

    public byte[] Read(int index)
    {
        using var use = Use();
        byte* bytes;
        nuint size;
        Call.Check(RadicleNative.ScriptSetRead(use.Pointer, (nuint)index, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public bool ParentChainValid(string objectName)
    {
        ArgumentNullException.ThrowIfNull(objectName);
        using var use = Use();
        int valid;
        Call.Check(RadicleNative.ScriptSetParentChainValid(use.Pointer, objectName, &valid));
        return valid != 0;
    }

    public ScriptCensus Census()
    {
        using var use = Use();
        IntPtr handle;
        Call.Check(RadicleNative.ScriptSetCensus(use.Pointer, &handle));
        using var census = new ScriptCensusHandle(handle);
        using var censusUse = new HandleUse(census, nameof(ScriptCensus));
        ScriptCensusTotals totals;
        Call.Check(RadicleNative.ScriptCensusTotalsGet(censusUse.Pointer, &totals));
        var unreadable = new string[checked((int)totals.UnreadableCount)];
        for (var i = 0; i < unreadable.Length; i++)
        {
            IntPtr text;
            Call.Check(RadicleNative.ScriptCensusUnreadable(censusUse.Pointer, (nuint)i, &text));
            unreadable[i] = Utf8.Read(text) ?? string.Empty;
        }
        var sites = new NativeCallSite[checked((int)totals.SiteCount)];
        for (var i = 0; i < sites.Length; i++)
        {
            ScriptCensusSite site;
            Call.Check(RadicleNative.ScriptCensusSiteGet(censusUse.Pointer, (nuint)i, &site));
            sites[i] = new NativeCallSite(Utf8.Read(site.Script) ?? string.Empty, Utf8.Read(site.Function) ?? string.Empty,
                                          checked((int)site.Instruction), site.IsStatic != 0,
                                          Utf8.Read(site.Target) ?? string.Empty,
                                          Utf8.Read(site.CalledFunction) ?? string.Empty);
        }
        var unresolved = new string[checked((int)totals.UnresolvedCount)];
        for (var i = 0; i < unresolved.Length; i++)
        {
            IntPtr text;
            Call.Check(RadicleNative.ScriptCensusUnresolved(censusUse.Pointer, (nuint)i, &text));
            unresolved[i] = Utf8.Read(text) ?? string.Empty;
        }
        return new ScriptCensus(checked((int)totals.ObjectCount), unreadable, sites,
                                checked((int)totals.ScriptCallCount), unresolved);
    }

    public NativeSurface BuildNativeSurface(IEnumerable<string> scripts, IEnumerable<string> boundNatives)
    {
        ArgumentNullException.ThrowIfNull(scripts);
        ArgumentNullException.ThrowIfNull(boundNatives);
        using var use = Use();
        using var strings = new NativeStrings();
        var scriptNames = scripts.Select(strings.Add).ToArray();
        var bound = boundNatives.Select(strings.Add).ToArray();
        IntPtr handle;
        fixed (IntPtr* s = scriptNames)
        fixed (IntPtr* b = bound)
            Call.Check(RadicleNative.ScriptNativeSurfaceBuild(use.Pointer, s, (nuint)scriptNames.Length, b, (nuint)bound.Length, &handle));
        using var surface = new NativeSurfaceHandle(handle);
        using var surfaceUse = new HandleUse(surface, nameof(NativeSurface));
        var rows = new NativeSurfaceRow[checked((int)RadicleNative.NativeSurfaceCount(surfaceUse.Pointer))];
        for (var i = 0; i < rows.Length; i++)
        {
            Native.NativeSurfaceRow row;
            Call.Check(RadicleNative.NativeSurfaceRowGet(surfaceUse.Pointer, (nuint)i, &row));
            rows[i] = new NativeSurfaceRow(Utf8.Read(row.Script) ?? string.Empty, Utf8.Read(row.DeclaringClass) ?? string.Empty,
                                           Utf8.Read(row.Native) ?? string.Empty, checked((int)row.CallCount), row.BoundInHost != 0);
        }
        var unresolved = new string[checked((int)RadicleNative.NativeSurfaceUnresolvedCount(surfaceUse.Pointer))];
        for (var i = 0; i < unresolved.Length; i++)
        {
            IntPtr text;
            Call.Check(RadicleNative.NativeSurfaceUnresolved(surfaceUse.Pointer, (nuint)i, &text));
            unresolved[i] = Utf8.Read(text) ?? string.Empty;
        }
        return new NativeSurface(rows, unresolved);
    }

    public void Dispose() => _handle.Dispose();

    private HandleUse Use() => new(_handle, nameof(ScriptSet));

    private static ScriptArchiveFailure[] ReadFailures(ScriptSetHandle handle)
    {
        using var use = new HandleUse(handle, nameof(ScriptSet));
        var failures = new ScriptArchiveFailure[checked((int)RadicleNative.ScriptSetFailureCount(use.Pointer))];
        for (var i = 0; i < failures.Length; i++)
        {
            ScriptSetFailureInfo failure;
            Call.Check(RadicleNative.ScriptSetFailure(use.Pointer, (nuint)i, &failure));
            failures[i] = new ScriptArchiveFailure(checked((int)failure.ArchiveIndex), Utf8.Read(failure.Path) ?? string.Empty,
                                                   Utf8.Read(failure.Message) ?? string.Empty);
        }
        return failures;
    }
}

public enum PapyrusDiagnosticSeverity
{
    Warning = 0,
    Error = 1,
}

public sealed record PapyrusDiagnostic(PapyrusDiagnosticSeverity Severity, string Code, int Line, int Column, string Message);

public sealed record PapyrusCompileResult(PexFile? Pex, IReadOnlyList<PapyrusDiagnostic> Diagnostics);

public sealed record PapyrusPathCompileResult(string Output, int Failed);

public static unsafe class PapyrusCompiler
{
    public static PapyrusCompileResult CompileSource(ReadOnlySpan<byte> source, string fileName, bool release = false,
        bool noDebugInfo = false, string? imports = null)
    {
        using var strings = new NativeStrings();
        var options = new Native.PapyrusCompileOptions
        {
            Release = release ? 1 : 0,
            NoDebugInfo = noDebugInfo ? 1 : 0,
            Imports = strings.Add(imports),
        };
        byte* empty = stackalloc byte[1];
        IntPtr handle = IntPtr.Zero;
        IntPtr* rows;
        nuint count;
        fixed (byte* pointer = source)
        {
            Call.Check(RadicleNative.PapyrusCompileSource(pointer == null ? empty : pointer, (nuint)source.Length, fileName,
                options, &handle, &rows, &count));
        }
        var diagnostics = Call.TakeStrings(rows, count).Select(ParseDiagnostic).ToArray();
        return new PapyrusCompileResult(handle == IntPtr.Zero ? null : PexFile.Snapshot(handle), diagnostics);
    }

    public static PapyrusPathCompileResult CompilePath(string source, string? outputPath = null, string? imports = null,
        bool release = false, bool noDebugInfo = false, string? flagFile = null, IEnumerable<string>? baseImports = null)
    {
        ArgumentNullException.ThrowIfNull(source);
        using var strings = new NativeStrings();
        var options = new Native.PapyrusCompilePathOptions
        {
            OutputPath = strings.Add(outputPath),
            Imports = strings.Add(imports),
            FlagFile = strings.Add(flagFile),
            Release = release ? 1 : 0,
            NoDebugInfo = noDebugInfo ? 1 : 0,
        };
        var roots = strings.AddAll(baseImports);
        int failed;
        byte* text = null;
        nuint size = 0;
        fixed (IntPtr* pointer = roots)
        {
            Call.Check(RadicleNative.PapyrusCompilePathCounted(source, &options, pointer, (nuint)roots.Length,
                &failed, &text, &size));
        }
        return new PapyrusPathCompileResult(Call.TakeText(text, size), failed);
    }

    public static string Decompile(PexFile pex, bool assembly = false)
    {
        using var use = pex.Use();
        byte* text = null;
        nuint size = 0;
        Call.Check(RadicleNative.PapyrusDecompile(use.Pointer, assembly ? 1 : 0, &text, &size));
        return Call.TakeText(text, size);
    }

    private static PapyrusDiagnostic ParseDiagnostic(string row)
    {
        var fields = row.Split('\t', 5);
        return new PapyrusDiagnostic(fields[0] == "error" ? PapyrusDiagnosticSeverity.Error : PapyrusDiagnosticSeverity.Warning,
            fields[1], int.Parse(fields[2], CultureInfo.InvariantCulture), int.Parse(fields[3], CultureInfo.InvariantCulture), fields[4]);
    }
}

public enum PexValueType : byte
{
    None = 0,
    Identifier = 1,
    String = 2,
    Integer = 3,
    Float = 4,
    Bool = 5,
}

public readonly record struct PexValue(PexValueType Type, int String, int Integer, float Real, bool Boolean);

public readonly record struct PexTypedName(int Name, int Type);

public sealed record PexInstruction(byte Opcode, int Line, IReadOnlyList<PexValue> Arguments);

public sealed record PexFunction(
    int State,
    int Name,
    int ReturnType,
    uint UserFlags,
    bool IsGlobal,
    bool IsNative,
    IReadOnlyList<PexTypedName> Parameters,
    IReadOnlyList<PexTypedName> Locals,
    IReadOnlyList<PexInstruction> Instructions);

public sealed record PexState(int Name, IReadOnlyList<int> Functions);

public sealed record PexVariable(int Name, int Type, uint UserFlags, bool IsConst, PexValue? DefaultValue);

public sealed record PexProperty(int Name, int Type, uint UserFlags, byte Flags, int AutoVarName, int ReadFunction, int WriteFunction);

public sealed record PexStruct(int Name, IReadOnlyList<PexVariable> Members);

public sealed record PexObjectCode(
    int AutoStateName,
    IReadOnlyList<PexState> States,
    IReadOnlyList<PexFunction> Functions,
    IReadOnlyList<PexVariable> Variables,
    IReadOnlyList<PexProperty> Properties,
    IReadOnlyList<PexStruct> Structs);

public sealed partial class PexFile
{
    public unsafe PexObjectCode ReadCode(int objectIndex)
    {
        using var use = Use();
        Native.PexObjectCode raw = default;
        Call.Check(Native.RadicleNative.PexObjectCodeGet(use.Pointer, (nuint)objectIndex, &raw));
        try
        {
            var values = (Native.PexValue*)raw.Values;
            var names = (Native.PexTypedName*)raw.TypedNames;
            var instructions = (Native.PexInstruction*)raw.Instructions;

            var functions = new PexFunction[(int)raw.FunctionCount];
            for (var index = 0; index < functions.Length; ++index)
            {
                var function = ((Native.PexFunction*)raw.Functions)[index];
                var code = new PexInstruction[(int)function.InstructionCount];
                for (var at = 0; at < code.Length; ++at)
                {
                    var instruction = instructions[(int)function.FirstInstruction + at];
                    var arguments = new PexValue[(int)instruction.ArgumentCount];
                    for (var argument = 0; argument < arguments.Length; ++argument)
                    {
                        arguments[argument] = Value(values[(int)instruction.FirstArgument + argument]);
                    }
                    code[at] = new PexInstruction(instruction.Opcode, instruction.Line, arguments);
                }
                functions[index] = new PexFunction(Index(function.State), Index(function.Name), Index(function.ReturnType),
                    function.UserFlags, function.IsGlobal != 0, function.IsNative != 0,
                    Names(names, function.FirstParameter, function.ParameterCount),
                    Names(names, function.FirstLocal, function.LocalCount), code);
            }

            var states = new PexState[(int)raw.StateCount];
            for (var index = 0; index < states.Length; ++index)
            {
                var state = ((Native.PexState*)raw.States)[index];
                states[index] = new PexState(Index(state.Name),
                    Enumerable.Range((int)state.FirstFunction, (int)state.FunctionCount).ToArray());
            }

            var properties = new PexProperty[(int)raw.PropertyCount];
            for (var index = 0; index < properties.Length; ++index)
            {
                var property = ((Native.PexProperty*)raw.Properties)[index];
                properties[index] = new PexProperty(Index(property.Name), Index(property.Type), property.UserFlags,
                    property.Flags, Index(property.AutoVarName), Index(property.ReadFunction), Index(property.WriteFunction));
            }

            var structs = new PexStruct[(int)raw.StructCount];
            for (var index = 0; index < structs.Length; ++index)
            {
                var row = ((Native.PexStruct*)raw.Structs)[index];
                structs[index] = new PexStruct(Index(row.Name),
                    Variables((Native.PexVariable*)raw.StructMembers, row.FirstMember, row.MemberCount));
            }

            return new PexObjectCode(Index(raw.AutoStateName), states, functions,
                Variables((Native.PexVariable*)raw.Variables, 0, raw.VariableCount), properties, structs);
        }
        finally
        {
            Native.RadicleNative.PexFreeObjectCode(&raw);
        }
    }

    internal static int Index(nuint value) => value == nuint.MaxValue ? -1 : checked((int)value);

    private static PexValue Value(Native.PexValue value) =>
        new((PexValueType)value.Type, Index(value.String), value.Integer, value.Real, value.Boolean != 0);

    private static unsafe PexTypedName[] Names(Native.PexTypedName* names, nuint first, nuint count)
    {
        var result = new PexTypedName[(int)count];
        for (var index = 0; index < result.Length; ++index)
        {
            var name = names[(int)first + index];
            result[index] = new PexTypedName(Index(name.Name), Index(name.Type));
        }
        return result;
    }

    private static unsafe PexVariable[] Variables(Native.PexVariable* rows, nuint first, nuint count)
    {
        var result = new PexVariable[(int)count];
        for (var index = 0; index < result.Length; ++index)
        {
            var row = rows[(int)first + index];
            result[index] = new PexVariable(Index(row.Name), Index(row.Type), row.UserFlags, row.IsConst != 0,
                row.HasDefault != 0 ? Value(row.DefaultValue) : null);
        }
        return result;
    }
}

public readonly record struct PexHeader(
    byte MajorVersion,
    byte MinorVersion,
    ushort GameId,
    long CompilationTime,
    int StringCount,
    int ObjectCount);

public readonly record struct PexObjectCounts(
    int StructCount,
    int VariableCount,
    int PropertyCount,
    int StateCount,
    int FunctionCount);

public sealed record PexObjectInfo(
    byte[] Name,
    byte[] ParentClassName,
    PexObjectCounts Counts);

public sealed partial class PexFile : IDisposable
{
    private readonly PexHandle _handle;

    private PexFile(IntPtr handle, PexHeader header, IReadOnlyList<PexObjectInfo> objects, IReadOnlyList<byte[]> stringTable)
    {
        _handle = new PexHandle(handle);
        Header = header;
        Objects = objects;
        StringTable = stringTable;
    }

    public PexHeader Header { get; }

    public IReadOnlyList<PexObjectInfo> Objects { get; }

    public IReadOnlyList<byte[]> StringTable { get; }

    public static unsafe string OpcodeName(byte opcode)
    {
        byte* name = null;
        nuint size = 0;
        Call.Check(RadicleNative.PexOpcodeName(opcode, &name, &size));
        return Call.TakeLatin1(name, size);
    }

    public static unsafe PexFile FromBytes(ReadOnlySpan<byte> bytes)
    {
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.PexParse(bytes.IsEmpty ? null : pointer, (nuint)bytes.Length, &handle));
        }
        return Snapshot(handle);
    }

    public static unsafe PexFile FromFile(string path)
    {
        IntPtr handle = IntPtr.Zero;
        Call.Check(RadicleNative.PexReadFile(path, &handle));
        return Snapshot(handle);
    }

    internal HandleUse Use() => new(_handle, nameof(PexFile));

    public unsafe byte[] ToBytes()
    {
        using var use = Use();
        byte* bytes = null;
        nuint size = 0;
        Call.Check(RadicleNative.PexWriteBytes(use.Pointer, &bytes, &size));
        return Call.TakeBytes(bytes, size);
    }

    public void Dispose() => _handle.Dispose();

    internal static unsafe PexFile Snapshot(IntPtr handle)
    {
        try
        {
            Native.PexHeader rawHeader = default;
            Call.Check(RadicleNative.PexGetHeader(handle, &rawHeader));
            var header = new PexHeader(rawHeader.MajorVersion, rawHeader.MinorVersion, rawHeader.GameId,
                rawHeader.CompilationTime, checked((int)rawHeader.StringCount), checked((int)rawHeader.ObjectCount));

            var objects = new List<PexObjectInfo>(header.ObjectCount);
            for (var index = 0; index < header.ObjectCount; ++index)
            {
                Native.PexObjectCounts rawCounts = default;
                Call.Check(RadicleNative.PexObjectGetCounts(handle, (nuint)index, &rawCounts));
                objects.Add(new PexObjectInfo(
                    ReadBytes(handle, index, NameKind.Object),
                    ReadBytes(handle, index, NameKind.ParentClass),
                    new PexObjectCounts(checked((int)rawCounts.StructCount), checked((int)rawCounts.VariableCount),
                        checked((int)rawCounts.PropertyCount), checked((int)rawCounts.StateCount),
                        checked((int)rawCounts.FunctionCount))));
            }

            var stringTable = new List<byte[]>(header.StringCount);
            for (var index = 0; index < header.StringCount; ++index)
            {
                stringTable.Add(ReadBytes(handle, index, NameKind.StringTableEntry));
            }

            return new PexFile(handle, header, objects, stringTable);
        }
        catch
        {
            RadicleNative.PexDestroy(handle);
            throw;
        }
    }

    private enum NameKind
    {
        Object,
        ParentClass,
        StringTableEntry,
    }

    private static unsafe byte[] ReadBytes(IntPtr handle, int index, NameKind kind)
    {
        byte* bytes = null;
        nuint size = 0;
        var status = kind switch
        {
            NameKind.Object => RadicleNative.PexObjectName(handle, (nuint)index, &bytes, &size),
            NameKind.ParentClass => RadicleNative.PexObjectParentName(handle, (nuint)index, &bytes, &size),
            _ => RadicleNative.PexStringTableEntry(handle, (nuint)index, &bytes, &size),
        };
        Call.Check(status);
        return Call.TakeBytes(bytes, size);
    }
}

public enum ScriptCandidateKind
{
    Archive = 0,
    Loose = 1,
}

public readonly record struct ScriptCandidateRow(string Name, ScriptCandidateKind Kind, string Container, int LoadIndex, long Size);

public sealed record ScriptWinnerRow(string Name, int CandidateIndex, int Replaced);

public static unsafe class ScriptNames
{
    static ScriptNames() => RadicleLibrary.Register();

    public static string Normalize(string relativePath)
    {
        ArgumentNullException.ThrowIfNull(relativePath);
        var input = Encoding.UTF8.GetBytes(relativePath.Replace('\\', '/'));
        byte* output = null;
        nuint size = 0;
        Status status;
        fixed (byte* bytes = input) status = RadicleNative.ScriptNormalizeName(bytes, (nuint)input.Length, &output, &size);
        if (status == Status.InvalidArgument)
            throw new ArgumentException($"Radicle refused the script name {relativePath}: {Utf8.Read(RadicleNative.LastError())}", nameof(relativePath));
        Call.Check(status);
        return Call.TakeText(output, size);
    }
}

public static unsafe class ScriptSelection
{
    static ScriptSelection() => RadicleLibrary.Register();

    public static IReadOnlyList<ScriptWinnerRow> Resolve(IReadOnlyList<ScriptCandidateRow> candidates)
    {
        ArgumentNullException.ThrowIfNull(candidates);
        var rows = new ScriptCandidate[candidates.Count];
        using var strings = new NativeStrings();
        for (var i = 0; i < rows.Length; i++)
        {
            var candidate = candidates[i];
            var name = candidate.Name ?? string.Empty;
            var container = candidate.Container ?? string.Empty;
            rows[i] = new ScriptCandidate
            {
                Name = strings.Add(name),
                NameSize = (nuint)Encoding.UTF8.GetByteCount(name),
                Kind = (byte)candidate.Kind,
                Container = strings.Add(container),
                ContainerSize = (nuint)Encoding.UTF8.GetByteCount(container),
                LoadIndex = candidate.LoadIndex,
                Size = (ulong)Math.Max(0, candidate.Size),
            };
        }
        ScriptWinner* winners = null;
        nuint count = 0;
        fixed (ScriptCandidate* pointer = rows)
            Call.Check(RadicleNative.ScriptResolve(pointer, (nuint)rows.Length, &winners, &count));
        try
        {
            var result = new ScriptWinnerRow[checked((int)count)];
            for (var i = 0; i < result.Length; i++)
            {
                var index = checked((int)winners[i].CandidateIndex);
                result[i] = new ScriptWinnerRow(candidates[index].Name ?? string.Empty, index, checked((int)winners[i].Replaced));
            }
            return result;
        }
        finally
        {
            if (winners != null) RadicleNative.ScriptFreeWinners(winners);
        }
    }
}

public static unsafe class PapyrusSourceSearch
{
    /// <summary>Returns the hits JSON; a set token stops the scan and the JSON reports Cancelled.</summary>
    public static string FindTextJson(IReadOnlyList<string> roots, string text, int limit = 0,
                                      CancellationToken cancellation = default)
    {
        ArgumentNullException.ThrowIfNull(roots);
        ArgumentNullException.ThrowIfNull(text);
        ArgumentOutOfRangeException.ThrowIfNegative(limit);
        using var strings = new NativeStrings();
        using var cancel = new CancelFlag(cancellation);
        var paths = strings.AddAll(roots);
        byte* bytes = null;
        nuint size = 0;
        fixed (IntPtr* p = paths)
            Call.Check(RadicleNative.PapyrusFindText(p, (nuint)paths.Length, text, (nuint)limit, cancel.Pointer, &bytes, &size));
        return Call.TakeText(bytes, size);
    }
}

public static unsafe class QuestScriptSource
{
    // Constraint: null means no readable source in importsDir or dataDir holds the script.
    public static string? Json(string scriptName, IReadOnlyList<string> pluginNames, string? dataDir = null,
                               string? importsDir = null)
    {
        ArgumentNullException.ThrowIfNull(scriptName);
        ArgumentNullException.ThrowIfNull(pluginNames);
        using var strings = new NativeStrings();
        var names = strings.AddAll(pluginNames);
        byte* bytes = null;
        nuint size = 0;
        Status status;
        fixed (IntPtr* p = names)
            status = RadicleNative.QuestScriptSourceJson(dataDir, p, (nuint)names.Length, scriptName, importsDir, &bytes, &size);
        return Call.Found(status) ? Call.TakeText(bytes, size) : null;
    }
}

public static unsafe class PapyrusWorkspaceSymbols
{
    public static string QueryFilteredJson(
        string query,
        string? kind = null,
        string? container = null,
        int limit = 0,
        string? imports = null,
        IReadOnlyList<string>? baseImports = null)
    {
        ArgumentNullException.ThrowIfNull(query);
        using var strings = new NativeStrings();
        var roots = (baseImports ?? Array.Empty<string>()).Select(r => strings.Add(r)).ToArray();
        var request = new PapyrusWorkspaceSymbolQuery
        {
            Query = strings.Add(query),
            Kind = kind is null ? IntPtr.Zero : strings.Add(kind),
            Container = container is null ? IntPtr.Zero : strings.Add(container),
            Limit = limit,
            Imports = imports is null ? IntPtr.Zero : strings.Add(imports),
            BaseImports = roots.Length == 0 ? IntPtr.Zero : (IntPtr)strings.AddArray(roots),
            BaseCount = (nuint)roots.Length,
        };
        byte* text = null;
        nuint size = 0;
        Call.Check(RadicleNative.PapyrusWorkspaceSymbolsFilteredJson(&request, &text, &size));
        return Encoding.UTF8.GetString(Call.TakeBytes(text, size));
    }
}
