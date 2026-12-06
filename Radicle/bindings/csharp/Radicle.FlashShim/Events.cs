using System;
using System.Collections.Generic;

namespace Flash.Events;

public static class EventPhase
{
    public const uint CAPTURING_PHASE = 1;
    public const uint AT_TARGET = 2;
    public const uint BUBBLING_PHASE = 3;
}

public class Event
{
    public const string ACTIVATE = "activate";
    public const string ADDED = "added";
    public const string ADDED_TO_STAGE = "addedToStage";
    public const string CANCEL = "cancel";
    public const string CHANGE = "change";
    public const string CLOSE = "close";
    public const string COMPLETE = "complete";
    public const string CONNECT = "connect";
    public const string DEACTIVATE = "deactivate";
    public const string ENTER_FRAME = "enterFrame";
    public const string EXIT_FRAME = "exitFrame";
    public const string FULLSCREEN = "fullScreen";
    public const string INIT = "init";
    public const string OPEN = "open";
    public const string REMOVED = "removed";
    public const string REMOVED_FROM_STAGE = "removedFromStage";
    public const string RENDER = "render";
    public const string RESIZE = "resize";
    public const string SCROLL = "scroll";
    public const string SELECT = "select";
    public const string UNLOAD = "unload";

    internal bool StopAfterNode;
    internal bool StopNow;
    internal bool Prevented;

    public Event(string type, bool bubbles = false, bool cancelable = false)
    {
        Type = type;
        Bubbles = bubbles;
        Cancelable = cancelable;
    }

    public string Type { get; }

    public bool Bubbles { get; }

    public bool Cancelable { get; }

    public object? Target { get; internal set; }

    public object? CurrentTarget { get; internal set; }

    public uint EventPhase { get; internal set; }

    public void StopPropagation() => StopAfterNode = true;

    public void StopImmediatePropagation()
    {
        StopAfterNode = true;
        StopNow = true;
    }

    public void PreventDefault()
    {
        if (Cancelable)
        {
            Prevented = true;
        }
    }

    public bool IsDefaultPrevented() => Prevented;

    public virtual Event Clone() => new Event(Type, Bubbles, Cancelable);

    public override string ToString() =>
        "[Event type=\"" + Type + "\" bubbles=" + (Bubbles ? "true" : "false") + " cancelable=" +
        (Cancelable ? "true" : "false") + " eventPhase=" + EventPhase + "]";
}

public class KeyboardEvent : Event
{
    public const string KEY_DOWN = "keyDown";
    public const string KEY_UP = "keyUp";

    public KeyboardEvent(string type, bool bubbles = true, bool cancelable = false, uint charCode = 0, uint keyCode = 0,
                         uint keyLocation = 0, bool ctrlKey = false, bool altKey = false, bool shiftKey = false)
        : base(type, bubbles, cancelable)
    {
        CharCode = charCode;
        KeyCode = keyCode;
        KeyLocation = keyLocation;
        CtrlKey = ctrlKey;
        AltKey = altKey;
        ShiftKey = shiftKey;
    }

    public uint CharCode { get; set; }

    public uint KeyCode { get; set; }

    public uint KeyLocation { get; set; }

    public bool CtrlKey { get; set; }

    public bool AltKey { get; set; }

    public bool ShiftKey { get; set; }

    public override Event Clone() =>
        new KeyboardEvent(Type, Bubbles, Cancelable, CharCode, KeyCode, KeyLocation, CtrlKey, AltKey, ShiftKey);
}

public class TextEvent : Event
{
    public const string LINK = "link";
    public const string TEXT_INPUT = "textInput";

    public TextEvent(string type, bool bubbles = false, bool cancelable = false, string text = "")
        : base(type, bubbles, cancelable)
    {
        Text = text;
    }

    public string Text { get; set; }

    public override Event Clone() => new TextEvent(Type, Bubbles, Cancelable, Text);
}

public class ErrorEvent : TextEvent
{
    public const string ERROR = "error";

    public ErrorEvent(string type, bool bubbles = false, bool cancelable = false, string text = "", int id = 0)
        : base(type, bubbles, cancelable, text)
    {
        ErrorID = id;
    }

    public int ErrorID { get; set; }

    public override Event Clone() => new ErrorEvent(Type, Bubbles, Cancelable, Text, ErrorID);
}

public class IOErrorEvent : ErrorEvent
{
    public const string IO_ERROR = "ioError";

    public IOErrorEvent(string type, bool bubbles = false, bool cancelable = false, string text = "", int id = 0)
        : base(type, bubbles, cancelable, text, id)
    {
    }

    public override Event Clone() => new IOErrorEvent(Type, Bubbles, Cancelable, Text, ErrorID);
}

public class ProgressEvent : Event
{
    public const string PROGRESS = "progress";

    public ProgressEvent(string type, bool bubbles = false, bool cancelable = false, double bytesLoaded = 0,
                         double bytesTotal = 0)
        : base(type, bubbles, cancelable)
    {
        BytesLoaded = bytesLoaded;
        BytesTotal = bytesTotal;
    }

    public double BytesLoaded { get; set; }

    public double BytesTotal { get; set; }

    public override Event Clone() => new ProgressEvent(Type, Bubbles, Cancelable, BytesLoaded, BytesTotal);
}

public class TimerEvent : Event
{
    public const string TIMER = "timer";
    public const string TIMER_COMPLETE = "timerComplete";

    public TimerEvent(string type, bool bubbles = false, bool cancelable = false)
        : base(type, bubbles, cancelable)
    {
    }

    public override Event Clone() => new TimerEvent(Type, Bubbles, Cancelable);
}

public class FullScreenEvent : Event
{
    public const string FULL_SCREEN = "fullScreen";

    public FullScreenEvent(string type, bool bubbles = false, bool cancelable = false, bool fullScreen = false)
        : base(type, bubbles, cancelable)
    {
        FullScreen = fullScreen;
    }

    public bool FullScreen { get; set; }

    public override Event Clone() => new FullScreenEvent(Type, Bubbles, Cancelable, FullScreen);
}

public interface IEventDispatcher
{
    void AddEventListener(string type, Delegate listener, bool useCapture = false, int priority = 0,
                          bool useWeakReference = false);

    void RemoveEventListener(string type, Delegate listener, bool useCapture = false);

    bool DispatchEvent(Event e);

    bool HasEventListener(string type);

    bool WillTrigger(string type);
}

public class EventDispatcher : IEventDispatcher
{
    private sealed class Listener
    {
        public Listener(Delegate handler, bool capture, int priority)
        {
            Handler = handler;
            Capture = capture;
            Priority = priority;
        }

        public Delegate Handler { get; }

        public bool Capture { get; }

        public int Priority { get; }
    }

    private readonly Dictionary<string, List<Listener>> _listeners = new Dictionary<string, List<Listener>>();
    private readonly object _target;

    public EventDispatcher(IEventDispatcher? target = null)
    {
        _target = target ?? this;
    }

    internal virtual EventDispatcher? EventParent => null;

    public virtual void AddEventListener(string type, Delegate listener, bool useCapture = false, int priority = 0,
                                         bool useWeakReference = false)
    {
        if (!_listeners.TryGetValue(type, out List<Listener>? list))
        {
            list = new List<Listener>();
            _listeners[type] = list;
        }
        foreach (Listener existing in list)
        {
            if (existing.Capture == useCapture && existing.Handler.Equals(listener))
            {
                return;
            }
        }
        int at = list.Count;
        for (int i = 0; i < list.Count; i++)
        {
            if (list[i].Priority < priority)
            {
                at = i;
                break;
            }
        }
        list.Insert(at, new Listener(listener, useCapture, priority));
    }

    public virtual void RemoveEventListener(string type, Delegate listener, bool useCapture = false)
    {
        if (!_listeners.TryGetValue(type, out List<Listener>? list))
        {
            return;
        }
        list.RemoveAll(existing => existing.Capture == useCapture && existing.Handler.Equals(listener));
        if (list.Count == 0)
        {
            _listeners.Remove(type);
        }
    }

    public virtual bool HasEventListener(string type) => _listeners.ContainsKey(type);

    public virtual bool WillTrigger(string type)
    {
        for (EventDispatcher? node = this; node != null; node = node.EventParent)
        {
            if (node.HasEventListener(type))
            {
                return true;
            }
        }
        return false;
    }

    public virtual bool DispatchEvent(Event e)
    {
        e.Target = _target;
        e.StopAfterNode = false;
        e.StopNow = false;
        List<EventDispatcher> path = new List<EventDispatcher>();
        for (EventDispatcher? node = EventParent; node != null; node = node.EventParent)
        {
            path.Add(node);
        }
        for (int i = path.Count - 1; i >= 0 && !e.StopAfterNode; i--)
        {
            path[i].Notify(e, EventPhase.CAPTURING_PHASE, true);
        }
        if (!e.StopAfterNode)
        {
            Notify(e, EventPhase.AT_TARGET, false);
        }
        if (e.Bubbles)
        {
            for (int i = 0; i < path.Count && !e.StopAfterNode; i++)
            {
                path[i].Notify(e, EventPhase.BUBBLING_PHASE, false);
            }
        }
        return !e.IsDefaultPrevented();
    }

    private void Notify(Event e, uint phase, bool capture)
    {
        e.CurrentTarget = _target;
        e.EventPhase = phase;
        if (!_listeners.TryGetValue(e.Type, out List<Listener>? list))
        {
            return;
        }
        foreach (Listener listener in list.ToArray())
        {
            if (e.StopNow)
            {
                break;
            }
            if (listener.Capture == capture)
            {
                Ops.Invoke(listener.Handler, e);
            }
        }
    }
}
