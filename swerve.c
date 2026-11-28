/* swerve: what a host such as the Swerve server builds on phasync (ext-phasync)
 *
 * Swerve\\ext\\sapi() (sapi.c) runs a request as a PHP SAPI would, under a host object; run_next()
 * and dup2() (also sapi.c) hand a worker its next request; include_global() (below) runs an app's
 * entry file in the global scope. Beside them three caches: memo.c (json_decode()/file_get_contents()/
 * unserialize()/scandir()/glob() results), statcache.c (the evented stat cache) and gc.c (a grace
 * period for young garbage). Coroutines are ext-phasync's (phasync\\ext\\Suspension); swerve loads
 * after it (ZEND_MOD_OPTIONAL below), so its hooks sit above ext-phasync's. */

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "swerve_php.h"
#include "swerve_arginfo.h"

/* ext/session's globals, NULL if it isn't loaded (sapi.c keeps its state per request) */
#ifdef PHASYNC_HAVE_SESSION
static php_ps_globals *phasync_ps;
#endif

/* ext-phasync's slot for the registered header callback (poller.c there never suspends in it), which
 * sapi() keeps per request. Without ext-phasync nothing reads it: a slot of our own. */
static zend_function *swerve_header_cb_own;
static zend_function **(*swerve_header_cb_slot_fn)(void);

#ifndef COMPILE_DL_SWERVE
/* built into PHP: so is ext-phasync, if at all, and its module has no handle to look the symbol up in */
extern zend_function **phasync_header_cb_slot(void) __attribute__((weak));
#endif

static zend_function **swerve_header_cb_slot(void)
{
	return swerve_header_cb_slot_fn ? swerve_header_cb_slot_fn() : &swerve_header_cb_own;
}

static php_socket_t phasync_stream_fd(php_stream *stream)
{
	php_socket_t fd = -1;
	php_stream_cast(stream, PHP_STREAM_AS_FD_FOR_SELECT | PHP_STREAM_CAST_INTERNAL, (void *) &fd, 0);
	return fd;
}

static zend_internal_function *phasync_find_ifunc(const char *name, size_t len)
{
	zend_function *f = zend_hash_str_find_ptr(CG(function_table), name, len);
	return f && f->type == ZEND_INTERNAL_FUNCTION ? &f->internal_function : NULL;
}

#include "sapi.c"
#include "statcache.c"
#include "memo.c"
#include "gc.c"

/* Swerve's script handler (Swerve::accept()) requires an app's entry file
 * (e.g. WordPress's index.php) from inside a method, so its top-level
 * variables land as that method's locals instead of globals -- the file
 * loses its own global scope. include_global() compiles $file and runs its
 * op_array the way Zend/zend.c's zend_execute_script() runs the primary
 * script: a top-level call frame bound to EG(symbol_table), never the
 * caller's locals, no matter how deeply nested the call (a function, a
 * closure, a Fiber). Unlike zend_execute_script(), an uncaught exception
 * is left for the normal internal-function return path to propagate to our
 * own caller instead of being turned into a fatal error -- there is a PHP
 * caller here to give it to. */
ZEND_FUNCTION(swerve_ext_include_global)
{
	zend_string *filename;
	zend_op_array *op_array;
	zend_execute_data *call;

	ZEND_PARSE_PARAMETERS_START(1, 1)
		Z_PARAM_PATH_STR(filename)
	ZEND_PARSE_PARAMETERS_END();

	op_array = compile_filename(ZEND_REQUIRE, filename);
	if (!op_array) {
		/* Already reported the way a bareword require() reports it: a
		 * missing file as E_COMPILE_ERROR, a syntax error as a thrown
		 * ParseError (EG(exception) is set in that case). */
		return;
	}

	/* A frame bound to the global symbol table owns its variables there (IS_INDIRECT to its CVs).
	 * Binding a second one with a variable of the same name would copy the value into both,
	 * with nothing to bind the first back afterwards, as require from the top level does.
	 *
	 * A name that does not exist yet is about to become this call's own -- inside a request,
	 * phasync_req_own_global() remembers it so phasync_req_finalize() destroys it (running any
	 * __destruct()) before that request's own output flush and headers, exactly as a fresh
	 * php-fpm process would when it exits. A name that already exists is left alone either way:
	 * either it is a real, pre-existing value this call does not own, or (above) still indirectly
	 * bound by code of this same shared global scope that has not returned yet. */
	for (uint32_t i = 0; i < op_array->last_var; i++) {
		zval *zv = zend_hash_find_known_hash(&EG(symbol_table), op_array->vars[i]);
		if (zv && Z_TYPE_P(zv) == IS_INDIRECT) {
			zend_throw_error(NULL, "Swerve\\ext\\include_global(): $%s is a top-level variable of code still running in the global scope, which %s cannot share",
				ZSTR_VAL(op_array->vars[i]), ZSTR_VAL(filename));
			zend_destroy_static_vars(op_array);
			destroy_op_array(op_array);
			efree_size(op_array, sizeof(zend_op_array));
			return;
		}
		if (!zv) {
			phasync_req_own_global(op_array->vars[i]);
		}
	}

	call = zend_vm_stack_push_call_frame(ZEND_CALL_TOP_CODE | ZEND_CALL_HAS_SYMBOL_TABLE,
		(zend_function *) op_array, 0, NULL);
	call->symbol_table = &EG(symbol_table);
	zend_init_code_execute_data(call, op_array, return_value);
	ZEND_OBSERVER_FCALL_BEGIN(call);
	zend_execute_ex(call);
	zend_vm_stack_free_call_frame(call);

	zend_destroy_static_vars(op_array);
	destroy_op_array(op_array);
	efree_size(op_array, sizeof(zend_op_array));
}

PHP_INI_BEGIN()
	PHP_INI_ENTRY("swerve.memo_memory", "16M", PHP_INI_SYSTEM, NULL) /* memo.c; 0: off */
	PHP_INI_ENTRY("swerve.memo_min_ns", "500", PHP_INI_SYSTEM, NULL)   /* memo.c: a json_decode()/unserialize() faster than this is not stored */
	PHP_INI_ENTRY("swerve.stat_cache", "0", PHP_INI_SYSTEM, NULL)    /* statcache.c */
	PHP_INI_ENTRY("swerve.stat_cache_watches", "4096", PHP_INI_SYSTEM, NULL)
	PHP_INI_ENTRY("swerve.test_stat_cache_untrusted", "0", PHP_INI_SYSTEM, NULL)   /* tests: no filesystem is trusted */
	PHP_INI_ENTRY("swerve.gc_grace", "0", PHP_INI_SYSTEM, NULL)        /* gc.c: ms; 0: off */
PHP_INI_END()

static PHP_MINIT_FUNCTION(swerve)
{
#if defined(ZTS) && defined(COMPILE_DL_SWERVE)
	ZEND_TSRMLS_CACHE_UPDATE();   /* this thread's globals, before the first CG()/EG() */
#endif
	/* dl() or FPM's php_admin_value[extension]: after startup, too late for the observers and hooks MINIT installs */
	if (php_get_module_initialized()) {
		EG(current_module)->module_started = 0;   /* no MSHUTDOWN for what never started */
		zend_error(E_CORE_ERROR, "swerve cannot be loaded after startup (dl() or php_admin_value[extension]); "
			"load it with extension=swerve.so in php.ini, or with -d extension= on the php/php-fpm command line");
		return FAILURE;
	}
	REGISTER_INI_ENTRIES();
	{
		zend_module_entry *m = zend_hash_str_find_ptr(&module_registry, ZEND_STRL("phasync"));

		if (m && m->handle) {
			swerve_header_cb_slot_fn = DL_FETCH_SYMBOL(m->handle, "phasync_header_cb_slot");
		}
#ifndef COMPILE_DL_SWERVE
		else if (m && phasync_header_cb_slot) {
			swerve_header_cb_slot_fn = phasync_header_cb_slot;
		}
#endif
	}
#ifdef PHASYNC_HAVE_SESSION
	{
		zend_module_entry *m = zend_hash_str_find_ptr(&module_registry, ZEND_STRL("session"));

		if (m) {
# ifdef ZTS
			phasync_ps = TSRMG_BULK(*m->globals_id_ptr, php_ps_globals *);
# else
			phasync_ps = m->globals_ptr;
# endif
		}
	}
#endif
	phasync_memo_startup();
	phasync_sc_startup();
	phasync_req_minit();
	phasync_next_minit();
	phasync_gc_minit();
	return SUCCESS;
}

static PHP_MINFO_FUNCTION(swerve)
{
	php_info_print_table_start();
	php_info_print_table_row(2, "swerve support", "enabled");
	php_info_print_table_row(2, "version", PHP_SWERVE_VERSION);
	php_info_print_table_row(2, "gc grace", phasync_gc_off_reason ? phasync_gc_off_reason : PHASYNC_GC(gc_grace) ? "on (swerve.gc_grace)" : "off");
	php_info_print_table_end();
	DISPLAY_INI_ENTRIES();
}

static PHP_MSHUTDOWN_FUNCTION(swerve)
{
	phasync_next_mshutdown();
	phasync_memo_shutdown();
	phasync_sc_shutdown();
	UNREGISTER_INI_ENTRIES();
	return SUCCESS;
}

static PHP_RINIT_FUNCTION(swerve)
{
#if defined(ZTS) && defined(COMPILE_DL_SWERVE)
	ZEND_TSRMLS_CACHE_UPDATE();   /* this thread's globals, before the first CG()/EG() */
#endif
	phasync_req_rinit();
	phasync_gc_rinit();
	return SUCCESS;
}

static PHP_RSHUTDOWN_FUNCTION(swerve)
{
	phasync_req_rshutdown();
	phasync_gc_rshutdown();
	return SUCCESS;
}

static ZEND_MODULE_POST_ZEND_DEACTIVATE_D(swerve)
{
	phasync_memo_request_end();
	return SUCCESS;
}

/* After ext-phasync (its CLI stdout hook goes under sapi()'s ub_write; its stdio and function
 * overrides are what the caches chain over) and after Scope (sapi()'s fiber observers register after
 * Scope's, so a session swap is undone in the right order, swerve#108). */
static const zend_module_dep swerve_deps[] = {
	ZEND_MOD_OPTIONAL("phasync")
	ZEND_MOD_OPTIONAL("scope")
	ZEND_MOD_OPTIONAL("session")
	ZEND_MOD_OPTIONAL("pcntl")
	ZEND_MOD_END
};

zend_module_entry swerve_module_entry = {
	STANDARD_MODULE_HEADER_EX, NULL, swerve_deps,
	"swerve",
	ext_functions,
	PHP_MINIT(swerve),
	PHP_MSHUTDOWN(swerve),
	PHP_RINIT(swerve),
	PHP_RSHUTDOWN(swerve),
	PHP_MINFO(swerve),
	PHP_SWERVE_VERSION,
	NO_MODULE_GLOBALS,
	ZEND_MODULE_POST_ZEND_DEACTIVATE_N(swerve),
	STANDARD_MODULE_PROPERTIES_EX
};

#ifdef COMPILE_DL_SWERVE
# ifdef ZTS
ZEND_TSRMLS_CACHE_DEFINE()
# endif
ZEND_GET_MODULE(swerve)
#endif
