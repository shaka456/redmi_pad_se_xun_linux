# Ingeniería inversa del subsistema de audio — Redmi Pad SE (dual-boot Arch)
## Informe de evidencia — REA + ADB (Android 15, kernel 5.15.148-android13, Root KernelSU)

Dispositivo: 23073RPBFL "xun" / SoC Qualcomm **SM6225 (bengal/khaje)**, tarjeta ASoC **`bengal-idp-snd-card`** (`qcom,bengal-asoc-snd`).
Objetivo: driver + librerías para Arch Linux que enciendan los **4 altavoces** (hoy solo1 con driver genérico).

---

## 1. Mapa de hardware de audio

| Elemento | Detalle | Evidencia |
|---|---|---|
| Codec | **WCD9370** (`WCD937X_1_0`), SWR slave dividido RX/TX, `qcom,split-codec=1` | `/proc/asound/card0/codecs/wcd937x/*` |
| Macros LPASS | **rx-macro@a600000**, tx-macro@a620000, va-macro@a730000 (Bolero 2.2) | DT `spf_core_platform/bolero-codec/` |
| Smart amps | **4× Foursemi FS1815** (compatible `foursemi,fs16xx`), I2C: `i2c-0@0x34/0x35`, `i2c-1@0x34/0x35` | `/sys/bus/i2c/drivers/fs16xx/` (4 bindeados) |
| Amps alternos (otro BOM) | 4× `si,sia81xx-i2c` @0x28/0x29 — **sin driver, chip ausente** | `/sys/bus/i2c/drivers/sipa/` (0 dispositivos) |
| Firmware cargable | **`/vendor/firmware/fs1815.fsm`** (2380 B) — NO se hace REA; elemento cargable vía `request_firmware` | dmesg + `fsm_firmware_init` |
| Reset FS1815 | DT `fsm,rst-gpio` (3 celdas: phandle 0x82, gpio 106, flags 0) | DT fs16xx@34 |
| Regulador amp | regulator **`fsm_vddd`** (`fsm_vddd_on/off`) | REA fs1815 |
| Reset WCD937x | pinctrl `wcd937x_reset_active/sleep` (nodo `qcom,wcd-rst-gpio-node`) | DT |
| Supplies codec | `cdc-vdd-buck` (0x1b3), `cdc-vddpx`/`cdc-vdd-rxtx` (0x83): 1.8 V; buck 650 mA, vddpx 20 mA, rxtx 10 mA; micbias1-3 = **2700 mV** | DT wcd937x-codec |
| Misc amp | `/proc/misc: 122 fs16xx` → **`/dev/fs16xx`** (ioctl userspace) | `/proc/misc` |
| ODM info | `lct_audio_info_dlkm` (Longcheer, GPL v2) → sysfs `audio_codec`/`audio_pa` (defaults WCD9370/AW87389; runtime: `fsm_pa`) | strings .ko |

---

## 2. Cadena de señal de los altavoces (VERIFICADA en vivo con YouTube reproduciendo)

```
PCM pcmC0D6p  (CODEC_DMA-LPAIF_RXTX-RX-1, 48 kHz / 16 bit / estéreo)
  └─ AFE LPASS RXTX → rx_macro (AIF2_PB → RX2 y RX3)  ← "RX_MACRO RX2/RX3 MUX = AIF2_PB"
       └─ SoundWire → WCD937x
            ├─ RX3 → RDAC4 → AUX_RDAC(Switch=1) → AUX PGA (R0x3128) ─┐
            │                                                        ├→ [FS1815_DEV_0] → pin AUX  → 2 amps (SpkrLeft_One/Two)  = PAR IZQUIERDO
            └─ RX1 → RDAC3_MUX(=RX1) → RDAC3 → EAR_RDAC(Switch=1) → EAR PGA (R0x300a) ─┐
                                                                                       ├→ [FS1815_DEV_0] → pin EAR → 2 amps (SpkrRight_One/Two) = PAR DERECHO
                                                 (también SIA81XX_DEV_0/1 en paralelo: BOM alterno)
```

- **Estéreo**: AUX = LEFT (ch0/ch1), EAR = RIGHT (ch2/ch3). HPHL/HPHR = auriculares 3.5 mm (inactivos).
- Confirmado con `/sys/kernel/debug/asoc/bengal-idp-snd-card/wcd937x-codec/dapm/*` en vivo: `AUX/EAR/FS1815_DEV_0/SIA81XX_DEV_*/RDAC3/RDAC4/RX1/RX3 = On`, `HPHL/HPHR/RX2 = Off`.
- Grafo completo volcado en **`wcd937x_dapm_full.txt`** (52 widgets).

### Canal por altavoz (paths de test del mixer XML — coherentes con el grafo)
| Path | Escena FSM | RX→INT | Salida codec | Amp (Sipa idx) |
|---|---|---|---|---|
| speaker-rd | 7 | RX3→INT2 | AUX | SpkrLeft_One (idx0, ch0) |
| speaker-ru | 11 | RX3→INT2 | AUX | SpkrLeft_Two (idx1, ch1) |
| speaker-lu | 9 | RX2→INT0 | EAR | SpkrRight_One (idx2, ch2) |
| speaker-ld | 13 | RX2→INT0 | EAR | SpkrRight_Two (idx3, ch3) |
| **speaker** (normal) | **0** | RX2→INT0 + RX3→INT2 | **AUX+EAR** | los4 (idx=4) |

---

## 3. Grafo de módulos (kernel Android) y responsabilidades

```
machine_dlkm ──► fsm_add_codec_controls (fs1815) ── FSM_Scene/FSM_Init
             ├──► soc_aux_init_only_sia81xx (sipa) ── registra4 aux: SpkrLeft_One/Two, SpkrRight_One/Two
             ├──► lct_audio_info_create_sysfs
             └──► (DT) DAI links: RXTX RX0-3/TX3-4, VA TX0-2, SLIM BT/FM. TDM/MI2S/AUXPCM deshabilitados (=0)
wcd937x_dlkm ──► fsm_speaker_onn/off (fs1815)      [evento DAPM widget FS1815_DEV_0]
             └──► wcd937x_sia81xx_resume/suspend (sipa) [eventos widgets SIA81XX_DEV_0/1 → sipa_multi_channel_power_on/off]
fs1815_dlkm  ──► lct_audio_info_set_pa_name("fsm_pa")
sipa_dlkm    ──► lct_audio_info_set_pa_name
```
- `machine` hw_params: solo MI2S/TDM requieren `audio_prm_set_lpass_clk_cfg` (PRM/ADSP). **CODEC_DMA no necesita PRM** → camino viable sin ADSP.

### Secuencia DAPM → amps (eventos, valores QTI: 1=PRE_PMU, 2=POST_PMU, 4=PRE_PMD, 8=POST_PMD)
- `fs1815_dev_0_pa_event`: 2→`fsm_speaker_onn()`, 4→`fsm_speaker_off()`
- `sia81xx_dev_0_pa_event` (AUX): idx<4→`resume(1<<idx)`; **idx=4→`resume(1)`+`resume(2)`** (ch0,ch1)
- `sia81xx_dev_1_pa_event` (EAR): idx=4→`resume(4)`+`resume(8)` (ch2,ch3)
- `wcd937x_sia81xx_index` (control) = **4** en reproducción normal; 0-3 en tests por esquina.

---

## 4. Secuencias de registro extraídas (REA / Ghidra)

### 4.1 FS1815 — `fsm_i2c_probe` (fs1815_dlkm.ko)
1. `i2c_check_functionality(I2C)`; alloc `fsm_dev` (0x308 B)
2. DT: `fsm,rst-gpio` → `devm_gpio_request_one` (nombre `FS1815_SDZ_%d_%02X_%d`); `fsm,dummy-addr` (=4)
3. **`fsm_vddd_on`** (regulador)
4. Reset: **GPIO=0 → delay 10 ms → GPIO=1 → delay 1 ms**
5. Detección: lee reg **0x01**; si falla y addr≠0x34 → reintenta en **0x34**; si `0x01==0x12` → escribe **reg0x10=2**, 15 ms
6. `fsm_probe` → relee 0x01: familia `(id & 0xfff0)==0x5b0` → flag; `fsm_detect_device(id)`:
   - id **0x12** → flag|0x10, lee **reg0x02** (hw version, p.ej. 0x11), `fs1815_ops()` (fija ops+firmware name=`fs1815.fsm`)
   - 6/0xb → flag|8; 0x17 → flag|0x20; 5 → error
7. Workqueues (`fs16xx`), timers monitor/IRQ, IRQ threaded (`fsm_irq_hander`) si GPIO irq <0x200
8. Si es el chip idx0 → `misc_register` → **`/dev/fs16xx`**; `lct_audio_info_set_pa_name("fsm_pa")`

### 4.2 FS1815 — `fs1815_reg_init` (arranque de chip)
```
reg0x10=2 → readback → delay 15ms → reg0x10=1 → lee reg0x0e, debe ser 3 o 0x300
(repite hasta 5 veces; si falla: "fs1815_i2c_reset" err -0x6e)
reg0x14 = (dev+0x2d2 srate_bits) << 1
fsm_write_reg_tbl(0xffff)      ← tabla de presets (datos del firmware .fsm)
fsm_write_reg_tbl(global)      ← tabla por defecto del driver
```

### 4.3 FS1815 — `fs1815_start_up` (al encender altavoz)
```
[si hwver==0x11: reg0xbc = 0x9433]
reg0x11 = 0x8f        ← formato/interfaz
reg0x10 = 0           ← modo run
fsm_config_vol()      ← en FS1815 (familia 0x5b1x) NO escribe nada
delay 10ms
```
`fsm_speaker_onn`: por cada chip de la lista global con máscara de escena activa → `fsm_stub_switch_preset` (aplica preset de escena desde firmware) + `ops->start_up`.

### 4.4 Escenas — `fsm_scene_put` (control `FSM_Scene`)
`FSM_Scene = N` (0..15) → máscara global `1<<N` → cada chip con `scene_mask & máscara` aplica su preset. Escenas usadas: **0 (playback), 2 (voice), 7/9/11/13 (test por esquina)**.
`FSM_Init` (bool) =1 → firmware parseado e init completo ("dev initilized").

### 4.5 WCD937x — arranque del codec (`FUN_00112918` desde `wcd937x_soc_codec_probe`)
```
0x3103 |= 0x0e ; 0x3103 |= 0x80 ; 1-10ms ; 0x3103 |= 0x40 ; 1-10ms
0x312a &= ~0x10
0x3029 = (0x3029 & ~0xf0) | 0x80
0x3001 |= 0x80 ; 0x3001 |= 0x40 ; 10-100ms ; 0x3001 &= ~0x40
0x30e2 = 0xd9 ; 0x300a |= 0x40 ; 0x306b = 0xfa ; 0x306e = 0xfa ; 0x3071 = 0xfa
```
Además: lee **0x34b0** → `variant = (val>>1)&0xf` (=6 → WCD9370), `wcd_cal_create_hwdep`, `wcd937x_mbhc_init`, `wcd_cls_h_init`, ignore_suspend de widgets.

### 4.6 WCD937x — evento AUX PA (`wcd937x_codec_enable_aux_pa`)
```
1 PRE_PMU : swr_slvdev_datapath_control(swr_dev, slvdev, 1) ; 0x3467 |= 0x05
2 POST_PMU: 1-10ms ; [variant 3|6] 0x3008 |= 0x02 ; notify(…,1,0x20000) ; wcd_enable_irq(0xf)
4 PRE_PMD : wcd_disable_irq(0xf) ; notify(…,1,0x20001)
8 POST_PMD: 2-20ms ; wcd_cls_h_fsm(clsh, 2, 8, variant) ; 0x3467 &= ~0x05
```

### 4.7 WCD937x — evento EAR PA (`wcd937x_codec_enable_ear_pa`)
```
1 PRE_PMU : swr_slvdev_datapath_control(...) ; lee 0x3450 (bit0 → ruta bias)
            si bit0=0: 0x3465 = (x&~0x17)|0x13 ; si no: 0x3467 |= 0x05
            si +0xcc==0: 0x300b |= 0x80
2 POST_PMU: 6ms ; [3|6] 0x3008 |= 0x02 ; notify(1,0) ; enable_irq(0xd|0xf según 0x3450)
4 PRE_PMD : disable_irq(0xd|0xf) ; contador -1 ; si <1 → notify(1,1)
8 POST_PMD: si +0xcc==0: 0x300b &= ~0x80 ; 7ms ; wcd_cls_h_fsm(2,1,variant) ; 0x30a4 |= 4
            0x3465/0x3467 &= ~mask ; 10ms ; 0x30e9 &= ~2 ; 0x300a |= 0x80 ; 0x300a &= ~0x80 ; 0x30e9 |= 2
```

### 4.8 WCD937x — evento AUX DAC (`wcd937x_codec_aux_dac_event`)
```
1 PRE_PMU : FUN_00112848(codec) ; 0x3408 |= 4 ; 0x3409 |= 4 ; 0x344f |= 1 ; wcd_cls_h_fsm(1,8,variant)
8 POST_PMD: 0x3408 &= ~4
```

### 4.9 sipa (potencia de los PAs por DAPM)
`sipa_multi_channel_power_on(bitmask)` / `power_off` — por cada canal (struct+0x224 = índice de bit):
- modo GPIO (`+0x1e0==0`): estado = `gpiod_get_raw_value(pin enable +0x1e4)`; si apagado → `sipa_reg_init` (i2c: defaults + `check_chip_id`) + `set_chip_on` + `check_trimming`
- modo i2c (`+0x1e0!=0`): estado vía `sipa_regmap_get_chip_en`
- `sipa_suspend`: `set_chip_off` + pin enable a0 + delay
- Ruta de control `Sipa Power`=1 → `sipa_resume` que genera **trenes de pulsos GPIO (OWI)** en pin `+0x1e8` (`gpio_produce_pulse_cycles`/`gpio_produce_one_pulse`, polaridad `+0x208`, nº pulsos tabla `+0x1f8[4]`) — protocolo de un solo hilo para chips SIA81xx (no presentes en este BOM).
- **En esta unidad**: chips sia81xx ausentes → cliente i2c NULL → `sipa_reg_init` se salta (`+0x30==0`); los logs `sipa_multi_channel_power_on: pa_idx:0x1/0x2/0x4/0x8` proceden de los eventos DAPM vía wcd937x.

---

## 5. Estado mixer en vivo (208 controles, dump = `ctl_A_playing.txt`)
Configuración de la ruta `speaker` (idéntica con audio activo o en pausa):

```
RX_MACRO RX0/RX1/RX4/RX5 MUX = ZERO     RX_MACRO RX2/RX3 MUX = AIF2_PB
RX INT0_1 MIX1 INP1 = RX2               RX INT2_1 MIX1 INP0 = RX3
RX INT0 DEM MUX = CLSH_DSM_OUT           RDAC3_MUX = RX1
EAR_RDAC Switch = 1                      AUX_RDAC Switch = 1
HPHL_RDAC/HPHR_RDAC Switch = 0           RX_EAR Mode = ON
AUX PATH Mode = HP_MODE                  EAR PA GAIN = G_0_DB
AUX_HPF Enable = 1                       RX HPH Mode = CLS_AB
wcd937x_sia81xx_index = 4                FSM_Scene = 0   FSM_Init = 1
Spkr{Left,Right}_{One,Two} Sipa Audio Scene = Playback  (Power=Off: control informativo)
RX_RX2 Digital Volume = 79 (RX_RX0/RX_RX1 = 84)   HPHL/HPHR Volume = 20
CODEC_DMA-LPAIF_RXTX-RX-1 Channel Map = {2, 3}
```
La ruta completa del XML está en `mixer_paths_bengal_idp.xml` paths `speaker`, `speaker-voice`, `speaker-rd/ru/lu/ld` (líneas 2609-2693).

### Secuencia observada con strace (PID 1272 = android.hardware.audio.service)
```
pause  → SNDRV_PCM_IOCTL_DROP (fd48=pcmC0D6p) → ~9 ELEM_WRITE (reconfig)
resume → ~12 ELEM_READ/ELEM_WRITE → HW_PARAMS → SW_PARAMS → SYNC_PTR → PREPARE → ELEM_READ
```
AudioFlinger: 48000 Hz / PCM_16_BIT / stereo, patch → `AUDIO_DEVICE_OUT_SPEAKER`.

---

## 6. DT de referencia (volcado en `dt_bolero_decoded.txt` + `bolero-codec/`)
- `sound/`: model `bengal-idp-snd-card`, compatible `qcom,bengal-asoc-snd`, `qcom,rxtx-bolero-codec=1`, `qcom,va-bolero-codec=1`, `qcom,wcn-btfm=1`, `qcom,tdm/mi2s/auxpcm-audio-intf=0`, `qcom,wsa-max-devs=0`, **`si,sia81xx-max-num=4`**, `si,sia81xx-aux-devs={0x352,0x353,0x354,0x355}`, prefix `SpkrLeft_One/SpkrLeft_Two/SpkrRight_One/SpkrRight_Two`, `qcom,audio-routing` (573 B, rutas WCD937x: AMIC1-3, DMIC0-3, IN1_HPHL/HPHL_OUT, IN2_HPHR/HPHR_OUT, IN3_AUX/AUX_OUT, RX_TX DEC0-3, VA/TX SWR…)
- `bolero-codec/wcd937x-codec/`: compatible `qcom,wcd937x-codec`, supplies/micbias (arriba), **`qcom,rx_swr_ch_map`** (u32s: 00,0e,01,00 / 0e,00,0f,02 / 00,0f,01,12 / 01,00,12,02 / 10,01,00,10 / 02,11,02,00,11,03,13,01,00,13,04,14,01,00,14,04,15,02…), **`qcom,tx_swr_ch_map`**, `qcom,swr-tx-port-params`, `qcom,split-codec=1`, `qcom,rx-slave`(ph0x34f), `qcom,tx-slave`(ph0x350), `qcom,wcd-rst-gpio-node`(ph0x34e)
- `rx-macro@a600000/`: compatible `qcom,rx-macro`, clocks (rx_core_clk, rx_…_lp…), `qcom,default-clk-id=0`, `qcom,rx-swr-gpios`(ph0x30d, LPI pinctrl), `qcom,rx-bcl-pmic-params`
- SWR slaves: `rx_swr_master/wcd937x-rx-slave` (compatible `qcom,wcd937x-slv`, reg {0x0a,…}), `va_swr_master/wcd937x-tx-slave`
- Pinctrl: `wcd937x_reset_active/sleep`, `lpi_pinctrl@ac40000` (rx_swr_clk/data, rx_swr_data1, tx_swr_*, va_swr_*)
- I2C amps: `foursemi,fs16xx` @0x34/0x35 con `fsm,rst-gpio`, `fsm,dummy-addr=4`, status okay; `si,sia81xx-i2c` @0x28/0x29 (sin chips)
- Nodos aux: `soc/si_pa_{L_one,L_two,R_one,R_two}`: compatible `si,sia81xx`, `channel_num=0..3`, `si,si_pa_type=sia8159`, `si,si_pa_disable_pin=1`

---

## 7. Inventario de evidencia (`/tmp/audio_work/`)
- `ko/*.ko` —19 módulos de audio (sin strip, con símbolos) de `/vendor_dlkm/lib/modules/`
- `ctl_A/B/C/D/E_*.txt` — dumps de controles ALSA (duplicador propio `ctldump`, compilado aarch64 estático)
- `hal_strace.txt`, `hal4.strace` — strace del HAL
- `wcd937x_dapm_full.txt` — grafo DAPM completo en vivo
- `mixer_paths_bengal_idp.xml` (+qrd) — rutas del HAL
- `audio.primary.bengal.so` — HAL AIDL/QTI (REA pendiente)
- `sound/` + `bolero-codec/` + `dt_bolero_decoded.txt` — device tree
- `fs1815.fsm` — firmware (cargable, sin REA)
- `audio_policy_configuration.xml`

## 8. REA ejecutado (Ghidra 12.1.2)
- `machine_dlkm.ko` (249 procs): probe, DAI links por DT, channel-map, hw_params/PRM
- `sipa_dlkm.ko` (303 procs): potencia, OWI GPIO, controles, aux components
- `fs1815_dlkm.ko` (263 procs): probe/detect/reg_init/start_up/escenas/firmware
- `wcd937x_dlkm.ko` (424 procs): eventos DAPM AUX/EAR/HPH, bootstrap, sia81xx_index, probe SWR

## 9. ARQUITECTURA DEL AUDIO EN ANDROID (resuelto — evidencia nueva)

###9.1 NO existe driver AFE en el kernel AP — el AFE lo gestiona el ADSP (SPF)
Evidencia (todas verificadas):
- **0 símbolos** en kallsyms (built-in y módulos) para `lpaif|afe_port|msm_afe|dai_fe|codec_dma|multicodec`
- **0 strings** en el kernel Image extraído (`boot_ex/kernel`,47MB) para `lpaif|LPAIF|afe_port|msm_afe|lpass_core`
- `modules.builtin`: solo `snd-soc-core` bajo sound/soc (el resto de drivers qcom ASoC NO están built-in)
- Ningún `.ko` en `/vendor_dlkm`, `/system_dlkm`, `/odm_dlkm` contiene `multicodec` ni `CODEC_DMA-LPAIF` (además de las plantillas del machine)
- **kprobe en vivo**: al cerrar YouTube → **85× `audio_pkt_write` +86× `gpr_send_pkt`**; al abrir/reproducir → **1× audio_pkt_write +6× gpr_send_pkt** → el grafo de audio se crea/destruye en el **ADSP vía APM/GPR** (SPF)
- logcat PAL confirma: `StreamACDB Create new ACDBSession`, `PayloadBuilder populateStreamKV` (KV/ACDB = datos de grafo ADSP)
- El HAL/audioserver tiene abiertos **`/dev/dma_heap/qcom,system-uncached`** y fds `/dmabuf:` → los buffers PCM viajan por **dma-buf compartido con el ADSP** (sin llamadas por buffer en kernel → coherente con los conteos bajos de apw/gpr)

**Flujo Android:**
```
userspace → HAL(PAL) ──GPR/audio_pkt──► ADSP (SPF: APM graph + AFE + DMA + ACDB)
                │                              │
                └── dma-buf (audio frames) ────┘
                                               ▼
                              LPASS AFE (RXTX) programado por ADSP
                                               ▼
        kernel AP: rx_macro/tx/va_macro (Bolero) + SWR ctrl + WCD937x + FS1815  ← configurados desde AP (DAPM/mixer)
```
- El string **`multicodec`** está en el **kernel GKI parcheado por QTI dentro de sound/soc** (contexto: strings de ASoC core + "ASoC: trigger FE cmd" = parche QTI) — el DAI virtual `multicodec-N` de los FE links multi-codec (asoc-codec-names = stub+bolero+wcd937x) lo crea el core parcheado. `CODEC_DMA-LPAIF_*` solo existe en las plantillas del machine (pcm id).
- `/dev/fs16xx` (misc, minor122) = API ioctl userspace del FSM (no usado por procesos visibles).

###9.2 Artefactos nuevos extraídos (solo lectura)
- `boot.img` (128MB) → `boot_ex/kernel` = **Image ARM64 GKI5.15 QTI** (47MB) — fuente built-in para REA si hace falta
- `vendor_boot.img` (96MB) → contiene **DTBs completos** (binwalk: DTB @0xDBB000 size280683, etc.) + ramdisk con los .ko del boot (sin "multicodec")
- `kallsyms_builtin.txt` (156.785 símbolos built-in con dirección tras `kptr_restrict=0`)

###9.3 wcd937x_bind (pendiente de detalle)
`wcd937x_bind`: populate_dt_data → msm_cdc_init/enable_static_supplies → pinctrl → component_bind_all → parse `qcom,rx/tx_swr_ch_map` + `qcom,swr-tx-port-params` (32 u32 =4 grupos×8) → get_matching_swr_slave_device(rx/tx) → `swr_init_port_params(rx,4,…)` → `__devm_regmap_init_swr` → borra `0x3474+i` (i<DAT_001005e8, ints PDM-WD) → wcd_irq_init → micbias vout → registro del codec.

##10. Huecos / próximos pasos
1. **DECISIÓN DE ARQUITECTURA PARA ARCH** (ver9.1): el AFE no existe en kernel → opciones:
   - **(A) Portar el stack QTI/SPF a Arch** (gpr, audio_pkt, spf_core, adsp_loader, audio_prm, audpkt_ion + firmware ADSP + core ASoC parcheado + macros/SWR/wcd937x/fs1815/machine + un equivalente de PAL para montar el grafo APM/ACDB). Solo viable si el kernel de Arch es derivado QTI5.15 (¡preguntar!).
   - **(B) Escribir un driver AFE (LPASS RXTX/DMA) para el kernel de Arch** (estilo mainline): requiere el mapa de registros del AFE de bengal — NO está en este kernel; fuentes posibles: REA del firmware ADSP (partición no-HLOS) o conocimiento QTI/mainline.
   - **(C) Híbrido**: AFE propio + macros/SWR/codec tal cual.
2. rx_macro/bolero: mapeo AIF→RXn (módulos ya descargados: rx_macro_dlkm, bolero_cdc_dlkm, swr_ctrl_dlkm).
3. `wcd937x_bind` completo + tabla de rutas del componente + defaults del regmap.
4. Eventos HPH L/R (no bloqueante).
5. HAL `audio.primary.bengal.so` (REA) — lógica de rutas/volumen userspace.
6. **Lado Arch: kernel, config y driver actual** — imprescindible para elegir (A)/(B).

##11. Incidentes de sesión (transparencia)
- Intento de kprobe+rmmod de `machine_dlkm` para identificar el registrador de DAIs: `cleanup_module` quedó bloqueado en `snd_card_free` (PCM abierto por HAL); matar el HAL provocó un **reinicio del dispositivo** (bootreason=reboot). Recuperado: debug inalámbrico (puerto nuevo **34629**), audio verificado OK (tarjeta+HAL+audioserver). Lecciones: no rmmod con streams activos; kprobes sí funcionan (con `tracing_on=1` y tracefs/debugfs montados — tras reinicio hay que remontarlos).

##12. REA rx_macro_dlkm (mapeo AIF→RXn, interpoladores, puertos SWR)
- **`rx_macro_mux_put`** ("RX_MACRO RXn MUX"): solo bookkeeping — `rx_priv+0x1c+n*4` = AIF actual (0=ZERO,1-4=AIF1-4); set/clear bit en bitmask por AIF `rx_priv+0x138+aif*8` (bits0-5 = RX0-5 activos); luego `snd_soc_dapm_mux_update_power` → los registros los escribe el evento DAPM.
- **`rx_macro_hw_params`** → `rx_macro_set_interpolator_rate`: rate→código: 88200→8,96000→4,176400→9,192000→5,352800→10,384000→6 (0x50=1 para familia≥88.2k); `rx_macro_set_prim_interpolator_rate`: primer RX activo del AIF (bit-scan de la máscara) → lee regs **0x1180/0x1184/0x1188/0x118c/0x1190/0x1194** (mapeo canal↔SWR) → si coincide `update_bits(0x1400|0x1480|0x1500, 0xf, código_rate)`; `rx_macro_set_mix_interpolator_rate` para el resto.
- **`rx_macro_event_handler`** (eventos DAPM): case1 → `0x1400+((p3>>9)&~0x7f)*? ... bit4=CLK`; case2 = power-down (0x1414=0 + tabla DAT_00111db8 de5×{reg,mask,val}); case3 = power-up por índice de tabla; case4/5 = SSR down/up (`swrm_wcd_notify`, `bolero_runtime_suspend`); case7 = `bolero_rsc_clk_reset`; case9 = `reg=0x1800+((p3>>16)*0x40)` read/write (**regs de puerto SWR:0x1800+port*0x40**); case0xc = `pm_runtime_resume + bolero_check_core_votes + bolero_clk_rsc_request_clock(enable→disable)` + timestamp.
- **`rx_macro_enable_rx_path_clk`**: `base=0x1400+rx*0x80`; PRE_PMU: `FUN_001150dc(...,1)` + `base|=0x10` + `base|=0x20`; POST_PMD: `base&=~0x10` + helper(...,8).
- **`rx_macro_enable_interp_clk`** (FUN_001150dc) — secuencia por grupo RX (rx0/1/2):
  - enable (refcount0→1): `0x1400+rx*0x80 |=0x10`; `rate_reg|=1` (rx0→0x1440, rx1→0x14c0, rx2→**0x154c**); `0x140c+rx*0x80 |=3`;
    si flag rx_priv+8: escribe50B de tabla `DAT_001102b8[rate_idx*0x32]` en pares a regs **0x1020/0x1024** (rx0) / **0x1034/0x1038** (rx1);
    si flag+0x199: `0x1780` bit0(rx0)/bit1(rx1), `0x1790=0`;
    si flag+0x54: rx0→`0x142c=(x&~0x3c)|0x14`,`0x1404|=4`; rx1→`0x14ac/0x1484`;
    sub-secuencias FUN_00115698/57dc/5a48 (+rx2: FUN_00115980 + `0x1508`); refcount++.
  - disable: `0x1400+rx*0x80` limpia0x10/0x20, pulso0x40, **nibble bajo=4**, `0x140c&=~3`, sub-secuencias inversas, refcount--.

##13. REA swr_ctrl_dlkm (controlador master SoundWire)
- **`swrm_connect_port`**: por cada canal del request: mapea slv port→mstr portid (`FUN_00109998`), crea entrada de puerto (struct0x28: ch, portid, ..., bandwidth+0x24) en lista por mstr-port (`+0x1ef0+portid*0x28`), agrega bandwidth (`+0x20`), setea bitmask activo `ctrl+0x1c68 |=1<<port`, acumula en `swrm_apply_port_config`.
- **`swrm_slvdev_datapath_control`** (lo llama wcd937x en PRE_PMU): lee estado reg **0x104c**; en enable: elige **tabla de config de puertos por tasa** (`rate==0xac4400 (44.1k×256) / +0x1f10==4800000 / +0x1ee0==600000` → `*(ctrl+0x3930)+idx*8`), copia13 entradas de12B (canal/timeslot/protocol por puerto); `FUN_0010516c(ctrl, (u16)(+0x1e90)*0x210, 0x1fdfd)`; `swrm_apply_port_config` → `FUN_001052b8(ctrl,1,0xf,old,(~st&1)<<4|0xe0)` (cmd enable port); cálculo de bandwidth/clock scaling (factores0x40/0x32×rate,0xe5b/4000).
- Otros: `swrm_init_port_params` (lo llama wcd937x_bind con4), `swrm_read/write/bulk_write`, `swrm_get_logical_dev_num`, `swrm_device_wakeup_vote/unvote`, `swrm_mstr_interrupt`, runtime PM con hw votes (`digital_cdc_rsc_mgr_hw_vote_*` de spf_core).

##14. REA bolero_cdc_dlkm (relojes de macros)
- **`bolero_clk_rsc_request_clock(rsc_clk_dev, clk_id0-7, clk_req0-7, enable)`**: contadores por clk id (`+0xe0*4`, `+0xa8*4`), helpers `FUN_0010995c`/`FUN_00109d34` (enable/disable de grupos; clk id3 = grupo especial), SSR guard, trace `clk_cnt: %d for requested clk`.
- **`bolero_runtime_resume`**: dos hw-votes vía **`digital_cdc_rsc_mgr_hw_vote_enable`** (exportado por **spf_core_dlkm**): handle "lpass **core** hw" (rsc+0x5c) y handle "lpass **audio** hw" (rsc+0x5d) con contadores; autosuspend100ms. El "audio-ref-clk" (DT compatible `qcom,audio-ref-clk`, **19.2 MHz**, clk-ids0x301/0x308/0x30d, ext-clk-src3/8/0xa) es el provider de `rx_core_clk`/`rx_npl_clk` del rx-macro.
- `bolero_register_macro/unregister`, `bolero_set_port_map`, `bolero_clk_rsc_fs_gen_request`, `bolero_tx_mclk_enable`.

##15. Artefactos DT definitivos
- **`running_dt.dts`** (15.632 líneas) = device tree FUSIONADO en ejecución (extraído de /proc con `tar -h` + `dtc -I fs`) → **referencia maestra para el DT de Arch**.
- `bengal.dts` (DTB base "Khaje SoC" de vendor_boot) + **47 overlays** de `dtbo.img` (`dtbs/*.dts`).
- rx-macro@ running: `clocks = <0x34a 0>, <0x34b 0>` = `rx_core_clk`, `rx_npl_clk` (providers `qcom,audio-ref-clk`19.2MHz); `swr1: rx_swr_master`: `compatible=qcom,swrm`, `swr_master_id=2`, `swr-master-version=0x1060000`, `swr-num-ports=5`, **`qcom,swr-port-mapping`**={01 0e01,01 0f02,02 1201,03 1001,03 1102,04 1301,05 1401,05 1502}, `qcom,swrm-hctl-reg=0xa6a9098`, `mipi-sdw-block-packing-mode=1`, `qcom,rx-swr-gpios=<0x30d>` (LPI pinctrl).
- `vote_lpass_audio_hw` = `qcom,audio-ref-clk`, `qcom,codec-ext-clk-src=0x0b`.
- Imagen kernel GKI QTI (47MB) y vendor_boot extraídos para futura REA.

##16. Estado de la REA (cobertura)
| Módulo | Estado | Piezas clave extraídas |
|---|---|---|
| machine_dlkm | ✅ completo | probe/DT/DAI links/channel map/hw_params(sin PRM para CODEC_DMA) |
| fs1815_dlkm | ✅ alto | probe/reset/reg_init/start_up/escenas/firmware/registros |
| sipa_dlkm | ✅ alto | potencia por canal, OWI GPIO, controles, aux components |
| wcd937x_dlkm | ⚙️ medio | bind, AUX/EAR/HPH events(regs), bootstrap, DAPM empírico completo; faltan: rutas estáticas, defaults regmap, eventos HPH |
| rx_macro_dlkm | ⚙️ medio-alto | mux/hw_params/eventos/interp clk (regs0x1400+n*0x80,0x1020/1034,0x1780,0x1404/142c...); faltan sub-secuencias FUN_00115698/57dc/5a48 |
| swr_ctrl_dlkm | ⚙️ medio | connect_port/datapath_control/init_port_params; faltan secuencias de registro detalladas de `swrm_write` (comandos SWR) |
| bolero_cdc_dlkm | ⚙️ medio | clk rsc/hw votes/runtime PM; faltan FUN_0010995c/09d34 (detalle de clocks) |
| tx/va_macro | ⬜ no hecho | (captura de micrófonos — no urgente para altavoces) |
| lct_audio_info | ✅ trivial | sysfs audio_codec/audio_pa (Longcheer ODM) |
| HAL audio.primary.bengal.so | ⬜ no hecho | userspace (rutas/volumen) — el XML de mixer ya cubre rutas |

##17. REA HAL `audio.primary.bengal.so` (userspace QTI/Xiaomi)
Binario: ELF aarch64,661KB, **símbolos C++ visibles**,1348 procedimientos. Es el **HAL AIDL QTI que envuelve PAL** (pal_get_param/pal_set_param); todo lo específico de hardware se delega a PAL→ADSP salvo la aplicación de controles mixer (`SessionAlsaPcm: mixer set param`).

###17.1 `speaker_number` (AudioDeviceCustom::SetParameters @0x188d28)
Param clave `speaker_number` → índice en `this+0x1c` + nombre de path:
`default`=0, `top`=1, `bottom`=2, `rd-spk`=3, `lu-spk`=4, `ru-spk`=5, `ld-spk`=6 → usa los paths mixer **speaker-top/bot/rd/lu/ru/ld** del XML (test por esquina de fábrica). También: `cs-mode` → `StreamOutPrimaryCustom::prepareCustomDevice`, `audio_karaoke_enable`, `audio_playback_capture_for_screen`, `screen_capture_start`.

###17.2 Swap L/R por rotación (AudioDevice::SetParameters @0x17ddbc)
Parámetro de rotación (0/90/180/270°): si cambia el estado → flag en `this+0x38` → **`pal_set_param(10, &flag,4)`** (swap en ADSP). Aplicado también por `AudioDevice::UpdateLRSwapp()` (@0x1889d8) y en `StreamOutPrimary::configurePalOutputStream`. → **Para Arch: swap = intercambio L/R trivial en channel-map/ALSA.**

###17.3 Calibración de altavoces (entera vía PAL/ADSP)
- `get_spkr_cal` (AudioDevice::GetParameters) → **`pal_get_param(0x31)`**
- `trigger_spkr_cal=true|yes` → **`pal_set_param(0x19, {0,1},0xc)`**
- Fábrica `fbsp_cfg_ftm_time`, `fbsp_v_vali_*`, `fbsp_cfg_wait_time` → `pal_set_param(0x19,...)`
→ Los datos viven en **ACDB/ADSP**. Sin ADSP en Arch: usar presets del `.fsm` (escenas) y opcionalmente leer **re25 vía ioctl `/dev/fs16xx`** (el driver exporta `fsm_get_re25/fsm_save_re25` y `fsm_misc_ioctl`).

###17.4 IDs de PAL param aprendidos
`10`=swap L/R · `0x19`=FTM/trigger cal · `0x31`=get spkr cal · `0xe`=A2DP reconfig · `0x10`=A2dpSuspended · `0x11`=TWS channel config (mono/dual-mono).

##18. Matriz de cobertura actualizada
| Módulo | Estado |
|---|---|
| machine_dlkm | ✅ |
| fs1815_dlkm | ✅ (falta parseo interno del .fsm y ioctl de /dev/fs16xx — detallar si hace falta) |
| sipa_dlkm | ✅ |
| wcd937x_dlkm | ⚙️~65% (faltan defaults regmap, eventos HPH L/R, sub-helper AUX DAC FUN_00112848) |
| rx_macro_dlkm | ⚙️~70% (faltan FUN_00115698/57dc/5a48) |
| swr_ctrl_dlkm | ⚙️~55% (falta detalle de comandos SWR: swrm_write/init_port_params) |
| bolero_cdc_dlkm | ⚙️~55% (faltan FUN_0010995c/09d34 = detalle de clocks) |
| **HAL audio.primary.bengal.so** | ✅ núcleo (speaker_number, swap, calibración, params) |
| tx/va_macro (captura) | ⬜ no urgente |
| lct_audio_info | ✅ trivial |

##19. Segunda ronda de REA — huecos cerrados

###19.1 wcd937x — eventos HPH L/R + helpers (regs completos)
- **HPHL PA** (`wcd937x_codec_enable_hphl_pa`): PRE_PMU → `swr_slvdev_datapath_control(1)` + `wcd_cls_h_fsm(1,2,var)` + `0x3009|=0x20` +100µs + `0x3465=(x&~0x17)|0x13`; POST_PMU → espera20ms/7ms + `0x313a|=2` + [var3|6]`0x3008|=2` + notify + `wcd_enable_irq(0xd)`; PRE_PMD → irq off + notify; POST_PMD → `0x3465&=~0x17` + notifier(10) + `0x3009&=~0x20` + `wcd_cls_h_fsm(2,2,var)`.
- **HPHR PA**: espejo con `0x3009`bit4(0x10), **`0x3466`**, IRQ **0xe**, clsh(1,4)/(2,4), notify0x10000/0x10001.
- **HPHL DAC**: PRE → `FUN_00112848` + `0x3409|=1` + `0x344e|=4` + `0x30d9&=~0x80`; POST → lee `0x34c0`(==2)&`0x3009`bits(0xc)→`0x30bf=(x&~0xf0)|0x90` + `0x3133` variant(1|6→2,4→6) + (`+0xcc==0`: `0x3414&=~2`,`0x30d3|=0x20`; else `0x3414|=2`,`0x30d3&=~0x20` [+0xcd: `0x3414|=1`,`0x30d6&=~0x20`]) +5ms + `0x313a&=~2`; POST_PMD → `0x30bf=(x&~0xf0)|0x80`, `0x3133&=~0xf` (+val1).
- **HPHR DAC**: espejo: `0x3409`bit1, `0x344e`bit3, **`0x3136`**, `0x3414`bit0/`0x30d6`.
- **`FUN_00112848` = init DAC compartido** (refcount codec+0x100):1ª vez → `0x3409|=8`,`0x3408|=1`,`0x3008|=1`,`0x340d/0e/0f&=~0x40`,`0x3408|=2`.
- **EAR DAC**: PRE → helper + `0x344e|=4` + `0x3409|=1` + `0x3133`(var) + [var0xcc]`0x3414|=2` +5ms + `0x30a4&=~4` + `wcd_cls_h_fsm(1,1,var)`; POST_PMD → var∈{1,4,6}→`0x3133=1`; [0xcc]`0x3414&=~2`.
- Sin tabla de defaults dedicada (init en probe + DAPM); `wcd937x_writeable/readable/volatile_register` = callbacks de máscara.

###19.2 rx_macro — sub-secuencias de reloj completas
- **`FUN_00115698`** (rx0/1): `0x1028/0x103c` bit0x80 + `0x181c/0x185c` bit0x20; flag+0x51 → `0x1408|=2`; disable → `0x1408&=~2`, limpia0x80, set0x20.
- **`FUN_001157dc`** (rx≠2): lee nibble rate en `0x1400+rx*0x80`→modo(3/1/2/0); `0x1410+rx*0x80` bits0-1; si SWR conectado: **`0x1800+rx*0x40`** (bit0 pulse, bit4) + `0x1404+rx*0x80|=2`; disable → `0x1410|=3`, puerto `|=4`, `0x1404&=~2`, limpia bits0/1/4.
- **`FUN_00115a48`** (común, refcount+0x48):1ª vez → reg `0x1200|=1`; rx0/1 → `0x1220=(x&~0xff)|0xc0`,`0x121c&=~0xf`,`0x120c` bits0-5=0x1c(o0x39 si flag+0x51),`0x1208&=~7`,`0x1404/0x1484|=0x40`; rx2 → `0x1504|=8` y `|=0x10`.
- **`FUN_00115980`** (rx2, flag+0x284): refcount+0x28c → `0x1140|=1`,`0x1144|=1`; disable inverso.

###19.3 swr_ctrl — protocolo de bus
- **`swrm_init_port_params(ctrl, n, count, params[4])`**: copia4 arrays (count×8B) a tablas en `ctrl+0x3978 / +0x3e48 / +0x4318 / +0x8160` (params del DT `qcom,swr-*-port-params`).
- **`swrm_write(swr, slv_dev, reg, data)`**: contador msg-id en `ctrl+0x1e8a`(0..0xe wrap) → **`FUN_001052b8(ctrl, slv_dev, reg, msg_id, data)`**.
- **`FUN_001052b8`** (emisor de comandos): msg-id en `+0x1e89`; `FUN_00105754(ctrl,0)` (vote); **word = `data&0xffff | slv_dev<<24 | reg<<20 | msg_id<<16`** escrito en reg `(+0x1e90 u16)*0x300` vía `FUN_0010516c`; espera ~150µs, o completion(`ctrl+0x1cd0`,50 jiffies) si msg_id==0xf (o10ms si versión==0x1040000; nuestra versión DT=0x1060000 → completion).

###19.4 bolero — relojes
- **`FUN_00109d34 = mux0_clk_request(rsc, clk_id, en)`**: contadores `rsc+0xa8+id*4`; en → `clk_prepare/enable(rsc->clk[id])` (array en `+0x68`) + clk secundario `rsc->clk[id+4]`; des → disable/unpare a0.
- **`FUN_0010995c = mux1_clk_request(rsc, clk_id, en)`** (ids1-3): muxsel handle `rsc[0x21/22/23]`; pre-request mux0 del muxsel (`rsc+0xe0+id*4`), clk primary+secondary, y si flag `rsc+0xd1`: **`FUN_0010879c(1, muxsel)` = escritura MMIO directa** (`*reg=val` con ftrace mmio) + lectura (`FUN_001086a0`) → traces "muxsel value after enable/disable".
- Relojes = framework Linux clk (providers `qcom,audio-ref-clk`19.2MHz del DT) + muxsel en dir DT `qcom,rx_mclk_mode_muxsel`(=0xa5640d8).

###19.5 fs1815 — firmware, escenas e ioctl
- **`fsm_parse_preset(buf,len)`**: copia la imagen a global; **header**: strings en +0x02/+0x10, u32 bitfields en +0x12 (`>>20`,`>>16&0xf`,`>>11&0x1f`,`>>6&0x1f`,`&0x3f`), **u16 tamaño total +0x16 (==len)**, **u16 checksum +0x18** (= `fsm_calc_checksum(data+0x1a, (len-0x1a)/2)`), datos desde +0x1a.
- **`fsm_write_reg_tbl(dev, mask)`**: en la imagen: u16 n_entries en +0x1a; directorio de entradas `{u16 off, u16 tipo}` desde +0x2a (base tabla = imagen+0x28+off): **tipo2 = tabla global** (4B/entrada, se aplica con mask=0xffff), **tipo3 = tabla por escena** (6B/entrada: máscara de escena + reg) → `fsm_reg_update_bits`.
- **`fsm_try_init` (FUN_001044a8)**: `fsm_firmware_init_sync(nombre)` → por cada chip `fsm_stub_dev_init`.
- **`fsm_stub_switch_preset`**: si escena actual≠global → `ops->shut_down` (si flag init) → si `escena & máscara_soportada_dev(+0x2ca)`: op+0x210 → **`fsm_write_reg_tbl(escena)`** → guarda escena actual (+0x2cc) → si el chip estaba activo: `ops->start_up`.
- **ioctl `/dev/fs16xx`** (magic0x7c): `0x706/0x7c0a`=set_slave(id→`fsm_get_fsm_dev`), **`0x40047c02`=`fsm_set_i2s_clocks(rate,clks)`**, **`0x40047c03`=`fsm_set_scene`**, `0x40047c04`=`fsm_init`, **`0x40047c05`=`fsm_speaker_onn`**, **`0x40047c06`=`fsm_speaker_off`**, `0x40047c07/08`=cmd con args, `0x80047c01`=lee `g_fsm_config`, `0x80087c09`=noop.

##20. Matriz final de cobertura (REA completa para el objetivo de4 altavoces)
| Módulo | Estado | Notas |
|---|---|---|
| machine_dlkm | ✅ | probe, DAI links, channel map, hw_params |
| fs1815_dlkm | ✅ | probe/reset/reg_init/start_up/escenas/firmware(.fsm format)/ioctl |
| sipa_dlkm | ✅ | potencia/OWI/controles/aux |
| wcd937x_dlkm | ✅ ~95% | bind+init+AUX/EAR/HPHL/HPHR events+helpers+index; falta solo MBHC (jack) |
| rx_macro_dlkm | ✅ ~95% | mux/hw_params/events/clk completos; captura (echo) menor |
| swr_ctrl_dlkm | ✅ ~90% | protocolo de comandos, port params, datapath; falta enumeración/detalle IRQ |
| bolero_cdc_dlkm | ✅ ~85% | clk rsc (mux0/mux1/muxsel), runtime PM/hw votes |
| HAL .so | ✅ | speaker_number, swap(rot→pal_set_param10), cal(pal0x19/0x31) |
| tx/va_macro | ⬜ | solo captura de micrófonos — NO requerido para altavoces |
| lct_audio_info | ✅ | sysfs ODM |
| **Pendiente solo si hace falta** | MBHC jack, tx/va macro, monitor IRQ fs1815, enumeración SWR | |

**REA considerada COMPLETA para el objetivo.** Listo para: reiniciar a Arch Linux → escribir y compilar el driver (AFE+macros+SWR+wcd937x+fs1815+machine+DT en mainline7.3), intervención en kernel solo si el usuario indica dónde.

##21. Implementación propia (fase kernel + userspace)

###21.1 Driver FS1815 propio — `xun-audio/kernel/fs1815.c`
Reemplaza al `kernel-audio/fs1815.c` (roto, un solo parlante). Escrito desde cero; conducta derivada del REA:
- i2c: escritura `[reg, val>>8, val&0xff]`, lectura write-reg + read2 (bswap),5 reintentos/5ms
- reset GPIO compartido por bus: primer chip dueño (pulso10ms/1ms), hermano recibe -EBUSY y lo omite
- detección: id byte bajo ==0x12 (FS1815); pre-step `reg0x10=2` +15ms; hwver=reg0x02
- `reg_init`: `reg0x10=2 →15ms → reg0x10=1 → lee reg0x0e (3|0x300)` ×5, `reg0x14=srate<<1` (48k→8), tablas globales (tipo2) + escena (tipo3)
- `start_up`: [hwver0x11: `reg0xbc=0x9433`], `reg0x11=0x8f`, `reg0x10=0`,10ms
- `shut_down`: `reg0x10=1`, `reg0x11=0`,10ms
- firmware `fs1815.fsm`: tamaño@0x16==len, **CRC16 tabular**@0x18 (algoritmo exacto del vendor, verificado: calcula0xedab = cabecera) sobre halfwords LE desde+0x1a; directorio `{off,tipo}` @0x28; tipo2={addr,val}4B; tipo3={scene,addr,val}6B; addr=`reg|shift<<8|(width-1)<<12` (RMW) o escritura directa ≥0xf000
- sysfs POR DISPOSITIVO (sysfs_create_group en probe): `chip_id`, `state`, `scene` (0-15), `amp_power` (renombrado: `power` choca con el PM del kernel)
- NOTA: `fousemi,dev-addr` es celda **u32 big-endian =0x34..0x37** (posición/preset; el read_u8 daba0)

###21.2 Librería userspace propia — `xun-audio/userspace/`
- `libxunaudio` (ioctls ALSA propios, sin alsa-lib) + `xun-audioctl` (estático aarch64)
- `apply`: routing completo verificado (AIF1→RX0/RX1, INT2←RX0→AUX, INT0←RX1→EAR, RDAC3_MUX=RX1, AUX/EAR_RDAC on, **RX INT0 DEM MUX=CLSH_DSM_OUT** (clave para encender EAR), volúmenes RX_RX0/1=84, RX_RX2=79, amps pos0x34..0x37 escena0 + power)
- `test rd|ru|lu|ld`: aísla UN altavoz (power-off de los otros3 + escena del rincón + solo su línea AUX/EAR) — igual que los paths de fábrica de Android
- `status`: DAPM (wcd937x) + estado de los4 amps
- Descubrimiento: **amixer recorta sufijos** ("EAR_RDAC Switch"→"EAR_RDAC") — los nombres reales del kernel llevan sufijo `Switch`/`Volume`

###21.3 Ciclos de bring-up (errores propios detectados y corregidos)
1. `asm/unaligned.h` no existe en7.3 → `linux/unaligned.h`
2. id del silicio = **0x012** (mi compuerta0x5b00 era errónea; el vendor solo exige byte bajo0x12)
3. `dev-addr` u32 BE (no u8) → pos0x34..0x37 (antes "dev0")
4. `driver.groups` = atributos en el objeto del DRIVER (no por-dispositivo) → `sysfs_create_group` en probe; `power`→`amp_power`
5. checksum: suma ingenua ≠ CRC tabular del vendor (tabla extraída del .ko por REA y verificada:0xedab ✓)

###21.4 Estado del build
- `build/build-xun.sh` editado (mínimo): añade `/lib/firmware/fs1815.fsm` al initramfs list
- árbol: `build/src/linux-7.3.5` + `build/kernel-audio/fs1815.c` (nuestro) — el suyo respaldado en `kernel/fs1815.theirs.c.bak`
- imagen: `build/out/boot-xun.img` → flash a **boot_b** (Android en boot_a intacto; backup previo en `/home/gustavo/boot_b_prev.img`)

##22. Bring-up ronda2 — por qué NO sonaba nada (y fix)
Codec verificado ON durante playback (AUX/EAR/PGA/RDACs/macro AUX_OUT+HPHL_OUT todos On) → el audio LLEGABA a las entradas de los amps; el fallo era100% de configuración de chip. Tres piezas que faltaban en nuestro driver (extraídas del REA de Android + validación empírica):

1. **`fsm_swap_channel`/`fsm_set_bf` (bitfield addr0x1304)** → **reg0x04 y0x17, bits3-4** (máscara0x0c, rotación0):
   - columna derecha (pos0x34/0x35, pos_bit1/2) → campo **2**
   - columna izquierda (pos0x36/0x37, pos_bit4/8) → campo **1**
   - RMW: `val = (val & ~0x18) | (field <<3)`
   - **Sin esto los amps encienden pero no pasan audio** (confirmado empíricamente: nuestra v1→0 parlantes)
2. **`reg0x14 =229<<1`** = coeficiente térmico del preset ("SPKCOEF", M84) — yo había puesto el código de sample-rate (0x10) → valor equivocado.
3. **`reg0x19`** (canal de entrada por columna): **0x0a** para derecha (0x34/0x35), **0x09** para izquierda (0x36/0x37) — RMW de5 bits (`val&~0x1f`).
   - Origen: su driver indica "From the stock fs1815.fsm (M84): dev-addr0x34→pos1,0x35→2,0x36→8,0x37→4" — la semántica de posiciones coincide con nuestra lectura u32 del DT.

Añadido: sysfs **`regs`** (lee0x04/0x0e/0x10/0x11/0x14/0x17/0x19/0x1f) para verificar el estado de chip tras el arranque.

##23. Formato real del `.fsm` (resuelto) — por qué nuestras tablas no se aplicaban

El walk anterior leía el directorio desde `+0x28` con tipos2/3 → **nunca encontró ninguna tabla** (tipo real del índice de archivo =0) → los chips quedaron con valores por defecto (0x3e=0500, 0x58=027a...). Forma correcta, derivada de `fsm_init_dev_list` (0x103c54) + `fsm_write_reg_tbl` (0x10464c) y verificada byte a byte contra el archivo:

###23.1 Cabecera e índice de archivo
- `+0x1a u16 ndev`, índice `{u16 off, u16 type}` en **`+0x1c`** (type0 = dev_list;4 entradas: off `0x2c,0x274,0x4bc,0x704`)
- `+0x16 u16 size`, `+0x18 u16 CRC16` (tabular, ya implementado ✓)

###23.2 dev_list (tabla por posición),584B cada una
- `+0x1a u16 nindex` (=3), índice `{u16 off, u16 type}` en **`+0x28`**:
  - **type1 SPK_INFO**: base=`+0x28+off`(=+0x34): `u16 count`(=17), vals[] → **vals[1] = tcoef = 229** (reg0x14 = tcoef<<1); vals[16] = pos_bit (1/2/8/4)
  - **type2 REG_COMMON** (base=+0x58): `u16 count`(=18), `{u16 addr, u16 val}`×18
  - **type3 REG_SCENES** (base=+0xa2): `u16 count`(=70), `{u16 scene_mask, u16 addr, u16 val}`×70 — aplicar si `scene_mask & (1<<escena)`
- `+0x1e u16 position` = `0x34..0x37` (== DT `foursemi,dev-addr`) → **match por posición**

###23.3 Escenas por posición (máscaras presentes en cada tabla)
| pos | escenas | esquina |
|---|---|---|
|0x34 | 0,1,2,3,5,**7**,8 | scene7 = rd/BR ✓ |
|0x35 | 0,1,2,3,5,**11**,12 | scene11 = ru/TR ✓ |
|0x36 | 0,1,2,3,5,**9**,10 | scene9 = lu/TL ✓ |
|0x37 | 0,1,2,3,5,**13**,14 | scene13 = ld/BL ✓ |
Escena0 (music/playback) = máscara0x0001 → presente en las4 ✓. `FSM_Scene=N → 1<<N` (INFORME §4.4) confirmado.

###23.4 Codificación de addr (uniforme, sin casos especiales en este archivo)
`reg=addr&0xff, shift=(addr>>8)&0xf, width=((addr>>12)&0xf)+1` (RMW); `0xf0xx` → shift0/width16 = escritura directa. Verificado: `0x44bc`→0xbc bits4-8, `0x034c`→0x4c bit3, `0x0f3f`→0x3f bit15, `0x4019`→0x19 bits0-4. Ninguna entrada cae en el caso especial `fsm_reg_case` (addr>0xfff && (addr&0xf00)==0xf00).

###23.5 Validación offline (Python, misma semántica que el C)
Simular SPKCOEF+common+scene0 por posición produce **exactamente** la secuencia probada: `0x14=01ca, 0x18=000a, 0x19=000a/0009, 0x1f=0000, 0x20=07c2, 0x22=0028, 0x23=0027, 0x2a=0030, 0x3e=8500, 0x3f=0110, 0x4c=7000, 0x58=821a, 0x59=0821, 0x5a=f8e0, 0x5d=a001, 0x88=a000, 0x89=0032, 0xb8=0002, 0xbc=0020`.

###23.6 Orden del vendor (`fs1815_start`, respaldado en `fs1815.theirs.c.bak`)
soft_reset (0x10=2→15ms→0x10=1→poll 0x0e) → SPKCOEF → common → escena (0x19 parcheado por posición) → [revid 0x11 → 0xbc=9433] → channel_select (0x04/0x17 bits3-4, ANTES de habilitar) → 0x11=0x8f → 0x10=0 → 10ms. Nuestro driver sigue este orden.

##25. Calibración final de las4 esquinas + configuración persistente

###25.1 Resultado:4/4 esquinas verificadas por oído (locuciones propias del usuario)
Audio WAV S16_LE/48kHz/estéreo reproducido **directo al hw** (`aplay -D hw:0,0`) con un solo amp encendido por prueba (aislamiento por potencia):

| Test | Amp aislado | Escena | Locución | ¿Dónde sonó? |
|---|---|---|---|---|
| `test rd` | 2-0034 (pos0x34) |7 | "InferiorDerecho" | ✅ abajo-derecha |
| `test ru` | 2-0035 (pos0x35) |11 | "SuperiorDerecho" | ✅ arriba-derecha |
| `test lu` | 3-0034 (pos0x36) |9 | "SuperiorIzquierdo" | ✅ arriba-izquierda |
| `test ld` | 3-0035 (pos0x37) |13 | "InferiorIzquierdo" | ✅ abajo-izquierda |

Mapeo posición↔esquina **confirmado correcto** (DT dev-addr → esquina física).

###25.2 Bug de aislamiento: lectura de1 byte en `amp_attr` (userspace)
`foursemi,dev-addr` es una celda **u32 big-endian** (`00 00 00 34`); `amp_attr` leía **1 byte** → `0x00` ≠ `0x34` → **ENOENT sistemático**. Consecuencias: `test <esquina>` nunca apagaba los otros3 amps ni aplicaba escenas (ret ignorado) — por eso el usuario oía "ecos" de altavoces paralelos en tests "aislados". Fix: leer4 bytes y combinar BE. Verificado: tras fix, `test rd` → solo 2-0034=`power=1`.

###25.3 EIO intermitente al reproducir: bisect → `AUX_RDAC=0`
Matriz de bisect (rc de `aplay`):
- `apply`+cualquier wav → OK; `apply` → `AUX_RDAC=1` restaurado → OK
- **solo `AUX_RDAC=0` (numid103) → EIO determinista** ✗
- `test lu` completo → EIO ✗; `test ru` (AUX on) → OK ✓

Causa: apagar `AUX_RDAC` des-encadena el interpolador **RX0** del macro → cambia la channel-map activa del AIF1 → el arranque del gráfico **Q6/AFE falla** (todo `aplay` posterior da `write error: -5`). Quirk de mainline; el EIO "se cura" reactivando AUX_RDAC (o reboot).

**Fix**: `xun_set_corner` ya **no toca AUX/EAR_RDAC** — ambas líneas del codec quedan siempre activas y el **aislamiento es solo por potencia de amps** (los no-objetivo en standby → silencio acústico). Validado: aislamiento limpio y sin EIO en las4 esquinas.

Nota: el EIO también aparecía al matar PipeWire con `-9` con streams activos (graphs ADSP colgados) → limpieza con reboot. No reproducido con parada limpia (`systemctl --user stop`).

###25.4 Power-save: NO hay apagados anómalos
-45s de stream continuo: PCM RUNNING,4 amps `power=1/state=running`, DAPM EAR/AUX On, **cero** cambios.
- Volcado completo de registros del chip (0x00-0x7f) sonido vs20s silencio: **idénticos**.
- Los "apagados" percibidos eran el EIO de §25.3 y/o PipeWire reteniendo el PCM (contención resuelta parando el servicio limpiamente).

###25.5 Configuración persistente del sistema de audio
```
/usr/local/bin/xun-audioctl          # binario permanente (antes en /tmp)
/etc/systemd/system/xun-audio.service # enabled; oneshot al arrancar:
                                      #   reintenta xun-audioctl apply×45s
                                      #   hasta que la tarjeta+firmware estén listos
/usr/share/alsa/ucm2/Qualcomm/sm6225/xun/HiFi.conf  # UCM con fixes:
                                      #   - RX_CODEC_DMA_RX_0 mixer = "1 1" (estéreo completo)
                                      #   - HPHL/HPHR Switch =1 (canal SWR de datos de EAR)
                                      #   - LO/AUX/EAR RDAC, DEM MUX=CLSH_DSM_OUT
```
- PipeWire+WirePlumber activos; sink por defecto `HiFi__Speaker__sink` (48kHz, 60%, unmuted); **cero errores** en journal de WirePlumber.
- Verificación end-to-end: `speaker-test` vía default → PCM **RUNNING**, DAPM **AUX=On EAR=On**,4 amps `power=1 scene=0`.
- Volumen RX digital restaurado a84 (el64 de pruebas era -20dB).

Estado final: **4 altavoces funcionando en Arch Linux** con driver FS1815 propio, librería libxunaudio propia y UCM propio — reproducido directo al hw y vía PipeWire (sonidos del sistema).

###25.6 Fix de orientación L/R (canal → columna)
Síntoma tras la calibración posicional: con sonido del sistema, **"prueba derecha → suena izquierda"** (invertido). Diagnóstico: PipeWire correcto (`Channel Map: front-left,front-right`) — la inversión estaba en el **origen ALSA del macro RX**:

| Línea | Mux ANTES (mal) | Mux DESPUÉS (correcto) |
|---|---|---|
| AUX → columna derecha (rd,ru) | `RX INT2_1 MIX1 INP0 = RX0` (=L) | **`= RX1`** (=R) |
| EAR → columna izquierda (lu,ld) | `RX INT0_1 MIX1 INP1 = RX1` (=R) | **`= RX0`** (=L) |

Aplicado en: **librería** (`xun_enum_settings`, binario en `/usr/local/bin`) y **UCM** (`HiFi.conf` Speaker EnableSequence) — con WirePlumber reiniciado para releer. Verificado con tonos por canal (A=330Hz solo L, B=550Hz solo R): **A→izquierda, B→derecha** ✓. Confirmado también con los sonidos del sistema por el usuario.

###25.7 Estado final (usuario verifica: "todo está en su lugar")
-4 altavoces en sus esquinas y sus canales (L/R correcto)
- Servicio `xun-audio.service` + UCM + librería = configuración persistente
- Sonidos del sistema (PipeWire) y reproducción directa (`aplay -D hw:0,0`) correctos
