#!/usr/bin/env bash
# Compila le librerie statiche di deckard-ffmpeg (fork LGPL di FFmpeg 9.1, timsoret/deckard-ffmpeg)
# ridotte a quello che serve all'ingresso video dei deck: lettura dei file, decodifica, conversione in BGRA.
#
#   scripts/build_ffmpeg.sh <cartella-destinazione> [arch]
#
# arch: vuoto = macchina corrente; su Mac "x86_64" o "arm64" (per il binario universale si compilano
# entrambe e si uniscono con lipo, vedi il workflow). Su Windows va lanciato da MSYS2 con l'ambiente
# MSVC già caricato: aggiunge --toolchain=msvc da solo.
set -euo pipefail

DEST="$(mkdir -p "$1" && cd "$1" && pwd)"
ARCH="${2:-}"
REF="${DECKARD_REF:-deckard-9.1-p9.1}"
SRC="${DECKARD_SRC:-$DEST/../deckard-src}"

if [ ! -d "$SRC/.git" ]; then
  git clone --quiet --depth 1 --branch "$REF" https://github.com/timsoret/deckard-ffmpeg.git "$SRC"
fi
cd "$SRC"

# Solo LGPL (niente --enable-gpl), niente librerie esterne cercate in automatico: il plugin resta
# autonomo e non dipende da cosa c'è installato sulla macchina.
COMMON=(
  --prefix="$DEST" --disable-shared --enable-static --enable-pic
  --disable-programs --disable-doc --disable-network --disable-autodetect --disable-everything
  --disable-avdevice --disable-avfilter --disable-swresample
  --enable-avformat --enable-avcodec --enable-swscale
  --enable-protocol=file
  --enable-demuxer=mov,matroska,avi,mpegps,mpegts,image2
  --enable-decoder=prores,h264,hevc,mpeg4,mpeg2video,mjpeg,dnxhd,vp8,vp9,png,rawvideo,qtrle,gif
  --enable-parser=h264,hevc,mpeg4video,mpegvideo,vp8,vp9,mjpeg,png,dnxhd
  --enable-bsf=vp9_superframe_split
)
EXTRA=()

case "$(uname -s)" in
  Darwin)
    A="${ARCH:-$(uname -m)}"
    CF="-arch $A -mmacosx-version-min=11.0"
    EXTRA+=(--arch="$A" --extra-cflags="$CF" --extra-ldflags="$CF")
    [ "$A" != "$(uname -m)" ] && EXTRA+=(--enable-cross-compile --target-os=darwin)
    JOBS=$(sysctl -n hw.ncpu) ;;
  MINGW*|MSYS*|CYGWIN*)
    # librerie per il linker MSVC, con la stessa CRT del plugin (/MD)
    EXTRA+=(--toolchain=msvc --extra-cflags=-MD)
    JOBS=$(nproc) ;;
  *)
    JOBS=$(nproc) ;;
esac

./configure "${COMMON[@]}" "${EXTRA[@]}"
make -j"$JOBS"
make install

# licenza e provenienza accanto alle librerie
cp COPYING.LGPLv2.1 "$DEST/" 2>/dev/null || true
{ echo "deckard-ffmpeg $REF"; git rev-parse HEAD; echo "https://github.com/timsoret/deckard-ffmpeg"; } > "$DEST/DECKARD-VERSION.txt"
echo "deckard-ffmpeg pronto in $DEST"
