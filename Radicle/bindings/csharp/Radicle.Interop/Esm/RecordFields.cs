using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public sealed record FieldSchemaEntry(string Path, FieldKind Kind, bool CanInsert, bool Repeated);

public static unsafe class RecordFieldSchema
{
    static RecordFieldSchema() => RadicleLibrary.Register();

    public static IReadOnlyList<FieldSchemaEntry> For(string signature)
    {
        ArgumentNullException.ThrowIfNull(signature);
        FieldSchemaRow* rows;
        nuint count;
        Call.Check(RadicleNative.RecordFieldSchema(signature, &rows, &count));
        try
        {
            var entries = new FieldSchemaEntry[checked((int)count)];
            for (var i = 0; i < entries.Length; ++i)
            {
                entries[i] = new FieldSchemaEntry(Utf8.Read(rows[i].Path) ?? string.Empty, rows[i].Kind, rows[i].CanInsert != 0, rows[i].Repeated != 0);
            }
            return entries;
        }
        finally
        {
            RadicleNative.FieldSchemaFree(rows);
        }
    }
}

public sealed record Subrecord(string Signature, byte[] Bytes, bool ExtendedSize);
public sealed record RecordPayload(ushort FormVersion, IReadOnlyList<Subrecord> Subrecords);

public sealed record WinnerFieldValue(FormKey Key, string? Text);

public sealed record WinnerFieldsRowValue(FormKey Key, IReadOnlyList<string?> Texts);

public sealed record FieldSchemaExEntry(
    string Path, FieldKind Kind, bool CanInsert, bool Repeated, string? Subrecord, string? CountSubrecord,
    int Storage, int Presentation, int Embedded, bool Localized, ulong Offset, ulong PayloadSize, ulong Stride,
    double Minimum, double Maximum, ushort MinFormVersion, ushort MaxFormVersion, IReadOnlyList<string> Names);

public sealed record FieldSchemaValue(string Name, long Value);

public static unsafe class RecordFieldWinners
{
    static RecordFieldWinners() => RadicleLibrary.Register();

    public static IReadOnlyList<WinnerFieldValue> Read(RadicleEnvironment env, string path, int index = 0,
        StringTables? strings = null)
    {
        ArgumentNullException.ThrowIfNull(env);
        ArgumentNullException.ThrowIfNull(path);
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        if (strings is not null && strings.Owner != env)
            throw new ArgumentException("The strings do not belong to this environment.", nameof(strings));
        using var envUse = env.Use();
        using var stringsUse = strings?.Borrow() ?? default;
        WinnerField* rows;
        nuint count;
        Call.Check(RadicleNative.EnvReadWinners(envUse.Pointer,
            strings is null ? IntPtr.Zero : stringsUse.Pointer, path, (nuint)index, &rows, &count));
        try
        {
            var values = new WinnerFieldValue[checked((int)count)];
            for (var i = 0; i < values.Length; ++i)
                values[i] = new WinnerFieldValue(FormKey.Required(rows[i].Key, "winner field"), Utf8.Read(rows[i].Text));
            return values;
        }
        finally
        {
            RadicleNative.EnvReadWinnersFree(rows, count);
        }
    }

    public static IReadOnlyList<WinnerFieldsRowValue> ReadFields(RadicleEnvironment env, string signature,
        IReadOnlyList<string> paths, int index = 0, StringTables? strings = null)
    {
        ArgumentNullException.ThrowIfNull(env);
        ArgumentNullException.ThrowIfNull(signature);
        ArgumentNullException.ThrowIfNull(paths);
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        if (paths.Count == 0) throw new ArgumentException("at least one path is required", nameof(paths));
        if (strings is not null && strings.Owner != env)
            throw new ArgumentException("The strings do not belong to this environment.", nameof(strings));
        var pathCount = (nuint)paths.Count;
        using var native = new NativeStrings();
        var utf8 = native.AddAll(paths);
        fixed (IntPtr* pathPtr = utf8)
        {
            using var envUse = env.Use();
            using var stringsUse = strings?.Borrow() ?? default;
            WinnerFieldsRow* rows;
            nuint count;
            Call.Check(RadicleNative.EnvReadFields(envUse.Pointer,
                strings is null ? IntPtr.Zero : stringsUse.Pointer, signature, pathPtr, pathCount, (nuint)index,
                &rows, &count));
            try
            {
                var values = new WinnerFieldsRowValue[checked((int)count)];
                for (var row = 0; row < values.Length; ++row)
                {
                    var texts = new string?[paths.Count];
                    for (var col = 0; col < texts.Length; ++col)
                    {
                        var pointer = Marshal.ReadIntPtr(rows[row].Texts, col * IntPtr.Size);
                        texts[col] = Utf8.Read(pointer);
                    }

                    values[row] = new WinnerFieldsRowValue(FormKey.Required(rows[row].Key, "winner field row"), texts);
                }

                return values;
            }
            finally
            {
                RadicleNative.EnvReadFieldsFree(rows, count, pathCount);
            }
        }
    }
}

public static unsafe class RecordFieldSchemaEx
{
    static RecordFieldSchemaEx() => RadicleLibrary.Register();

    public static IReadOnlyList<FieldSchemaExEntry> For(string signature)
    {
        ArgumentNullException.ThrowIfNull(signature);
        FieldSchemaExRow* rows;
        nuint count;
        Call.Check(RadicleNative.RecordFieldSchemaEx(signature, &rows, &count));
        try
        {
            var entries = new FieldSchemaExEntry[checked((int)count)];
            for (var i = 0; i < entries.Length; ++i)
            {
                var row = rows[i];
                var names = new List<string>(checked((int)row.NameCount));
                if (row.Names != IntPtr.Zero && row.NameCount > 0)
                {
                    var nameRows = (FieldSchemaName*)row.Names;
                    for (var name = 0u; name < row.NameCount; ++name)
                        names.Add(Utf8.Read(nameRows[name].Name) ?? string.Empty);
                }

                entries[i] = new FieldSchemaExEntry(Utf8.Read(row.Path) ?? string.Empty, row.Kind, row.CanInsert != 0,
                    row.Repeated != 0, Utf8.Read(row.Subrecord), Utf8.Read(row.CountSubrecord), row.Storage,
                    row.Presentation, row.Embedded, row.Localized != 0, row.Offset, row.PayloadSize, row.Stride,
                    row.Minimum, row.Maximum, row.MinFormVersion, row.MaxFormVersion, names);
            }

            return entries;
        }
        finally
        {
            RadicleNative.FieldSchemaExFree(rows);
        }
    }

    public static IReadOnlyList<FieldSchemaValue>? Values(string signature, string path)
    {
        ArgumentNullException.ThrowIfNull(signature);
        ArgumentNullException.ThrowIfNull(path);
        FieldSchemaExRow* rows;
        nuint count;
        Call.Check(RadicleNative.RecordFieldSchemaEx(signature, &rows, &count));
        try
        {
            for (nuint i = 0; i < count; ++i)
            {
                if (!string.Equals(Utf8.Read(rows[i].Path), path, StringComparison.Ordinal)) continue;
                var values = new List<FieldSchemaValue>();
                if (rows[i].Names != IntPtr.Zero)
                {
                    var nameRows = (FieldSchemaName*)rows[i].Names;
                    for (nuint name = 0; name < rows[i].NameCount; ++name)
                        values.Add(new FieldSchemaValue(Utf8.Read(nameRows[name].Name) ?? string.Empty, nameRows[name].Value));
                }

                return values;
            }

            return null;
        }
        finally
        {
            RadicleNative.FieldSchemaExFree(rows);
        }
    }

    public static long? ValueOf(string signature, string path, string name)
    {
        ArgumentNullException.ThrowIfNull(name);
        var row = Values(signature, path)?.FirstOrDefault(v => string.Equals(v.Name, name, StringComparison.OrdinalIgnoreCase));
        return row?.Value;
    }

    public static string? NameOf(string signature, string path, long value) =>
        Values(signature, path)?.FirstOrDefault(v => v.Value == value)?.Name;

    public static IReadOnlyList<string> Signatures()
    {
        IntPtr* signatures;
        nuint count;
        Call.Check(RadicleNative.SchemaRecordSignatures(&signatures, &count));
        try
        {
            var values = new string[checked((int)count)];
            for (var i = 0; i < values.Length; ++i) values[i] = Utf8.Read(signatures[i]) ?? string.Empty;
            return values;
        }
        finally
        {
            RadicleNative.SchemaRecordSignaturesFree(signatures);
        }
    }
}

public sealed unsafe partial class RadicleEnvironment
{
    public string? GetField(Record record, string path, int index = 0)
    {
        ArgumentNullException.ThrowIfNull(path);
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        using var use = Use(record);
        IntPtr text;
        if (!Call.Found(RadicleNative.RecordGetField(use.Pointer, record.Handle, path, (nuint)index, &text))) return null;
        try
        {
            return Utf8.Read(text);
        }
        finally
        {
            RadicleNative.RecordScalarFree(text);
        }
    }

    // Constraint: record must be an EXPL; null means a null link or no DATA subrecord, and a non-EXPL record throws like GetField.
    public FormKey? ExplosionPlacedObject(Record record)
    {
        var text = GetField(record, "EXPL\\ImpactPlacedObject");
        if (string.IsNullOrEmpty(text)) return null;
        var colon = text.IndexOf(':');
        return new FormKey(text[(colon + 1)..], System.Convert.ToUInt32(text[..colon], 16));
    }

    // Constraint: path must name one schema record-flag row such as LIGH\RandomAnimStart; an unknown path or a row of another record type throws instead of reading as a clear flag.
    public bool GetRecordFlag(Record record, string path)
    {
        ArgumentNullException.ThrowIfNull(path);
        using var use = Use(record);
        int value;
        Call.Check(RadicleNative.RecordGetFlag(use.Pointer, record.Handle, path, &value));
        return value != 0;
    }

    public bool TryListSize(Record record, string path, out int size)
    {
        ArgumentNullException.ThrowIfNull(path);
        size = 0;
        using var use = Use(record);
        nuint native;
        if (!Call.Found(RadicleNative.RecordListSize(use.Pointer, record.Handle, path, &native)))
            return false;
        size = checked((int)native);
        return true;
    }

    public IReadOnlyList<Record> TopicChildren(Record record)
    {
        using var use = Use(record);
        IntPtr* items;
        nuint count;
        Call.Check(RadicleNative.RecordTopicChildren(use.Pointer, record.Handle, &items, &count));
        return Records(items, count);
    }

    public RecordPayload ReadPayload(Record record)
    {
        using var use = Use(record);
        ushort version;
        nuint count;
        Call.Check(RadicleNative.RecordPayloadInfo(use.Pointer, record.Handle, &version, &count));
        var subs = new Subrecord[checked((int)count)];
        var signature = stackalloc byte[4];
        for (var i = 0; i < subs.Length; ++i)
        {
            byte* bytes;
            nuint size;
            int extended;
            Call.Check(RadicleNative.RecordCopySubrecord(use.Pointer, record.Handle, (nuint)i, signature, &bytes, &size, &extended));
            try
            {
                subs[i] = new Subrecord(Encoding.Latin1.GetString(signature, 4), Utf8.Raw((IntPtr)bytes, size), extended != 0);
            }
            finally
            {
                if (bytes != null) RadicleNative.FreeBytes(bytes);
            }
        }
        return new RecordPayload(version, subs);
    }

    public string? GetScalar(Record record, string path, int index = 0)
    {
        if (index < 0) throw new ArgumentOutOfRangeException(nameof(index));
        using var use = Use(record);
        IntPtr text;
        if (!Call.Found(RadicleNative.RecordGetScalar(use.Pointer, record.Handle, path, (nuint)index, &text))) return null;
        try
        {
            return Utf8.Read(text);
        }
        finally
        {
            RadicleNative.RecordScalarFree(text);
        }
    }

    public IReadOnlyList<FormKey> RecordKeywords(Record record)
    {
        using var use = Use(record);
        Native.FormKey* keys;
        nuint count;
        Call.Check(RadicleNative.RecordKeywords(use.Pointer, record.Handle, &keys, &count));
        try { return Call.Copy<Native.FormKey>((IntPtr)keys, count).Select(key => FormKey.Required(key, "record keyword")).ToArray(); }
        finally { RadicleNative.FreeFormKeys(keys); }
    }

    public FormKey? ResolveFormId(Record record, uint rawFormId)
    {
        using var use = Use(record);
        Native.FormKey key;
        Call.Check(RadicleNative.RecordResolveFormId(use.Pointer, record.Handle, rawFormId, &key));
        return FormKey.FromNative(key);
    }
}
