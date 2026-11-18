--TEST--
swerve loads after phasync whatever the order on the command line: sapi() output reaches write() whole, and it also runs without phasync
--FILE--
<?php
$ph = realpath(ini_get('extension_dir') . '/phasync.so');
$sw = realpath(ini_get('extension_dir') . '/swerve.so');
$code = <<<'PHP'
require $argv[1] . '/sink.inc';
require $argv[1] . '/loop.inc';
$s = new class extends Sink {
    public array $sizes = [];
    public function write(string $data): bool { $this->sizes[] = strlen($data); return parent::write($data); }
};
$run = function () use ($s) { Swerve\ext\sapi(function () { echo str_repeat('x', 131072); }, $s); };
function_exists('phasync\ext\Suspension::manage') || class_exists('phasync\ext\Suspension') ? (new Loop)->runAll($run) : $run();
$m = array_map('strtolower', get_loaded_extensions());
echo implode(',', $s->sizes), ' ', array_search('phasync', $m) === false ? 'no-phasync' : (array_search('phasync', $m) < array_search('swerve', $m) ? 'phasync-first' : 'swerve-first'), "\n";
PHP;
foreach ([[$sw, $ph], [$ph, $sw], [$sw]] as $exts) {
    $cmd = escapeshellarg(PHP_BINARY) . ' -n';
    foreach ($exts as $e) {
        $cmd .= ' -d extension=' . escapeshellarg($e);
    }
    echo trim(shell_exec($cmd . ' -r ' . escapeshellarg($code) . ' ' . escapeshellarg(__DIR__) . ' 2>&1')), "\n";
}
?>
--EXPECT--
131072 phasync-first
131072 phasync-first
131072 no-phasync
