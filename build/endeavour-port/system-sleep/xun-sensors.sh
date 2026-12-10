#!/bin/sh
# systemd system-sleep hook for xun (adapted from sleeply4cat/aupad-linux).
# With the SSC/ADSP sensor pipeline running, resume trips:
#   qcom_q6v5_pas a400000.remoteproc: fatal error received:
#   err_qdi.c:1045:EX:sensor_process:0x1:frpc_dsp:0xd1
# and leaves the ADSP offline (no rotation, no audio). Stopping the two
# consumers before sleep and restarting them after avoids the frozen daemon
# making an fastrpc call into a suspended ADSP.

LOG=/var/log/xun-sleep.log
echo "$(date '+%F %T') $1/$2 begin" >> "$LOG"

case "$1/$2" in
	pre/*)
		systemctl stop iio-sensor-proxy hexagonrpcd-adsp-sensorspd
		;;
	post/*)
		systemctl start hexagonrpcd-adsp-sensorspd
		sleep 3
		systemctl start iio-sensor-proxy
		sleep 2
		# iio-sensor-proxy keeps AccelerometerOrientation=undefined until a
		# client claims the sensor. GNOME does not re-claim it after resume,
		# so claim it here; the value stays valid after this call exits.
		gdbus call --system --dest net.hadess.SensorProxy \
			--object-path /net/hadess/SensorProxy \
			--method net.hadess.SensorProxy.ClaimAccelerometer \
			>> "$LOG" 2>&1
		;;
esac

echo "$(date '+%F %T') $1/$2 end" >> "$LOG"
