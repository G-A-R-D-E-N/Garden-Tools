using System;
using Microsoft.Win32.SafeHandles;
using Radicle.Interop.Native;

namespace Radicle.Interop;

/// <summary>Invariant: Fallout4.ini, then Fallout4Prefs.ini, then Fallout4Custom.ini; a later file wins, a missing file is skipped, names ignore case.</summary>
public sealed class GameIni : IDisposable
{
    private readonly GameIniHandle _handle;

    private GameIni(IntPtr handle) => _handle = new GameIniHandle(handle);

    public static unsafe GameIni Load(string configDirectory)
    {
        ArgumentException.ThrowIfNullOrEmpty(configDirectory);
        IntPtr handle;
        Call.Check(RadicleNative.IniLoadFo4Cascade(configDirectory, &handle));
        return new GameIni(handle);
    }

    public unsafe string? Get(string section, string key)
    {
        ArgumentNullException.ThrowIfNull(section);
        ArgumentNullException.ThrowIfNull(key);
        var added = false;
        try
        {
            _handle.DangerousAddRef(ref added);
            IntPtr value;
            return Call.Found(RadicleNative.IniGetString(_handle.DangerousGetHandle(), section, key, &value))
                ? Utf8.Read(value)
                : null;
        }
        finally { if (added) _handle.DangerousRelease(); }
    }

    public void Dispose() => _handle.Dispose();
}

internal sealed class GameIniHandle : SafeHandleZeroOrMinusOneIsInvalid
{
    public GameIniHandle(IntPtr handle) : base(ownsHandle: true) => SetHandle(handle);

    protected override bool ReleaseHandle()
    {
        RadicleNative.IniFree(handle);
        return true;
    }
}
