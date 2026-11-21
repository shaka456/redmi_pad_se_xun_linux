#!/bin/sh
# Crear las carpetas XDG en español para el usuario gustavo.
set -e
HOME_DIR="${1:-/home/gustavo}"
mkdir -p "$HOME_DIR"/{Escritorio,Descargas,Documentos,Imágenes,Música,Vídeos,Capturas\ de\ pantalla,Plantillas,Público,Proyectos}
install -d -m 700 -o 1000 -g 1000 "$HOME_DIR/.config"
install -m 644 -o 1000 -g 1000 "$(dirname "$0")/xdg/user-dirs.dirs" \
	"$HOME_DIR/.config/user-dirs.dirs"
echo "Carpetas XDG instaladas en $HOME_DIR"
