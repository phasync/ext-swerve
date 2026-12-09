--TEST--
sapi(): a client gone (ignore_user_abort off) releases the request's variables as its code unwinds, as PHP does when an aborted script ends: their destructors run before sapi() returns, not when the process ends (phasync/swerve#137)
--EXTENSIONS--
phasync
swerve
--FILE--
<?php
require __DIR__ . '/sink.inc';
use function Swerve\ext\sapi;

$log = [];
class Guard { public function __construct(public string $name) {} public function __destruct() { $GLOBALS['log'][] = "released {$this->name}"; } }

function inner(): void
{
    $inner = new Guard('inner');
    try {
        echo "one";              // the client is gone: the request ends here
    } catch (\Throwable) {
        $GLOBALS['log'][] = 'caught';     // never: no catch, as for exit()
    } finally {
        $GLOBALS['log'][] = 'finally';    // never: no finally, as for exit()
    }
    $GLOBALS['log'][] = 'after the write';   // never
}

$s = new Sink; $s->gone = true;
sapi(function () {
    $outer = new Guard('outer');
    inner();
}, $s);
$log[] = 'sapi() returned';

// In a coroutine of the request too (a generator here: its frame is the code's)
$s = new Sink; $s->gone = true;
sapi(function () {
    $events = (function () { $g = new Guard('generator'); yield 1; yield 2; })();
    foreach ($events as $e) {
        echo $e;
    }
}, $s);
$log[] = 'sapi() returned';
echo implode("\n", $log), "\n";
var_dump(connection_status());
?>
--EXPECT--
released inner
released outer
sapi() returned
released generator
sapi() returned
int(0)
