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

## Other rootfs notes

- Fedora/Ubuntu/Arch/Deepin/glibc-based systems use `locale-gen` and
  `es_MX.UTF-8` / `es_ES.UTF-8` normally; musl is the only one with the
  restricted locale set.
- Nura (also musl-based) uses the same `musl-locales` mechanism. Its existing
  locale config came from pmbootstrap (`en_US` by default in our build).
