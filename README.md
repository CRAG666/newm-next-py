# newm-next-py

A Wayland compositor which arranges your windows on an endless wall instead of on numbered workspaces. You move around on it, zoom out to see more, and zoom in to focus. It is made for laptops and touchpads, and works just as well with the keyboard.

| | |
|---|---|
| ![Desktop with awww as wallpaper and widgets made with Quickshell](https://github.com/CRAG666/newm-next-core/blob/main/doc/images/desktop.jpg?raw=true) | ![Tiled windows](https://github.com/CRAG666/newm-next-core/blob/main/doc/images/windows.jpg?raw=true) |
| ![Overview of the wall with two blocks of windows](https://github.com/CRAG666/newm-next-core/blob/main/doc/images/blocks.jpg?raw=true) | ![Switching windows with a launcher made with Quickshell](https://github.com/CRAG666/newm-next-core/blob/main/doc/images/window-switcher.jpg?raw=true) |

This is newm with its configuration in Python. newm itself is written in C and lives in [newm-next-core](https://github.com/CRAG666/newm-next-core), this repository only embeds Python to read `config.py`. The same with Lua: [newm-next-lua](https://github.com/CRAG666/newm-next-lua).

## Install

Needs `newm-next-core` next to this directory (or its path in `NEWM_CORE`). As your user:

```sh
git clone --recurse-submodules https://github.com/CRAG666/newm-next-core.git
git clone https://github.com/CRAG666/newm-next-py.git
cd newm-next-py
./install.sh
```

It asks for your terminal, your keyboard layout, and, if newm-next-shell is next to this directory, whether you want that desktop shell (bar, launcher, notifications, quick settings, lock screen). Then it installs the missing packages, builds newm, writes a configuration and adds newm to the login screen. Log out and choose "newm (python)", or run `start-newm` from a TTY.

Without questions: `./install.sh --yes --terminal kitty --keyboard azerty --no-shell`. `./install.sh --help` lists all options.

There is a package list for Arch Linux and its derivatives. On other distributions install the equivalents of the packages in `newm-next-core/installer/distros/arch.sh` yourself and use `--skip-packages`.

| Path                                                   |                                                         |
|--------------------------------------------------------|---------------------------------------------------------|
| `~/.config/newm/`                                      | Your configuration, updates never touch it              |
| `~/.local/share/newm-python/`                          | newm itself                                             |
| `~/.local/bin/`                                        | `start-newm`, `newmctl`, `newm-panel` and `newm-py-update` |
| `/usr/share/wayland-sessions/newm-python-user.desktop` | The entry on the login screen                           |
| `~/.cache/newm/newm_log`                               | The log, the one of the previous run is `newm_log.old`  |
| `~/.cache/newm/shaders`                                | Compiled shaders, only with NVIDIA. Can be deleted      |

`newm-py-update` updates, `./install.sh uninstall` removes everything but the configuration, the logs and the system packages.

### Package for Arch Linux

```sh
cd arch && makepkg -si
```

Builds and installs `newm-next-py-git` for all users, with newm-next-core included, which has to be next to this directory. It builds what is committed. To update, pull both repositories and run it again. The default configuration is `/usr/share/newm-py/config.py`, copy it to `~/.config/newm/` to change it. `newm-next-py-git` and `newm-next-lua-git` can not be installed at the same time.

### By hand

Needs Python >= 3.12 and an installed newm-next-core:

```sh
meson setup build
ninja -C build
meson test -C build
sudo meson install -C build
```

## First steps

| Keys                     |                                    |
|--------------------------|------------------------------------|
| `Super`                  | Overview of all windows, and back  |
| `Super+Enter`            | Terminal                           |
| `Super+Space`            | Launcher                           |
| `Super+arrows` or `hjkl` | Go to another window               |
| `Super+Shift+arrows`     | Move the window                    |
| `Super+Ctrl+arrows`      | Resize the window                  |
| `Super+u` / `Super+n`    | Zoom out / in                      |
| `Super+f`                | Fullscreen                         |
| `Super+v`                | Let the window float               |
| `Super+q`                | Close the window                   |
| `Super+g`                | Put the window into a block        |
| `Super+p`                | Lock the screen                    |
| `Super+Shift+c`          | Apply changes of the configuration |
| `Super+Shift+p`          | Quit                               |

On the touchpad: three fingers move around, four zoom, five open the launcher. `Super` and one finger moves the window, `Super` and two resize it.

These are the keys of the configuration written by the installer, all of them can be changed.

## Configuration

`~/.config/newm/config.py`, for example:

```python
outputs = [
    {'name': "eDP-1", 'scale': 1.5},
    {'name': "Samsung Electric Company S27E360 0x304E4135", 'mode': "1920x1080@60Hz"},
]

anim_curve = 'jelly'

def key_bindings(layout):
    return [
        ("L-Return", lambda: layout.spawn("foot")),
        ("L-Left", lambda: layout.move(-1, 0)),
        ("L-f", layout.toggle_fullscreen),
    ]
```

`layout.<action>` calls into newm. `newm.helper` has `BacklightManager`, `WobRunner`, `PaCtl` and `BarDisplay`. `import newm` gives the same as `newm.<action>` anywhere, e.g. `newm.on("window_open", function)`, see [scripting](https://github.com/CRAG666/newm-next-core/blob/main/doc/scripting.md). Every action has to be called from the main thread, not from threads started by the configuration.

Coming from newm-next: the configuration stays the same, but outputs, keyboard and pointer are in `outputs` and `wm`, and constants like `TRANSFORM_90` are in `newm`. It is still started by `start-newm`, `newm-cmd` is `newmctl` and `newm-panel-basic` is `newm-panel`.

`Super+Shift+c` or `newmctl update-config` applies changes. If there is an error the previous configuration stays in use.

- [All options](https://github.com/CRAG666/newm-next-core/blob/main/doc/config.md)
- [All actions](https://github.com/CRAG666/newm-next-core/blob/main/doc/actions.md)
- [Agents](https://github.com/CRAG666/newm-next-core/blob/main/doc/agents.md): let Claude Code and others see and use the desktop
- [Look and feel](https://github.com/CRAG666/newm-next-core/blob/main/doc/look_and_feel.md), [blocks](https://github.com/CRAG666/newm-next-core/blob/main/doc/blocks.md), [your own lock screen, launcher or bar](https://github.com/CRAG666/newm-next-core/blob/main/doc/components.md), [tips and tricks](https://github.com/CRAG666/newm-next-core/blob/main/doc/tips_and_tricks.md)

## Troubleshooting

If newm does not start, the reason is most likely at the end of `~/.cache/newm/newm_log`. `start-newm -d` from a TTY gives more details. Touchscreens are not supported yet.

## License

[MIT](./LICENSE). newm was started by Jonas Bucher and continued by Atharv Gupte (newm-atha) and the contributors to newm-next.
