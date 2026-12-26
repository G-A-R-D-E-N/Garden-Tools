using System.Collections.Generic;
using System.Linq;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

// Constraint: PACK, INFO and SCEN store fragment bindings under a flag byte, so the key a host passes is the bit index the writer shifts: OnBegin 0, OnEnd 1, OnChange 2. Only PACK carries the third bit; the writer refuses a key past a record's own bit count.
public enum VmadFragmentFlag : byte
{
    OnBegin = 0,
    OnEnd = 1,
    OnChange = 2,
}

// Constraint: each record family keys its VMAD fragment bindings differently, so a host must address a fragment through the shape that matches the record it holds: QUST by (stage, stage index), PERK and TERM by fragment index, PACK/INFO/SCEN by flag bit. Every shape delegates to the existing typed writer entry points, so a refusal leaves the plugin bytes untouched and a repeated edit reports unchanged.
// Constraint: a scene phase fragment is keyed by (phase index, phase flag), so a caller must pass both and the flag must name one phase event.
public enum VmadPhaseFlag : byte
{
    OnStart = 1,
    OnCompletion = 2,
}

// Invariant: Unknown is the entry's own byte, which a write preserves and a new binding sets to zero.
public sealed record ScenePhaseFragmentInfo(uint PhaseIndex, VmadPhaseFlag Flag, byte Unknown, string Script, string Function);

public sealed unsafe partial class PluginFile
{
    // Constraint: a quest may bind one stage twice, so the pair form is required; the writer refuses an ambiguous stage-only address and a pair it does not hold.
    public bool SetQuestFragment(FormKey record, ushort stage, int stageIndex, string script, string function)
    {
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        return SetQuestVmadFragment(record, stage, stageIndex, script, function);
    }

    // Constraint: the caller must supply stageIndex, the log entry slot the fragment list is keyed by; false means the plugin has no such record, the record has no VMAD, or its VMAD has no fragment section with a named fragment script, and nothing is written; a pair that is already bound or a non-QUST record throws RadicleException with the bytes untouched.
    public bool AddQuestFragment(FormKey record, ushort stage, int stageIndex, string script, string function)
    {
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        return Edit(record, (plugin, s, key) => RadicleNative.PluginAddQuestVmadFragment(plugin, key, stage, stageIndex, script, function));
    }

    // Constraint: false means the pair is absent; a non-QUST record is refused by the writer instead of reporting absence.
    public bool RemoveQuestFragment(FormKey record, ushort stage, int stageIndex) =>
        RemoveQuestVmadFragment(record, stage, stageIndex);

    // Constraint: PERK fragments are keyed by the fragment index the record's own fragment list uses, not by position.
    public void AddPerkFragment(FormKey record, ushort index, string script, string function) =>
        AddIndexedFragment(record, index, script, function);

    public void RemovePerkFragment(FormKey record, ushort index) => RemoveVmadFragment(record, index);

    public void AddTerminalFragment(FormKey record, ushort index, string script, string function) =>
        AddIndexedFragment(record, index, script, function);

    public void RemoveTerminalFragment(FormKey record, ushort index) => RemoveVmadFragment(record, index);

    // Constraint: a package carries three flag bits, so OnChange is addressable only on PACK.
    public void AddPackageFragment(FormKey record, VmadFragmentFlag flag, string script, string function)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnChange, "PACK");
        AddKeyedFragment(record, (uint)flag, script, function);
    }

    public void RemovePackageFragment(FormKey record, VmadFragmentFlag flag)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnChange, "PACK");
        RemoveVmadFragment(record, (uint)flag);
    }

    // Constraint: INFO carries only the OnBegin and OnEnd bits the writer exposes, so OnChange is refused before the ABI call.
    public void AddInfoFragment(FormKey record, VmadFragmentFlag flag, string script, string function)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnEnd, "INFO");
        AddKeyedFragment(record, (uint)flag, script, function);
    }

    public void RemoveInfoFragment(FormKey record, VmadFragmentFlag flag)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnEnd, "INFO");
        RemoveVmadFragment(record, (uint)flag);
    }

    // Constraint: SCEN carries two fragment lists, so this pair addresses only the two record-level flag bits; a phase fragment is keyed by (phase index, phase flag) and goes through SetScenePhaseFragment and RemoveScenePhaseFragment.
    public void AddSceneFragment(FormKey record, VmadFragmentFlag flag, string script, string function)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnEnd, "SCEN");
        AddKeyedFragment(record, (uint)flag, script, function);
    }

    public void RemoveSceneFragment(FormKey record, VmadFragmentFlag flag)
    {
        FragmentFlag(flag, VmadFragmentFlag.OnEnd, "SCEN");
        RemoveVmadFragment(record, (uint)flag);
    }

    // Constraint: a set creates an unbound (phase index, phase flag) pair and renames a bound one, so a fresh scene gains its first phase fragment.
    public void SetScenePhaseFragment(FormKey record, uint phaseIndex, VmadPhaseFlag flag, string script, string function)
    {
        PhaseFragmentAddress(flag);
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        using var use = Use();
        using var strings = new NativeStrings();
        Call.Check(RadicleNative.PluginSetSceneVmadPhaseFragment(use.Pointer, strings.Key(record), phaseIndex, (byte)flag, script, function));
    }

    // Constraint: false means the plugin has no such record, the record has no fragment section, or the (phase index, phase flag) pair is not bound; nothing is written in any of those cases.
    public bool RemoveScenePhaseFragment(FormKey record, uint phaseIndex, VmadPhaseFlag flag)
    {
        PhaseFragmentAddress(flag);
        return Edit(record, (plugin, s, key) => RadicleNative.PluginRemoveSceneVmadPhaseFragment(plugin, key, phaseIndex, (byte)flag));
    }

    // Constraint: binds or renames the fragment stored under one flag-bit key on an INFO, PACK or SCEN record; false means the plugin has no such record or the record has no fragment section.
    public bool SetKeyedFragment(FormKey record, uint fragmentKey, string script, string function)
    {
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        return Edit(record, (plugin, s, key) => RadicleNative.PluginSetVmadFragment(plugin, key, fragmentKey, script, function));
    }

    // Constraint: adds a new (phase index, phase flag) binding to a scene that already has a fragment section; false means the plugin has no such record or no fragment section.
    public bool AddScenePhaseFragment(FormKey record, uint phaseIndex, VmadPhaseFlag flag, string script, string function)
    {
        PhaseFragmentAddress(flag);
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        return Edit(record, (plugin, s, key) =>
            RadicleNative.PluginAddSceneVmadPhaseFragment(plugin, key, phaseIndex, (byte)flag, script, function));
    }

    // Constraint: a scene has no fragment section until one is bootstrapped, so this must run before the first phase binding; a second bootstrap of the same record is refused, so a caller binds first and bootstraps only when the bind reports NotFound.
    public void BootstrapFragmentSection(FormKey record, string script)
    {
        FragmentName(script, "VMAD fragment script name");
        using var use = Use();
        using var strings = new NativeStrings();
        Call.Check(RadicleNative.PluginBootstrapVmadFragment(use.Pointer, strings.Key(record), script));
    }

    // Constraint: the reads stay on the plugin being edited, so a caller sees unsaved phase edits and a record without a fragment section reports an empty list.
    public IReadOnlyList<ScenePhaseFragmentInfo> ScenePhaseFragments(FormKey record)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr handle;
        var status = RadicleNative.PluginVmadPhaseFragments(use.Pointer, strings.Key(record), &handle);
        if (status == Status.NotFound) return Array.Empty<ScenePhaseFragmentInfo>();
        Call.Check(status);
        try
        {
            var count = RadicleNative.VmadPhaseFragmentCount(handle);
            var result = new ScenePhaseFragmentInfo[checked((int)count)];
            for (var index = 0; index < result.Length; ++index)
            {
                Native.VmadPhaseFragment row;
                Call.Check(RadicleNative.VmadPhaseFragmentsAt(handle, (nuint)index, &row));
                result[index] = new ScenePhaseFragmentInfo(row.PhaseIndex, (VmadPhaseFlag)row.PhaseFlag, row.Unknown,
                    Utf8.Read(row.Script) ?? string.Empty, Utf8.Read(row.Function) ?? string.Empty);
            }
            return result;
        }
        finally
        {
            RadicleNative.FreeVmadPhaseFragments(handle);
        }
    }

    // Constraint: a flag outside OnStart and OnCompletion names no phase event, so it is refused before the ABI call.
    private static void PhaseFragmentAddress(VmadPhaseFlag flag)
    {
        if (flag != VmadPhaseFlag.OnStart && flag != VmadPhaseFlag.OnCompletion)
            throw new ArgumentOutOfRangeException(nameof(flag), flag, "A scene phase fragment flag must be OnStart or OnCompletion.");
    }

    // Constraint: the keyed writer takes the raw fragment index, and both TERM and PERK declare that index as an unsigned 16-bit field.
    private void AddIndexedFragment(FormKey record, ushort index, string script, string function)
    {
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        AddVmadFragment(record, index, script, function);
    }

    private void AddKeyedFragment(FormKey record, uint key, string script, string function)
    {
        FragmentName(script, "VMAD fragment script name");
        FragmentName(function, "VMAD fragment function name");
        AddVmadFragment(record, key, script, function);
    }

    // Constraint: the writer refuses an empty fragment script name and requires valid UTF-8, so both names are checked before the record is touched.
    private static void FragmentName(string value, string what)
    {
        ArgumentNullException.ThrowIfNull(value, what);
        if (value.Length == 0) throw new ArgumentException($"{what} is required.", what);
        if (value.Contains('\0')) throw new ArgumentException($"{what} cannot hold an embedded NUL through this API.", what);
    }

    // Constraint: only the flag bits the record type carries are addressable, so a wider bit is refused here instead of becoming a key the writer rejects as out of range.
    private static void FragmentFlag(VmadFragmentFlag flag, VmadFragmentFlag highest, string shape)
    {
        if (!Enum.IsDefined(flag)) throw new ArgumentOutOfRangeException(nameof(flag), flag, "Unknown VMAD fragment flag.");
        if ((byte)flag > (byte)highest)
            throw new ArgumentOutOfRangeException(nameof(flag), flag,
                $"{shape} carries only OnBegin and OnEnd; OnChange is a PACK-only flag bit.");
    }
}

public sealed unsafe partial class PluginFile
{
    public (ushort? Index, string? Name) ReadSceneActionStartPhase(FormKey scene, int action, int index)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        byte hasIndex, hasName;
        byte* name;
        ushort phase;
        nuint size;
        Call.Check(RadicleNative.PluginReadSceneActionStartPhase(use.Pointer, strings.Key(scene), Index(action), Index(index),
            &hasIndex, &phase, &hasName, &name, &size));
        var text = Call.TakeText(name, size);
        return (hasIndex != 0 ? phase : null, hasName != 0 ? text : null);
    }

    public bool SetSceneActionStartPhaseIndex(FormKey scene, int action, int index, ushort? value)
    {
        var at = Index(action);
        var entry = Index(index);
        return Edit(scene, (plugin, strings, key) => RadicleNative.PluginSetSceneActionStartPhaseIndex(
            plugin, key, at, entry, value.HasValue ? (byte)1 : (byte)0, value.GetValueOrDefault()));
    }

    public bool SetSceneActionStartPhaseName(FormKey scene, int action, int index, string? value)
    {
        var at = Index(action);
        var entry = Index(index);
        return Edit(scene, (plugin, strings, key) => RadicleNative.PluginSetSceneActionStartPhaseName(plugin, key, at, entry, value));
    }

    public bool InsertSceneActionStartScene(FormKey scene, int action, int index, FormKey target)
    {
        var at = Index(action);
        var entry = Index(index);
        return Edit(scene, (plugin, strings, key) =>
        {
            var native = strings.Key(target);
            return RadicleNative.PluginInsertSceneActionStartScene(plugin, key, at, entry, &native);
        });
    }

    public bool SetSceneActionStartScene(FormKey scene, int action, int index, FormKey target)
    {
        var at = Index(action);
        var entry = Index(index);
        return Edit(scene, (plugin, strings, key) =>
        {
            var native = strings.Key(target);
            return RadicleNative.PluginSetSceneActionStartScene(plugin, key, at, entry, &native);
        });
    }

    public bool RemoveSceneActionStartScene(FormKey scene, int action, int index)
    {
        var at = Index(action);
        var entry = Index(index);
        return Edit(scene, (plugin, strings, key) => RadicleNative.PluginRemoveSceneActionStartScene(plugin, key, at, entry));
    }

    public IReadOnlyList<FormKey> ReadSceneActionPackages(FormKey scene, int action)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        Native.ScenePackageList* list;
        Call.Check(RadicleNative.PluginReadSceneActionPackages(use.Pointer, strings.Key(scene), Index(action), &list));
        try
        {
            return Call.Copy<Native.FormKey>(list->Packages, list->Count)
                .Select(key => FormKey.FromNative(key) ?? throw new InvalidOperationException("Package link has no owner"))
                .ToArray();
        }
        finally { RadicleNative.ScenePackageListFree(list); }
    }

    public bool SetSceneActionPackages(FormKey scene, int action, IReadOnlyList<FormKey> packages)
    {
        ArgumentNullException.ThrowIfNull(packages);
        var at = Index(action);
        return Edit(scene, (plugin, strings, key) =>
        {
            var native = packages.Select(item => strings.Key(item)).ToArray();
            fixed (Native.FormKey* values = native)
                return RadicleNative.PluginSetSceneActionPackages(plugin, key, at, values, (nuint)native.Length);
        });
    }

    public (float Fov, float Rate)? ReadSceneActionCamera(FormKey scene, int action)
    {
        using var use = Use();
        using var strings = new NativeStrings();
        byte hasValue;
        float fov, rate;
        Call.Check(RadicleNative.PluginReadSceneActionCamera(use.Pointer, strings.Key(scene), Index(action),
            &hasValue, &fov, &rate));
        return hasValue != 0 ? (fov, rate) : null;
    }

    public bool SetSceneActionCamera(FormKey scene, int action, (float Fov, float Rate)? value)
    {
        var at = Index(action);
        return Edit(scene, (plugin, strings, key) => RadicleNative.PluginSetSceneActionCamera(plugin, key, at,
            value.HasValue ? (byte)1 : (byte)0, value.GetValueOrDefault().Fov, value.GetValueOrDefault().Rate));
    }
}

// Constraint: a property value is reported by kind, so a caller must switch on Kind before reading Text, Integer, Real, Boolean or ObjectFormId.
public readonly record struct VmadPropertyValue(
    VmadValueKind Kind,
    uint ObjectFormId,
    short Alias,
    string? Text,
    int Integer,
    float Real,
    bool Boolean);

public sealed record VmadPropertyInfo(
    string Name,
    byte Type,
    byte Flags,
    VmadPropertyValue Value,
    uint DeclaredElementCount)
{
    public VmadValueKind ElementKind { get; init; }

    public IReadOnlyList<VmadElementInfo> Elements { get; init; } = Array.Empty<VmadElementInfo>();

    public int ElementTotal => Elements.Count;
}

// Constraint: for a struct (type 7) or struct array (type 17) property Kind is the member's own kind and a struct with no members has no row, so a consumer groups rows by StructIndex and compares the group count with DeclaredElementCount.
public readonly record struct VmadElementInfo(
    VmadValueKind Kind,
    string? MemberName,
    int StructIndex,
    int IndexInProperty,
    byte Type,
    byte Flags,
    VmadPropertyValue Value)
{
    public IReadOnlyList<VmadElementInfo>? Children { get; init; }
}

// Constraint: a read cut short at a property of unknown size names that script and property and the script count the file declares; the scripts before ScriptIndex are complete and the scripts after it are absent.
public sealed record VmadReadStop(int ScriptIndex, string Property, byte PropertyType, int DeclaredScripts);

// Constraint: Unsupported describes the whole read, so every script of one result reports the same value; it does not say which script or property is incomplete; when an undecodable property ended the read, the scripts after it are absent.
public sealed record VmadScriptInfo(string Name, byte Flags, IReadOnlyList<VmadPropertyInfo> Properties)
{
    public bool Unsupported { get; init; }

    public long TrailingBytes { get; init; }

    public VmadReadStop? Stop { get; init; }
}

// Constraint: these reads stay on the plugin handle being edited, so a script sees its own unsaved VMAD edits without a load order; a record or VMAD that is absent reports false instead of throwing.
public sealed unsafe partial class PluginFile
{
    public IReadOnlyList<VmadScriptInfo> Scripts(FormKey record) =>
        TryScripts(record, out var scripts)
            ? scripts
            : throw new KeyNotFoundException($"Record or VMAD not found: {record}");

    public bool TryScripts(FormKey record, out IReadOnlyList<VmadScriptInfo> scripts)
    {
        scripts = Array.Empty<VmadScriptInfo>();
        using var use = Use();
        using var strings = new NativeStrings();
        IntPtr handle;
        var status = RadicleNative.PluginVmadScripts(use.Pointer, strings.Key(record), &handle);
        if (status == Status.NotFound) return false;
        Call.Check(status);
        try
        {
            scripts = VmadScriptReader.Read(handle);
            return true;
        }
        finally
        {
            RadicleNative.VmadScriptsDestroy(handle);
        }
    }
}

// Constraint: these reads decode the record's own VMAD script list; a record with no VMAD reports false, and an undecodable record or VMAD throws RadicleException, which a caller must treat as an incomplete read.
public sealed unsafe partial class RadicleEnvironment
{
    public IReadOnlyList<VmadScriptInfo> Scripts(Record record) =>
        TryScripts(record, out var scripts)
            ? scripts
            : throw new KeyNotFoundException("The record has no VMAD.");

    public bool TryScripts(Record record, out IReadOnlyList<VmadScriptInfo> scripts)
    {
        scripts = Array.Empty<VmadScriptInfo>();
        using var use = Use(record);
        IntPtr handle;
        var status = RadicleNative.RecordVmadScripts(use.Pointer, record.Handle, &handle);
        if (status == Status.NotFound) return false;
        Call.Check(status);
        try
        {
            scripts = VmadScriptReader.Read(handle);
            return true;
        }
        finally
        {
            RadicleNative.VmadScriptsDestroy(handle);
        }
    }
}

internal static unsafe class VmadScriptReader
{
    // Requires: handle is a live radicle_vmad_scripts; the caller destroys it after this returns.
    public static VmadScriptInfo[] Read(IntPtr handle)
    {
        var result = new VmadScriptInfo[checked((int)RadicleNative.VmadScriptCount(handle))];
        for (var index = 0; index < result.Length; ++index) result[index] = ReadScript(handle, index);
        return result;
    }

    // Requires: handle is a live radicle_vmad_scripts holding a script at index; the caller destroys it after this returns.
    public static VmadScriptInfo ReadScript(IntPtr handle, int index)
    {
        VmadScript script;
        Call.Check(RadicleNative.VmadScriptsScript(handle, (nuint)index, &script));
        var properties = new VmadPropertyInfo[checked((int)script.PropertyCount)];
        for (var propertyIndex = 0; propertyIndex < properties.Length; ++propertyIndex)
        {
            VmadProperty property;
            Call.Check(RadicleNative.VmadScriptsProperty(handle, (nuint)index, (nuint)propertyIndex, &property));
            properties[propertyIndex] = new VmadPropertyInfo(
                Utf8.Read(property.Name) ?? string.Empty,
                property.Type,
                property.Flags,
                Value(property.ValueKind, property.ObjectFormId, property.Alias, property.Text, property.Integer, property.Real, property.Boolean),
                property.DeclaredElementCount)
            {
                ElementKind = property.ElementKind,
                Elements = Elements(handle, index, propertyIndex, property.ElementTotal),
            };
        }
        return new VmadScriptInfo(Utf8.Read(script.Name) ?? string.Empty, script.Flags, properties)
        {
            Unsupported = script.Unsupported != 0,
            TrailingBytes = checked((long)script.TrailingBytes),
            Stop = ReadStop(handle),
        };
    }

    private static VmadReadStop? ReadStop(IntPtr handle)
    {
        nuint scriptIndex;
        IntPtr name;
        byte type;
        nuint declared;
        var status = RadicleNative.VmadScriptsStop(handle, &scriptIndex, &name, &type, &declared);
        if (status == Status.NotFound) return null;
        Call.Check(status);
        return new VmadReadStop(checked((int)scriptIndex), Utf8.Read(name) ?? string.Empty, type, checked((int)declared));
    }

    private static bool IsContainer(byte type) => type == 7 || (type >= 11 && type <= 15) || type == 17;

    private static VmadElementInfo[] Children(IntPtr handle, nuint node)
    {
        var rows = new VmadElementInfo[checked((int)RadicleNative.VmadNodeChildCount(handle, node))];
        for (var index = 0; index < rows.Length; ++index)
        {
            VmadElement element;
            Call.Check(RadicleNative.VmadNodeChild(handle, node, (nuint)index, &element));
            rows[index] = Row(element);
            if (!IsContainer(element.Type)) continue;
            nuint child;
            Call.Check(RadicleNative.VmadNodeChildNode(handle, node, (nuint)index, &child));
            rows[index] = rows[index] with { Children = Children(handle, child) };
        }
        return rows;
    }

    private static VmadElementInfo Row(VmadElement element) => new(
        element.Kind,
        Utf8.Read(element.MemberName),
        checked((int)element.StructIndex),
        checked((int)element.IndexInProperty),
        element.Type,
        element.Flags,
        Value(element.Kind, element.ObjectFormId, element.Alias, element.Text, element.Integer, element.Real, element.Boolean));

    private static VmadElementInfo[] Elements(IntPtr handle, int script, int property, nuint total)
    {
        if (total == 0) return [];
        var rows = new VmadElementInfo[checked((int)total)];
        for (var index = 0; index < rows.Length; ++index)
        {
            VmadElement element;
            Call.Check(RadicleNative.VmadScriptsElement(handle, (nuint)script, (nuint)property, (nuint)index, &element));
            rows[index] = Row(element);
            if (!IsContainer(element.Type)) continue;
            nuint node;
            Call.Check(RadicleNative.VmadScriptsElementNode(handle, (nuint)script, (nuint)property, (nuint)index, &node));
            rows[index] = rows[index] with { Children = Children(handle, node) };
        }
        return rows;
    }

    private static VmadPropertyValue Value(VmadValueKind kind, uint objectFormId, short alias, IntPtr text, int integer, float real, int boolean) =>
        new(kind, objectFormId, alias, Utf8.Read(text), integer, real, boolean != 0);
}
