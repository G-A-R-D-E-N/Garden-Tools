using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Text.RegularExpressions;
using System;
using Flash.Display;
using Flash.Events;
using Flash.External;
using Flash.Filters;
using Flash.Geom;
using Flash.Media;
using Flash.Net;
using Flash.System;
using Flash.Text;
using Flash.Ui;
using Flash;
using Scaleform.Gfx;
using Xunit;
using ByteArray = Flash.Utils.ByteArray;
using FlashDictionary = Flash.Utils.Dictionary;
using FlashTimer = Flash.Utils.Timer;
using NetGlobals = Flash.Net.Globals;
using Scheduler = Flash.Utils.Scheduler;
using SystemGlobals = Flash.System.Globals;
using UtilGlobals = Flash.Utils.Globals;

namespace Radicle.Interop.Tests;

public class FlashEventTests
{
    private sealed class Host : IEventDispatcher
    {
        private readonly EventDispatcher _inner;

        public Host()
        {
            _inner = new EventDispatcher(this);
        }

        public void AddEventListener(string type, Delegate listener, bool useCapture = false, int priority = 0,
                                     bool useWeakReference = false) =>
            _inner.AddEventListener(type, listener, useCapture, priority, useWeakReference);

        public void RemoveEventListener(string type, Delegate listener, bool useCapture = false) =>
            _inner.RemoveEventListener(type, listener, useCapture);

        public bool DispatchEvent(Event e) => _inner.DispatchEvent(e);

        public bool HasEventListener(string type) => _inner.HasEventListener(type);

        public bool WillTrigger(string type) => _inner.WillTrigger(type);
    }

    private static Action<Event> Mark(List<string> log, string label) => e => log.Add(label);

    private static Action<Event> MarkPhase(List<string> log, string label) =>
        e => log.Add(label + ":" + e.EventPhase);

    [Fact]
    public void ConstantsMatchTheActionScriptStrings()
    {
        Assert.Equal("enterFrame", Event.ENTER_FRAME);
        Assert.Equal("addedToStage", Event.ADDED_TO_STAGE);
        Assert.Equal("removedFromStage", Event.REMOVED_FROM_STAGE);
        Assert.Equal("click", MouseEvent.CLICK);
        Assert.Equal("mouseDown", MouseEvent.MOUSE_DOWN);
        Assert.Equal("rollOver", MouseEvent.ROLL_OVER);
        Assert.Equal("keyDown", KeyboardEvent.KEY_DOWN);
        Assert.Equal("focusIn", FocusEvent.FOCUS_IN);
        Assert.Equal("timerComplete", TimerEvent.TIMER_COMPLETE);
        Assert.Equal("ioError", IOErrorEvent.IO_ERROR);
        Assert.Equal("progress", ProgressEvent.PROGRESS);
        Assert.Equal(1u, EventPhase.CAPTURING_PHASE);
        Assert.Equal(2u, EventPhase.AT_TARGET);
        Assert.Equal(3u, EventPhase.BUBBLING_PHASE);
    }

    [Fact]
    public void EventStoresItsFlagsAndCloneKeepsThem()
    {
        Event e = new Event("custom", true, true);
        Assert.Equal("custom", e.Type);
        Assert.True(e.Bubbles);
        Assert.True(e.Cancelable);
        Assert.Equal(0u, e.EventPhase);
        Event copy = e.Clone();
        Assert.NotSame(e, copy);
        Assert.Equal("custom", copy.Type);
        Assert.True(copy.Bubbles);
        Assert.True(copy.Cancelable);
        Assert.Equal("[Event type=\"custom\" bubbles=true cancelable=true eventPhase=0]", e.ToString());
    }

    [Fact]
    public void ListenerReceivesTheEventWithTargetAndPhase()
    {
        EventDispatcher d = new EventDispatcher();
        Event? seen = null;
        uint phase = 0;
        object? current = null;
        Action<Event> handler = e =>
        {
            seen = e;
            phase = e.EventPhase;
            current = e.CurrentTarget;
        };
        d.AddEventListener("ping", handler);
        Assert.True(d.HasEventListener("ping"));
        Assert.False(d.HasEventListener("pong"));
        Event ping = new Event("ping");
        Assert.True(d.DispatchEvent(ping));
        Assert.Same(ping, seen);
        Assert.Same(d, ping.Target);
        Assert.Same(d, current);
        Assert.Equal(EventPhase.AT_TARGET, phase);
    }

    [Fact]
    public void DuplicateRegistrationIsIgnoredUnlessTheCaptureFlagDiffers()
    {
        Stage stage = new Stage();
        Sprite child = new Sprite();
        stage.AddChild(child);
        int calls = 0;
        Action<Event> handler = e => calls++;
        stage.AddEventListener("x", handler);
        stage.AddEventListener("x", handler);
        child.DispatchEvent(new Event("x", true));
        Assert.Equal(1, calls);
        stage.AddEventListener("x", handler, true);
        child.DispatchEvent(new Event("x", true));
        Assert.Equal(3, calls);
    }

    [Fact]
    public void RemovedListenersStopFiringAndTheTypeIsForgotten()
    {
        EventDispatcher d = new EventDispatcher();
        int calls = 0;
        Action<Event> handler = e => calls++;
        d.AddEventListener("x", handler);
        d.RemoveEventListener("x", handler, true);
        d.DispatchEvent(new Event("x"));
        Assert.Equal(1, calls);
        d.RemoveEventListener("x", handler);
        d.DispatchEvent(new Event("x"));
        Assert.Equal(1, calls);
        Assert.False(d.HasEventListener("x"));
        d.RemoveEventListener("never", handler);
    }

    [Fact]
    public void HigherPriorityRunsFirstAndTiesKeepInsertionOrder()
    {
        EventDispatcher d = new EventDispatcher();
        List<string> log = new List<string>();
        d.AddEventListener("x", Mark(log, "low"), false, -5);
        d.AddEventListener("x", Mark(log, "high"), false, 10);
        d.AddEventListener("x", Mark(log, "mid1"), false, 0);
        d.AddEventListener("x", Mark(log, "mid2"), false, 0);
        d.DispatchEvent(new Event("x"));
        Assert.Equal(new[] { "high", "mid1", "mid2", "low" }, log);
    }

    [Fact]
    public void StopImmediatePropagationSkipsTheRestOfTheNodeButStopPropagationDoesNot()
    {
        EventDispatcher d = new EventDispatcher();
        List<string> log = new List<string>();
        Action<Event> immediate = e => e.StopImmediatePropagation();
        d.AddEventListener("now", immediate, false, 5);
        d.AddEventListener("now", Mark(log, "after"));
        d.DispatchEvent(new Event("now"));
        Assert.Empty(log);

        Action<Event> polite = e => e.StopPropagation();
        d.AddEventListener("soft", polite, false, 5);
        d.AddEventListener("soft", Mark(log, "after"));
        d.DispatchEvent(new Event("soft"));
        Assert.Equal(new[] { "after" }, log);
    }

    [Fact]
    public void PreventDefaultOnlyWorksOnCancelableEvents()
    {
        EventDispatcher d = new EventDispatcher();
        Action<Event> veto = e => e.PreventDefault();
        d.AddEventListener("x", veto);
        Event cancelable = new Event("x", false, true);
        Assert.False(d.DispatchEvent(cancelable));
        Assert.True(cancelable.IsDefaultPrevented());
        Event plain = new Event("x");
        Assert.True(d.DispatchEvent(plain));
        Assert.False(plain.IsDefaultPrevented());
    }

    [Fact]
    public void ListenerMayRemoveItselfAndListenersAddedDuringDispatchWaitForTheNextOne()
    {
        EventDispatcher d = new EventDispatcher();
        List<string> log = new List<string>();
        Action<Event> late = e => log.Add("late");
        Action<Event>? once = null;
        once = e =>
        {
            log.Add("once");
            d.RemoveEventListener("x", once!);
            d.AddEventListener("x", late);
        };
        d.AddEventListener("x", once, false, 5);
        d.AddEventListener("x", Mark(log, "steady"));
        d.DispatchEvent(new Event("x"));
        Assert.Equal(new[] { "once", "steady" }, log);
        log.Clear();
        d.DispatchEvent(new Event("x"));
        Assert.Equal(new[] { "steady", "late" }, log);
    }

    [Fact]
    public void ListenersMayDeclareFewerOrMoreParametersThanTheEvent()
    {
        EventDispatcher d = new EventDispatcher();
        int none = 0;
        Action bare = () => none++;
        Func<Event, object?, int> wide = (e, extra) => 1;
        d.AddEventListener("x", bare);
        d.AddEventListener("x", wide);
        d.DispatchEvent(new Event("x"));
        Assert.Equal(1, none);
    }

    [Fact]
    public void ListenerExceptionsReachTheDispatcher()
    {
        EventDispatcher d = new EventDispatcher();
        Action<Event> boom = e => throw new InvalidOperationException("boom");
        d.AddEventListener("x", boom);
        Assert.Throws<InvalidOperationException>(() => d.DispatchEvent(new Event("x")));
    }

    [Fact]
    public void DelegatingDispatcherReportsTheWrapperAsTarget()
    {
        Host host = new Host();
        object? target = null;
        Action<Event> handler = e => target = e.Target;
        host.AddEventListener("x", handler);
        host.DispatchEvent(new Event("x"));
        Assert.Same(host, target);
        Assert.True(host.WillTrigger("x"));
    }

    [Fact]
    public void DispatchWalksCaptureThenTargetThenBubbleUpTheDisplayList()
    {
        Stage stage = new Stage();
        Sprite a = new Sprite();
        Sprite b = new Sprite();
        stage.AddChild(a);
        a.AddChild(b);
        List<string> log = new List<string>();
        stage.AddEventListener("ping", MarkPhase(log, "stage-capture"), true);
        stage.AddEventListener("ping", MarkPhase(log, "stage-bubble"));
        a.AddEventListener("ping", MarkPhase(log, "a-capture"), true);
        a.AddEventListener("ping", MarkPhase(log, "a-bubble"));
        b.AddEventListener("ping", MarkPhase(log, "b-capture"), true);
        b.AddEventListener("ping", MarkPhase(log, "b-target"));
        Event bubbling = new Event("ping", true);
        b.DispatchEvent(bubbling);
        Assert.Equal(
            new[] { "stage-capture:1", "a-capture:1", "b-target:2", "a-bubble:3", "stage-bubble:3" }, log);
        Assert.Same(b, bubbling.Target);
        log.Clear();
        b.DispatchEvent(new Event("ping", false));
        Assert.Equal(new[] { "stage-capture:1", "a-capture:1", "b-target:2" }, log);
    }

    [Fact]
    public void StopPropagationEndsAfterTheCurrentNode()
    {
        Stage stage = new Stage();
        Sprite a = new Sprite();
        Sprite b = new Sprite();
        stage.AddChild(a);
        a.AddChild(b);
        List<string> log = new List<string>();
        Action<Event> stop = e => e.StopPropagation();
        a.AddEventListener("ping", stop, true);
        a.AddEventListener("ping", Mark(log, "a-capture-second"), true);
        b.AddEventListener("ping", Mark(log, "b"));
        stage.AddEventListener("ping", Mark(log, "stage-bubble"));
        b.DispatchEvent(new Event("ping", true));
        Assert.Equal(new[] { "a-capture-second" }, log);

        log.Clear();
        a.RemoveEventListener("ping", stop, true);
        a.AddEventListener("ping", stop);
        b.DispatchEvent(new Event("ping", true));
        Assert.Equal(new[] { "a-capture-second", "b" }, log);
    }

    [Fact]
    public void WillTriggerLooksUpTheParentChain()
    {
        Stage stage = new Stage();
        Sprite child = new Sprite();
        stage.AddChild(child);
        stage.AddEventListener("ping", Mark(new List<string>(), "x"));
        Assert.True(child.WillTrigger("ping"));
        Assert.False(child.HasEventListener("ping"));
        Assert.False(child.WillTrigger("pong"));
    }

    [Fact]
    public void MouseEventDefaultsAndClone()
    {
        MouseEvent click = new MouseEvent(MouseEvent.CLICK);
        Assert.True(click.Bubbles);
        Assert.False(click.Cancelable);
        Assert.True(double.IsNaN(click.LocalX));
        MouseEvent full = new MouseEvent(MouseEvent.MOUSE_WHEEL, false, true, 3, 4, null, true, false, true, true, -2);
        full.StageX = 30;
        full.StageY = 40;
        MouseEvent copy = Assert.IsType<MouseEvent>(full.Clone());
        Assert.Equal("mouseWheel", copy.Type);
        Assert.False(copy.Bubbles);
        Assert.True(copy.Cancelable);
        Assert.Equal(3.0, copy.LocalX);
        Assert.Equal(4.0, copy.LocalY);
        Assert.Equal(30.0, copy.StageX);
        Assert.Equal(40.0, copy.StageY);
        Assert.True(copy.CtrlKey);
        Assert.False(copy.AltKey);
        Assert.True(copy.ShiftKey);
        Assert.True(copy.ButtonDown);
        Assert.Equal(-2, copy.Delta);
    }

    [Fact]
    public void KeyboardAndFocusEventsClone()
    {
        KeyboardEvent key = new KeyboardEvent(KeyboardEvent.KEY_DOWN, true, false, 97, 65, 1, true, false, true);
        KeyboardEvent keyCopy = Assert.IsType<KeyboardEvent>(key.Clone());
        Assert.Equal(97u, keyCopy.CharCode);
        Assert.Equal(65u, keyCopy.KeyCode);
        Assert.Equal(1u, keyCopy.KeyLocation);
        Assert.True(keyCopy.CtrlKey);
        Assert.True(keyCopy.ShiftKey);
        Sprite related = new Sprite();
        FocusEvent focus = new FocusEvent(FocusEvent.FOCUS_OUT, true, false, related, true, 9);
        FocusEvent focusCopy = Assert.IsType<FocusEvent>(focus.Clone());
        Assert.Same(related, focusCopy.RelatedObject);
        Assert.True(focusCopy.ShiftKey);
        Assert.Equal(9u, focusCopy.KeyCode);
    }

    [Fact]
    public void ErrorProgressTimerAndFullScreenEventsClone()
    {
        IOErrorEvent io = new IOErrorEvent(IOErrorEvent.IO_ERROR, false, false, "boom", 2032);
        IOErrorEvent ioCopy = Assert.IsType<IOErrorEvent>(io.Clone());
        Assert.Equal("boom", ioCopy.Text);
        Assert.Equal(2032, ioCopy.ErrorID);
        ErrorEvent error = new ErrorEvent(ErrorEvent.ERROR, false, false, "bad", 7);
        Assert.IsType<ErrorEvent>(error.Clone());
        ProgressEvent progress = new ProgressEvent(ProgressEvent.PROGRESS, false, false, 10, 40);
        ProgressEvent progressCopy = Assert.IsType<ProgressEvent>(progress.Clone());
        Assert.Equal(10.0, progressCopy.BytesLoaded);
        Assert.Equal(40.0, progressCopy.BytesTotal);
        TimerEvent timer = new TimerEvent(TimerEvent.TIMER);
        Assert.IsType<TimerEvent>(timer.Clone());
        TextEvent link = new TextEvent(TextEvent.LINK, false, false, "event:go");
        Assert.Equal("event:go", Assert.IsType<TextEvent>(link.Clone()).Text);
        FullScreenEvent screen = new FullScreenEvent(FullScreenEvent.FULL_SCREEN, false, false, true);
        Assert.True(Assert.IsType<FullScreenEvent>(screen.Clone()).FullScreen);
    }
}

public class FlashGeomTests
{
    private const int Digits = 10;

    private static void AssertPoint(double x, double y, Point actual)
    {
        Assert.Equal(x, actual.X, Digits);
        Assert.Equal(y, actual.Y, Digits);
    }

    private static void AssertMatrix(double a, double b, double c, double d, double tx, double ty, Matrix m)
    {
        Assert.Equal(a, m.A, Digits);
        Assert.Equal(b, m.B, Digits);
        Assert.Equal(c, m.C, Digits);
        Assert.Equal(d, m.D, Digits);
        Assert.Equal(tx, m.Tx, Digits);
        Assert.Equal(ty, m.Ty, Digits);
    }

    [Fact]
    public void PointLengthAddSubtractAndClone()
    {
        Point p = new Point(3, 4);
        Assert.Equal(5.0, p.Length);
        AssertPoint(4, 6, new Point(1, 2).Add(new Point(3, 4)));
        AssertPoint(2, 2, new Point(3, 4).Subtract(new Point(1, 2)));
        Point copy = p.Clone();
        copy.X = 99;
        Assert.Equal(3.0, p.X);
        Assert.True(p.Equals(new Point(3, 4)));
        Assert.False(p.Equals(new Point(3, 5)));
        Assert.False(p.Equals(null));
    }

    [Fact]
    public void PointNormalizeScalesToThicknessAndLeavesZeroAlone()
    {
        Point p = new Point(3, 4);
        p.Normalize(10);
        AssertPoint(6, 8, p);
        Point unit = new Point(0, 5);
        unit.Normalize();
        AssertPoint(0, 1, unit);
        Point zero = new Point(0, 0);
        zero.Normalize(7);
        AssertPoint(0, 0, zero);
    }

    [Fact]
    public void PointOffsetDistanceInterpolateAndPolar()
    {
        Point p = new Point(1, 1);
        p.Offset(2, -3);
        AssertPoint(3, -2, p);
        Assert.Equal(5.0, Point.Distance(new Point(0, 0), new Point(3, 4)));
        Point from = new Point(0, 0);
        Point to = new Point(10, 20);
        AssertPoint(7.5, 15, Point.Interpolate(from, to, 0.25));
        AssertPoint(10, 20, Point.Interpolate(from, to, 0));
        AssertPoint(0, 0, Point.Interpolate(from, to, 1));
        AssertPoint(2, 0, Point.Polar(2, 0));
        AssertPoint(0, 1, Point.Polar(1, Math.PI / 2));
    }

    [Fact]
    public void PointToStringUsesActionScriptFormat()
    {
        Assert.Equal("(x=1.5, y=-2)", new Point(1.5, -2).ToString());
        Assert.Equal("(x=0, y=0)", new Point().ToString());
    }

    [Fact]
    public void RectangleEdgesAndCorners()
    {
        Rectangle r = new Rectangle(10, 20, 30, 40);
        Assert.Equal(10.0, r.Left);
        Assert.Equal(20.0, r.Top);
        Assert.Equal(40.0, r.Right);
        Assert.Equal(60.0, r.Bottom);
        AssertPoint(10, 20, r.TopLeft);
        AssertPoint(40, 60, r.BottomRight);
    }

    [Fact]
    public void RectangleLeftAndTopKeepTheOppositeEdge()
    {
        Rectangle r = new Rectangle(10, 20, 30, 40);
        r.Left = 0;
        Assert.Equal(0.0, r.X);
        Assert.Equal(40.0, r.Width);
        Assert.Equal(40.0, r.Right);
        r.Top = 10;
        Assert.Equal(50.0, r.Height);
        Assert.Equal(60.0, r.Bottom);
    }

    [Fact]
    public void RectangleRightAndBottomChangeTheSize()
    {
        Rectangle r = new Rectangle(10, 20, 30, 40);
        r.Right = 100;
        r.Bottom = 120;
        Assert.Equal(10.0, r.X);
        Assert.Equal(90.0, r.Width);
        Assert.Equal(100.0, r.Height);
        r.TopLeft = new Point(20, 30);
        Assert.Equal(80.0, r.Width);
        Assert.Equal(90.0, r.Height);
        r.BottomRight = new Point(50, 60);
        Assert.Equal(30.0, r.Width);
        Assert.Equal(30.0, r.Height);
    }

    [Fact]
    public void RectangleEmptiness()
    {
        Assert.True(new Rectangle().IsEmpty());
        Assert.True(new Rectangle(0, 0, 0, 5).IsEmpty());
        Assert.True(new Rectangle(0, 0, -3, 5).IsEmpty());
        Assert.False(new Rectangle(0, 0, 5, 5).IsEmpty());
        Rectangle r = new Rectangle(1, 2, 3, 4);
        r.SetEmpty();
        Assert.True(r.IsEmpty());
        Assert.Equal(0.0, r.X);
        Assert.Equal(0.0, r.Height);
    }

    [Fact]
    public void RectangleContainsExcludesTheFarEdges()
    {
        Rectangle r = new Rectangle(0, 0, 10, 10);
        Assert.True(r.Contains(0, 0));
        Assert.True(r.Contains(9.9, 9.9));
        Assert.False(r.Contains(10, 10));
        Assert.False(r.Contains(-1, 5));
        Assert.True(r.ContainsPoint(new Point(5, 5)));
        Assert.False(r.ContainsPoint(new Point(5, 10)));
    }

    [Fact]
    public void RectangleContainsRect()
    {
        Rectangle outer = new Rectangle(0, 0, 10, 10);
        Assert.True(outer.ContainsRect(new Rectangle(2, 2, 3, 3)));
        Assert.True(outer.ContainsRect(outer.Clone()));
        Assert.False(outer.ContainsRect(new Rectangle(5, 5, 10, 10)));
    }

    [Fact]
    public void RectangleIntersectsAndIntersection()
    {
        Rectangle a = new Rectangle(0, 0, 10, 10);
        Assert.True(a.Intersects(new Rectangle(5, 5, 10, 10)));
        Assert.False(a.Intersects(new Rectangle(10, 0, 5, 5)));
        Assert.False(a.Intersects(new Rectangle(5, 5, 0, 0)));
        Rectangle overlap = a.Intersection(new Rectangle(5, 5, 10, 10));
        Assert.True(overlap.Equals(new Rectangle(5, 5, 5, 5)));
        Rectangle none = a.Intersection(new Rectangle(50, 50, 1, 1));
        Assert.True(none.IsEmpty());
        Assert.Equal(0.0, none.X);
    }

    [Fact]
    public void RectangleUnionSkipsEmptyOperandsAndClones()
    {
        Rectangle a = new Rectangle(0, 0, 10, 10);
        Assert.True(a.Union(new Rectangle(20, 20, 5, 5)).Equals(new Rectangle(0, 0, 25, 25)));
        Rectangle fromEmpty = new Rectangle().Union(a);
        Assert.True(fromEmpty.Equals(a));
        Assert.NotSame(a, fromEmpty);
        Assert.True(a.Union(new Rectangle()).Equals(a));
    }

    [Fact]
    public void RectangleInflateOffsetEqualsAndToString()
    {
        Rectangle r = new Rectangle(10, 10, 10, 10);
        r.Inflate(2, 3);
        Assert.True(r.Equals(new Rectangle(8, 7, 14, 16)));
        r.InflatePoint(new Point(-2, -3));
        Assert.True(r.Equals(new Rectangle(10, 10, 10, 10)));
        r.Offset(5, -5);
        Assert.True(r.Equals(new Rectangle(15, 5, 10, 10)));
        r.OffsetPoint(new Point(-5, 5));
        Assert.True(r.Equals(new Rectangle(10, 10, 10, 10)));
        Assert.False(r.Equals(null));
        Assert.Equal("(x=1, y=2, w=3, h=4)", new Rectangle(1, 2, 3, 4).ToString());
    }

    [Fact]
    public void MatrixDefaultsToIdentity()
    {
        Matrix m = new Matrix();
        AssertMatrix(1, 0, 0, 1, 0, 0, m);
        AssertPoint(3, 4, m.TransformPoint(new Point(3, 4)));
        Assert.Equal("(a=1, b=0, c=0, d=1, tx=0, ty=0)", m.ToString());
    }

    [Fact]
    public void MatrixTranslateScaleAndRotate()
    {
        Matrix t = new Matrix();
        t.Translate(5, 6);
        AssertPoint(5, 6, t.TransformPoint(new Point(0, 0)));
        Matrix s = new Matrix();
        s.Scale(2, 3);
        AssertMatrix(2, 0, 0, 3, 0, 0, s);
        Matrix both = new Matrix();
        both.Translate(10, 10);
        both.Scale(2, 2);
        AssertMatrix(2, 0, 0, 2, 20, 20, both);
        Matrix r = new Matrix();
        r.Rotate(Math.PI / 2);
        AssertMatrix(0, 1, -1, 0, 0, 0, r);
        AssertPoint(0, 1, r.TransformPoint(new Point(1, 0)));
    }

    [Fact]
    public void MatrixConcatAppliesTheReceiverFirst()
    {
        Matrix translateThenScale = new Matrix(1, 0, 0, 1, 10, 0);
        translateThenScale.Concat(new Matrix(2, 0, 0, 2, 0, 0));
        AssertPoint(20, 0, translateThenScale.TransformPoint(new Point(0, 0)));
        Matrix scaleThenTranslate = new Matrix(2, 0, 0, 2, 0, 0);
        scaleThenTranslate.Concat(new Matrix(1, 0, 0, 1, 10, 0));
        AssertPoint(10, 0, scaleThenTranslate.TransformPoint(new Point(0, 0)));
    }

    [Fact]
    public void MatrixDeltaTransformIgnoresTranslation()
    {
        Matrix m = new Matrix(2, 0, 0, 3, 100, 100);
        AssertPoint(2, 3, m.DeltaTransformPoint(new Point(1, 1)));
        AssertPoint(102, 103, m.TransformPoint(new Point(1, 1)));
    }

    [Fact]
    public void MatrixInvertRoundTripsAndLeavesSingularMatricesUnchanged()
    {
        Matrix m = new Matrix(2, 0, 0, 4, 10, 20);
        Matrix original = m.Clone();
        m.Invert();
        AssertPoint(-5, -5, m.TransformPoint(new Point(0, 0)));
        m.Concat(original);
        AssertMatrix(1, 0, 0, 1, 0, 0, m);

        Matrix singular = new Matrix(0, 0, 0, 0, 5, 5);
        Assert.False(singular.TryInvert());
        singular.Invert();
        AssertMatrix(0, 0, 0, 0, 5, 5, singular);

        Matrix skewed = new Matrix(1, 2, 3, 4, 5, 6);
        Matrix copy = skewed.Clone();
        Assert.True(skewed.TryInvert());
        skewed.Concat(copy);
        AssertMatrix(1, 0, 0, 1, 0, 0, skewed);
    }

    [Fact]
    public void MatrixCreateBoxCloneAndIdentity()
    {
        Matrix m = new Matrix();
        m.CreateBox(2, 3, 0, 5, 6);
        AssertMatrix(2, 0, 0, 3, 5, 6, m);
        m.CreateBox(1, 1, Math.PI / 2);
        AssertMatrix(0, 1, -1, 0, 0, 0, m);
        Matrix copy = m.Clone();
        copy.A = 42;
        Assert.NotEqual(42.0, m.A);
        copy.Identity();
        AssertMatrix(1, 0, 0, 1, 0, 0, copy);
    }

    [Fact]
    public void ColorTransformColorGetAndSet()
    {
        ColorTransform ct = new ColorTransform();
        Assert.Equal(0u, ct.Color);
        ct.Color = 0xFF8040;
        Assert.Equal(0.0, ct.RedMultiplier);
        Assert.Equal(0.0, ct.GreenMultiplier);
        Assert.Equal(0.0, ct.BlueMultiplier);
        Assert.Equal(1.0, ct.AlphaMultiplier);
        Assert.Equal(255.0, ct.RedOffset);
        Assert.Equal(128.0, ct.GreenOffset);
        Assert.Equal(64.0, ct.BlueOffset);
        Assert.Equal(0xFF8040u, ct.Color);
        ct.RedOffset = 300;
        ct.GreenOffset = -5;
        Assert.Equal(0xFF0040u, ct.Color);
    }

    [Fact]
    public void ColorTransformConcatMultipliesAndCarriesOffsets()
    {
        ColorTransform first = new ColorTransform(0.5, 0.5, 0.5, 1, 10, 10, 10, 0);
        first.Concat(new ColorTransform(2, 2, 2, 1, 5, 5, 5, 0));
        Assert.Equal(25.0, first.RedOffset);
        Assert.Equal(25.0, first.BlueOffset);
        Assert.Equal(1.0, first.RedMultiplier);
        Assert.Equal(1.0, first.AlphaMultiplier);
        Assert.Equal(0.0, first.AlphaOffset);
        Assert.Equal(
            "(redMultiplier=1, greenMultiplier=1, blueMultiplier=1, alphaMultiplier=1, redOffset=25, greenOffset=25, blueOffset=25, alphaOffset=0)",
            first.ToString());
    }

    [Fact]
    public void TransformHoldsAnIdentityMatrixAndColorTransform()
    {
        Transform t = new Transform();
        AssertMatrix(1, 0, 0, 1, 0, 0, t.Matrix);
        Assert.Equal(1.0, t.ColorTransform.RedMultiplier);
    }

    [Fact]
    public void Vector3DArithmetic()
    {
        Vector3D v = new Vector3D(1, 2, 2);
        Assert.Equal(3.0, v.Length);
        Assert.Equal(9.0, v.LengthSquared);
        Assert.Equal(11.0, v.DotProduct(new Vector3D(1, 2, 3)));
        Vector3D cross = new Vector3D(1, 0, 0).CrossProduct(new Vector3D(0, 1, 0));
        Assert.Equal(0.0, cross.X);
        Assert.Equal(0.0, cross.Y);
        Assert.Equal(1.0, cross.Z);
        Assert.Equal(1.0, cross.W);
        Vector3D sum = v.Add(new Vector3D(1, 1, 1));
        Assert.Equal(2.0, sum.X);
        Assert.Equal(3.0, sum.Y);
        Assert.Equal(3.0, sum.Z);
        Assert.Equal(3.0, Vector3D.Distance(new Vector3D(0, 0, 0), v));
    }

    [Fact]
    public void Vector3DNormalizeNegateScaleAndClone()
    {
        Vector3D v = new Vector3D(0, 3, 4);
        Assert.Equal(5.0, v.Normalize());
        Assert.Equal(0.6, v.Y, Digits);
        Assert.Equal(0.8, v.Z, Digits);
        v.Negate();
        Assert.Equal(-0.6, v.Y, Digits);
        v.Scale(5);
        Assert.Equal(-3.0, v.Y, Digits);
        Vector3D copy = v.Clone();
        copy.X = 9;
        Assert.Equal(0.0, v.X);
        Vector3D zero = new Vector3D();
        Assert.Equal(0.0, zero.Normalize());
    }
}
