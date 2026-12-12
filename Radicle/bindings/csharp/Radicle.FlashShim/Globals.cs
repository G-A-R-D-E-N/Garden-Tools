using System;
using System.Globalization;
using System.Text.RegularExpressions;

namespace Flash;

public static class Globals
{
    private static readonly Regex FloatPrefix =
        new Regex(@"^([+-]?)(Infinity|([0-9]+\.?[0-9]*|\.[0-9]+)([eE][+-]?[0-9]+)?)", RegexOptions.CultureInvariant);

    public static Action<string>? TraceSink { get; set; }

    public static void Trace(params object?[]? args)
    {
        object?[] items = Ops.Rest(args);
        string[] parts = new string[items.Length];
        for (int i = 0; i < parts.Length; i++)
        {
            parts[i] = Ops.ToString(items[i]);
        }
        string line = string.Join(" ", parts);
        Action<string>? sink = TraceSink;
        if (sink != null)
        {
            sink(line);
        }
        else
        {
            Console.WriteLine(line);
        }
    }

    public static double ParseInt(object? text, double radix = 0)
    {
        string s = Ops.ToString(text).TrimStart();
        bool negative = false;
        int at = 0;
        if (at < s.Length && (s[at] == '+' || s[at] == '-'))
        {
            negative = s[at] == '-';
            at++;
        }
        int r = double.IsNaN(radix) ? 0 : (int)radix;
        if ((r == 0 || r == 16) && at + 1 < s.Length && s[at] == '0' && (s[at + 1] == 'x' || s[at + 1] == 'X'))
        {
            at += 2;
            r = 16;
        }
        if (r == 0)
        {
            r = 10;
        }
        if (r < 2 || r > 36)
        {
            return double.NaN;
        }
        double value = 0;
        int digits = 0;
        for (; at < s.Length; at++)
        {
            int digit = DigitValue(s[at]);
            if (digit < 0 || digit >= r)
            {
                break;
            }
            value = value * r + digit;
            digits++;
        }
        if (digits == 0)
        {
            return double.NaN;
        }
        return negative ? -value : value;
    }

    private static int DigitValue(char c)
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        if (c >= 'a' && c <= 'z')
        {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'Z')
        {
            return c - 'A' + 10;
        }
        return -1;
    }

    public static double ParseFloat(object? text)
    {
        Match match = FloatPrefix.Match(Ops.ToString(text).TrimStart());
        if (!match.Success)
        {
            return double.NaN;
        }
        bool negative = match.Groups[1].Value == "-";
        if (match.Groups[2].Value == "Infinity")
        {
            return negative ? double.NegativeInfinity : double.PositiveInfinity;
        }
        double value = double.Parse(match.Groups[2].Value, NumberStyles.Float, CultureInfo.InvariantCulture);
        return negative ? -value : value;
    }
}

public static class AsMath
{
    public const double E = Math.E;
    public const double LN10 = 2.302585092994046;
    public const double LN2 = 0.6931471805599453;
    public const double LOG10E = 0.4342944819032518;
    public const double LOG2E = 1.4426950408889634;
    public const double PI = Math.PI;
    public const double SQRT1_2 = 0.7071067811865476;
    public const double SQRT2 = 1.4142135623730951;

    public static double Abs(double value) => Math.Abs(value);

    public static double Ceil(double value) => Math.Ceiling(value);

    public static double Floor(double value) => Math.Floor(value);

    public static double Round(double value) => Math.Floor(value + 0.5);

    public static double Pow(double x, double y) => Math.Pow(x, y);

    public static double Sqrt(double value) => Math.Sqrt(value);

    public static double Sin(double value) => Math.Sin(value);

    public static double Cos(double value) => Math.Cos(value);

    public static double Tan(double value) => Math.Tan(value);

    public static double Asin(double value) => Math.Asin(value);

    public static double Acos(double value) => Math.Acos(value);

    public static double Atan(double value) => Math.Atan(value);

    public static double Atan2(double y, double x) => Math.Atan2(y, x);

    public static double Exp(double value) => Math.Exp(value);

    public static double Log(double value) => Math.Log(value);

    public static double Max(params double[] values)
    {
        double result = double.NegativeInfinity;
        foreach (double value in values)
        {
            result = double.IsNaN(value) || double.IsNaN(result) ? double.NaN : Math.Max(result, value);
        }
        return result;
    }

    public static double Min(params double[] values)
    {
        double result = double.PositiveInfinity;
        foreach (double value in values)
        {
            result = double.IsNaN(value) || double.IsNaN(result) ? double.NaN : Math.Min(result, value);
        }
        return result;
    }

    public static double Random() => global::System.Random.Shared.NextDouble();
}
