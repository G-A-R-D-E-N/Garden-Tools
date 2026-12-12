using System;
using System.Runtime.InteropServices;

namespace Radicle.Interop.Native;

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