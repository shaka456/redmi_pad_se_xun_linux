# Pendientes de prueba y decisión

Lista corta. Los detalles técnicos y el historial no van aquí: están en el
documento de cada subsistema. Estado global: `docs/ESTADO.md`.

## Audio (`docs/AUDIO.md`)
- [ ] Identificar cuál de los 4 altavoces suena y si la salida viva es AUX o EAR.
- [ ] Volver a los 4 altavoces en estéreo desde el estado `5c416fc`.
- [ ] Corregir la inversión de canales sin romper el estéreo (preferiblemente en userspace).
- [ ] Que el jack con mic active `Mic Jack` y cambie la fuente en PipeWire.
- [ ] Decidir qué hacer con los altavoces como dispositivo secundario al conectar jack (WirePlumber).

## Brillo (`docs/BRIGHTNESS.md`)
- [ ] Confirmar visualmente que la rampa (~0,25 s) es suave.
- [ ] Comprobar si el CABC-off sube el brillo máximo; si no, comparar el init completo del panel 42 con el 36 oficial.
- [ ] El mínimo medido en Android es DCS 73 / KTZ 0x49; Linux ya usa 73.

## Cámaras (`docs/CAMERAS.md`)
- [ ] `gc08a3 0-0010: Error reading reg 0x03f0: -6`. Confirmar dirección real.
- [ ] `gc05a2` no llega a probe en `1-003f`.
- [ ] No ha sido posible sondear con las cámaras alimentadas; utils `i2c-tools` disponibles en Linux.

## Suspensión (`docs/SUSPEND.md`)
- [ ] `mem_sleep=[s2idle] deep` ya aplicado. Probar `loginctl suspend` y resume con botón de encendido.
- [ ] Verificar que no se pierden periféricos ni audio tras el resume.

## Rotación y CPU (`docs/SENSORS-ROTATION.md`, `docs/CPU-GOVERNOR.md`)
- [ ] Confirmar el toggle de rotación automática en Ajustes → Pantalla.
- [ ] Verificar `schedutil` + cpuset `0-2,4-7` y el reparto little/big con `xun-cpu-probe`.

## Restauración
- Boot images y respaldos en `build/out/boot-xun.prev-*.img`.
- Último image escrito en `boot_b`: el revert al estado `5c416fc`.
- Slots: Android en `_a`, Linux en `_b`; no se ha tocado `boot_a`.
