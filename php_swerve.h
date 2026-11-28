/* The name php-src looks for when swerve is built into PHP (ext/swerve, --enable-swerve):
 * main/internal_functions.c includes it and registers phpext_swerve_ptr. */
#ifndef PHP_SWERVE_H
#define PHP_SWERVE_H

#include "php.h"

extern zend_module_entry swerve_module_entry;
#define phpext_swerve_ptr &swerve_module_entry

#endif /* PHP_SWERVE_H */
