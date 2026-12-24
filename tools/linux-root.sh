#!/bin/sh
# Collect host x86-64 Linux programs, with their shared libraries, into an image overlay.
#   tools/linux-root.sh OUTDIR PROGRAM...      ("gcc" and "git" also bring their support files)
#   make LINUX_ROOT=OUTDIR PEBBLE_IMG_MB=512 && make LINUX_ROOT=OUTDIR PEBBLE_IMG_MB=512 run
set -eu
[ $# -ge 2 ] || { echo "usage: $0 OUTDIR PROGRAM..." >&2; exit 1; }
OUT=$1; shift
put() { [ -e "$1" ] || return 0; mkdir -p "$OUT$(dirname "$1")"; cp -L "$1" "$OUT$1"; }
libs() { for l in $(ldd "$1" 2>/dev/null | grep -o '/[^ :)]*' || true); do put "$l"; done; }
# copy what the linker would use for NAME (or an absolute path); if it is a linker script, its inputs too
seen=" "
lib() {
    set -- "$1" "$($cc -print-file-name="$1")"
    case $2 in /*) ;; *) return 0 ;; esac
    [ -f "$2" ] || return 0
    set -- "$(realpath -s "$2")"
    case $seen in *" $1 "*) return 0 ;; esac
    seen="$seen$1 "
    put "$1"
    case $1 in *.so) ;; *) return 0 ;; esac
    [ "$(head -c 4 "$1" | tail -c 3)" != ELF ] || return 0
    for t in $(tr '(),' '   ' < "$1"); do
        case $t in
        -l*) lib "lib${t#-l}.so" ;;
        /*.so* | /*.a | lib*.so* | lib*.a) lib "$t" ;;
        esac
    done
}
# install HOSTFILE as /usr/bin/NAME
bin() { mkdir -p "$OUT/usr/bin"; cp -L "$1" "$OUT/usr/bin/$2"; libs "$1"; }
find_prog() { command -v "$1" || { echo "$0: $1 not found" >&2; exit 1; }; }

# env(1) is needed by the check below
case " $* " in *" gcc "*) set -- "$@" env ;; esac
for p in "$@"; do
    case $p in
    gcc)
        cc=$(find_prog gcc); bin "$cc" gcc; ln -sf gcc "$OUT/usr/bin/cc"
        bin "$(find_prog as)" as; bin "$(find_prog ld)" ld
        for f in cc1 collect2 liblto_plugin.so; do f=$($cc -print-file-name=$f); [ -e "$f" ] || f=$($cc -print-prog-name="${f##*/}"); put "$f"; libs "$f"; done
        # everything linkable in GCC's own directory (GCC 16 adds lib*_asneeded.so scripts there)
        d=$(dirname "$($cc -print-libgcc-file-name)")
        for f in "$d"/*.o "$d"/*.a "$d"/*.so*; do put "$f"; done
        # C runtime and libraries, following linker scripts to whatever they name
        for f in Scrt1.o crt1.o rcrt1.o gcrt1.o crti.o crtn.o libc.so libc.a libc_nonshared.a libm.so libm.a \
            libpthread.a libdl.a librt.a libgcc_s.so libgcc_s_asneeded.so libatomic.so libatomic.a libatomic_asneeded.so; do
            lib "$f"
        done
        for f in /lib64/ld-linux-x86-64.so.2 /usr/lib64/ld-linux-x86-64.so.2 /usr/lib/ld-linux-x86-64.so.2; do put "$f"; done
        # shared libraries that programs built inside Pebble load at run time
        for f in libc.so.6 libm.so.6 libmvec.so.1 libgcc_s.so.1 libatomic.so.1; do
            f=$($cc -print-file-name=$f); [ -e "$f" ] || continue
            f=$(realpath -s "$f"); put "$f"; put "${f#/usr}"; put "/usr${f#/usr}"
        done
        put /lib64/ld-linux-x86-64.so.2
        inc=$($cc -print-file-name=include); mkdir -p "$OUT$inc" "$OUT/usr/include"
        cp -r "$inc/." "$OUT$inc/"
        if command -v dpkg >/dev/null && dpkg -s libc6-dev >/dev/null 2>&1; then
            for f in $(dpkg -L libc6-dev linux-libc-dev | grep '^/usr/include/'); do [ -d "$f" ] || put "$f"; done
        else cp -rL /usr/include/. "$OUT/usr/include/"; fi ;;
    git)
        # git --exec-path holds the real binary even where "git" on PATH is a wrapper script
        x=$("$(find_prog git)" --exec-path); g=$x/git; [ -x "$g" ] || g=$(find_prog git)
        bin "$g" git; mkdir -p "$OUT$x"
        for f in git git-upload-pack git-receive-pack git-upload-archive; do ln -sf /usr/bin/git "$OUT$x/$f"; done
        t=/usr/share/git-core/templates
        [ -d $t ] && mkdir -p "$OUT$t" && cp -r $t/. "$OUT$t/" ;;
    *) bin "$(find_prog "$p")" "${p##*/}" ;;
    esac
done
# busybox supplies whatever else was not imported (ls, cat, vi, ...) as applet links
if [ -x "$OUT/usr/bin/busybox" ]; then
    for a in $("$OUT/usr/bin/busybox" --list); do [ -e "$OUT/usr/bin/$a" ] || ln -s busybox "$OUT/usr/bin/$a"; done
fi
# Linux programs need a POSIX /bin/sh (system(), git hooks, make): the kernel maps it to /usr/bin/sh
for s in busybox dash; do [ -e "$OUT/usr/bin/$s" ] && { ln -sf $s "$OUT/usr/bin/sh"; break; }; done
# Link sample programs inside OUT itself: a file missing from the overlay fails here, not inside Pebble
if [ -e "$OUT/usr/bin/gcc" ]; then
    if unshare -r true 2>/dev/null; then
        mkdir -p "$OUT/tmp"
        echo 'int main(void){return 0;}' > "$OUT/tmp/check.c"
        for mode in -pie -no-pie -static; do
            [ $mode != -static ] || [ -e "$OUT$(realpath -s "$(gcc -print-file-name=libc.a)")" ] || continue
            unshare -r chroot "$OUT" /usr/bin/env -i PATH=/usr/bin /usr/bin/gcc $mode /tmp/check.c -o /tmp/check ||
                { echo "$0: toolchain check FAILED ($mode); please report the lines above" >&2; exit 1; }
        done
        rm -f "$OUT/tmp/check.c" "$OUT/tmp/check"
        echo "toolchain check OK"
    else echo "toolchain check skipped (unprivileged user namespaces are off)"; fi
fi
du -sh "$OUT"
