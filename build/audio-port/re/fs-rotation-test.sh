#!/bin/sh
# Programa el campo de selección de canal de los 4 FS1815 como hace Android.
# Extraído de fs1815_dlkm.ko: fsm_swap_channel @0x10459c / fsm_set_bf @0x102b60
# (REA ev_73577fb2..., ev_a93851c4...).
#
# Android, con rotación 0° (máscara 0x0c), escribe 1 en los chips de posición
# 4/8 (bus i2c-3) y 2 en los de posición 1/2 (bus i2c-2), en el campo
# reg 0x04 (o 0x17) bits 3-4: valor << 3.
#
# Uso en la tablet con Linux arrancado:
#   sudo sh fs-rotation-test.sh apply     # guarda valores y aplica
#   sudo sh fs-rotation-test.sh restore   # vuelve a los valores guardados

I2CGET=${I2CGET:-i2cget}
I2CSET=${I2CSET:-i2cset}
BACKUP=${BACKUP:-/var/lib/xun-fs1815-backup.txt}
MASK=0x0018

apply() {
	: > "$BACKUP"
	for spec in "2 0x34 2" "2 0x35 2" "3 0x34 1" "3 0x35 1"; do
		set -- $spec
		bus=$1; addr=$2; val=$3
		for reg in 0x04 0x17; do
			cur=$($I2CGET -f -w "$bus" "$addr" "$reg" w) || {
				echo "no se puede leer $bus $addr $reg" >&2
				continue
			}
			echo "$bus $addr $reg $cur" >> "$BACKUP"
			new=$(( (cur & ~MASK) | (val << 3) ))
			$I2CSET -f -y "$bus" "$addr" "$reg" "$new" w
			echo "i2c-$bus $addr reg$reg: $cur -> $new (field=$val)"
		done
	done
	echo "Ahora reproduce un tono estéreo y comprueba los 4 altavoces."
}

restore() {
	[ -f "$BACKUP" ] || { echo "sin copia de seguridad: $BACKUP" >&2; exit 1; }
	while read -r bus addr reg cur; do
		$I2CSET -f -y "$bus" "$addr" "$reg" "$cur" w
		echo "restaurado i2c-$bus $addr reg$reg = $cur"
	done < "$BACKUP"
}

case "${1:-apply}" in
	apply) apply ;;
	restore) restore ;;
	*) echo "uso: $0 [apply|restore]" >&2; exit 2 ;;
esac
