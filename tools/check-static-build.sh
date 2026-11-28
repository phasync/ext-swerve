#!/bin/sh
# Builds PHP <version> from its release tarball with this extension and ext-phasync compiled in
# (ext/swerve and ext/phasync, not phpize), as an embedding build does (phasync/ext-phasync#26),
# and checks that both load, in order, and that a request runs.
#   tools/check-static-build.sh 8.5 /path/to/ext-phasync [workdir]   (8.5: its latest release)
set -eu
VER=$1
PHASYNC_SRC=$(cd "$2" && pwd)
case $VER in
	*.*.*) ;;
	*) VER=$(curl -fsSL "https://www.php.net/releases/index.php?json&version=$VER" | sed -n 's/.*"version":"\([0-9.]*\)".*/\1/p') ;;
esac
WORK=${3:-$(mktemp -d)}; mkdir -p "$WORK"
SRC=$(cd "$(dirname "$0")/.." && pwd)
cd "$WORK"
[ -d "php-$VER" ] || { curl -fsSL "https://www.php.net/distributions/php-$VER.tar.xz" | tar xJ; }
cd "php-$VER"
for e in swerve:"$SRC" phasync:"$PHASYNC_SRC"; do
	n=${e%%:*}; d=${e#*:}
	rm -rf "ext/${n:?}" && mkdir "ext/$n"
	(cd "$d" && git ls-files -z | xargs -0 tar cf -) | tar xf - -C "ext/$n"
done
./buildconf --force >/dev/null
# session is required (both link against it); pcntl is what Swerve's workers use
./configure --disable-all --disable-cgi --disable-phpdbg --enable-cli --enable-session --enable-pcntl \
	--enable-phasync --enable-swerve >/dev/null
make -j"$(nproc 2>/dev/null || sysctl -n hw.ncpu)" >/dev/null
cat > "$WORK/smoke.php" <<'PHP'
<?php
// swerve starts after phasync (and session, pcntl), so its hooks wrap phasync's
$e = get_loaded_extensions();
foreach (['session', 'pcntl', 'phasync'] as $before) {
    if (array_search($before, $e) > array_search('swerve', $e)) { echo "swerve loads before $before\n"; exit(1); }
}
$sapi = new class {
    public string $out = '';
    public function name(): string { return 'static'; }
    public function write(string $d): bool { $this->out .= $d; return true; }
    public function send_headers(int $status, ?string $line, array $headers): void { $this->out .= "[$status]"; }
};
Swerve\ext\sapi(function () { echo PHP_SAPI, ' ok'; }, $sapi);
if ($sapi->out !== '[200]static ok') { echo "request said: $sapi->out\n"; exit(1); }
echo 'static PHP ', PHP_VERSION, ': phasync ', phpversion('phasync'), ', swerve ', phpversion('swerve'), ", a request ran\n";
PHP
sapi/cli/php -n "$WORK/smoke.php"
