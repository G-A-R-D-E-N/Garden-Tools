using Flash.Display;

namespace Flash.Events;

public class MouseEvent : Event
{
    public const string CLICK = "click";
    public const string DOUBLE_CLICK = "doubleClick";
    public const string MOUSE_DOWN = "mouseDown";
    public const string MOUSE_MOVE = "mouseMove";
    public const string MOUSE_OUT = "mouseOut";
    public const string MOUSE_OVER = "mouseOver";
    public const string MOUSE_UP = "mouseUp";
    public const string MOUSE_WHEEL = "mouseWheel";
    public const string ROLL_OUT = "rollOut";
    public const string ROLL_OVER = "rollOver";

    public MouseEvent(string type, bool bubbles = true, bool cancelable = false, double localX = double.NaN,
                      double localY = double.NaN, InteractiveObject? relatedObject = null, bool ctrlKey = false,
                      bool altKey = false, bool shiftKey = false, bool buttonDown = false, int delta = 0)
        : base(type, bubbles, cancelable)
    {
        LocalX = localX;
        LocalY = localY;
        RelatedObject = relatedObject;
        CtrlKey = ctrlKey;
        AltKey = altKey;
        ShiftKey = shiftKey;
        ButtonDown = buttonDown;
        Delta = delta;
    }

    public double LocalX { get; set; }

    public double LocalY { get; set; }

    public double StageX { get; set; }

    public double StageY { get; set; }

    public InteractiveObject? RelatedObject { get; set; }

    public bool CtrlKey { get; set; }

    public bool AltKey { get; set; }

    public bool ShiftKey { get; set; }

    public bool ButtonDown { get; set; }

    public int Delta { get; set; }

    public override Event Clone()
    {
        MouseEvent copy = new MouseEvent(Type, Bubbles, Cancelable, LocalX, LocalY, RelatedObject, CtrlKey, AltKey,
                                         ShiftKey, ButtonDown, Delta);
        copy.StageX = StageX;
        copy.StageY = StageY;
        return copy;
    }
}

public class FocusEvent : Event
{
    public const string FOCUS_IN = "focusIn";
    public const string FOCUS_OUT = "focusOut";
    public const string KEY_FOCUS_CHANGE = "keyFocusChange";
    public const string MOUSE_FOCUS_CHANGE = "mouseFocusChange";

    public FocusEvent(string type, bool bubbles = true, bool cancelable = false, InteractiveObject? relatedObject = null,
                      bool shiftKey = false, uint keyCode = 0)
        : base(type, bubbles, cancelable)
    {
        RelatedObject = relatedObject;
        ShiftKey = shiftKey;
        KeyCode = keyCode;
    }

    public InteractiveObject? RelatedObject { get; set; }

    public bool ShiftKey { get; set; }

    public uint KeyCode { get; set; }

    public override Event Clone() => new FocusEvent(Type, Bubbles, Cancelable, RelatedObject, ShiftKey, KeyCode);
}
