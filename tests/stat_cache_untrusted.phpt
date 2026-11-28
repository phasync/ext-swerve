--TEST--
stat cache: on a filesystem inotify cannot vouch for (forced here by the test hook swerve.test_stat_cache_untrusted) nothing is cached or watched, and every result is PHP's own
--EXTENSIONS--
phasync
swerve
--SKIPIF--
<?php if (PHP_OS_FAMILY !== 'Linux') die('skip Linux only'); ?>
--INI--
swerve.stat_cache=1
swerve.test_stat_cache_untrusted=1
--FILE--
<?php
$d = sys_get_temp_dir() . '/phasync-sc-untrusted-' . getmypid();
mkdir($d);
$f = "$d/f";
$show = static function () use ($f) {
    for ($i = 0; $i < 2; $i++) {
        is_dir('/');
        $r = [file_exists($f), is_file($f), is_readable($f), @filesize($f), realpath($f) !== false];   // realpath(): PHP's realpath cache (NTS: still true once deleted; ZTS has none: false)
    }
    echo json_encode($r), "\n";
};
$show();
exec('printf abc > ' . escapeshellarg($f));
$show();
exec('rm ' . escapeshellarg($f));
$show();
rmdir($d);
$s = Swerve\ext\stat_cache_stats();
var_dump($s['enabled'], $s['hits'], $s['watches'], $s['entries'], $s['fallbacks'] > 0);
?>
--EXPECTF--
[false,false,false,false,false]
[true,true,true,3,true]
[false,false,false,false,%s]
bool(true)
int(0)
int(0)
int(0)
bool(true)
