# Modos USB (gadget vs host / OTG)

El puerto USB-C del xun tiene dos usos:

| Modo | Qué es | Cómo se activa |
| --- | --- | --- |
| **Dispositivo (gadget)** | La tablet aparece ante el PC como tarjeta de red ECM (`usb0`, 172.16.42.1) + consola serie ACM. Es el enlace de desarrollo. | `sudo xun-usb-mode gadget` o la app "USB como Dispositivo" |
| **Host (OTG)** | El gadget se desactiva y el UDC queda libre; con un pendrive/teclado conectado al USB-C la tablet actúa como host. | `sudo xun-usb-mode host` o la app "USB como Host (OTG)" |

## Apps en el menú

Dos entradas `.desktop` en `usr/share/applications/`:

- **USB como Host (OTG)** → `xun-usb-mode-gui host`
- **USB como Dispositivo** → `xun-usb-mode-gui gadget`

El wrapper pide confirmación con zenity y llama al helper root vía sudo (regla
NOPASSWD en `/etc/sudoers.d/xun-usb-mode`).

## Detalles importantes

- El **rol físico** (device/host) lo decide el controlador Type-C **WUSB3801**
  según el cable o adaptador que conectes. `/sys/class/typec/port0/data_role`
  es de solo lectura y no se puede forzar por software; por eso el modo "host"
  se limita a **desenlazar el gadget** (`echo "" > .../g1/UDC`), liberando el
  UDC para que el hardware negocie el rol.
- **No hacer unbind/bind del dwc3 para cambiar de rol**: eso solo vuelve a
  registrar el UDC y provoca errores `failed to enable ep0out`. El unbind/bind
  sí se usa en el hook de resume (`50-usb-gadget.sh`) para recuperar el gadget
  tras la suspensión, que es otro caso.
- Al pasar a host se pierde la red USB (ECM) y la consola ACM. Si necesitas
  seguir accediendo a la tablet, usa el SSH por WiFi (`192.168.0.14`) antes
  de cambiar.
- El log de cambios está en `/var/log/xun-usb-mode.log`.
- El estado se consulta con:
  ```sh
  cat /sys/kernel/config/usb_gadget/g1/UDC     # vacio = host, 4e00000.usb = gadget
  cat /sys/class/typec/port0/data_role
  ip link show usb0
  ```

## Relación con la suspensión

Antes de suspender, el hook `50-usb-gadget.sh` desenvuelve el UDC para evitar
que `dwc3_gadget_suspend()` falle con `-11` y abortara el suspend. Al resumir
vuelve a enlazarlo. Los modos de esta nota son para el uso activo (OTG), no
para la suspensión.
