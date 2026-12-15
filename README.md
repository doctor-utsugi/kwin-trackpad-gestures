# kwin-trackpad-gestures

Three-finger touchpad gestures for KDE Plasma 6 (Wayland) that follow your
fingers, as on macOS:

| Swipe | Does |
|---|---|
| Three fingers up | Exposé (Present Windows) |
| Three fingers down | Show desktop, or bring the windows back |
| Three fingers left or right | Slide to the next or previous activity |
| Four fingers left or right | The same, taking the focused window along |
| Anything else | Set it in the Trackpad Gestures app (see below) |

Each one moves as far as your fingers have gone. If you lift them past half the
distance, or flick quickly, it completes; otherwise it falls back.

They are three KWin effects, built out of tree against the installed KWin. Each
can be turned on or off on its own in System Settings > Desktop Effects:
"Trackpad Exposé", "Trackpad Show Desktop" and "Activity Slide".

## Exposé

When you swipe up, the windows spread out as you move. Swiping down while it is
open closes it the same way. The built-in Present Windows (Ctrl+F9) still works
from the keyboard and mouse; this effect only handles the touchpad. Its code is
a fork of KWin's own `windowview` effect.

A middle click, or a two-finger click or tap on the touchpad, closes the window
under the pointer. There is no search field.

The view follows the fingers and stops at either end, with no bounce. Opening
and closing, whether you lift the fingers, pick a window, press Esc or use the
shortcut, ease out along a sine: an even pace that slows down smoothly
just before the end. Building the view
stalls KWin for about 100 ms, so it starts while three fingers rest on the
touchpad, before they move, and is dropped if the swipe goes any other way.

## Show desktop

When you swipe down with Exposé closed, the windows move towards the nearest
corner of the screen. Swiping down again while the desktop is shown brings them
back the same way. Showing the desktop with Meta+D or the panel button plays the
same movement, so `install.sh` turns off KWin's Window Aperture effect, which
would animate it a second time.

## Activity slide

A sideways swipe drags the next or previous activity in under your fingers. At
the first or last activity the desktop only gives a little and springs back.
Activities follow the order the activity manager lists them in. Switches made
from the activity pager or with Meta+Tab slide the same way.

With four fingers the focused window stays where it is while the activities
slide under it, and ends up on the new activity with focus.

The windows of both activities are live while they slide. Plasma only draws the
desktop (wallpaper and desktop widgets) of the current activity, so the other
one is a picture taken when it was last shown. To have one for every activity
from the start, the effect visits each activity once a few seconds after login,
behind a still image of the screen. After a switch the picture stays over the
real desktop until Plasma has finished redrawing it, so desktop widgets that
reload don't flicker.

### Plasma's own desktop slide

Plasma's desktop view slides the new activity's wallpaper and widgets in by
itself, which plays a second slide after this one. `install.sh` runs
`plasma/disable-desktop-slide.sh`, which copies the system desktop shell
(`/usr/share/plasma/shells/org.kde.plasma.desktop`) to
`~/.local/share/plasma/shells/` with that animation switched off. Plasma loads
the copy in your data dir before the system one. The upgrade hook refreshes the
copy when Plasma's files change; restart plasmashell afterwards. To go back to
the stock shell:

```bash
plasma/disable-desktop-slide.sh --remove
systemctl --user restart plasma-plasmashell
```

### Activity tabs widget

[plasma-activity-tabs](https://github.com/doctor-utsugi/plasma-activity-tabs)
is a panel widget that shows the activities as tabs. With this effect loaded,
its highlight bar follows the swipe. The slide's state is on the session bus
(`org.kde.KWin`, `/ActivitySlide`, interface
`io.github.doctorutsugi.ActivitySlide`), and the widget hands the effect the
geometry of its bar with `SetIndicator`, so the effect draws the bar itself and
it keeps up with the fingers.

## Trackpad Gestures app

KDE lacks a settings page for touchpad gestures, so this repo installs one: **Trackpad Gestures** in the application menu (`trackpad-gestures-config`). It shows a touchpad diagram with buttons for each direction for three- and four-finger swipes. You can assign each swipe to:

- Exposé on a swipe up, show desktop on a swipe down, or activity slide left and right, using your choice of finger count.
- Volume or screen brightness, tracking your fingers step by step.
- Any global KDE shortcut, selected from a searchable list.
- A shell command.

Volume, brightness, shortcuts, and commands run through the Trackpad Actions effect, which reads its configuration from `[Effect-trackpadactions]` in `kwinrc`. Clicking Apply reloads only the modified effects.

Some gestures are reserved by KWin and cannot be reassigned: three-finger and four-finger swipes left or right switch virtual desktops whenever multiple desktops sit in a row. The app displays these as locked. KWin's Overview also uses four-finger swipes up and down; if you assign actions to these directions, the app flags the conflict and offers to disable Overview.

## Install

```bash
git clone https://github.com/doctor-utsugi/kwin-trackpad-gestures.git
cd kwin-trackpad-gestures
./install.sh
```

Then log out and back in. Keep the clone: the upgrade hook rebuilds from it.

The effects are compiled against the KWin you have, so `install.sh` first
installs what the build needs with your package manager. It knows apt (Debian,
Ubuntu, KDE neon), dnf (Fedora), pacman (Arch) and zypper (openSUSE); it asks for
sudo. Then it builds, installs the plugins into Qt's plugin directory, enables
the effects in `kwinrc` and loads them in the running session.

On other systems, install KWin's development files, cmake, extra-cmake-modules
and a C++ compiler yourself, then run `./install.sh`.

If you had installed kwin-trackpad-expose or kwin-activity-slide, `install.sh`
removes their upgrade hooks; this repo replaces both.

## KWin upgrades

KWin only loads effects built against its exact version, so `install.sh` also
adds a hook that rebuilds the effects after KWin is upgraded:

| System | Hook |
|---|---|
| apt | `/etc/apt/apt.conf.d/99kwin-trackpad-gestures` |
| pacman | `/etc/pacman.d/hooks/kwin-trackpad-gestures.hook` |
| dnf 5 | `/etc/dnf/libdnf5-plugins/actions.d/kwin-trackpad-gestures.actions` (installs `libdnf5-plugin-actions`) |
| dnf 4 | `/etc/dnf/plugins/post-transaction-actions.d/kwin-trackpad-gestures.action` |

openSUSE has no simple hook for this: run `./install.sh` again after KWin
upgrades. If a rebuild fails, the hook removes the plugins so KWin doesn't load
a stale build; run `./install.sh` by hand to see why. After an upgrade, log out
and back in.

## Settings

Set these in `~/.config/kwinrc` (these are the defaults), then reload the effect
or log out and back in:

```ini
[Effect-trackpadexpose]
FingerCount=3
DistanceThreshold=0.3
FlickVelocity=1.5
MaxSpeed=6
ReleaseSpeed=12

[Effect-trackpadshowdesktop]
FingerCount=3
SwipeDistance=200
DistanceThreshold=0.3
FlickVelocity=1.0
MaxSpeed=6
ReleaseSpeed=12

[Effect-activityslide]
FingerCount=3
CarryFingerCount=4
SwipeDistance=400
DistanceThreshold=0.5
FlickVelocity=1.5
NaturalSwipe=true
PreloadDesktops=true
```

- `FingerCount` is the number of fingers for the swipe, and `CarryFingerCount`
  the number for the swipe that takes the focused window along (0 turns it off).
- `SwipeDistance` is the finger travel, in touchpad units, of a full movement.
  For Exposé it is fixed at 200 logical pixels.
- `DistanceThreshold` is the fraction of a full movement needed to complete it.
- `MaxSpeed` caps how fast the expose and show desktop movements chase the fingers, in
  full movements per second, so a fast flick glides instead of jumping. 0 means no limit.
- `ReleaseSpeed` caps the show desktop animation after the fingers lift, in the same
  units. Meta+D or the panel button always runs at the normal speed. Exposé ignores it.
- `trackpad-speed` sets both and applies them at once: `trackpad-speed 6 12`, or with no
  argument it asks for values in a loop, to try several in a row.
- `FlickVelocity` is how many full movements per second count as a flick.
- With `NaturalSwipe=true`, swiping left brings in the next activity from the
  right; set it to `false` to reverse that.
- `PreloadDesktops=false` skips the visit to every activity after login; then an
  activity's desktop slides in black until you have been on it once.

```bash
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.reconfigureEffect activityslide
```

The finger counts are read only when an effect loads, so after changing them
unload and load the effect:

```bash
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.unloadEffect activityslide
qdbus6 org.kde.KWin /Effects org.kde.kwin.Effects.loadEffect activityslide
```

A changed build of an effect only runs after KWin restarts: KWin keeps the
previous plugin library loaded until then.

## Uninstall

```bash
./install.sh --uninstall
```

## License

GPL-2.0-or-later, like the KWin code the Exposé effect is based on.
