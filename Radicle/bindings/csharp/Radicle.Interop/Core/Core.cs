using System;
using System.Collections.Generic;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.Marshalling;
using System.Text;
using Microsoft.Win32.SafeHandles;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed class RadicleException : InvalidOperationException
{
    public RadicleException(Status status, string message) : base(message) => Status = status;

    public Status Status { get; }
}

public sealed class RadicleAbiMismatchException : InvalidOperationException
{
    public RadicleAbiMismatchException(string message) : base(message) { }
}

public static class RadicleLibrary
{
    private static readonly object Gate = new();
    private static string? _path;
    private static IntPtr _handle;

    static RadicleLibrary() => NativeLibrary.SetDllImportResolver(typeof(RadicleNative).Assembly, Resolve);

    public static void SetPath(string path)
    {
        lock (Gate)
        {
            if (_handle != IntPtr.Zero && path != _path)
                throw new InvalidOperationException("The native radicle library is already loaded; set its path before the first call.");
            _path = path;
        }
    }

    internal static void Register() { }

    public static uint AbiVersion => RadicleNative.CompiledAbiVersion;

    public static uint LoadedAbiVersion => RadicleNative.AbiVersion();

    private static IntPtr Resolve(string name, Assembly assembly, DllImportSearchPath? searchPath)
    {
        if (name != RadicleNative.Library) return IntPtr.Zero;
        lock (Gate)
        {
            if (_handle != IntPtr.Zero) return _handle;
            var path = _path ?? Environment.GetEnvironmentVariable("RADICLE_NATIVE_PATH");
            IntPtr handle;
            if (string.IsNullOrEmpty(path))
            {
                if (!NativeLibrary.TryLoad(name, assembly, searchPath, out handle)) return IntPtr.Zero;
            }
            else handle = NativeLibrary.Load(path);
            try { VerifyAbi(handle, RadicleNative.CompiledAbiMajor, RadicleNative.CompiledAbiMinor, string.IsNullOrEmpty(path) ? name : path); }
            catch
            {
                NativeLibrary.Free(handle);
                throw;
            }
            _path ??= path;
            _handle = handle;
            return _handle;
        }
    }

    private static unsafe void VerifyAbi(IntPtr library, uint expectedMajor, uint expectedMinor, string description)
    {
        if (!NativeLibrary.TryGetExport(library, "radicle_abi_major", out var majorExport) ||
            !NativeLibrary.TryGetExport(library, "radicle_abi_minor", out var minorExport))
        {
            if (NativeLibrary.TryGetExport(library, "radicle_abi_version", out var legacyExport))
                throw new RadicleAbiMismatchException(
                    $"{description} reports legacy Radicle ABI {((delegate* unmanaged[Cdecl]<uint>)legacyExport)()}, which predates MAJOR.MINOR; " +
                    "use a build from the same commit as these bindings.");
            throw new RadicleAbiMismatchException($"{description} does not export radicle_abi_major and radicle_abi_minor, so it is not a Radicle library.");
        }
        var loadedMajor = ((delegate* unmanaged[Cdecl]<uint>)majorExport)();
        var loadedMinor = ((delegate* unmanaged[Cdecl]<uint>)minorExport)();
        if (loadedMajor != expectedMajor || loadedMinor < expectedMinor)
            throw new RadicleAbiMismatchException(
                $"{description} reports Radicle ABI {loadedMajor}.{loadedMinor}, but Radicle.Interop was generated for ABI {expectedMajor}.{expectedMinor} " +
                $"(the major must match and the minor must be at least {expectedMinor}). " +
                "Use a Radicle build from the same commit as these bindings.");
    }
}

public readonly record struct FormKey(string Plugin, uint LocalId)
{
    public static FormKey? FromNative(Native.FormKey key) =>
        key.Plugin == IntPtr.Zero ? null : new FormKey(Utf8.Read(key.Plugin)!, key.LocalId);

    public static FormKey Required(Native.FormKey key, string what) =>
        FromNative(key) ?? throw new InvalidOperationException($"Radicle returned a null plugin for {what}.");

    public bool Equals(FormKey other) =>
        LocalId == other.LocalId && string.Equals(Plugin, other.Plugin, StringComparison.OrdinalIgnoreCase);

    public override int GetHashCode() => HashCode.Combine(LocalId, Plugin is null ? 0 : StringComparer.OrdinalIgnoreCase.GetHashCode(Plugin));

    public override string ToString() => $"{LocalId:X6}:{Plugin}";
}

internal static class Utf8
{
    public static string? Read(IntPtr text) => text == IntPtr.Zero ? null : Marshal.PtrToStringUTF8(text);

    public static unsafe byte[] Raw(IntPtr text, nuint size)
    {
        var bytes = new byte[checked((int)size)];
        if (size != 0) new ReadOnlySpan<byte>((void*)text, bytes.Length).CopyTo(bytes);
        return bytes;
    }
}

[CustomMarshaller(typeof(string), MarshalMode.ManagedToUnmanagedIn, typeof(Utf8NoNulMarshaler))]
internal static unsafe class Utf8NoNulMarshaler
{
    public static IntPtr Allocate(string text)
    {
        if (text.Contains('\0')) throw new ArgumentException("A string argument cannot hold an embedded NUL.");
        return Marshal.StringToCoTaskMemUTF8(text);
    }

    public static byte* ConvertToUnmanaged(string? managed) =>
        managed is null ? null : (byte*)Allocate(managed);

    public static void Free(byte* unmanaged) => Marshal.FreeCoTaskMem((IntPtr)unmanaged);
}

internal sealed class NativeStrings : IDisposable
{
    private readonly List<IntPtr> _owned = new();

    public IntPtr Add(string? text)
    {
        if (text is null) return IntPtr.Zero;
        var pointer = Utf8NoNulMarshaler.Allocate(text);
        _owned.Add(pointer);
        return pointer;
    }

    public unsafe IntPtr AddArray<T>(T[] items) where T : unmanaged => AddArray<T>(items.AsSpan());

    internal static unsafe int ArrayByteCount<T>(int count) where T : unmanaged => checked(count * sizeof(T));

    public unsafe IntPtr AddArray<T>(ReadOnlySpan<T> items) where T : unmanaged
    {
        if (items.IsEmpty) return IntPtr.Zero;
        var pointer = Marshal.AllocCoTaskMem(ArrayByteCount<T>(items.Length));
        _owned.Add(pointer);
        items.CopyTo(new Span<T>((void*)pointer, items.Length));
        return pointer;
    }

    public IntPtr[] AddAll(IEnumerable<string>? texts) => (texts ?? Array.Empty<string>()).Select(Add).ToArray();

    public Native.FormKey Key(FormKey? key) =>
        key is { } value ? new Native.FormKey { Plugin = Add(value.Plugin), LocalId = value.LocalId } : default;

    public void Dispose()
    {
        foreach (var pointer in _owned) Marshal.FreeCoTaskMem(pointer);
        _owned.Clear();
    }
}

internal sealed class EnvironmentHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public EnvironmentHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.EnvDestroy(handle);
        return true;
    }
}

internal sealed class PluginHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public PluginHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.PluginDestroy(handle);
        return true;
    }
}

internal sealed class PexHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public PexHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.PexDestroy(handle);
        return true;
    }
}

internal sealed class SeqHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public SeqHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.SeqDestroy(handle);
        return true;
    }
}

internal sealed class StringsHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public StringsHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.StringsDestroy(handle);
        return true;
    }
}

internal sealed class Bk2ContainerHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public Bk2ContainerHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.Bk2ContainerDestroy(handle);
        return true;
    }
}

internal sealed class Bk2DecoderHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public Bk2DecoderHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.Bk2DecoderDestroy(handle);
        return true;
    }
}

internal sealed class AssetsHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public AssetsHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.AssetsDestroy(handle);
        return true;
    }
}

internal sealed class Ba2Handle : SafeHandleZeroOrMinusOneIsInvalid
{
    private readonly bool _owned;

    public Ba2Handle(IntPtr handle, bool owned) : base(ownsHandle: true)
    {
        _owned = owned;
        SetHandle(handle);
    }

    protected override bool ReleaseHandle()
    {
        if (_owned) RadicleNative.Ba2Close(handle);
        return true;
    }
}

internal sealed class RuntimeHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public RuntimeHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.RuntimeClose(handle);
        return true;
    }
}

internal sealed class MovieHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    private readonly RuntimeHandle _owner;
    private readonly Action<IntPtr> _close;

    public MovieHandle(IntPtr handle, RuntimeHandle owner) : this(handle, owner, RadicleNative.MovieClose) { }

    internal MovieHandle(IntPtr handle, RuntimeHandle owner, Action<IntPtr> close) : base(ownsHandle: true)
    {
        _close = close;
        var added = false;
        try { owner.DangerousAddRef(ref added); }
        catch
        {
            _close(handle);
            if (added) owner.DangerousRelease();
            throw;
        }
        if (!added)
        {
            _close(handle);
            throw new ObjectDisposedException(nameof(Runtime));
        }
        _owner = owner;
        SetHandle(handle);
    }

    protected override bool ReleaseHandle()
    {
        _close(handle);
        _owner.DangerousRelease();
        return true;
    }
}

internal sealed class PapyrusRuntimeHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public Action? AfterRelease;

    public PapyrusRuntimeHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.PapyrusRuntimeDestroy(handle);
        AfterRelease?.Invoke();
        return true;
    }
}

internal sealed class PapyrusLifecycleHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    private readonly PapyrusRuntimeHandle _owner;
    private readonly Action<IntPtr> _destroy;

    public PapyrusLifecycleHandle(IntPtr handle, PapyrusRuntimeHandle owner) : this(handle, owner, RadicleNative.PapyrusLifecycleDestroy) { }

    internal PapyrusLifecycleHandle(IntPtr handle, PapyrusRuntimeHandle owner, Action<IntPtr> destroy) : base(ownsHandle: true)
    {
        _destroy = destroy;
        var added = false;
        try { owner.DangerousAddRef(ref added); }
        catch
        {
            _destroy(handle);
            if (added) owner.DangerousRelease();
            throw;
        }
        if (!added)
        {
            _destroy(handle);
            throw new ObjectDisposedException(nameof(PapyrusRuntime));
        }
        _owner = owner;
        SetHandle(handle);
    }

    protected override bool ReleaseHandle()
    {
        _destroy(handle);
        _owner.DangerousRelease();
        return true;
    }
}

internal sealed class MaterialFileHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public MaterialFileHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.MaterialFileDestroy(handle);
        return true;
    }
}

internal sealed class NifAnimHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public NifAnimHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.NifAnimDestroy(handle);
        return true;
    }
}

internal sealed class TriMorphHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public TriMorphHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.TriFree(handle);
        return true;
    }
}

internal sealed class CollisionNamesHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public CollisionNamesHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.CollisionNamesDestroy(handle);
        return true;
    }
}

internal readonly struct HandleUse : IDisposable
{
    private readonly SafeHandle _handle;

    public HandleUse(SafeHandle handle, string name)
    {
        var added = false;
        handle.DangerousAddRef(ref added);
        if (!added) throw new ObjectDisposedException(name);
        _handle = handle;
    }

    public IntPtr Pointer => _handle.DangerousGetHandle();

    public void Dispose() => _handle?.DangerousRelease();
}

internal static unsafe class Call
{
    public static void Check(Status status)
    {
        if (status == Status.Ok) return;
        throw new RadicleException(status, Utf8.Read(RadicleNative.LastError()) ?? status.ToString());
    }

    public static void ThrowGetterError() =>
        throw new RadicleException(Status.InternalError, Utf8.Read(RadicleNative.LastError()) ?? "lifecycle getter failed");

    public static bool Found(Status status)
    {
        if (status == Status.NotFound) return false;
        Check(status);
        return true;
    }

    public static IntPtr[] TakeRecords(IntPtr* items, nuint count)
    {
        try
        {
            var result = new IntPtr[checked((int)count)];
            for (var i = 0; i < result.Length; ++i) result[i] = items[i];
            return result;
        }
        finally { if (items != null) RadicleNative.FreeRecordArray(items); }
    }

    public static string[] TakeStrings(IntPtr* items, nuint count)
    {
        try
        {
            var result = new string[checked((int)count)];
            for (var i = 0; i < result.Length; ++i) result[i] = Utf8.Read(items[i]) ?? string.Empty;
            return result;
        }
        finally { if (items != null) RadicleNative.FreeStringArray(items, count); }
    }

    public static byte[] TakeBytes(byte* bytes, nuint size)
    {
        try { return Utf8.Raw((IntPtr)bytes, size); }
        finally { if (bytes != null) RadicleNative.FreeBytes(bytes); }
    }

    public static string TakeText(byte* text, nuint size) => Encoding.UTF8.GetString(TakeBytes(text, size));

    public static string TakeLatin1(byte* text, nuint size) => Encoding.Latin1.GetString(TakeBytes(text, size));

    public static float[] TakeFloats(float* values, nuint count)
    {
        try
        {
            var result = new float[checked((int)count)];
            if (count != 0) new ReadOnlySpan<float>(values, result.Length).CopyTo(result);
            return result;
        }
        finally { if (values != null) RadicleNative.FreeFloats(values); }
    }

    public delegate Status FloatReader(IntPtr handle, nuint index, float** values, nuint* count);

    public static float[] ReadFloats(IntPtr handle, nuint index, FloatReader reader)
    {
        float* values = null;
        nuint count = 0;
        Check(reader(handle, index, &values, &count));
        return TakeFloats(values, count);
    }

    public static T[] Reinterpret<T>(float[] values) where T : unmanaged => Reinterpret<T>(values.AsSpan());

    public static T[] Reinterpret<T>(ReadOnlySpan<float> values) where T : unmanaged => MemoryMarshal.Cast<float, T>(values).ToArray();

    public static ushort[] TakeTriangles(ushort* values, nuint count)
    {
        try
        {
            var result = new ushort[checked((int)count)];
            if (count != 0) new ReadOnlySpan<ushort>(values, result.Length).CopyTo(result);
            return result;
        }
        finally { if (values != null) RadicleNative.FreeTriangles(values); }
    }

    public static short[] TakeIndices(short* values, nuint count)
    {
        try
        {
            var result = new short[checked((int)count)];
            if (count != 0) new ReadOnlySpan<short>(values, result.Length).CopyTo(result);
            return result;
        }
        finally { if (values != null) RadicleNative.HkxFreeIndices(values); }
    }

    public static uint[] TakeNodeRefs(uint* values, nuint count)
    {
        try
        {
            var result = new uint[checked((int)count)];
            if (count != 0) new ReadOnlySpan<uint>(values, result.Length).CopyTo(result);
            return result;
        }
        finally { if (values != null) RadicleNative.FreeNodeRefs(values); }
    }
    public static T[] Copy<T>(IntPtr items, nuint count) where T : unmanaged
    {
        var result = new T[checked((int)count)];
        if (count != 0) new ReadOnlySpan<T>((void*)items, result.Length).CopyTo(result);
        return result;
    }
}
