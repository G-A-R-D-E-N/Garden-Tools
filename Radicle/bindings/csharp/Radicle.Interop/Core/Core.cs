using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.Marshalling;
using System.Text;
using System.Threading;
using Microsoft.Win32.SafeHandles;
using Radicle.Interop.Native;

namespace Radicle.Interop.Native
{
    public static unsafe partial class RadicleNative
    {
        static RadicleNative() => RadicleLibrary.Register();
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public unsafe delegate int RuntimeResolveAssetCallback(void* user, byte* path, byte** outBytes, nuint* outSize);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public unsafe delegate int RuntimeReadStorageCallback(void* user, byte* name, byte** outBytes, nuint* outSize);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public unsafe delegate int RuntimeWriteStorageCallback(void* user, byte* name, byte* bytes, nuint size);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public unsafe delegate int RuntimeHostCallCallback(void* user, byte* method, byte** arguments, nuint argumentCount,
        byte** outText, nuint* outSize);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    public unsafe delegate int RuntimeValueHostCallCallback(void* user, byte* method, byte* argsJson, nuint argsJsonSize,
        byte** outResultJson, nuint* outResultJsonSize, byte** outMutatedArgsJson, nuint* outMutatedArgsJsonSize);
}

namespace Radicle.Interop
{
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

    internal sealed unsafe class CancelFlag : IDisposable
    {
        private readonly int* _flag = (int*)NativeMemory.AllocZeroed(sizeof(int));
        private readonly CancellationTokenRegistration _registration;

        public CancelFlag(CancellationToken token) =>
            _registration = token.Register(static state => Volatile.Write(ref *(int*)(IntPtr)state!, 1), (IntPtr)_flag);

        public int* Pointer => _flag;

        public void Dispose()
        {
            _registration.Dispose();
            NativeMemory.Free(_flag);
        }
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

    internal abstract class OwnedHandle : SafeHandleZeroOrMinusOneIsInvalid
    {
        private readonly Action<IntPtr> _release;

        protected OwnedHandle(IntPtr handle, Action<IntPtr> release) : base(ownsHandle: true)
        {
            _release = release;
            SetHandle(handle);
        }

        protected override bool ReleaseHandle()
        {
            _release(handle);
            return true;
        }
    }

    internal abstract class ChildHandle<TOwner> : SafeHandleZeroOrMinusOneIsInvalid where TOwner : SafeHandle
    {
        protected readonly TOwner _owner;
        private readonly Action<IntPtr> _release;

        protected ChildHandle(IntPtr handle, TOwner owner, Action<IntPtr> release, string ownerName) : base(ownsHandle: true)
        {
            _release = release;
            var added = false;
            try { owner.DangerousAddRef(ref added); }
            catch
            {
                _release(handle);
                if (added) owner.DangerousRelease();
                throw;
            }
            if (!added)
            {
                _release(handle);
                throw new ObjectDisposedException(ownerName);
            }
            _owner = owner;
            SetHandle(handle);
        }

        protected override bool ReleaseHandle()
        {
            _release(handle);
            _owner.DangerousRelease();
            return true;
        }
    }

    internal sealed class EnvironmentHandle(IntPtr h) : OwnedHandle(h, RadicleNative.EnvDestroy);
    internal sealed class PluginHandle(IntPtr h) : OwnedHandle(h, RadicleNative.PluginDestroy);
    internal sealed class PexHandle(IntPtr h) : OwnedHandle(h, RadicleNative.PexDestroy);
    internal sealed class SeqHandle(IntPtr h) : OwnedHandle(h, RadicleNative.SeqDestroy);
    internal sealed class StringsHandle(IntPtr h) : OwnedHandle(h, RadicleNative.StringsDestroy);
    internal sealed class Bk2ContainerHandle(IntPtr h) : OwnedHandle(h, RadicleNative.Bk2ContainerDestroy);
    internal sealed class Bk2DecoderHandle(IntPtr h) : OwnedHandle(h, RadicleNative.Bk2DecoderDestroy);
    internal sealed class AssetsHandle(IntPtr h) : OwnedHandle(h, RadicleNative.AssetsDestroy);
    internal sealed class RuntimeHandle(IntPtr h) : OwnedHandle(h, RadicleNative.RuntimeClose);
    internal sealed class MaterialFileHandle(IntPtr h) : OwnedHandle(h, RadicleNative.MaterialFileDestroy);
    internal sealed class NifAnimHandle(IntPtr h) : OwnedHandle(h, RadicleNative.NifAnimDestroy);
    internal sealed class TriMorphHandle(IntPtr h) : OwnedHandle(h, RadicleNative.TriFree);
    internal sealed class CollisionNamesHandle(IntPtr h) : OwnedHandle(h, RadicleNative.CollisionNamesDestroy);
    internal sealed class GameIniHandle(IntPtr h) : OwnedHandle(h, RadicleNative.IniFree);
    internal sealed class EngineDefaultsHandle(IntPtr h) : OwnedHandle(h, RadicleNative.ExeSettingsFree);

    internal sealed class Ba2Handle(IntPtr h, bool owned)
        : OwnedHandle(h, owned ? RadicleNative.Ba2Close : static _ => { });

    internal sealed class MovieHandle : ChildHandle<RuntimeHandle>
    {
        public MovieHandle(IntPtr handle, RuntimeHandle owner) : this(handle, owner, RadicleNative.MovieClose) { }
        internal MovieHandle(IntPtr handle, RuntimeHandle owner, Action<IntPtr> close)
            : base(handle, owner, close, nameof(Runtime)) { }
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

    internal sealed class PapyrusLifecycleHandle : ChildHandle<PapyrusRuntimeHandle>
    {
        public PapyrusLifecycleHandle(IntPtr handle, PapyrusRuntimeHandle owner)
            : this(handle, owner, RadicleNative.PapyrusLifecycleDestroy) { }
        internal PapyrusLifecycleHandle(IntPtr handle, PapyrusRuntimeHandle owner, Action<IntPtr> destroy)
            : base(handle, owner, destroy, nameof(PapyrusRuntime)) { }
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

        public static string TakeText(IntPtr text)
        {
            try { return Utf8.Read(text) ?? string.Empty; }
            finally { if (text != IntPtr.Zero) RadicleNative.FreeText(text); }
        }

        public static string TakeLatin1(byte* text, nuint size) => Encoding.Latin1.GetString(TakeBytes(text, size));

        public static T[] TakeArray<T>(T* values, nuint count, delegate*<T*, void> free) where T : unmanaged
        {
            try
            {
                var result = new T[checked((int)count)];
                if (count != 0) new ReadOnlySpan<T>(values, result.Length).CopyTo(result);
                return result;
            }
            finally { if (values != null) free(values); }
        }

        public static float[] TakeFloats(float* values, nuint count) => TakeArray(values, count, &RadicleNative.FreeFloats);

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

        public static ushort[] TakeTriangles(ushort* values, nuint count) => TakeArray(values, count, &RadicleNative.FreeTriangles);

        public static short[] TakeIndices(short* values, nuint count) => TakeArray(values, count, &RadicleNative.HkxFreeIndices);

        public static uint[] TakeNodeRefs(uint* values, nuint count) => TakeArray(values, count, &RadicleNative.FreeNodeRefs);

        public static T[] Copy<T>(IntPtr items, nuint count) where T : unmanaged
        {
            var result = new T[checked((int)count)];
            if (count != 0) new ReadOnlySpan<T>((void*)items, result.Length).CopyTo(result);
            return result;
        }
    }

    /// <summary>Invariant: Fallout4.ini, then Fallout4Prefs.ini, then Fallout4Custom.ini; a later file wins, a missing file is skipped, names ignore case.</summary>
    public sealed class GameIni : IDisposable
    {
        private readonly GameIniHandle _handle;

        private GameIni(IntPtr handle) => _handle = new GameIniHandle(handle);

        public static unsafe GameIni Create()
        {
            IntPtr handle;
            Call.Check(RadicleNative.IniCreate(&handle));
            return new GameIni(handle);
        }

        public static unsafe GameIni Parse(string text)
        {
            ArgumentNullException.ThrowIfNull(text);
            IntPtr handle;
            Call.Check(RadicleNative.IniParseText(text, (nuint)Encoding.UTF8.GetByteCount(text), &handle));
            return new GameIni(handle);
        }

        public static unsafe GameIni Load(string configDirectory)
        {
            ArgumentException.ThrowIfNullOrEmpty(configDirectory);
            IntPtr handle;
            Call.Check(RadicleNative.IniLoadFo4Cascade(configDirectory, &handle));
            return new GameIni(handle);
        }

        public unsafe void Merge(string text)
        {
            ArgumentNullException.ThrowIfNull(text);
            using var use = new HandleUse(_handle, nameof(GameIni));
            Call.Check(RadicleNative.IniMergeText(use.Pointer, text, (nuint)Encoding.UTF8.GetByteCount(text)));
        }

        public unsafe void LoadFile(string path)
        {
            ArgumentException.ThrowIfNullOrEmpty(path);
            using var use = new HandleUse(_handle, nameof(GameIni));
            Call.Check(RadicleNative.IniLoadFile(use.Pointer, path));
        }

        public unsafe string? Get(string section, string key)
        {
            ArgumentNullException.ThrowIfNull(section);
            ArgumentNullException.ThrowIfNull(key);
            using var use = new HandleUse(_handle, nameof(GameIni));
            IntPtr value;
            return Call.Found(RadicleNative.IniGetString(use.Pointer, section, key, &value)) ? Utf8.Read(value) : null;
        }

        public unsafe long? GetInt(string section, string key)
        {
            ArgumentNullException.ThrowIfNull(section);
            ArgumentNullException.ThrowIfNull(key);
            using var use = new HandleUse(_handle, nameof(GameIni));
            long value;
            return Call.Found(RadicleNative.IniGetInt(use.Pointer, section, key, &value)) ? value : null;
        }

        public unsafe double? GetFloat(string section, string key)
        {
            ArgumentNullException.ThrowIfNull(section);
            ArgumentNullException.ThrowIfNull(key);
            using var use = new HandleUse(_handle, nameof(GameIni));
            double value;
            return Call.Found(RadicleNative.IniGetFloat(use.Pointer, section, key, &value)) ? value : null;
        }

        public unsafe bool? GetBool(string section, string key)
        {
            ArgumentNullException.ThrowIfNull(section);
            ArgumentNullException.ThrowIfNull(key);
            using var use = new HandleUse(_handle, nameof(GameIni));
            int value;
            return Call.Found(RadicleNative.IniGetBool(use.Pointer, section, key, &value)) ? value != 0 : null;
        }

        public unsafe int SectionCount
        {
            get
            {
                using var use = new HandleUse(_handle, nameof(GameIni));
                nuint count;
                Call.Check(RadicleNative.IniSectionCount(use.Pointer, &count));
                return checked((int)count);
            }
        }

        public unsafe int EntryCount
        {
            get
            {
                using var use = new HandleUse(_handle, nameof(GameIni));
                nuint count;
                Call.Check(RadicleNative.IniEntryCount(use.Pointer, &count));
                return checked((int)count);
            }
        }

        public void Dispose() => _handle.Dispose();
    }

    public readonly record struct EngineSetting(ExeSettingType Type, double Number, string Text);

    /// <summary>Invariant: engine defaults from the game executable only; INI and GMST overrides are not applied.</summary>
    public sealed class EngineDefaults : IDisposable
    {
        private readonly EngineDefaultsHandle _handle;

        private EngineDefaults(IntPtr handle) => _handle = new EngineDefaultsHandle(handle);

        public static unsafe EngineDefaults? Load(string executablePath)
        {
            ArgumentException.ThrowIfNullOrEmpty(executablePath);
            IntPtr handle;
            return Call.Found(RadicleNative.ExeSettingsLoad(executablePath, &handle)) ? new EngineDefaults(handle) : null;
        }

        /// <summary>INI settings are named "key:Section".</summary>
        public unsafe EngineSetting? Get(string name)
        {
            ArgumentNullException.ThrowIfNull(name);
            using var use = new HandleUse(_handle, nameof(EngineDefaults));
            ExeSettingType type;
            double number;
            IntPtr text;
            return Call.Found(RadicleNative.ExeSettingsGet(use.Pointer, name, &type, &number, &text))
                ? new EngineSetting(type, number, Utf8.Read(text) ?? string.Empty)
                : null;
        }

        public void Dispose() => _handle.Dispose();
    }

    public static unsafe class OfficialPolicy
    {
        public static bool IsOfficialPluginName(string name) { ArgumentNullException.ThrowIfNull(name); return RadicleNative.PolicyIsOfficialPluginName(name) != 0; }
        public static bool IsOfficialMasterPluginName(string name) { ArgumentNullException.ThrowIfNull(name); return RadicleNative.PolicyIsOfficialMasterPluginName(name) != 0; }
        public static bool IsCreationClubPluginName(string name) { ArgumentNullException.ThrowIfNull(name); return RadicleNative.PolicyIsCreationClubPluginName(name) != 0; }
        public static bool IsOfficialArchiveName(string name) { ArgumentNullException.ThrowIfNull(name); return RadicleNative.PolicyIsOfficialArchiveName(name) != 0; }
        public static bool IsCreationClubArchiveName(string name) { ArgumentNullException.ThrowIfNull(name); return RadicleNative.PolicyIsCreationClubArchiveName(name) != 0; }

        public static IReadOnlyList<string> OfficialMasterPlugins(bool includeAe = false)
        {
            IntPtr* items = null;
            nuint count = 0;
            Call.Check(RadicleNative.PolicyOfficialMasterPlugins(includeAe ? 1 : 0, &items, &count));
            return Call.TakeStrings(items, count);
        }

        public static IReadOnlyList<string> OfficialArchiveStems(bool includeAe = false)
        {
            IntPtr* items = null;
            nuint count = 0;
            Call.Check(RadicleNative.PolicyOfficialArchiveStems(includeAe ? 1 : 0, &items, &count));
            return Call.TakeStrings(items, count);
        }
    }

    public static unsafe class Fomod
    {
        public static string ReadFolderJson(string modFolder)
        {
            ArgumentNullException.ThrowIfNull(modFolder);
            IntPtr json = IntPtr.Zero;
            Call.Check(RadicleNative.FomodReadFolderJson(modFolder, &json));
            return TakeFomodString(json);
        }

        public static string ValidateJson(string modFolder, string? documentJson = null)
        {
            ArgumentNullException.ThrowIfNull(modFolder);
            IntPtr json = IntPtr.Zero;
            Call.Check(RadicleNative.FomodValidateJson(modFolder, documentJson, &json));
            return TakeFomodString(json);
        }

        public static string WriteFolderJson(string modFolder, string documentJson, bool dryRun = false)
        {
            ArgumentNullException.ThrowIfNull(modFolder);
            ArgumentNullException.ThrowIfNull(documentJson);
            IntPtr json = IntPtr.Zero;
            Call.Check(RadicleNative.FomodWriteFolderJson(modFolder, documentJson, dryRun ? 1 : 0, &json));
            return TakeFomodString(json);
        }

        public static string ListDirectoryJson(string modFolder, string? relativePath = null)
        {
            ArgumentNullException.ThrowIfNull(modFolder);
            IntPtr json = IntPtr.Zero;
            Call.Check(RadicleNative.FomodListDirectoryJson(modFolder, relativePath, &json));
            return TakeFomodString(json);
        }

        private static string TakeFomodString(IntPtr text)
        {
            try { return Utf8.Read(text) ?? string.Empty; }
            finally { if (text != IntPtr.Zero) RadicleNative.FomodStringFree(text); }
        }
    }

    public readonly record struct EditorSchemaFlagEntry(uint Bit, string Label, string? ShortLabel, string? Help, bool Locked);

    public readonly record struct EditorSchemaEnumEntry(uint Value, string Label);

    public static unsafe class EditorSchemas
    {
        public static IReadOnlyList<EditorSchemaFlagEntry>? FlagTable(string tableName)
        {
            ArgumentNullException.ThrowIfNull(tableName);
            SchemaFlagEntry* rows = null;
            nuint count = 0;
            if (!Call.Found(RadicleNative.SchemaFlagTable(tableName, &rows, &count))) return null;
            var result = new EditorSchemaFlagEntry[checked((int)count)];
            for (var i = 0; i < result.Length; ++i)
            {
                var row = rows[i];
                result[i] = new EditorSchemaFlagEntry(row.Bit, Utf8.Read(row.Label) ?? string.Empty, Utf8.Read(row.ShortLabel), Utf8.Read(row.Help), row.Locked != 0);
            }
            return result;
        }

        public static IReadOnlyList<EditorSchemaEnumEntry>? EnumTable(string tableName)
        {
            ArgumentNullException.ThrowIfNull(tableName);
            SchemaEnumEntry* rows = null;
            nuint count = 0;
            if (!Call.Found(RadicleNative.SchemaEnumTable(tableName, &rows, &count))) return null;
            var result = new EditorSchemaEnumEntry[checked((int)count)];
            for (var i = 0; i < result.Length; ++i)
                result[i] = new EditorSchemaEnumEntry(rows[i].Value, Utf8.Read(rows[i].Label) ?? string.Empty);
            return result;
        }

        public static IReadOnlyList<string>? StringEnumTable(string tableName)
        {
            ArgumentNullException.ThrowIfNull(tableName);
            IntPtr* values = null;
            nuint count = 0;
            if (!Call.Found(RadicleNative.SchemaStringEnumTable(tableName, &values, &count))) return null;
            var result = new string[checked((int)count)];
            for (var i = 0; i < result.Length; ++i)
                result[i] = Utf8.Read(values[i]) ?? string.Empty;
            return result;
        }

        public static string TablesJson()
        {
            IntPtr json = IntPtr.Zero;
            Call.Check(RadicleNative.SchemaTablesJson(&json));
            return Utf8.Read(json) ?? string.Empty;
        }
    }
}
