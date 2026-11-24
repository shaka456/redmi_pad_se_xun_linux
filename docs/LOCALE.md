# Locale / language on the xun rootfs (2026-11-24)

## The "spanglish" problem on Alpine

Alpine uses **musl**, not glibc. musl does not generate locales with
`locale-gen`; instead the `musl-locales` package ships a fixed set of locale
definitions under `/usr/share/i18n/locales/musl/`. Only a handful exist:

```
cs_CZ de_DE en_GB en_US es_ES fi_FI fr_FR it_IT nb_NO nl_NL pt_BR pt_PT ru_RU sv_SE ...UTF-8
```

**There is no `es_MX.UTF-8`.** Our Alpine rootfs had this in three places:

- `/etc/profile.d/10-locale.sh` (loaded after `00locale.sh` sets
  `MUSL_LOCPATH`, and before `20locale.sh` which sets
  `LC_COLLATE=${LC_COLLATE:-C}`)
- `/etc/locale.conf`
- `/etc/environment`

```
LANG=es_MX.UTF-8
LC_ALL=es_MX.UTF-8
LANGUAGE=es_MX:es
```

Because `es_MX.UTF-8` does not exist in musl, anything that honours `LANG`
falls back to `C` (English) while the gettext `LANGUAGE=es_ES:es` still asks
for Spanish translations. Result: a **mixed Spanish/English UI ("spanglish")**.

## Fix

Replace `es_MX` with `es_ES` (the locale musl actually has) in all three
files. If Alpine is not booted, mount its root read-write from another distro
(e.g. Nura) and edit there:

```sh
mount -o rw /dev/mmcblk?p3 /tmp/alpine-root
sed -i 's/es_MX\.UTF-8/es_ES.UTF-8/g; s/es_MX:es/es_ES:es/g' \
  /tmp/alpine-root/etc/profile.d/10-locale.sh \
  /tmp/alpine-root/etc/locale.conf \
  /tmp/alpine-root/etc/environment
sync && umount /tmp/alpine-root
```

Also make sure the translation packages are installed (**this is the other
half of the fix**): `apk add lang` is the official Alpine meta-package that
pulls in the `-lang` packages of **every installed application**. Without it,
even with `LANG=es_ES.UTF-8` the apps stay in English (mixed UI). `lang`
depends on `musl-locales` and installs `.mo` files into
`/usr/share/locale/es/LC_MESSAGES/` (NetworkManager, WebKitGTK, appstream,
accounts-service, at-spi2-core, …). If Alpine is not booted, run it against
the rootfs from another distro:

```sh
apk --root /tmp/alpine-root add lang
```

`musl-locales` provides the `locale` binary and the locale definitions.

### LANGUAGE order matters

In our Alpine rootfs the `.mo` translations are under `/usr/share/locale/es/`
(124 files: nautilus, epiphany, gnome-control-center, …), while `es_ES/`
has only 2. Set **`LANGUAGE=es:es_ES`** (generic Spanish first) in
`10-locale.sh` and `/etc/environment`. With `LANGUAGE=es_ES:es`, apps that
look up `es_ES/LC_MESSAGES` find nothing and fall back to English, producing
the mixed UI (Settings in Spanish, Files/browser in English).

For apps that are not Alpine packages (Flatpak, or KDE apps such as Dolphin
when running from another rootfs), `lang` cannot help: they need their own
translation bundles / `-lang` subpackages in that distro. Check with
`find /usr/share/locale/es -name '<app>*.mo'` and install the matching
package (e.g. `dolphin-lang`, `firefox-lang`) where available.

## Verification after next Alpine boot

```sh
locale            # LANG=es_ES.UTF-8, LC_ALL=es_ES.UTF-8
locale -a         # must list es_ES.UTF-8 (from musl-locales)
ls /usr/share/locale/es/LC_MESSAGES | head   # translations present
```

The UI should now be consistently Spanish (or consistently another single
language). `LANGUAGE=es_ES:es` only affects gettext message translation;
`LANG`/`LC_ALL` affect formatting, collation and locale-aware libraries.

## Nura / Plasma Mobile (systemd) — Spanish, Dolphin, Angelfish (2026-11-24)

Nura is also musl-based, but it uses **systemd**, so the locale is managed by
`systemd-localed` and `/etc/profile.d/20locale.sh` is deliberately stubbed out
("use `localectl set-locale`"). The Alpine-style `10-locale.sh` is not used.

Symptom: Settings in Spanish, Dolphin and Angelfish (web browser) in English.
The translations were actually installed (`dolphin-lang`, `angelfish-lang`,
and `/usr/share/locale/es/LC_MESSAGES/{dolphin,angelfish}.mo` existed) — the
problem was the environment never reaching the Plasma session:

1. `localectl status` → `LANG=en_US.UTF-8`. Fix with:
   ```sh
   localectl set-locale LANG=es_ES.UTF-8     # writes /etc/locale.conf
   ```
   `localectl set-locale LANGUAGE=...` is **rejected** ("Locale es:es_ES is
   not valid"); put it in `/etc/environment` instead:
   ```
   LANGUAGE=es:es_ES
   ```
   (generic `es` first — the `.mo` files live in `es/`, not `es_ES/`, same as
   Alpine).
2. The systemd **user** session did not inherit `/etc/locale.conf` (it had
   `LANG=C.UTF-8`, `LANGUAGE` empty). Set it persistently with
   `~/.config/environment.d/99-xun-locale.conf`:
   ```
   LANG=es_ES.UTF-8
   LANGUAGE=es:es_ES
   LC_ALL=es_ES.UTF-8
   ```
   and for the running session:
   ```sh
   systemctl --user set-environment LANG=es_ES.UTF-8 LANGUAGE=es:es_ES LC_ALL=es_ES.UTF-8
   ```
3. **The real culprit**: `/etc/systemd/system/display-manager.service` had
   `Environment=LANG=C.UTF-8` at line 32, which overrode everything for
   `startplasmamobile` and its children (`plasmashell`, Dolphin, Angelfish).
   Change it to `Environment=LANG=es_ES.UTF-8`, `systemctl daemon-reload`,
   restart the display manager.
4. Bonus bug found: the same unit had **`User=1000`** while our `gustavo` is
   **UID 10000** (pmbootstrap default). systemd failed with
   `Failed to determine credentials for user '1000': Unknown user`,
   `status=217/USER`, and Plasma never started (restart counter 25+). Fix:
   `User=gustavo` in that unit. This is required on every image built with
   pmbootstrap's UID 10000 default.

After these fixes `plasmashell` inherits `LANG=es_ES.UTF-8`, `LANGUAGE=es`,
`LC_ALL=es_ES.UTF-8` and the whole Plasma Mobile UI (Dolphin, Angelfish,
Settings) is in Spanish.

### XDG library folders and Dolphin bookmarks

Localising the UI does not rename the home folders: they stay `Documents`,
`Music`, etc. To get Spanish folder names and sidebar entries:

1. rename the directories in `~/` (Desktop→Escritorio, Documents→Documentos,
   Downloads→Descargas, Music→Música, Pictures→Imágenes, Videos→Vídeos,
   Templates→Plantillas, Public→Público, Projects→Proyectos);
2. rewrite `~/.config/user-dirs.dirs` with the new `$HOME/...` paths and set
   `~/.config/user-dirs.locale` to `es_ES`;
3. KDE/Dolphin sidebar bookmarks live in
   `~/.local/share/user-places.xbel` — update both the `href="file:///..."`
   URLs and the `<title>` values (Home→Inicio, Network→Red, Trash→Papelera,
   Recent Files→Archivos recientes, Recent Locations→Ubicaciones recientes).
   Some titles are regenerated by KDE using the locale; with the locale fix
   above they already come out in Spanish.

Restart Dolphin (or the session) after editing the XBEL.

## Other rootfs notes

- Fedora/Ubuntu/Arch/Deepin/glibc-based systems use `locale-gen` and
  `es_MX.UTF-8` / `es_ES.UTF-8` normally; musl is the only one with the
  restricted locale set.
- Nura (also musl-based) uses the same `musl-locales` mechanism. Its existing
  locale config came from pmbootstrap (`en_US` by default in our build).
