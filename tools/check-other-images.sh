#!/bin/sh
# Builds ext-phasync and ext-swerve as the release does (the minor's latest Debian 12 image), then
# loads them, every symbol resolved at once, and runs the tests on another official image of that
# minor: one binary serves every patch release and every image of a PHP minor, and a PHP symbol
# that image lacks failed only at its first use (sapi_read_post_data, static before 8.3.36: every
# form POST on 8.3.0-8.3.35; php_strlcpy, which PHP built on Debian 13's libc does not have: the
# stat cache's first inotify event on the default images). Needs docker. BUILD_IMAGE overrides the
# build image, TESTS the tests run (default tests/).
#
#   tools/check-other-images.sh <minor> <image tag to run on> <ext-phasync dir>
#   e.g. tools/check-other-images.sh 8.3 8.3.0-cli ../ext-phasync
set -eu
[ $# -eq 3 ] || { echo "usage: tools/check-other-images.sh <minor> <image tag to run on> <ext-phasync dir>" >&2; exit 2; }
minor=$1 run=$2
here=$(cd "$(dirname "$0")/.." && pwd)
phasync=$(cd "$3" && pwd)
case "$(uname -m)" in aarch64|arm64) platform=linux/arm64;; *) platform=linux/amd64;; esac
build=${BUILD_IMAGE:-php:$minor-cli-bookworm}
# An official image from Amazon ECR's mirror of Docker Hub's library first (no anonymous pull
# limit to speak of), from Docker Hub second; retried, as either may refuse for a while
pull() {
    for i in 1 2 3 4 5; do
        docker pull -q --platform "$platform" "public.ecr.aws/docker/library/$1" >/dev/null 2>&1 \
            && docker tag "public.ecr.aws/docker/library/$1" "$1" && return 0
        docker pull -q --platform "$platform" "$1" >/dev/null 2>&1 && return 0
        sleep 30
    done
    echo "check-other-images: cannot pull $1" >&2
    return 1
}
pull "$build"
pull "php:$run"
work=$(mktemp -d)
# the sources as git has them (tracked and new files, not a build's leftovers)
for e in phasync swerve; do
    dir=$here; [ $e = phasync ] && dir=$phasync
    mkdir -p "$work/src/$e" && (cd "$dir" && git ls-files -co --exclude-standard -z | xargs -0 tar -cf - | tar -xf - -C "$work/src/$e")
done
trap 'docker run --rm --pull=never -v "$work:/w" "$build" rm -rf /w/b /w/src 2>/dev/null; rm -rf "$work"' EXIT
docker run --rm --pull=never --platform "$platform" -v "$work:/w" "$build" sh -ec '
    for i in 1 2 3 4; do   # the mirrors are retried
        apt-get -qq update >/dev/null && apt-get -qq install -y --no-install-recommends libxml2-dev >/dev/null && break
        [ $i = 4 ] && exit 1; sleep 20
    done
    mkdir -p /w/b && cp -r /w/src/phasync /w/b/phasync && cp -r /w/src/swerve /w/b/swerve
    for e in phasync swerve; do
        cd /w/b/$e
        phpize >/dev/null && ./configure -q --enable-$e CFLAGS="-O2 -Werror=implicit-function-declaration" >/dev/null && make -j"$(nproc)" >/dev/null
    done
    cp /w/b/phasync/modules/phasync.so /w/b/swerve/modules/
    php -v | head -1'
docker run --rm --pull=never --platform "$platform" -v "$work:/w" -e TESTS="${TESTS:-tests/}" "php:$run" sh -ec '
    php -v | head -1
    docker-php-ext-install pcntl sockets >/dev/null 2>&1
    cp /w/b/swerve/modules/phasync.so /w/b/swerve/modules/swerve.so "$(php-config --extension-dir)"
    # every symbol resolved as the module loads, not at its first use
    LD_BIND_NOW=1 php -d extension=phasync -d extension=swerve \
        -r "extension_loaded(\"swerve\") && extension_loaded(\"phasync\") or exit(1); echo \"loaded on \", PHP_VERSION, \"\n\";"
    cd /w/b/swerve
    NO_INTERACTION=1 php run-tests.php -q --show-diff -d extension=phasync -d extension=swerve $TESTS > /w/tests.log 2>&1 \
        || { sed -n "/FAILED TEST SUMMARY/,\$p" /w/tests.log; for f in tests/*.diff; do echo "== $f"; head -30 "$f"; done; exit 1; }
    grep -E "^Tests (passed|failed|skipped)" /w/tests.log'
