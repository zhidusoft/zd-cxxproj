#pragma once
#ifndef ZCE_ZDB_MYSQL
#    define ZCE_ZDB_MYSQL 0
#endif
#ifndef ZCE_ZDB_PGSQL
#    define ZCE_ZDB_PGSQL 1
#endif
#ifndef ZCE_ZDB_SQLITE
#    define ZCE_ZDB_SQLITE 1
#endif
#ifndef ZCE_ZDB_REDIS
#    define ZCE_ZDB_REDIS 1
#endif
#ifndef ZCE_SUPPORT_PYVM
#    define ZCE_SUPPORT_PYVM 1
#endif
#ifndef ZCE_SUPPORT_LUAVM
#    define ZCE_SUPPORT_LUAVM 1
#endif
#ifndef ZCE_SUPPORT_CCVM
#    define ZCE_SUPPORT_CCVM 0
#endif
#ifndef ZCE_SUPPORT_SSL
#    define ZCE_SUPPORT_SSL 1
#endif

#ifdef _WIN32
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <winsock2.h>
#    include <ws2tcpip.h>
#    include <stdio.h>
#    include <stdlib.h>
#    include <stdint.h>
#    include <windows.h>
#    include <direct.h>
#    include <io.h>
#    include <sys/stat.h>
#    define ZDP_GEP
#elif defined(__APPLE__)
#    include <unistd.h>
#    include <fcntl.h>
#    include <sys/socket.h>
#    include <sys/poll.h>
#    include <netinet/in.h>
#    include <netinet/tcp.h>
#    include <arpa/inet.h>
#    include <netdb.h>
#    include <memory.h>
#    include <sys/types.h>
#    include <sys/wait.h>
#    include <libkern/OSAtomic.h>
#    include "TargetConditionals.h"
#    if TARGET_IPHONE_SIMULATOR
#    elif TARGET_OS_IPHONE
#    elif TARGET_OS_MAC
#        include <CoreServices/CoreServices.h>
#    else
#    endif
#    define SOCKET int
#    define SOCKET_ERROR -1
#    define INVALID_SOCKET -1
#else
#    include <arpa/inet.h>
#    include <fcntl.h>
#    include <memory.h>
#    include <netdb.h>
#    include <netinet/in.h>
#    include <netinet/tcp.h>
#    include <pthread.h>
#    include <stdarg.h>
#    include <stdlib.h>
#    include <string.h>
#    include <sys/poll.h>
#    include <sys/resource.h>
#    include <sys/socket.h>
#    include <sys/syscall.h>
#    include <sys/stat.h>
#    include <sys/time.h>
#    include <sys/types.h>
#    include <sys/wait.h>
#    include <unistd.h>
#    define SOCKET int
#    define SOCKET_ERROR -1
#    define INVALID_SOCKET -1
#    ifdef __ANDROID__
#        include <android/log.h>
#        include <jni.h>
#        define HASNOT_UUID 1
#        define ZCE_API __attribute__((visibility("default")))
#    else
#    endif
#endif

#if defined(_WIN32)
#    if defined(_WIN64)
#        define FORCE_UNDEFINED_SYMBOL(x) __pragma(comment(linker, "/include:" #x))
#    else
#        define FORCE_UNDEFINED_SYMBOL(x) __pragma(comment(linker, "/include:_" #x))
#    endif
#else
#    define FORCE_UNDEFINED_SYMBOL(x) \
        extern "C" void x(void);      \
        void (*__##x##_fp)(void) = &x;
#endif

#ifdef __cpluscplus
#    include <string>
#    if defined(__APPLE__)
#        include <cstddef>
#    endif  //__APPLE__
#    include <gsl/gsl>
#endif  //__cpluscplus

// ZCE_API marks what libzce exports (ymwang78/libzce#213). On Windows it is dllexport while
// zce.dll is built (ZCE_EXPORTS), dllimport in code that uses zce.dll (ZCE_DLL, which the CMake
// target zce passes on to its users), and nothing for the static libzce.lib, which is what the
// MSBuild projects and their users build. On ELF / Mach-O it is default visibility, so that a
// libzce.so built with -fvisibility=hidden exports exactly what is marked; a static libzce.a is
// not affected by it.
#ifndef ZCE_API
#    if defined(_WIN32)
#        if defined(ZCE_EXPORTS)
#            define ZCE_API __declspec(dllexport)
#        elif defined(ZCE_DLL)
#            define ZCE_API __declspec(dllimport)
#        else
#            define ZCE_API
#        endif
#    elif defined(__GNUC__)
#        define ZCE_API __attribute__((visibility("default")))
#    else
#        define ZCE_API
#    endif
#endif

#ifndef ZCE_OBJECT_NO_MONITOR
#    define ZCE_OBJECT_DECLARE ::zce::ObjectCounterProxy object_proxy_
#    define ZCE_OBJECT_IMPLEMENT(x) , object_proxy_(x##_object_counter)
#    define ZCE_OBJECT_IMPLEMENT_EMPTY(x)   :object_proxy_(x##_object_counter)
#    define ZCE_OBJECT_INSTANCE(x) static zce::ObjectCounter x##_object_counter(#x);
#else
#    define ZCE_OBJECT_DECLARE
#    define ZCE_OBJECT_IMPLEMENT(x)
#    define ZCE_OBJECT_IMPLEMENT_EMPTY(x)
#    define ZCE_OBJECT_INSTANCE(x)
#endif

#ifdef _WIN32
#    define ZCE_PATH_SEPERATOR '\\'
#    define ZCE_SYSPATH_SEPERATOR ";"
#else
#    define ZCE_PATH_SEPERATOR '/'
#    define ZCE_SYSPATH_SEPERATOR ":"
#endif
#define ZCE_WIDE_STRING_HELPER(str) L##str
#define ZCE_WIDE_STRING(str) ZCE_WIDE_STRING_HELPER(str)

enum ERV_ZCE_ERROR {
    ZCE_ERROR_OK = 0,

    ZDB_SUCCE_COMMON = 0x2000000,  // ZDB SUCCESS
    ZDB_SUCCE_MULTIRESPONSE,

    ZCE_ERROR_BASE = 0x81000000,  // keep for stdc error

    ZCE_ERROR_COMMON = 0x81010000,  // ZCE ERROR
    ZCE_ERROR_MALLOC = 0x81010001,
    ZCE_ERROR_UNSUPPORT = 0x81010002,
    ZCE_ERROR_SHRTLEN = 0x81010003,
    ZCE_ERROR_EXCDLEN = 0x81010004,
    ZCE_ERROR_CORRUPT = 0x81010005,
    ZCE_ERROR_SYNTAX = 0x81010006,
    ZCE_ERROR_ZIP = 0x81010007,
    ZCE_ERROR_TIMEOUT = 0x81010008,
    ZCE_ERROR_CONVERTOR = 0x81010009,
    ZCE_ERROR_CLOSED = 0x8101000a,
    ZCE_ERROR_TOCLOSE = 0x8101000b,
    ZCE_ERROR_PREVNULL = 0x8101000c,
    ZCE_ERROR_OVERFLOW = 0x8101000d,
    ZCE_ERROR_INVALID = 0x8101000e,
    ZCE_ERROR_DUPLICATED = 0x8101000f,
    ZCE_ERROR_UNINIT = 0x81010010,
    ZCE_ERROR_BADPRC = 0x81010011,
    ZCE_ERROR_NORESOURCE = 0x81010012,
    ZCE_ERROR_VERSION = 0x81010013,
    ZCE_ERROR_READ = 0x81010014,
    ZCE_ERROR_WRITE = 0x81010015,
    ZCE_ERROR_NOT_FOUND = 0x81010016,
    ZCE_ERROR_EXLIMIT = 0x81010017,

    ZCE_ERROR_UVBASE = 0x81020000,

    ZDB_ERROR_COMMON = 0x82000000,  // ZDB ERROR
    ZDB_ERROR_CONNECTION,
    ZDB_ERROR_SQLINVALID,
    ZDB_ERROR_COLUMNOVERLOW,
    ZDB_ERROR_BINDERROR,
    ZDB_ERROR_PARAMCNT,
    ZDB_ERROR_FOPEN,
    ZDB_ERROR_FILEEXPAND,
    ZDB_ERROR_TAGNOTEXISTS,

    ZDB_ERROR_SQLITE_COMMON = 0x82010000,  // SQLITE  ERROR CODE
    ZDB_ERROR_SQLITE_BACKUP_CONFILICT,
    ZDB_ERROR_SQLITE_BACKUP_FAILED,

    ZDB_ERROR_MYSQL_COMMON = 0x82020000,  // MYSQL ERROR CODE
    ZDB_ERROR_PGSQL_COMMON = 0x82030000,  // PGSQL ERROR CODE
    ZDB_ERROR_REDIS_COMMON = 0x82040000,  // REDIS ERROR CODE

    ZVM_SUCCESS_BASE = 0x02100000,
    ZVM_ERROR_BASE = 0x82100000,  // ZVM ERROR
    ZVM_ERROR_INVALID,
    ZVM_ERROR_INVALIDMETHOD,
    ZVM_ERROR_INVALIDPARAM,
    ZVM_ERROR_DISCONNECT,
    ZVM_ERROR_INCONNECT,

    // ZAP application-module error segments: 0x83<module><code>, one 64K segment
    // per module. The module owns everything inside its segment and declares its
    // own sub-codes in its own header; this table only registers who holds which
    // segment, so that a new module can pick a free one. Each error segment has a
    // matching success segment at 0x03<module>xxxx.
    //
    // 0x01 reads "ZMPC", not "COIN", because that is where libmpc's codes have
    // always been: zmpc.h hard-codes 0x83010000 and has shipped 31 sub-codes from
    // it, over the wire, to every xOptCon in the field. libcoin never defined a
    // single sub-code here, so correcting the table costs nothing while
    // renumbering libmpc would break mixed-version client/server pairs. libident
    // did vacate this segment (its online codes moved to 0x83030800), because
    // nothing outside libident referenced those two values.
    //
    // libcoin is parked at 0x81, away from the run of control-stack modules, so
    // that the low ids stay contiguous for them and nobody has to remember that
    // 0x02 is spoken for by a module that emits nothing.
    ZAP_ERROR_BASE = 0x83000000,    // ZAP ERROR
    ZAP_ERROR_ZMPC = 0x83010000,    // libmpc       (zmpc.h,         ZMPC_ERRCODE_*)
    ZAP_ERROR_ZIDENT = 0x83030000,  // libident     (zident_error.h, ZIDENT_ERRCODE_*)
    ZAP_ERROR_ZFGW = 0x83040000,    // libfgw       (zfgw.h,         ZFGW_ERRCODE_*)
    ZAP_ERROR_ZSSM = 0x83050000,    // libsoftsensor(zssm.h,         ZSSM_ERRCODE_*)
    ZAP_ERROR_ZRTO = 0x83060000,    // xRto backend (reserved, not implemented yet)
    ZAP_ERROR_ZKTRACE = 0x83070000, // libkeeltrace (ktrace.h,       KTRACE_ERRCODE_*)
    ZAP_ERROR_ZKSIM = 0x83080000,   // KeelSim      (ksim.h,         KSIM_ERRCODE_*)
    ZAP_ERROR_ZKTASK = 0x83090000,  // KeelTask     (ktask.h,        KTASK_ERRCODE_*)
    ZAP_ERROR_ZKAGENT = 0x830A0000, // KeelAgent    (kagent.h,       KAGENT_ERRCODE_*)
    ZAP_ERROR_COIN = 0x83810000,    // libcoin      (no sub-codes defined yet)
};

#include <zce/zce_types.h>
