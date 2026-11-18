--TEST--
stat cache: a write made by a coroutine of ext-phasync's loop (stdio write, truncate, child process) is seen by the next stat
--EXTENSIONS--
phasync
swerve
--SKIPIF--
<?php if (PHP_OS_FAMILY !== 'Linux') die('skip Linux only'); ?>
--INI--
swerve.stat_cache=1
--FILE--
<?php
require __DIR__ . '/loop.inc';
$d = sys_get_temp_dir() . '/swerve-sc-fiber-' . getmypid();
mkdir($d);
$f = "$d/f";
$bad = 0;
// PHP's own one-entry stat cache is not ours: a stat of another file goes in between
$size = function () use ($f, $d) { filemtime($d); return filesize($f); };
$ex = function (string $p) use ($d) { filemtime($d); return file_exists($p); };
(new Loop)->runAll(function () use ($f, &$bad, $size, $ex) {
    $h = fopen($f, 'w');
    $len = 0;
    for ($n = 1; $n <= 3000; $n++) {   // many rounds: the watcher thread is not what makes the stat see the write
        fwrite($h, 'x'); fflush($h);
        $bad += $size() !== ++$len;
        if ($n % 1000 === 0) {
            ftruncate($h, 3); fseek($h, 3);
            $bad += $size() !== ($len = 3);
        }
    }
    fclose($h);
    for ($i = 1; $i <= 20; $i++) {
        $bad += $ex("$f.x");   // a miss in the cache
        exec('touch ' . escapeshellarg("$f.x"));
        $bad += !$ex("$f.x");
        exec('rm ' . escapeshellarg("$f.x"));
        $bad += $ex("$f.x");
    }
    unlink($f);
    $bad += $ex($f);
});
var_dump($bad, Swerve\ext\stat_cache_stats()['enabled']);
exec('rm -rf ' . escapeshellarg($d));
?>
--EXPECT--
int(0)
bool(true)
