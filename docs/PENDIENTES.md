# Pendientes de prueba y decisión

Lista corta. Los detalles técnicos y el historial no van aquí: están en el
documento de cada subsistema. Estado global: `docs/ESTADO.md`.

## Audio (`docs/AUDIO.md`)
- [ ] Identificar cuál de los 4 altavoces suena y si la salida viva es AUX o EAR.
- [ ] Probar `build/audio-port/re/fs-rotation-test.sh apply` (campo de selección de canal FS1815) y restaurar si no mejora. Ver `docs/AUDIO-RE-ANDROID-HAL.md`.
- [ ] Volver a los 4 altavoces en estéreo desde el estado `5c416fc`.
- [ ] Corregir la inversión de canales sin romper el estéreo: Android usa `channel_mapping={2,1}` en el MFC del DSP (`build/audio-port/re/xun-mfc-payload`).
- [ ] Que el jack con mic active `Mic Jack` y cambie la fuente en PipeWire.
- [ ] Decidir qué hacer con los altavoces como dispositivo secundario al conectar jack (WirePlumber).

## Brillo (`docs/BRIGHTNESS.md`)
- [x] **Rediseño stock-exact (2026-12-02)**: decompilación de `msm_drm.ko` demostró
  que stock no envía DBV runtime; el único control es el KTZ8866. Panel sin rampa
  DCS, backlight por phandle DT, BL_EN sin toggle, sync service fuera. Registros
  y sweep verificados idénticos a Android en el kernel #23.
- [ ] Confirmar visualmente que el mínimo (nivel 1 raw ≈ 0,05 % PWM del chip) es
  utilizable; si KDE necesita suelo perceptual, hacerlo en KWin/PowerDevil, no en
  el kernel (así lo hace Android: el suelo 73 lo pone el HAL).
- [ ] Comprobar si el CABC-off sube el brillo máximo; si no, comparar el init completo del panel 42 con el 36 oficial.

## Cámaras (`docs/CAMERAS.md`)
- [ ] `gc08a3 0-0010: Error reading reg 0x03f0: -6`. Confirmar dirección real.
- [ ] `gc05a2` no llega a probe en `1-003f`.
- [ ] No ha sido posible sondear con las cámaras alimentadas; utils `i2c-tools` disponibles en Linux.

## Suspensión (`docs/SUSPEND.md`, `docs/SUSPEND-ESTADO.md`, `docs/SLOT-SWITCH.md`)
- [x] **Suspensión funcional (2026-12-06)**: `mem_sleep=[s2idle] deep` aplicado;
  el sistema suspende y **despierta de forma inmediata**. Tras repetidos ciclos
  suspend/resume se recupera **todo el hardware**, incluido el touchscreen.
- [x] **Crash del ADSP al resumir**: `/usr/lib/systemd/system-sleep/xun-sensors.sh`
  para los servicios SSC antes de suspend y los reinicia después; evita
  `sensor_process: frpc_dsp`. El mismo hook hace `ClaimAccelerometer` para que
  `iio-sensor-proxy` devuelva una orientación real tras el resume.
- [x] **Touchscreen tras resume**: el fallo observado una vez (FT8203 sin IRQs,
  SPI `runtime_status=suspended`, re-probe con ROM `id=0003/0004` y
  `firmware upload failed: -19`) **no se reprodució**: tras suspender y reanudar
  muchas veces el touch sigue respondiendo. Tratado como caso aislado; sin cambio
  de código. Si vuelve a aparecer, revisar `ft8203_resume()` en
  `build/kernel-touch/ft8203-spi.c`.
- [ ] Canal de logs del resume (solo diagnóstico, no funcional): RAM normal se
  pone a cero y `pstore`/ramoops se limpian en Linux y Android; ver
  `/home/deck/xun-modern-suspend/06-linux-resume/`.

## Rotación y CPU (`docs/SENSORS-ROTATION.md`, `docs/CPU-GOVERNOR.md`)
- [x] **Rotación tras resume**: corregida con el `ClaimAccelerometer` del hook de
  suspend. `HasAccelerometer=<true>` y orientación `left-up` verificados.
- [ ] Confirmar el toggle de rotación automática en Ajustes → Pantalla.
- [ ] Verificar `schedutil` + cpuset `0-2,4-7` y el reparto little/big con `xun-cpu-probe`.

## Cambio de slot (`docs/SLOT-SWITCH.md`)
- [x] Lanzador **Cambiar a Android** con diálogo Qt y sudo NOPASSWD limitado;
  probado por el usuario: reinició en Android (slot A).
- [x] App **Switch My Slot** en Android: diálogo Sí/No al abrir, llama al HAL AIDL
  (`service call android.hardware.boot.IBootControl/default 9 i32 1`), reinicia
  solo si no hay error. Instalada por ADB y probada por el usuario: reinició en
  Linux (slot B). `bootctl` de KernelSU descartado (HIDL, no existe en xun).
- [x] **Ciclo B → A → B verificado (2026-12-10)**: ambos lados funcionales;
  Linux arranca con kernel `7.3.5-xun` y `Active slot: _b`.
- [x] `qbootctl-fixed` con el fix de GUID (PR #10) y guard que prohíbe `-s b`.
- [x] Initramfs sin depender de `mmcblk0`/`mmcblk1`: detecta eMMC/SD por
  `device/type` en sysfs. Boot image `boot_b` md5 `1ec0a594357d25ea3156f1c71ca88a03`.

## Restauración
- Boot images y respaldos en `build/out/boot-xun.prev-*.img`.
- Último image escrito en `boot_b`: `1ec0a594357d25ea3156f1c71ca88a03`
  (70.619.136 bytes), con el initramfs de detección eMMC/SD.
- Slots: Android en `_a`, Linux en `_b`; no se ha tocado `boot_a`.
- GPT y particiones respaldados en `build/gpt-backups/` y en la Ventoy
  (`xun-partitions/`). Si hace falta volver al estado anterior, restaurar desde ahí.
