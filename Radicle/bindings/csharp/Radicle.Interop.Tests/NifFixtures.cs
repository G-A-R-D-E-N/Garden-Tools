using System;
using System.Collections.Generic;
using System.Linq;

namespace Radicle.Interop.Tests;

internal static class NifFixtures
{
    private const uint HasUv = 1U << 1;
    private const uint HasNormal = 1U << 3;
    private const uint HasTangent = 1U << 4;
    private const uint HasColour = 1U << 5;
    private const uint HasSkin = 1U << 6;
    private const uint Full = 1U << 10;

    private static readonly float[] Identity = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };

    internal sealed class Writer
    {
        private readonly List<byte> _bytes = new();

        public void U8(byte value) => _bytes.Add(value);

        public void U16(ushort value)
        {
            U8((byte)value);
            U8((byte)(value >> 8));
        }

        public void U32(uint value)
        {
            U16((ushort)value);
            U16((ushort)(value >> 16));
        }

        public void U64(ulong value)
        {
            U32((uint)value);
            U32((uint)(value >> 32));
        }

        public void I32(int value) => U32(unchecked((uint)value));

        public void F32(float value) => U32(BitConverter.SingleToUInt32Bits(value));

        public void Text(string value)
        {
            foreach (var ch in value) U8((byte)ch);
        }

        public void Sized(string value)
        {
            U32((uint)value.Length);
            Text(value);
        }

        public void ShortString(string value)
        {
            U8((byte)value.Length);
            Text(value);
        }

        public void Append(byte[] bytes) => _bytes.AddRange(bytes);

        public void Transform(float[] translation, float scale) => Transform(translation, Identity, scale);

        public void Transform(float[] translation, float[] rotation, float scale)
        {
            foreach (var value in translation) F32(value);
            foreach (var value in rotation) F32(value);
            F32(scale);
        }

        public byte[] Bytes() => _bytes.ToArray();
    }

    private sealed record Block(string Type, byte[] Data);

    internal static byte[] ParticleNif(int scaleTarget)
    {
        byte[] Prefix(uint order, int target)
        {
            var p = new Writer();
            p.I32(1);
            p.U32(order);
            p.I32(target);
            p.U8(1);
            return p.Bytes();
        }

        var scale = new Writer();
        scale.Append(Prefix(2500, scaleTarget));
        scale.U32(3);
        foreach (var value in new[] { 0f, 1f, 0.5f }) scale.F32(value);
        var blocks = new List<Block>
        {
            new("BSPSysScaleModifier", scale.Bytes()),
            new("NiPSysPositionModifier", Prefix(6000, -1)),
            new("NiPSysPositionModifier", Prefix(6000, -1)),
        };
        return BuildNif(new[] { "Sys", "Mod" }, blocks, new[] { 0 });
    }

    private static byte[] BuildNif(IReadOnlyList<string> strings, IReadOnlyList<Block> blocks, IReadOnlyList<int> roots)
    {
        var types = new List<string>();
        var indices = new List<ushort>();
        foreach (var block in blocks)
        {
            var found = types.IndexOf(block.Type);
            if (found < 0)
            {
                types.Add(block.Type);
                found = types.Count - 1;
            }
            indices.Add((ushort)found);
        }

        var w = new Writer();
        w.Text("Gamebryo File Format, Version 20.2.0.7\n");
        w.U32(0x14020007U);
        w.U8(1);
        w.U32(12);
        w.U32((uint)blocks.Count);
        w.U32(130);
        for (var i = 0; i < 4; ++i) w.ShortString("");
        w.U16((ushort)types.Count);
        foreach (var type in types) w.Sized(type);
        foreach (var index in indices) w.U16(index);
        foreach (var block in blocks) w.U32((uint)block.Data.Length);
        w.U32((uint)strings.Count);
        w.U32(0);
        foreach (var value in strings) w.Sized(value);
        w.U32(0);
        foreach (var block in blocks) w.Append(block.Data);
        w.U32((uint)roots.Count);
        foreach (var root in roots) w.I32(root);
        return w.Bytes();
    }

    private static byte[] NodeBody(int name, float[] translation, float[] rotation, float scale, int[] children)
    {
        var w = new Writer();
        w.I32(name);
        w.U32(0);
        w.I32(-1);
        w.U32(0);
        w.Transform(translation, rotation, scale);
        w.I32(-1);
        w.U32((uint)children.Length);
        foreach (var child in children) w.I32(child);
        return w.Bytes();
    }

    private static Block NodeBlock(string type, int name, float[] translation, float scale, int[] children) =>
        new(type, NodeBody(name, translation, Identity, scale, children));

    private static byte[] CollisionObjectBody(int target, int data, uint bodyId, ushort flags = 0)
    {
        var w = new Writer();
        w.I32(target);
        w.U16(flags);
        w.I32(data);
        w.U32(bodyId);
        return w.Bytes();
    }

    private static byte[] ShapeBody(uint flags, int stride, int skin, int shader, int alpha, byte[] vertices,
        ushort[] triangles, float[] translation, byte[]? trailing = null)
    {
        var w = new Writer();
        w.I32(0);
        w.U32(0);
        w.I32(-1);
        w.U32(0);
        w.Transform(translation, 1.0f);
        w.I32(-1);
        for (var i = 0; i < 4; ++i) w.F32(0);
        w.I32(skin);
        w.I32(shader);
        w.I32(alpha);
        w.U64(((ulong)flags << 44) | (stride == 44 ? 0x87650400UL : 0) | (uint)(stride / 4));
        w.U32((uint)(triangles.Length / 3));
        w.U16((ushort)(vertices.Length / stride));
        w.U32((uint)(vertices.Length + triangles.Length * 2));
        w.Append(vertices);
        foreach (var index in triangles) w.U16(index);
        if (trailing != null) w.Append(trailing);
        return w.Bytes();
    }

    private static byte[] Vertex(float x, float y, float z)
    {
        var w = new Writer();
        w.F32(x);
        w.F32(y);
        w.F32(z);
        w.F32(0.5f);
        w.U16(0x3800);
        w.U16(0x3400);
        foreach (var value in new byte[] { 255, 0, 128, 0x11 }) w.U8(value);
        foreach (var value in new byte[] { 0, 255, 128, 0x22 }) w.U8(value);
        foreach (var value in new byte[] { 255, 0, 51, 102 }) w.U8(value);
        foreach (var value in new ushort[] { 0x3C00, 0x3800, 0x3400, 0 }) w.U16(value);
        foreach (var value in new byte[] { 0, 0, 0, 0 }) w.U8(value);
        return w.Bytes();
    }

    private static byte[] LightingShader(int name, int textureSet)
    {
        var w = new Writer();
        w.U32(1);
        w.I32(name);
        w.U32(0);
        w.I32(-1);
        w.U32(0x80400201U);
        w.U32(0x21U);
        w.F32(0);
        w.F32(0);
        w.F32(1);
        w.F32(1);
        w.I32(textureSet);
        for (var i = 0; i < 3; ++i) w.F32(0);
        w.F32(1);
        w.I32(-1);
        w.U32(3);
        w.F32(1);
        w.F32(0);
        w.F32(1);
        for (var i = 0; i < 3; ++i) w.F32(1);
        w.F32(1);
        w.F32(0);
        w.F32(BitConverter.UInt32BitsToSingle(0x7F7FFFFFU));
        w.F32(0);
        w.F32(1);
        w.F32(5);
        for (var i = 0; i < 6; ++i) w.F32(-1);
        w.F32(1);
        w.U8(0);
        w.U8(0);
        return w.Bytes();
    }

    internal static byte[] FullNif(int bones = 1)
    {
        var shader = LightingShader(2, 5);

        var textures = new Writer();
        textures.U32(2);
        textures.Sized("textures\\body_d.dds");
        textures.Sized("textures\\body_n.dds");

        var skin = new Writer();
        skin.I32(0);
        skin.I32(3);
        skin.U32((uint)bones);
        for (var i = 0; i < bones; ++i) skin.I32(6);
        skin.U32(0);

        var boneData = new Writer();
        boneData.U32((uint)bones);
        for (var bone = 0; bone < bones; ++bone)
        {
            foreach (var value in new float[] { 1, 2, 3 }) boneData.F32(value);
            boneData.F32(4);
            for (var i = 1; i <= 9; ++i) boneData.F32(i);
            foreach (var value in new float[] { 5, 6, 7 }) boneData.F32(value);
            boneData.F32(2);
        }

        var vertices = new List<byte>();
        vertices.AddRange(Vertex(1, 2, 3));
        vertices.AddRange(Vertex(4, 5, 6));

        var flags = Full | HasUv | HasNormal | HasTangent | HasColour | HasSkin;
        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 10, 0, 0 }, 2.0f, new[] { 1 }),
            new("BSTriShape", ShapeBody(flags, 44, 2, 4, -1, vertices.ToArray(), new ushort[] { 0, 1, 1 },
                new float[] { 7, 8, 9 })),
            new("BSSkin::Instance", skin.Bytes()),
            new("BSSkin::BoneData", boneData.Bytes()),
            new("BSLightingShaderProperty", shader),
            new("BSShaderTextureSet", textures.Bytes()),
            NodeBlock("NiNode", 1, new float[] { 0, 0, 0 }, 1.0f, Array.Empty<int>()),
        };
        return BuildNif(new[]
        {
            "shape", "RootBone", "materials\\body.bgsm", "textures\\body_d.dds", "textures\\body_n.dds",
        }, blocks, new[] { 0 });
    }

    internal static byte[] NodeChainNif()
    {
        var shape = ShapeBody(Full, 16, -1, -1, -1, new byte[16], new ushort[] { 0, 0, 0 }, new float[] { 7, 8, 9 });
        var blocks = new List<Block>
        {
            new("BSFadeNode", NodeBody(0, new float[] { 1, 2, 3 }, new float[] { 0, -1, 0, 1, 0, 0, 0, 0, 1 }, 2.0f,
                new[] { 1 })),
            new("NiNode", NodeBody(1, new float[] { 4, 5, 6 }, Identity, 3.0f, new[] { 2 })),
            new("BSTriShape", shape),
        };
        return BuildNif(new[] { "Root", "Chest", "shape" }, blocks, new[] { 0 });
    }

    private static Block LightBlock(string type, int name, float[] values)
    {
        var w = new Writer();
        w.I32(name);
        w.U32(0);
        w.I32(-1);
        w.U32(0);
        w.Transform(new float[] { 1, 2, 3 }, 1.0f);
        w.I32(-1);
        foreach (var value in values) w.F32(value);
        return new(type, w.Bytes());
    }

    internal static byte[] LightNif()
    {
        var blocks = new List<Block>
        {
            new("NiNode", NodeBody(0, new float[] { 0, 0, 0 }, Identity, 1.0f, new[] { 1, 2 })),
            LightBlock("NiPointLight", 1, new float[] { 4.5f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 70, 80, 90, 0.25f, 1.5f, 2.5f }),
            LightBlock("NiDirectionalLight", 2, new float[] { 0.75f, 1, 2, 3, 4, 5, 6, 7, 8, 9 }),
        };
        return BuildNif(new[] { "Root", "Lamp", "Sun" }, blocks, new[] { 0 });
    }

    internal static byte[] DeepChainNif(int depth)
    {
        var blocks = new List<Block>(depth);
        for (int i = 0; i < depth; i++)
        {
            var children = i + 1 < depth ? new[] { i + 1 } : Array.Empty<int>();
            blocks.Add(new("NiNode", NodeBody(-1, new float[] { 1, 0, 0 }, Identity, 1.0f, children)));
        }
        return BuildNif(Array.Empty<string>(), blocks, new[] { 0 });
    }

    internal static byte[] SelfParentNif()
    {
        var blocks = new List<Block> { new("NiNode", NodeBody(-1, new float[] { 0, 0, 0 }, Identity, 1.0f, new[] { 0 })) };
        return BuildNif(Array.Empty<string>(), blocks, new[] { 0 });
    }
    internal static byte[] CollisionNif()
    {
        var payload = new byte[] { 0x57, 0xE0, 0xE0, 0x57, 0x10, 0xC0, 0xC0, 0x10 };
        var blob = new Writer();
        blob.U32((uint)payload.Length);
        blob.Append(payload);
        var blocks = new List<Block>
        {
            new("bhkPhysicsSystem", blob.Bytes()),
            new("bhkNPCollisionObject", CollisionObjectBody(2, 0, 7, 0x0003)),
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, Array.Empty<int>()),
        };
        return BuildNif(new[] { "collision" }, blocks, new[] { 2 });
    }

    internal const float UnitsPerMetre = 69.99125f;

    internal static byte[] OwnedChainCollisionNif()
    {
        var blob = new Writer();
        blob.U32(4);
        blob.Append(new byte[] { 0x57, 0xE0, 0xE0, 0x57 });
        var quarterTurnZ = new float[] { 0, -1, 0, 1, 0, 0, 0, 0, 1 };
        var blocks = new List<Block>
        {
            new("NiNode", NodeBody(0, new float[] { 1000, 2000, 3000 }, Identity, 5.0f, new[] { 1 })),
            new("NiNode", NodeBody(0, new float[] { UnitsPerMetre, 2 * UnitsPerMetre, 3 * UnitsPerMetre }, quarterTurnZ, 2.0f, Array.Empty<int>())),
            new("bhkPhysicsSystem", blob.Bytes()),
            new("bhkNPCollisionObject", CollisionObjectBody(1, 2, 7)),
            new("bhkNPCollisionObject", CollisionObjectBody(0, 2, 8)),
        };
        return BuildNif(new[] { "chain" }, blocks, new[] { 0 });
    }

    internal static byte[] UnownedCollisionNif()
    {
        var blob = new Writer();
        blob.U32(1);
        blob.Append(new byte[] { 0x01 });
        var blocks = new List<Block> { new("bhkRagdollSystem", blob.Bytes()) };
        return BuildNif(Array.Empty<string>(), blocks, Array.Empty<int>());
    }

    internal static byte[] BadShaderNif()
    {
        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, new[] { 1 }),
            new("BSTriShape", ShapeBody(Full, 16, -1, 2, -1, new byte[16], new ushort[] { 0, 0, 0 },
                new float[] { 7, 8, 9 })),
            new("BSLightingShaderProperty", LightingShader(1, 99)),
        };
        return BuildNif(new[] { "Root", "materials\\body.bgsm" }, blocks, new[] { 0 });
    }

    internal static byte[] SegmentedNif()
    {
        var table = new Writer();
        table.U32(8);
        table.U32(2);
        table.U32(6);
        table.U32(0);
        table.U32(4);
        table.U32(0);
        table.U32(2);
        foreach (var value in new uint[] { 0, 1, 0, 0xDEADBEEFU, 1, 3, 2, 0 }) table.U32(value);
        table.U32(4);
        table.U32(2);
        table.U32(1);
        table.U32(1);
        foreach (var value in new uint[] { 4, 2, 1, 0 }) table.U32(value);
        table.U32(3);
        table.U32(5);
        table.U32(0);
        table.U32(4);
        table.U32(9);
        foreach (var user in new (uint Index, uint Bone, float[] Cuts)[]
                 {
                     (7, 9, new[] { 0.5f, 1.5f }), (8, 10, Array.Empty<float>()), (0, 0, Array.Empty<float>()),
                     (0, 0, Array.Empty<float>()), (11, 12, new[] { 2.5f }),
                 })
        {
            table.U32(user.Index);
            table.U32(user.Bone);
            table.U32((uint)user.Cuts.Length);
            foreach (var cut in user.Cuts) table.F32(cut);
        }
        table.U16((ushort)"Data\\Fx.ssf".Length);
        table.Text("Data\\Fx.ssf");

        var vertices = new byte[16];
        var triangles = new ushort[] { 0, 0, 0 };
        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, Array.Empty<int>()),
            new("BSSubIndexTriShape", ShapeBody(Full, 16, -1, -1, -1, vertices, triangles, new float[] { 0, 0, 0 },
                table.Bytes())),
            new("BSTriShape", ShapeBody(Full, 16, -1, -1, -1, vertices, triangles, new float[] { 0, 0, 0 })),
        };
        return BuildNif(new[] { "shape" }, blocks, Array.Empty<int>());
    }

    internal static byte[] SegmentedMeshNif(int[] subCounts, uint[] userSlots)
    {
        var table = new Writer();
        table.U32(8);
        table.U32((uint)subCounts.Length);
        table.U32((uint)(subCounts.Length + subCounts.Sum()));
        foreach (var count in subCounts)
        {
            foreach (var value in new uint[] { 0, 1, 0, (uint)count }) table.U32(value);
            for (var sub = 0; sub < count; ++sub)
            {
                foreach (var value in new uint[] { 0, 1, 0, 0 }) table.U32(value);
            }
        }
        table.U32(0);
        table.U32((uint)userSlots.Length);
        foreach (var slot in userSlots)
        {
            table.U32(slot);
            table.U32(0);
            table.U32(0);
        }
        table.U16(0);

        var vertices = new List<byte>();
        foreach (var at in new[] { 1f, 4f, 7f }) vertices.AddRange(Vertex(at, at + 1, at + 2).AsSpan(0, 32).ToArray());
        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, new[] { 1 }),
            new("BSSubIndexTriShape", ShapeBody(Full | HasUv | HasNormal | HasTangent | HasColour, 32, -1, -1, -1, vertices.ToArray(),
                new ushort[] { 0, 1, 2 }, new float[] { 0, 0, 0 }, table.Bytes())),
        };
        return BuildNif(new[] { "cap" }, blocks, new[] { 0 });
    }

    private static byte[] DistinctLightingShader()
    {
        var w = new Writer();
        w.U32(5);
        w.I32(0);
        w.U32(0);
        w.I32(-1);
        w.U32(0x11U);
        w.U32(0x22U);
        foreach (var value in new[] { 0.25f, 0.5f, 2.0f, 3.0f }) w.F32(value);
        w.I32(-1);
        foreach (var value in new[] { 0.5f, 0.25f, 0.125f, 4.0f }) w.F32(value);
        w.I32(1);
        w.U32(3);
        foreach (var value in new[] { 0.5f, 0.25f, 0.75f, 0.1f, 0.2f, 0.3f, 0.875f, 0.125f }) w.F32(value);
        w.F32(BitConverter.UInt32BitsToSingle(0x7F7FFFFFU));
        foreach (var value in new[] { 2.5f, 0.625f, 7.5f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f }) w.F32(value);
        foreach (var value in new[] { 0.1f, 0.2f, 0.3f, 0.4f }) w.F32(value);
        return w.Bytes();
    }

    internal static byte[] DistinctLightingShaderNif()
    {
        var blocks = new List<Block>
        {
            new("BSLightingShaderProperty", DistinctLightingShader()),
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, Array.Empty<int>()),
        };
        return BuildNif(new[] { "fx", "materials\\root.bgsm" }, blocks, new[] { 1 });
    }

    internal static byte[] MeshMaterialNif(ushort alphaFlags, byte alphaThreshold, bool secondRoot = false)
    {
        var vertices = new List<byte>();
        foreach (var at in new[] { 1f, 4f, 7f })
        {
            vertices.AddRange(Vertex(at, at + 1, at + 2).AsSpan(0, 32).ToArray());
        }

        var alpha = new Writer();
        alpha.I32(-1);
        alpha.U32(0);
        alpha.I32(-1);
        alpha.U16(alphaFlags);
        alpha.U8(alphaThreshold);

        var flags = Full | HasUv | HasNormal | HasTangent | HasColour;
        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, new[] { 1 }),
            new("BSTriShape", ShapeBody(flags, 32, -1, 2, 3, vertices.ToArray(), new ushort[] { 0, 1, 2 },
                new float[] { 0, 0, 0 })),
            new("BSLightingShaderProperty", DistinctLightingShader()),
            new("NiAlphaProperty", alpha.Bytes()),
        };
        if (secondRoot) blocks.Add(NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, Array.Empty<int>()));
        return BuildNif(new[] { "fx", "materials\\root.bgsm" }, blocks, secondRoot ? new[] { 0, 4 } : new[] { 0 });
    }

    internal static byte[] OcShellNif()
    {
        var root = new Writer();
        root.I32(-1);
        root.U32(1);
        root.I32(2);
        root.I32(-1);
        root.U32(0);
        root.Transform(new float[] { 0, 0, 0 }, 1.0f);
        root.I32(-1);
        root.U32(1);
        root.I32(1);

        var vertices = new List<byte>();
        foreach (var at in new[] { 0f, 1f, 2f })
        {
            vertices.AddRange(Vertex(at, at + 1, at + 2).AsSpan(0, 16).ToArray());
        }

        var extra = new Writer();
        extra.I32(-1);
        extra.U64(5);
        extra.U32(1);
        extra.U32(1);
        extra.U64(0);
        extra.U32(1);
        extra.U32(0x2088054DU);
        extra.U32(0x500U);
        extra.U32(300U);
        extra.U32(3U);
        uint words = 0;
        foreach (var count in new[] { 200U, 100U, 50U })
        {
            extra.U32(count);
            extra.U32(words);
            words += 3U * count;
        }
        extra.U32(1);
        extra.U32(0);
        foreach (var value in new[] { 1f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f, 0f, 0f, 0f, 1f })
        {
            extra.F32(value);
        }
        extra.U64(5);

        var blocks = new List<Block>
        {
            new("NiNode", root.Bytes()),
            new("BSTriShape", ShapeBody(Full, 16, -1, -1, -1, vertices.ToArray(), new ushort[] { 0, 1, 2 },
                new float[] { 0, 0, 0 })),
            new("BSPackedCombinedSharedGeomDataExtra", extra.Bytes()),
        };
        return BuildNif(new[] { "OcRoot" }, blocks, new[] { 0 });
    }

    internal static byte[] StaticMeshNif()
    {
        // Shipped FO4 12-byte vertex layout (k_desc_12 = 0x0000900000020003):
        // flags = 0x09 (HasVertex | HasNormal), half-float position (8B) + packed normal (4B).
        var vertices = new Writer();
        foreach (var (x, y) in new (ushort, ushort)[] { (0x0000, 0x0000), (0x3C00, 0x0000), (0x0000, 0x3C00) })
        {
            vertices.U16(x);
            vertices.U16(y);
            vertices.U16(0x0000);
            vertices.U16(0x0000);
            vertices.U8(128);
            vertices.U8(128);
            vertices.U8(255);
            vertices.U8(0);
        }

        var shape = new Writer();
        shape.I32(0);
        shape.U32(0);
        shape.I32(-1);
        shape.U32(0);
        shape.Transform(new float[] { 0, 0, 0 }, 1.0f);
        shape.I32(-1);
        for (var i = 0; i < 4; ++i) shape.F32(0);
        shape.I32(-1);
        shape.I32(-1);
        shape.I32(-1);
        shape.U64(0x0000900000020003UL);
        shape.U32(1);
        shape.U16(3);
        shape.U32(42);
        shape.Append(vertices.Bytes());
        foreach (var index in new ushort[] { 0, 1, 2 }) shape.U16(index);

        var blocks = new List<Block>
        {
            NodeBlock("NiNode", 0, new float[] { 0, 0, 0 }, 1.0f, new[] { 1 }),
            new("BSTriShape", shape.Bytes()),
        };
        return BuildNif(new[] { "Rock" }, blocks, new[] { 0 });
    }
}
