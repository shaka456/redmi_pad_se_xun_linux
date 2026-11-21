#!/bin/sh
# Audio definitivo para Ubuntu 26.10 en xun.
# La solucion NO es desactivar ACP: es instalar el perfil UCM2 completo
# (alsa-ucm-conf de Alpine + el perfil xun) con permisos legibles y el
# topology de AudioReach. ACP/WirePlumber entonces crea el sink
# "Audio Interno Speaker" y el sonido funciona.
set -e
ROOT="${1:-/}"

# 1. UCM2 completo (ucm.conf + codecs + perfiles + xun)
mkdir -p "$ROOT/usr/share/alsa"
tar -C "$ROOT/usr/share/alsa" -xf "$(dirname "$0")/ucm2-final/ucm2.tar"
chmod -R a+rX "$ROOT/usr/share/alsa/ucm2"

# 2. Topology de AudioReach (lo pide el driver q6apm al probear la card)
mkdir -p "$ROOT/lib/firmware/qcom/sm4250"
install -m 644 "$(dirname "$0")/../../firmware/qcom/sm4250/SM6225-Xun-tplg.bin" \
	"$ROOT/lib/firmware/qcom/sm4250/SM6225-Xun-tplg.bin"

# 3. Asegurar que no quede la regla equivocada que desactiva ACP
rm -f "$ROOT/etc/wireplumber/wireplumber.conf.d/99-xun-audio.conf"

echo "Audio instalado. Verificar: alsaucm -c SM6225-Xun set _verb HiFi"
