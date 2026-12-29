# Used as long as there is no ~/.config/newm/config.py. Every key is explained in
# newm-next-core/doc/config.md, everything layout.<action> can do in newm-next-core/doc/actions.md
from typing import Any

import os
import platform
import pwd
import time

from newm.helper import BacklightManager, PaCtl, WobRunner
from newm.layout import Layout

outputs = [
    { 'name': 'eDP-1' },
    { 'name': 'virt-1', 'pos_x': -1280, 'pos_y': 0, 'width': 1280, 'height': 720 }
]

wob_runner = WobRunner("wob -a bottom -M 100")
backlight_manager = BacklightManager(anim_time=1., bar_display=wob_runner)
kbdlight_manager = BacklightManager(args="--device='*::kbd_backlight'", anim_time=1., bar_display=wob_runner)
pactl = PaCtl(0, wob_runner)

def key_bindings(layout: Layout) -> list[tuple[Any, ...]]:
    return [
        ("L-h", layout.move, -1, 0),
        ("L-j", layout.move, 0, 1),
        ("L-k", layout.move, 0, -1),
        ("L-l", layout.move, 1, 0),
        ("L-u", layout.basic_scale, 1),
        ("L-n", layout.basic_scale, -1),
        ("L-t", layout.move_in_stack, 1),

        ("L-H", layout.move_focused_view, -1, 0),
        ("L-J", layout.move_focused_view, 0, 1),
        ("L-K", layout.move_focused_view, 0, -1),
        ("L-L", layout.move_focused_view, 1, 0),

        ("L-C-h", layout.resize_focused_view, -1, 0),
        ("L-C-j", layout.resize_focused_view, 0, 1),
        ("L-C-k", layout.resize_focused_view, 0, -1),
        ("L-C-l", layout.resize_focused_view, 1, 0),

        ("L-Return", layout.spawn, "alacritty"),
        ("L-q", layout.close_focused_view),

        ("L-p", lambda: layout.ensure_locked(dim=True)),
        ("L-P", layout.terminate),
        ("L-C", layout.update_config),

        ("L-f", layout.toggle_fullscreen),

        ("L-", layout.toggle_overview),

        ("XF86MonBrightnessUp", lambda: backlight_manager.set(backlight_manager.get() + 0.1)),
        ("XF86MonBrightnessDown", lambda: backlight_manager.set(backlight_manager.get() - 0.1)),
        ("XF86KbdBrightnessUp", lambda: kbdlight_manager.set(kbdlight_manager.get() + 0.1)),
        ("XF86KbdBrightnessDown", lambda: kbdlight_manager.set(kbdlight_manager.get() - 0.1)),
        ("XF86AudioRaiseVolume", lambda: pactl.volume_adj(5)),
        ("XF86AudioLowerVolume", lambda: pactl.volume_adj(-5)),
        ("XF86AudioMute", lambda: pactl.mute()),
    ]

panels = {
    'top_bar': {
        'native': {
            'enabled': True,
            'texts': lambda: [
                pwd.getpwuid(os.getuid())[0],
                time.strftime("%c"),
            ],
        }
    },
    'bottom_bar': {
        'native': {
            'enabled': True,
            'texts': lambda: [
                "newm",
                "Python " + platform.python_version()
            ],
        }
    },
}

energy = {
    'idle_callback': backlight_manager.callback
}
