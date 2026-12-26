using System;

namespace Flash.Geom;

public class Point
{
    public Point(double x = 0, double y = 0)
    {
        X = x;
        Y = y;
    }

    public double X { get; set; }

    public double Y { get; set; }

    public double Length => Math.Sqrt(X * X + Y * Y);

    public Point Add(Point v) => new Point(X + v.X, Y + v.Y);

    public Point Subtract(Point v) => new Point(X - v.X, Y - v.Y);

    public Point Clone() => new Point(X, Y);

    public void Normalize(double thickness = 1)
    {
        double length = Length;
        if (length == 0)
        {
            return;
        }
        double scale = thickness / length;
        X *= scale;
        Y *= scale;
    }

    public void Offset(double dx, double dy)
    {
        X += dx;
        Y += dy;
    }

    public bool Equals(Point? toCompare) => toCompare != null && X == toCompare.X && Y == toCompare.Y;

    public static double Distance(Point pt1, Point pt2)
    {
        double dx = pt1.X - pt2.X;
        double dy = pt1.Y - pt2.Y;
        return Math.Sqrt(dx * dx + dy * dy);
    }

    public static Point Interpolate(Point pt1, Point pt2, double f) =>
        new Point(pt2.X + f * (pt1.X - pt2.X), pt2.Y + f * (pt1.Y - pt2.Y));

    public static Point Polar(double len, double angle) => new Point(len * Math.Cos(angle), len * Math.Sin(angle));

    public override string ToString() => "(x=" + Ops.ToString(X) + ", y=" + Ops.ToString(Y) + ")";
}

public class Rectangle
{
    public Rectangle(double x = 0, double y = 0, double width = 0, double height = 0)
    {
        X = x;
        Y = y;
        Width = width;
        Height = height;
    }

    public double X { get; set; }

    public double Y { get; set; }

    public double Width { get; set; }

    public double Height { get; set; }

    public double Left
    {
        get => X;
        set
        {
            Width += X - value;
            X = value;
        }
    }

    public double Top
    {
        get => Y;
        set
        {
            Height += Y - value;
            Y = value;
        }
    }

    public double Right
    {
        get => X + Width;
        set => Width = value - X;
    }

    public double Bottom
    {
        get => Y + Height;
        set => Height = value - Y;
    }

    public Point TopLeft
    {
        get => new Point(Left, Top);
        set
        {
            Left = value.X;
            Top = value.Y;
        }
    }

    public Point BottomRight
    {
        get => new Point(Right, Bottom);
        set
        {
            Right = value.X;
            Bottom = value.Y;
        }
    }

    public bool IsEmpty() => !(Width > 0) || !(Height > 0);

    public void SetEmpty()
    {
        X = 0;
        Y = 0;
        Width = 0;
        Height = 0;
    }

    public Rectangle Clone() => new Rectangle(X, Y, Width, Height);

    public bool Contains(double x, double y) => x >= X && x < X + Width && y >= Y && y < Y + Height;

    public bool ContainsPoint(Point point) => Contains(point.X, point.Y);

    public bool ContainsRect(Rectangle rect) =>
        rect.X >= X && rect.Y >= Y && rect.Right <= Right && rect.Bottom <= Bottom;

    public bool Intersects(Rectangle toIntersect)
    {
        if (IsEmpty() || toIntersect.IsEmpty())
        {
            return false;
        }
        return X < toIntersect.Right && toIntersect.X < Right && Y < toIntersect.Bottom && toIntersect.Y < Bottom;
    }

    public Rectangle Intersection(Rectangle toIntersect)
    {
        if (!Intersects(toIntersect))
        {
            return new Rectangle();
        }
        double left = Math.Max(X, toIntersect.X);
        double top = Math.Max(Y, toIntersect.Y);
        double right = Math.Min(Right, toIntersect.Right);
        double bottom = Math.Min(Bottom, toIntersect.Bottom);
        return new Rectangle(left, top, right - left, bottom - top);
    }

    public Rectangle Union(Rectangle toUnion)
    {
        if (IsEmpty())
        {
            return toUnion.Clone();
        }
        if (toUnion.IsEmpty())
        {
            return Clone();
        }
        double left = Math.Min(X, toUnion.X);
        double top = Math.Min(Y, toUnion.Y);
        double right = Math.Max(Right, toUnion.Right);
        double bottom = Math.Max(Bottom, toUnion.Bottom);
        return new Rectangle(left, top, right - left, bottom - top);
    }

    public void Inflate(double dx, double dy)
    {
        X -= dx;
        Width += 2 * dx;
        Y -= dy;
        Height += 2 * dy;
    }

    public void InflatePoint(Point point) => Inflate(point.X, point.Y);

    public void Offset(double dx, double dy)
    {
        X += dx;
        Y += dy;
    }

    public void OffsetPoint(Point point) => Offset(point.X, point.Y);

    public bool Equals(Rectangle? toCompare) =>
        toCompare != null && X == toCompare.X && Y == toCompare.Y && Width == toCompare.Width &&
        Height == toCompare.Height;

    public override string ToString() =>
        "(x=" + Ops.ToString(X) + ", y=" + Ops.ToString(Y) + ", w=" + Ops.ToString(Width) + ", h=" +
        Ops.ToString(Height) + ")";
}

public class Matrix
{
    public Matrix(double a = 1, double b = 0, double c = 0, double d = 1, double tx = 0, double ty = 0)
    {
        A = a;
        B = b;
        C = c;
        D = d;
        Tx = tx;
        Ty = ty;
    }

    public double A { get; set; }

    public double B { get; set; }

    public double C { get; set; }

    public double D { get; set; }

    public double Tx { get; set; }

    public double Ty { get; set; }

    public Matrix Clone() => new Matrix(A, B, C, D, Tx, Ty);

    public void Identity()
    {
        A = 1;
        B = 0;
        C = 0;
        D = 1;
        Tx = 0;
        Ty = 0;
    }

    public void Concat(Matrix m)
    {
        double a = A * m.A + B * m.C;
        double b = A * m.B + B * m.D;
        double c = C * m.A + D * m.C;
        double d = C * m.B + D * m.D;
        double tx = Tx * m.A + Ty * m.C + m.Tx;
        double ty = Tx * m.B + Ty * m.D + m.Ty;
        A = a;
        B = b;
        C = c;
        D = d;
        Tx = tx;
        Ty = ty;
    }

    public void Translate(double dx, double dy)
    {
        Tx += dx;
        Ty += dy;
    }

    public void Scale(double sx, double sy) => Concat(new Matrix(sx, 0, 0, sy, 0, 0));

    public void Rotate(double angle)
    {
        double cos = Math.Cos(angle);
        double sin = Math.Sin(angle);
        Concat(new Matrix(cos, sin, -sin, cos, 0, 0));
    }

    public Point TransformPoint(Point point) =>
        new Point(A * point.X + C * point.Y + Tx, B * point.X + D * point.Y + Ty);

    public Point DeltaTransformPoint(Point point) =>
        new Point(A * point.X + C * point.Y, B * point.X + D * point.Y);

    public bool TryInvert()
    {
        double det = A * D - B * C;
        if (det == 0 || double.IsNaN(det))
        {
            return false;
        }
        double a = D / det;
        double b = -B / det;
        double c = -C / det;
        double d = A / det;
        double tx = (C * Ty - D * Tx) / det;
        double ty = (B * Tx - A * Ty) / det;
        A = a;
        B = b;
        C = c;
        D = d;
        Tx = tx;
        Ty = ty;
        return true;
    }

    public void Invert() => TryInvert();

    public void CreateBox(double scaleX, double scaleY, double rotation = 0, double tx = 0, double ty = 0)
    {
        double cos = Math.Cos(rotation);
        double sin = Math.Sin(rotation);
        A = cos * scaleX;
        B = sin * scaleX;
        C = -sin * scaleY;
        D = cos * scaleY;
        Tx = tx;
        Ty = ty;
    }

    public override string ToString() =>
        "(a=" + Ops.ToString(A) + ", b=" + Ops.ToString(B) + ", c=" + Ops.ToString(C) + ", d=" + Ops.ToString(D) +
        ", tx=" + Ops.ToString(Tx) + ", ty=" + Ops.ToString(Ty) + ")";
}

public class ColorTransform
{
    public ColorTransform(double redMultiplier = 1, double greenMultiplier = 1, double blueMultiplier = 1,
                          double alphaMultiplier = 1, double redOffset = 0, double greenOffset = 0,
                          double blueOffset = 0, double alphaOffset = 0)
    {
        RedMultiplier = redMultiplier;
        GreenMultiplier = greenMultiplier;
        BlueMultiplier = blueMultiplier;
        AlphaMultiplier = alphaMultiplier;
        RedOffset = redOffset;
        GreenOffset = greenOffset;
        BlueOffset = blueOffset;
        AlphaOffset = alphaOffset;
    }

    public double RedMultiplier { get; set; }

    public double GreenMultiplier { get; set; }

    public double BlueMultiplier { get; set; }

    public double AlphaMultiplier { get; set; }

    public double RedOffset { get; set; }

    public double GreenOffset { get; set; }

    public double BlueOffset { get; set; }

    public double AlphaOffset { get; set; }

    public uint Color
    {
        get => (Channel(RedOffset) << 16) | (Channel(GreenOffset) << 8) | Channel(BlueOffset);
        set
        {
            RedMultiplier = 0;
            GreenMultiplier = 0;
            BlueMultiplier = 0;
            RedOffset = (value >> 16) & 0xFF;
            GreenOffset = (value >> 8) & 0xFF;
            BlueOffset = value & 0xFF;
        }
    }

    private static uint Channel(double offset)
    {
        if (double.IsNaN(offset))
        {
            return 0;
        }
        return (uint)Math.Min(255, Math.Max(0, Math.Truncate(offset)));
    }

    public void Concat(ColorTransform second)
    {
        RedOffset = RedOffset * second.RedMultiplier + second.RedOffset;
        GreenOffset = GreenOffset * second.GreenMultiplier + second.GreenOffset;
        BlueOffset = BlueOffset * second.BlueMultiplier + second.BlueOffset;
        AlphaOffset = AlphaOffset * second.AlphaMultiplier + second.AlphaOffset;
        RedMultiplier *= second.RedMultiplier;
        GreenMultiplier *= second.GreenMultiplier;
        BlueMultiplier *= second.BlueMultiplier;
        AlphaMultiplier *= second.AlphaMultiplier;
    }

    public override string ToString() =>
        "(redMultiplier=" + Ops.ToString(RedMultiplier) + ", greenMultiplier=" + Ops.ToString(GreenMultiplier) +
        ", blueMultiplier=" + Ops.ToString(BlueMultiplier) + ", alphaMultiplier=" + Ops.ToString(AlphaMultiplier) +
        ", redOffset=" + Ops.ToString(RedOffset) + ", greenOffset=" + Ops.ToString(GreenOffset) +
        ", blueOffset=" + Ops.ToString(BlueOffset) + ", alphaOffset=" + Ops.ToString(AlphaOffset) + ")";
}

public class Transform
{
    public Transform()
    {
        Matrix = new Matrix();
        ColorTransform = new ColorTransform();
    }

    public Matrix Matrix { get; set; }

    public ColorTransform ColorTransform { get; set; }
}

public class Vector3D
{
    public Vector3D(double x = 0, double y = 0, double z = 0, double w = 0)
    {
        X = x;
        Y = y;
        Z = z;
        W = w;
    }

    public double X { get; set; }

    public double Y { get; set; }

    public double Z { get; set; }

    public double W { get; set; }

    public double Length => Math.Sqrt(LengthSquared);

    public double LengthSquared => X * X + Y * Y + Z * Z;

    public Vector3D Add(Vector3D a) => new Vector3D(X + a.X, Y + a.Y, Z + a.Z);

    public Vector3D Subtract(Vector3D a) => new Vector3D(X - a.X, Y - a.Y, Z - a.Z);

    public double DotProduct(Vector3D a) => X * a.X + Y * a.Y + Z * a.Z;

    public Vector3D CrossProduct(Vector3D a) =>
        new Vector3D(Y * a.Z - Z * a.Y, Z * a.X - X * a.Z, X * a.Y - Y * a.X, 1);

    public double Normalize()
    {
        double length = Length;
        if (length != 0)
        {
            X /= length;
            Y /= length;
            Z /= length;
        }
        return length;
    }

    public Vector3D Clone() => new Vector3D(X, Y, Z, W);

    public void Scale(double s)
    {
        X *= s;
        Y *= s;
        Z *= s;
    }

    public void Negate()
    {
        X = -X;
        Y = -Y;
        Z = -Z;
    }

    public static double Distance(Vector3D pt1, Vector3D pt2) => pt1.Subtract(pt2).Length;

    public override string ToString() =>
        "Vector3D(" + Ops.ToString(X) + ", " + Ops.ToString(Y) + ", " + Ops.ToString(Z) + ")";
}
