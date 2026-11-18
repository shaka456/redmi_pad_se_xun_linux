# Themes

## Yaru (Ubuntu)

Yaru is not packaged in Alpine, so it is built from source on the host and
copied to the tablet:

```sh
git clone --depth 1 https://github.com/ubuntu/yaru.git
cd yaru
meson setup build --prefix=/usr \
  -Dmetacity=false -Dgtksourceview=false -Dsounds=false \
  -Dsessions=false -Dubuntu-unity=false -Dxfwm4=false \
  -Dcinnamon-shell=false
DESTDIR=/tmp/yaru-install ninja -C build install
tar czf yaru.tar.gz -C /tmp/yaru-install usr
scp yaru.tar.gz gustavo@172.16.42.1:/tmp/
ssh ... 'sudo tar xzf /tmp/yaru.tar.gz -C /'
```

Requires `meson >= 1.4`, `ninja` and `sassc` on the host.

Apply the theme (as the `gustavo` user, with the session bus from
gnome-shell):

```sh
P=$(pgrep -u gustavo -f gnome-shell.real | head -1)
export DBUS_SESSION_BUS_ADDRESS=$(tr '\0' '\n' < /proc/$P/environ | \
  sed -n 's/^DBUS_SESSION_BUS_ADDRESS=//p')
export XDG_RUNTIME_DIR=/run/user/1000
gsettings set org.gnome.desktop.interface gtk-theme Yaru
gsettings set org.gnome.desktop.interface icon-theme Yaru
gsettings set org.gnome.desktop.wm.preferences theme Yaru
# GNOME Shell theme needs the User Themes extension (gnome-shell-extensions):
gsettings set org.gnome.shell enabled-extensions \
  "['user-theme@gnome-shell-extensions.gcampax.github.com']"
gsettings set org.gnome.shell.extensions.user-theme name Yaru
```

Restart GDM for the Shell theme to take effect.
