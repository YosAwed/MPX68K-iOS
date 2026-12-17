#pragma once
#include <stdio.h>
typedef void* os_log_t;
#define OS_LOG_DEFAULT ((os_log_t)0)
#define os_log_create(a,b) ((os_log_t)0)
#define os_log(l, ...) ((void)0)
#define os_log_info(l, ...) ((void)0)
#define os_log_debug(l, ...) ((void)0)
#define os_log_error(l, ...) ((void)0)
#define os_log_fault(l, ...) ((void)0)
#define os_log_with_type(l,t, ...) ((void)0)
