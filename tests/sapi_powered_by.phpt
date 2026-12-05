--TEST--
sapi(): with expose_php, X-Powered-By names the running PHP's version (not the one the extension was built against)
--EXTENSIONS--
phasync
swerve
--INI--
expose_php=1
--FILE--
<?php
require __DIR__ . '/sink.inc';
use function Swerve\ext\sapi;

$s = new Sink;
sapi(function () { echo "x"; }, $s);
var_dump(in_array('X-Powered-By: PHP/' . PHP_VERSION, $s->headers[2], true));
?>
--EXPECT--
bool(true)
