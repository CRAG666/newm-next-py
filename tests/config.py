import module
import newm
from newm.helper import BacklightManager, BarDisplay, PaCtl, WobRunner
from newm.layout import Layout
from newm.view import View
from newm import MOD_LOGO

anim_time = .1
panels = {'lock': {'cmd': "true"}, 'launcher': {'cmd': "true"}}
wob = WobRunner("cat > /dev/null")
pactl = PaCtl(0, wob)
instance: Layout


class Display(BarDisplay):
    values: list[float] = []

    def display(self, val):
        self.values.append(val)


def fails(error, function, *args, **kwargs):
    try:
        function(*args, **kwargs)
    except error as e:
        return str(e)
    raise AssertionError("%s should fail" % function)


newm.cancel(newm.on("window_open", print))


pressed = []


def named(number):
    pass


def key_bindings(layout):
    global instance
    assert isinstance(layout, Layout)
    instance = layout
    return [("L-x", layout.close_focused_view), ("L-y", lambda: layout.ensure_locked(dim=True)),
            ("L-z", lambda callback, x, y: callback(x + y), pressed.append, 40, 2), ("L-w", named, 1)]


def on_startup():
    assert module.answer == 42 and MOD_LOGO == 64
    assert instance.is_locked() is False
    assert instance.get_active_workspace() == 0
    assert instance.views() == [] and instance.find_focused_view() is None
    assert instance.ipc.emit("nobody listens", {'a': [1, 2.5, None]}) is False
    assert View(title="a").title == "a"
    fails(AttributeError, lambda: instance.nonsense)
    assert "Unknown view" in fails(RuntimeError, instance.focus_view, 77)
    fails(TypeError, instance.move, 1, nonsense=1)
    instance.press_binding("L-z")
    assert pressed == [42]
    assert instance.press_binding("L-w") is None
    wob.display(.5)
    shown = []
    for display in (Display(), shown.append):
        PaCtl(99, display).mute()
        BacklightManager(args="--device=none", bar_display=display).set(.5)
    assert Display.values == shown == [0]
    fails(AttributeError, lambda: newm.nonsense)
    newm.exec("newmctl binds | grep -c 'named 1\\|append 40 2'; newmctl -p eval 'module.answer + 1'; newmctl -p eval 'answer = 3'; newmctl -p eval answer; exit 3", finish)


def finish(output, status):
    assert output.split() == ["2", "43", "3"] and status == 3, output
    print("STARTED", flush=True)
    newm.after(.01, instance.update_config)


def on_reconfigure():
    print("RECONFIGURED", flush=True)
    instance.terminate()
