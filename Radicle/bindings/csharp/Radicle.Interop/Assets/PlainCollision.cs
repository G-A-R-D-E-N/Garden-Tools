using System.Collections.Generic;
using System.Numerics;
using System.Text;
using System;
using Radicle.Interop.Native;

namespace Radicle.Interop;

public enum PlainCollisionShapeKind : uint
{
    Box = 1,
    Sphere = 2,
    Capsule = 3,
    ConvexHull = 4,
    TriangleMesh = 5,
}

public sealed class PlainCollisionShape
{
    public required uint CollisionIndex { get; init; }
    public required uint Body { get; init; }
    public required PlainCollisionShapeKind Kind { get; init; }
    public required uint Material { get; init; }
    public uint ShapeFlags { get; init; }
    public required Vector3 Origin { get; init; }
    public required float[] Basis { get; init; }
    public required Vector3 HalfExtents { get; init; }
    public required float Radius { get; init; }
    public required Vector3 PointA { get; init; }
    public required Vector3 PointB { get; init; }
    public required float Margin { get; init; }
    public required float[] Points { get; init; }
    public required uint[] Indices { get; init; }
    public required uint[] TriangleMaterials { get; init; }
}

// Invariant: engine axes and metres; Rotation is row-major column-vector like a body Basis; Scale is the node chain's uniform scale and is not folded into Rotation; the root node is not part of the chain.
public sealed record PlainCollisionTransform(Vector3 Translation, float[] Rotation, float Scale)
{
    public static PlainCollisionTransform Identity => new(new Vector3(0, 0, 0), [1, 0, 0, 0, 1, 0, 0, 0, 1], 1f);

    internal static unsafe PlainCollisionTransform FromBuffers(float* translation, float* rotation, float scale)
    {
        var matrix = new float[9];
        for (var i = 0; i < matrix.Length; ++i) matrix[i] = rotation[i];
        return new PlainCollisionTransform(new Vector3(translation[0], translation[1], translation[2]), matrix, scale);
    }
}

// Invariant: the first bhkNPCollisionObject naming the body's system and Body ID; TargetNodeIndex is -1 when its target is not a node.
public sealed record PlainCollisionOwner(int OwnerBlock, int TargetNodeIndex, PlainCollisionTransform Transform);

// Invariant: one matching bhkNPCollisionObject naming a body's system and Body ID, including its raw flags.
public sealed record PlainCollisionOwnerEntry(int OwnerBlock, int TargetNodeIndex, ushort Flags, PlainCollisionTransform Transform);

// Invariant: raw Havok dynamic inertia fields as stored in the packfile.
public sealed record PlainCollisionInertia(float InverseMass, float Mass, float Density, Vector3 InverseInertia, Vector4 InertiaOrientation, ushort MotionPropertiesId);

// Invariant: raw Havok hknpMaterial fields not present on PlainCollisionBody/Motion; SurfaceVelocityObject is -1 when absent.
public sealed record PlainCollisionMaterial(
    byte TriggerManifoldTolerance,
    byte FrictionCombinePolicy,
    byte RestitutionCombinePolicy,
    float WeldingTolerance,
    float MaxContactImpulse,
    float FractionOfClippedImpulseToApply,
    byte MassChangerCategory,
    float MassChangerHeavyObjectFactor,
    float SoftContactForceFactor,
    float SoftContactDampFactor,
    byte SoftContactSeparationVelocity,
    long SurfaceVelocityObject,
    float DisablingCollisionsBetweenCvxCvxDynamicObjectsDistance);

// Invariant: an unsupported Havok shape encountered during packfile decoding.
public sealed record PlainCollisionUnsupportedShape(uint CollisionIndex, ulong ObjectIndex, string ClassName);

// Invariant: bit positions match the winning COLL record's GNAM flags.
[Flags]
public enum CollisionLayerFlags : uint
{
    None = 0,
    TriggerVolume = 1,
    Sensor = 2,
    NavmeshObstacle = 4,
}

public sealed record PlainCollisionAngularLimit(bool Present, float Min, float Max, float Tau);

public sealed record PlainCollisionLinearLimit(bool Present, float Min, float Max, float Tau);

public sealed class PlainCollisionConstraint
{
    public required uint CollisionIndex { get; init; }
    public required int ChildBody { get; init; }
    public required int ParentBody { get; init; }
    public required string Kind { get; init; }
    public required bool Breakable { get; init; }
    public required float BreakThreshold { get; init; }
    public required bool HasFrames { get; init; }
    public required Vector3 PivotA { get; init; }
    public required Vector3 PivotB { get; init; }
    public required float[] RotationA { get; init; }
    public required float[] RotationB { get; init; }
    public required PlainCollisionAngularLimit Twist { get; init; }
    public required PlainCollisionAngularLimit Cone { get; init; }
    public required PlainCollisionAngularLimit Plane { get; init; }
    public required PlainCollisionAngularLimit Hinge { get; init; }
    public required float Friction { get; init; }
    public required bool MotorEnabled { get; init; }
    public required PlainCollisionLinearLimit LinearLimit { get; init; }
    public required bool LinearMotorEnabled { get; init; }
    public required bool SetupStabilization { get; init; }
    public required byte BallSocketMethod { get; init; }
    public required ushort UnreadAtom { get; init; }
}

public sealed class PlainCollisionBone
{
    public required uint CollisionIndex { get; init; }
    public required int Parent { get; init; }
    public required Vector3 Translation { get; init; }
    public required float TranslationW { get; init; }
    public required Vector4 Rotation { get; init; }
    public required Vector3 Scale { get; init; }
    public required float ScaleW { get; init; }
    public required bool LockTranslation { get; init; }
}

// Invariant: damping is per second and velocities are as stored in the Havok motion.
public sealed record PlainCollisionMotion(float GravityFactor, float LinearDamping, float AngularDamping, float MaxLinearVelocity, float MaxAngularVelocity);

public sealed class PlainCollisionBody
{
    public required uint CollisionIndex { get; init; }
    public required uint Body { get; init; }
    public required uint Layer { get; init; }
    public required bool Dynamic { get; init; }
    public required byte TriggerType { get; init; }
    public required float? Mass { get; init; }
    public required Vector3? CenterOfMass { get; init; }
    public required Vector3 Origin { get; init; }
    public required float[] Basis { get; init; }
    public required uint SkippedShapes { get; init; }
    public required IReadOnlyList<PlainCollisionShape> Shapes { get; init; }

    // Invariant: null when no collision object names this body; the body is still listed.
    public PlainCollisionOwner? Owner { get; init; }

    // Invariant: all matching bhkNPCollisionObject owners in block order, including flags.
    public IReadOnlyList<PlainCollisionOwnerEntry> Owners { get; init; } = Array.Empty<PlainCollisionOwnerEntry>();

    // Invariant: raw Havok material values, set for every body.
    public float Friction { get; init; }
    public float StaticFriction { get; init; }
    public float Restitution { get; init; }

    // Invariant: raw Havok packed_filter and decoded fields (Layer is the low 7 bits, 0..127).
    public uint PackedFilter { get; init; }
    public byte BipedPart { get; init; }
    public bool NoCollideCc { get; init; }
    public ushort SystemGroup { get; init; }
    public uint Flags { get; init; }
    public byte Quality { get; init; }
    public ushort MaterialSlot { get; init; }
    public uint MaterialFlags { get; init; }
    public uint ResolvedMaterialCrc { get; init; }

    // Invariant: null unless the body is dynamic and its inertia entry decoded.
    public PlainCollisionInertia? Inertia { get; init; }

    // Invariant: null unless the body is dynamic and its motion decoded.
    public PlainCollisionMotion? Motion { get; init; }

    // Invariant: extended raw Havok hknpMaterial fields decoded from the body's material slot.
    public PlainCollisionMaterial? MaterialDetails { get; init; }
}

public sealed class PlainCollision
{
    private PlainCollision(
        IReadOnlyList<PlainCollisionBody> bodies,
        IReadOnlyList<PlainCollisionShape> shapes,
        IReadOnlyList<PlainCollisionConstraint> constraints,
        IReadOnlyList<PlainCollisionBone> bones,
        IReadOnlyDictionary<uint, int[]> boneToBodyBySystem,
        IReadOnlyList<PlainCollisionUnsupportedShape> unsupportedShapes,
        uint skippedShapes,
        uint undecodableSystems)
    {
        Bodies = bodies;
        Shapes = shapes;
        Constraints = constraints;
        Bones = bones;
        BoneToBodyBySystem = boneToBodyBySystem;
        UnsupportedShapes = unsupportedShapes;
        SkippedShapes = skippedShapes;
        UndecodableSystems = undecodableSystems;
    }

    public IReadOnlyList<PlainCollisionBody> Bodies { get; }
    public IReadOnlyList<PlainCollisionShape> Shapes { get; }
    public IReadOnlyList<PlainCollisionConstraint> Constraints { get; }
    public IReadOnlyList<PlainCollisionBone> Bones { get; }
    public IReadOnlyDictionary<uint, int[]> BoneToBodyBySystem { get; }
    public IReadOnlyList<PlainCollisionUnsupportedShape> UnsupportedShapes { get; }
    public uint SkippedShapes { get; }
    public uint UndecodableSystems { get; }

    public static unsafe PlainCollision FromBytes(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(bytes));
        IntPtr nif = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.NifRead(pointer, (nuint)bytes.Length, &nif));
        }
        try
        {
            IntPtr plain = IntPtr.Zero;
            Call.Check(RadicleNative.NifCollisionPlain(nif, &plain));
            try
            {
                return Read(plain);
            }
            finally
            {
                RadicleNative.CollisionPlainDestroy(plain);
            }
        }
        finally
        {
            RadicleNative.NifDestroy(nif);
        }
    }

    private static unsafe PlainCollision Read(IntPtr plain)
    {
        nuint shapeCount = 0;
        Call.Check(RadicleNative.CollisionPlainShapeCount(plain, &shapeCount));
        var shapes = new PlainCollisionShape[checked((int)shapeCount)];
        for (var index = 0; index < shapes.Length; ++index) shapes[index] = ReadShape(plain, (nuint)index);

        nuint bodyCount = 0;
        Call.Check(RadicleNative.CollisionPlainBodyCount(plain, &bodyCount));
        var bodies = new PlainCollisionBody[checked((int)bodyCount)];
        for (var index = 0; index < bodies.Length; ++index) bodies[index] = ReadBody(plain, (nuint)index, shapes);

        nuint constraintCount = 0;
        Call.Check(RadicleNative.CollisionPlainConstraintCount(plain, &constraintCount));
        var constraints = new PlainCollisionConstraint[checked((int)constraintCount)];
        for (var index = 0; index < constraints.Length; ++index) constraints[index] = ReadConstraint(plain, (nuint)index);

        nuint boneCount = 0;
        Call.Check(RadicleNative.CollisionPlainBoneCount(plain, &boneCount));
        var bones = new PlainCollisionBone[checked((int)boneCount)];
        for (var index = 0; index < bones.Length; ++index) bones[index] = ReadBone(plain, (nuint)index);

        var systemIndices = new HashSet<uint>();
        foreach (var body in bodies) systemIndices.Add(body.CollisionIndex);
        foreach (var constraint in constraints) systemIndices.Add(constraint.CollisionIndex);
        foreach (var bone in bones) systemIndices.Add(bone.CollisionIndex);
        var boneToBodyBySystem = new Dictionary<uint, int[]>();
        foreach (var systemIndex in systemIndices)
        {
            nuint mapCount = 0;
            Call.Check(RadicleNative.CollisionPlainSystemBoneToBodyCount(plain, systemIndex, &mapCount));
            var map = new int[checked((int)mapCount)];
            for (var index = 0; index < map.Length; ++index)
            {
                int mappedBody = -1;
                Call.Check(RadicleNative.CollisionPlainSystemBoneToBodyAt(plain, systemIndex, (nuint)index, &mappedBody));
                map[index] = mappedBody;
            }
            boneToBodyBySystem[systemIndex] = map;
        }

        nuint unsupportedCount = 0;
        Call.Check(RadicleNative.CollisionPlainUnsupportedShapeCount(plain, &unsupportedCount));
        var unsupportedShapes = new PlainCollisionUnsupportedShape[checked((int)unsupportedCount)];
        for (var index = 0; index < unsupportedShapes.Length; ++index)
        {
            uint collisionIndex = 0;
            nuint objIndex = 0;
            byte* classPtr = null;
            nuint classSize = 0;
            Call.Check(RadicleNative.CollisionPlainUnsupportedShapeAt(plain, (nuint)index, &collisionIndex, &objIndex, &classPtr, &classSize));
            var className = Encoding.UTF8.GetString(Call.TakeArray(classPtr, classSize, &RadicleNative.FreeBytes));
            unsupportedShapes[index] = new PlainCollisionUnsupportedShape(collisionIndex, (ulong)objIndex, className);
        }

        uint skipped = 0;
        uint undecodable = 0;
        Call.Check(RadicleNative.CollisionPlainCounts(plain, &skipped, &undecodable));
        return new PlainCollision(bodies, shapes, constraints, bones, boneToBodyBySystem, unsupportedShapes, skipped, undecodable);
    }

    private static unsafe PlainCollisionBody ReadBody(IntPtr plain, nuint index, PlainCollisionShape[] shapes)
    {
        CollisionPlainBody body;
        Call.Check(RadicleNative.CollisionPlainReadBody(plain, index, &body));
        var first = checked((int)body.FirstShape);
        var count = checked((int)body.ShapeCount);
        if (first < 0 || count < 0 || first + count > shapes.Length) throw new InvalidOperationException("a collision body names shapes outside the shape list");
        CollisionPlainPhysics physics;
        Call.Check(RadicleNative.CollisionPlainBodyPhysics(plain, index, &physics));
        CollisionPlainBodyDetails details;
        Call.Check(RadicleNative.CollisionPlainBodyDetailsRead(plain, index, &details));
        CollisionPlainInertia inertia;
        Call.Check(RadicleNative.CollisionPlainBodyInertia(plain, index, &inertia));
        CollisionPlainMaterial material;
        Call.Check(RadicleNative.CollisionPlainBodyMaterial(plain, index, &material));
        var owners = ReadOwners(plain, index);
        return new PlainCollisionBody {
            CollisionIndex = body.CollisionIndex,
            Body = body.Body,
            Layer = body.Layer,
            Dynamic = body.Dynamic != 0,
            TriggerType = body.TriggerType,
            Mass = body.HasMass != 0 ? body.Mass : null,
            CenterOfMass = body.HasCenterOfMass != 0 ? ToVector(body.CenterOfMass) : null,
            Origin = ToVector(body.Origin),
            Basis = ToMatrix(body.Basis),
            SkippedShapes = body.SkippedShapes,
            Shapes = new ArraySegment<PlainCollisionShape>(shapes, first, count),
            Owner = ReadOwner(plain, index),
            Owners = owners,
            Friction = physics.Friction,
            StaticFriction = physics.StaticFriction,
            Restitution = physics.Restitution,
            PackedFilter = details.PackedFilter,
            BipedPart = details.BipedPart,
            NoCollideCc = details.NoCollideCc != 0,
            SystemGroup = details.SystemGroup,
            Flags = details.Flags,
            Quality = details.Quality,
            MaterialSlot = details.MaterialSlot,
            MaterialFlags = details.MaterialFlags,
            ResolvedMaterialCrc = details.ResolvedMaterialCrc,
            Inertia = inertia.HasInertia != 0
                ? new PlainCollisionInertia(inertia.InverseMass, inertia.Mass, inertia.Density, ToVector(inertia.InverseInertia), ToVector4(inertia.InertiaOrientation), inertia.MotionPropertiesId)
                : null,
            Motion = physics.HasMotion != 0
                ? new PlainCollisionMotion(physics.GravityFactor, physics.LinearDamping, physics.AngularDamping, physics.MaxLinearVelocity, physics.MaxAngularVelocity)
                : null,
            MaterialDetails = new PlainCollisionMaterial(
                material.TriggerManifoldTolerance,
                material.FrictionCombinePolicy,
                material.RestitutionCombinePolicy,
                material.WeldingTolerance,
                material.MaxContactImpulse,
                material.FractionOfClippedImpulseToApply,
                material.MassChangerCategory,
                material.MassChangerHeavyObjectFactor,
                material.SoftContactForceFactor,
                material.SoftContactDampFactor,
                material.SoftContactSeparationVelocity,
                material.SurfaceVelocityObject,
                material.DisablingCollisionsBetweenCvxCvxDynamicObjectsDistance),
        };
    }

    private static unsafe PlainCollisionOwner? ReadOwner(IntPtr plain, nuint index)
    {
        int ownerBlock = -1;
        int targetNode = -1;
        var translation = stackalloc float[3];
        var rotation = stackalloc float[9];
        float scale = 1f;
        Call.Check(RadicleNative.CollisionPlainBodyOwner(plain, index, &ownerBlock, &targetNode, translation, rotation, &scale));
        return ownerBlock < 0 ? null : new PlainCollisionOwner(ownerBlock, targetNode, PlainCollisionTransform.FromBuffers(translation, rotation, scale));
    }

    private static unsafe IReadOnlyList<PlainCollisionOwnerEntry> ReadOwners(IntPtr plain, nuint index)
    {
        nuint ownerCount = 0;
        Call.Check(RadicleNative.CollisionPlainBodyOwnerCount(plain, index, &ownerCount));
        if (ownerCount == 0) return Array.Empty<PlainCollisionOwnerEntry>();
        var owners = new PlainCollisionOwnerEntry[checked((int)ownerCount)];
        for (var i = 0; i < owners.Length; ++i)
        {
            CollisionPlainOwnerInfo info;
            Call.Check(RadicleNative.CollisionPlainBodyOwnerRead(plain, index, (nuint)i, &info));
            owners[i] = new PlainCollisionOwnerEntry(
                info.OwnerBlock,
                info.TargetNode,
                info.Flags,
                PlainCollisionTransform.FromBuffers(info.Translation, info.Rotation, info.Scale));
        }
        return owners;
    }

    private static unsafe PlainCollisionConstraint ReadConstraint(IntPtr plain, nuint index)
    {
        CollisionPlainConstraint c;
        Call.Check(RadicleNative.CollisionPlainReadConstraint(plain, index, &c));
        byte* kindPtr = null;
        nuint kindSize = 0;
        Call.Check(RadicleNative.CollisionPlainConstraintKind(plain, index, &kindPtr, &kindSize));
        var kind = Encoding.UTF8.GetString(Call.TakeArray(kindPtr, kindSize, &RadicleNative.FreeBytes));
        return new PlainCollisionConstraint {
            CollisionIndex = c.CollisionIndex,
            ChildBody = c.ChildBody,
            ParentBody = c.ParentBody,
            Kind = kind,
            Breakable = c.Breakable != 0,
            BreakThreshold = c.BreakThreshold,
            HasFrames = c.HasFrames != 0,
            PivotA = ToVector(c.PivotA),
            PivotB = ToVector(c.PivotB),
            RotationA = ToMatrix(c.RotationA),
            RotationB = ToMatrix(c.RotationB),
            Twist = new PlainCollisionAngularLimit(c.Twist.Present != 0, c.Twist.Min, c.Twist.Max, c.Twist.Tau),
            Cone = new PlainCollisionAngularLimit(c.Cone.Present != 0, c.Cone.Min, c.Cone.Max, c.Cone.Tau),
            Plane = new PlainCollisionAngularLimit(c.Plane.Present != 0, c.Plane.Min, c.Plane.Max, c.Plane.Tau),
            Hinge = new PlainCollisionAngularLimit(c.Hinge.Present != 0, c.Hinge.Min, c.Hinge.Max, c.Hinge.Tau),
            Friction = c.Friction,
            MotorEnabled = c.MotorEnabled != 0,
            LinearLimit = new PlainCollisionLinearLimit(c.LinearLimit.Present != 0, c.LinearLimit.Min, c.LinearLimit.Max, c.LinearLimit.Tau),
            LinearMotorEnabled = c.LinearMotorEnabled != 0,
            SetupStabilization = c.SetupStabilization != 0,
            BallSocketMethod = c.BallSocketMethod,
            UnreadAtom = c.UnreadAtom,
        };
    }

    private static unsafe PlainCollisionBone ReadBone(IntPtr plain, nuint index)
    {
        CollisionPlainBone b;
        Call.Check(RadicleNative.CollisionPlainReadBone(plain, index, &b));
        return new PlainCollisionBone {
            CollisionIndex = b.CollisionIndex,
            Parent = b.Parent,
            Translation = ToVector(b.Translation),
            TranslationW = b.TranslationW,
            Rotation = ToVector4(b.Rotation),
            Scale = ToVector(b.Scale),
            ScaleW = b.ScaleW,
            LockTranslation = b.LockTranslation != 0,
        };
    }

    private static unsafe PlainCollisionShape ReadShape(IntPtr plain, nuint index)
    {
        CollisionPlainShape shape;
        Call.Check(RadicleNative.CollisionPlainReadShape(plain, index, &shape));
        uint shapeFlags = 0;
        Call.Check(RadicleNative.CollisionPlainShapeFlags(plain, index, &shapeFlags));
        uint* indices = null;
        nuint indexCount = 0;
        Call.Check(RadicleNative.CollisionPlainShapeIndices(plain, index, &indices, &indexCount));
        var indexValues = Call.TakeNodeRefs(indices, indexCount);
        uint* materials = null;
        nuint materialCount = 0;
        Call.Check(RadicleNative.CollisionPlainShapeTriangleMaterials(plain, index, &materials, &materialCount));
        var materialValues = Call.TakeNodeRefs(materials, materialCount);
        return new PlainCollisionShape {
            CollisionIndex = shape.CollisionIndex,
            Body = shape.Body,
            Kind = (PlainCollisionShapeKind)shape.Kind,
            Material = shape.Material,
            ShapeFlags = shapeFlags,
            Origin = ToVector(shape.Origin),
            Basis = ToMatrix(shape.Basis),
            HalfExtents = ToVector(shape.HalfExtents),
            Radius = shape.Radius,
            PointA = ToVector(shape.PointA),
            PointB = ToVector(shape.PointB),
            Margin = shape.Margin,
            Points = Call.ReadFloats(plain, index, RadicleNative.CollisionPlainShapePoints),
            Indices = indexValues,
            TriangleMaterials = materialValues,
        };
    }

    private static unsafe Vector3 ToVector(float* values) => new(values[0], values[1], values[2]);

    private static unsafe Vector4 ToVector4(float* values) => new(values[0], values[1], values[2], values[3]);

    private static unsafe float[] ToMatrix(float* values)
    {
        var result = new float[9];
        for (var i = 0; i < result.Length; ++i) result[i] = values[i];
        return result;
    }
}

public sealed class PlainCollisionNames : IDisposable
{
    private readonly CollisionNamesHandle _handle;

    private PlainCollisionNames(IntPtr handle) => _handle = new CollisionNamesHandle(handle);

    private HandleUse Use() => new(_handle, nameof(PlainCollisionNames));

    public static unsafe PlainCollisionNames Build(RadicleEnvironment environment)
    {
        ArgumentNullException.ThrowIfNull(environment);
        IntPtr handle = IntPtr.Zero;
        using (var use = environment.Use())
        {
            Call.Check(RadicleNative.CollisionNamesBuild(use.Pointer, &handle));
        }
        return new PlainCollisionNames(handle);
    }

    public void Dispose() => _handle.Dispose();

    public unsafe string? Layer(uint layer)
    {
        using var use = Use();
        IntPtr name = IntPtr.Zero;
        Call.Check(RadicleNative.CollisionNamesLayer(use.Pointer, layer, &name));
        return Utf8.Read(name);
    }

    // Invariant: data-defined from the winning COLL CollidesWith lists: true only for a layer whose list is empty and that no other layer lists; false for an unnamed layer or one past LayerCount.
    public unsafe bool CollidesWithNothing(uint layer)
    {
        using var use = Use();
        int flag = 0;
        Call.Check(RadicleNative.CollisionNamesLayerCollidesWithNothing(use.Pointer, layer, &flag));
        return flag != 0;
    }

    // Invariant: the layer indexes its winning COLL CollidesWith list names, ascending and unique, copied out of the table; empty for an unnamed layer, a gap, one past LayerCount or a layer with no list.
    public unsafe uint[] CollidesWith(uint layer)
    {
        using var use = Use();
        uint* values = null;
        nuint count = 0;
        Call.Check(RadicleNative.CollisionNamesLayerCollidesWith(use.Pointer, layer, &values, &count));
        return Call.Copy<uint>((IntPtr)values, count);
    }

    public unsafe string? Material(uint material)
    {
        using var use = Use();
        IntPtr name = IntPtr.Zero;
        Call.Check(RadicleNative.CollisionNamesMaterial(use.Pointer, material, &name));
        return Utf8.Read(name);
    }

    // Invariant: ascending id order; null at or past MaterialCount.
    public unsafe (uint Id, string Name)? MaterialAt(int index)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        using var use = Use();
        uint id = 0;
        IntPtr name = IntPtr.Zero;
        Call.Check(RadicleNative.CollisionNamesMaterialAt(use.Pointer, (nuint)index, &id, &name));
        return Utf8.Read(name) is { } text ? (id, text) : null;
    }

    // Invariant: returns the winning MATT record's BNAM buoyancy float (0.0 when absent or truncated), or null if the material CRC is not in the table.
    public unsafe float? MaterialBuoyancy(uint material)
    {
        using var use = Use();
        float buoyancy = 0.0f;
        int found = 0;
        Call.Check(RadicleNative.CollisionNamesMaterialBuoyancy(use.Pointer, material, &buoyancy, &found));
        return found != 0 ? buoyancy : null;
    }

    // Invariant: returns the winning COLL record's GNAM flags (0 when absent or truncated), or null for an unnamed or out-of-range layer.
    public unsafe CollisionLayerFlags? LayerFlags(uint layer)
    {
        using var use = Use();
        uint flags = 0;
        int found = 0;
        Call.Check(RadicleNative.CollisionNamesLayerFlags(use.Pointer, layer, &flags, &found));
        return found != 0 ? (CollisionLayerFlags)flags : null;
    }

    // Invariant: returns the winning MATT record's FNAM flags (0 when absent or truncated), or null if the material CRC is not in the table.
    public unsafe uint? MaterialFlags(uint material)
    {
        using var use = Use();
        uint flags = 0;
        int found = 0;
        Call.Check(RadicleNative.CollisionNamesMaterialFlags(use.Pointer, material, &flags, &found));
        return found != 0 ? flags : null;
    }

    // Invariant: returns the winning MATT record's raw PNAM parent material form ID (0 when absent or truncated), or null if the material CRC is not in the table.
    public unsafe uint? MaterialParentFormId(uint material)
    {
        using var use = Use();
        uint formId = 0;
        int found = 0;
        Call.Check(RadicleNative.CollisionNamesMaterialParentFormId(use.Pointer, material, &formId, &found));
        return found != 0 ? formId : null;
    }

    // Invariant: returns the winning MATT record's raw HNAM Havok impact data set form ID (0 when absent or truncated), or null if the material CRC is not in the table.
    public unsafe uint? MaterialHavokImpactDatasetFormId(uint material)
    {
        using var use = Use();
        uint formId = 0;
        int found = 0;
        Call.Check(RadicleNative.CollisionNamesMaterialHavokImpactDatasetFormId(use.Pointer, material, &formId, &found));
        return found != 0 ? formId : null;
    }

    public int LayerCount
    {
        get
        {
            Counts(out var layers, out _);
            return layers;
        }
    }

    public int MaterialCount
    {
        get
        {
            Counts(out _, out var materials);
            return materials;
        }
    }

    private unsafe void Counts(out int layers, out int materials)
    {
        using var use = Use();
        nuint layerCount = 0;
        nuint materialCount = 0;
        Call.Check(RadicleNative.CollisionNamesCounts(use.Pointer, &layerCount, &materialCount));
        layers = checked((int)layerCount);
        materials = checked((int)materialCount);
    }
}

public sealed class NifAnimControlled
{
    public required string NodeName { get; init; }
    public required string ControllerType { get; init; }
    public required string InterpolatorId { get; init; }
    public required int InterpolatorRef { get; init; }
    public required int ControllerRef { get; init; }
    public required byte Priority { get; init; }
    /// <summary>Invariant: the shader variable a shader property controller drives (effect shader: 0 emissive multiple, 5 alpha), -1 for any other controller.</summary>
    public int ControlledVariable { get; init; } = -1;
}

public sealed class NifAnimSequenceInfo
{
    public required int Block { get; init; }
    public required string Name { get; init; }
    public required float Weight { get; init; }
    public required int TextKeysRef { get; init; }
    public required uint Cycle { get; init; }
    public required float Frequency { get; init; }
    public required float StartTime { get; init; }
    public required float StopTime { get; init; }
    public required int ManagerRef { get; init; }
    public required string AccumRoot { get; init; }
    public required NifAnimControlled[] Controlled { get; init; }
}

public sealed class NifAnimTextKeyInfo
{
    public required float Time { get; init; }
    public required string Text { get; init; }
}

public sealed class NifAnimGraphInfo
{
    public required int Block { get; init; }
    public required string GraphFile { get; init; }
    public required bool ControlsBaseSkeleton { get; init; }
}

public sealed class NifAnimPoseInfo
{
    public required string NodeName { get; init; }
    public required System.Numerics.Vector3 Translation { get; init; }
    public required System.Numerics.Vector4 Rotation { get; init; }
    public required float Scale { get; init; }
}

public sealed class NifAnimManagerInfo
{
    public required int Block { get; init; }
    public required int Cumulative { get; init; }
    public required int[] SequenceBlocks { get; init; }
}

public sealed class NifAnimValueKeyFrame
{
    public required float Time { get; init; }
    public required System.Numerics.Vector3 Value { get; init; }
    public required System.Numerics.Vector3 Forward { get; init; }
    public required System.Numerics.Vector3 Backward { get; init; }
    public required System.Numerics.Vector3 Tbc { get; init; }
}

public sealed class NifAnimValueKeys
{
    public required int Components { get; init; }
    public required uint Interpolation { get; init; }
    public required int DataRef { get; init; }
    public required System.Numerics.Vector3 Pose { get; init; }
    public required NifAnimValueKeyFrame[] Keys { get; init; }
}

public sealed class NifAnimFile : IDisposable
{
    private readonly NifAnimHandle _handle;

    private NifAnimFile(IntPtr handle) => _handle = new NifAnimHandle(handle);

    private HandleUse Use() => new(_handle, nameof(NifAnimFile));

    public static unsafe NifAnimFile FromBytes(ReadOnlySpan<byte> bytes)
    {
        if (bytes.IsEmpty) throw new ArgumentException("a NIF needs at least a header", nameof(bytes));
        IntPtr handle = IntPtr.Zero;
        fixed (byte* pointer = bytes)
        {
            Call.Check(RadicleNative.NifAnimRead(pointer, (nuint)bytes.Length, &handle));
        }
        return new NifAnimFile(handle);
    }

    public void Dispose() => _handle.Dispose();

    public unsafe IReadOnlyList<NifAnimSequenceInfo> Sequences
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimSequenceCount(use.Pointer, &count));
            var outList = new List<NifAnimSequenceInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i) outList.Add(ReadSequence(i));
            return outList;
        }
    }

    public unsafe IReadOnlyList<int> SequenceBlocks
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimSequenceCount(use.Pointer, &count));
            var outList = new int[checked((int)count)];
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimSequence seq;
                Call.Check(RadicleNative.NifAnimReadSequence(use.Pointer, i, &seq));
                outList[checked((int)i)] = checked((int)seq.Block);
            }
            return outList;
        }
    }

    public unsafe IReadOnlyList<NifAnimManagerInfo> Managers
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimManagerCount(use.Pointer, &count));
            var outList = new List<NifAnimManagerInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimManager manager;
                Call.Check(RadicleNative.NifAnimReadManager(use.Pointer, i, &manager));
                var sequences = new int[checked((int)manager.SequenceCount)];
                var native = (uint*)manager.Sequences;
                for (var s = 0; s < sequences.Length; ++s) sequences[s] = checked((int)native[s]);
                outList.Add(new NifAnimManagerInfo {
                    Block = checked((int)manager.Block),
                    Cumulative = manager.Cumulative,
                    SequenceBlocks = sequences,
                });
            }
            return outList;
        }
    }

    public unsafe NifAnimValueKeys ReadValueKeys(int interpolatorBlock)
    {
        using var use = Use();
        Native.NifAnimValueKeyInfo info;
        Call.Check(RadicleNative.NifAnimReadValueKeys(use.Pointer, (uint)interpolatorBlock, &info));
        var keys = new NifAnimValueKeyFrame[checked((int)info.KeyCount)];
        for (var i = 0; i < keys.Length; ++i)
        {
            Native.NifAnimValueKey key;
            Call.Check(RadicleNative.NifAnimReadValueKey(use.Pointer, (uint)interpolatorBlock, (nuint)i, &key));
            keys[i] = new NifAnimValueKeyFrame {
                Time = key.Time,
                Value = new System.Numerics.Vector3(key.Value[0], key.Value[1], key.Value[2]),
                Forward = new System.Numerics.Vector3(key.Forward[0], key.Forward[1], key.Forward[2]),
                Backward = new System.Numerics.Vector3(key.Backward[0], key.Backward[1], key.Backward[2]),
                Tbc = new System.Numerics.Vector3(key.Tbc[0], key.Tbc[1], key.Tbc[2]),
            };
        }
        return new NifAnimValueKeys {
            Components = checked((int)info.Components),
            Interpolation = info.Interpolation,
            DataRef = info.DataRef,
            Pose = new System.Numerics.Vector3(info.Pose[0], info.Pose[1], info.Pose[2]),
            Keys = keys,
        };
    }

    private unsafe NifAnimSequenceInfo ReadSequence(nuint index)
    {
        using var use = Use();
        NifAnimSequence seq;
        Call.Check(RadicleNative.NifAnimReadSequence(use.Pointer, index, &seq));
        byte* name = null; nuint nameSize = 0;
        Call.Check(RadicleNative.NifAnimSequenceName(use.Pointer, index, &name, &nameSize));
        byte* accum = null; nuint accumSize = 0;
        Call.Check(RadicleNative.NifAnimSequenceAccumRoot(use.Pointer, index, &accum, &accumSize));
        nuint controlledCount = 0;
        Call.Check(RadicleNative.NifAnimControlledCount(use.Pointer, index, &controlledCount));
        var controlled = new NifAnimControlled[checked((int)controlledCount)];
        for (nuint s = 0; s < controlledCount; ++s) controlled[checked((int)s)] = ReadControlled(index, s);
        return new NifAnimSequenceInfo {
            Block = checked((int)seq.Block),
            Name = Call.TakeLatin1(name, nameSize),
            Weight = seq.Weight,
            TextKeysRef = seq.TextKeysRef,
            Cycle = seq.Cycle,
            Frequency = seq.Frequency,
            StartTime = seq.StartTime,
            StopTime = seq.StopTime,
            ManagerRef = seq.ManagerRef,
            AccumRoot = Call.TakeLatin1(accum, accumSize),
            Controlled = controlled,
        };
    }

    private unsafe NifAnimControlled ReadControlled(nuint index, nuint slot)
    {
        using var use = Use();
        Native.NifAnimControlled entry;
        Call.Check(RadicleNative.NifAnimReadControlled(use.Pointer, index, slot, &entry));
        byte* node = null; nuint nodeSize = 0;
        Call.Check(RadicleNative.NifAnimControlledNode(use.Pointer, index, slot, &node, &nodeSize));
        byte* ctype = null; nuint ctypeSize = 0;
        Call.Check(RadicleNative.NifAnimControlledControllerType(use.Pointer, index, slot, &ctype, &ctypeSize));
        byte* iid = null; nuint iidSize = 0;
        Call.Check(RadicleNative.NifAnimControlledInterpolatorId(use.Pointer, index, slot, &iid, &iidSize));
        int variable = -1;
        Call.Check(RadicleNative.NifAnimControlledVariable(use.Pointer, index, slot, &variable));
        return new NifAnimControlled {
            NodeName = Call.TakeLatin1(node, nodeSize),
            ControllerType = Call.TakeLatin1(ctype, ctypeSize),
            InterpolatorId = Call.TakeLatin1(iid, iidSize),
            InterpolatorRef = entry.InterpolatorRef,
            ControllerRef = entry.ControllerRef,
            Priority = entry.Priority,
            ControlledVariable = variable,
        };
    }

    public unsafe IReadOnlyList<NifAnimTextKeyInfo> ReadTextKeys(int block)
    {
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.NifAnimTextKeyCount(use.Pointer, (uint)block, &count));
        var outList = new List<NifAnimTextKeyInfo>(checked((int)count));
        for (nuint i = 0; i < count; ++i)
        {
            NifAnimTextKey key;
            Call.Check(RadicleNative.NifAnimReadTextKey(use.Pointer, (uint)block, i, &key));
            byte* text = null; nuint textSize = 0;
            Call.Check(RadicleNative.NifAnimTextKeyText(use.Pointer, (uint)block, i, &text, &textSize));
            outList.Add(new NifAnimTextKeyInfo { Time = key.Time, Text = Call.TakeLatin1(text, textSize) });
        }
        return outList;
    }

    public unsafe IReadOnlyList<NifAnimGraphInfo> Graphs
    {
        get
        {
            using var use = Use();
            nuint count = 0;
            Call.Check(RadicleNative.NifAnimGraphCount(use.Pointer, &count));
            var outList = new List<NifAnimGraphInfo>(checked((int)count));
            for (nuint i = 0; i < count; ++i)
            {
                NifAnimGraph graph;
                Call.Check(RadicleNative.NifAnimReadGraph(use.Pointer, i, &graph));
                byte* file = null; nuint fileSize = 0;
                Call.Check(RadicleNative.NifAnimGraphFile(use.Pointer, i, &file, &fileSize));
                outList.Add(new NifAnimGraphInfo {
                    Block = checked((int)graph.Block),
                    GraphFile = Call.TakeLatin1(file, fileSize),
                    ControlsBaseSkeleton = graph.ControlsBaseSkeleton != 0,
                });
            }
            return outList;
        }
    }

    public unsafe IReadOnlyList<NifAnimPoseInfo> Evaluate(int sequenceBlock, float time)
    {
        using var use = Use();
        nuint count = 0;
        Call.Check(RadicleNative.NifAnimEvaluateCount(use.Pointer, (uint)sequenceBlock, time, &count));
        var outList = new List<NifAnimPoseInfo>(checked((int)count));
        for (nuint i = 0; i < count; ++i)
        {
            byte* node = null; nuint nodeSize = 0;
            Call.Check(RadicleNative.NifAnimEvaluateNode(use.Pointer, (uint)sequenceBlock, time, i, &node, &nodeSize));
            NifAnimPose pose;
            Call.Check(RadicleNative.NifAnimEvaluatePose(use.Pointer, (uint)sequenceBlock, time, i, &pose));
            outList.Add(new NifAnimPoseInfo {
                NodeName = Call.TakeLatin1(node, nodeSize),
                Translation = new System.Numerics.Vector3(pose.Translation[0], pose.Translation[1], pose.Translation[2]),
                Rotation = new System.Numerics.Vector4(pose.Rotation[0], pose.Rotation[1], pose.Rotation[2], pose.Rotation[3]),
                Scale = pose.Scale,
            });
        }
        return outList;
    }
}
