#pragma once
// ***************************************************************
//  zce_abi  -  what a module built against libzce must share with the libzce it runs with
// ***************************************************************
// A plugin (DLL / shared object) compiled against libzce's headers runs with whatever libzce is
// already in the process. That only works if both were compiled from compatible headers
// (ZCE_ABI_VERSION) and with the same compiler, standard library and configuration
// (ZCE_BUILD_ID): std::string, std::function and zce::SmartPtr cross the boundary as they are.
//
// A host compares the two values a module was compiled with, which the module reports through
// its own descriptor, against zce_abi_version() and zce_build_id(), the values libzce itself was
// compiled with. zce_abi_check() does that comparison and says what differs.
// ***************************************************************
#include <zce/zce_inc.h>
#include <stddef.h>
#include <string>  // for the standard library's configuration macros used by ZCE_BUILD_ID

/**
 * @brief Version of libzce's binary interface. +1 on any incompatible change to the public headers.
 *
 * Bump it, in the same change, when a module compiled against the old headers would misbehave
 * with the new libzce or the other way round. For example:
 * - a class in include/zce/ that crosses the module boundary gains, loses or reorders a data
 *   member, a base class or a virtual function (zvm::Machine, VirtualMachineStub, Reactor,
 *   Object, Service, ...);
 * - an exported function changes signature, or modules start needing a function an older
 *   libzce lacks;
 * - a type that zdp / zds pack and unpack across modules changes layout;
 * - an inline function or template changes how it uses state that libzce keeps, as
 *   zce::Singleton reads its slot.
 * Header-only helpers that only ever run inside the module, and changes inside libzce's own
 * .cpp files, do not count.
 *
 * History:
 * - 1: first version (ymwang78/libzce#214), with zce::Singleton keeping its instances in
 *      libzce (ymwang78/libzce#212).
 * - 2: (ymwang78/libzce#215) the Lua 5.4.9 core is compiled into libzce and exported from it,
 *      where Windows used to link vcpkg's Lua 5.5.0, whose API differs; a shared libzce no
 *      longer contains the Python API (zce_init_pyenv and the rest), libzcepy does.
 * - 3: (ymwang78/libzce#213) libzce builds as a shared library: ZCE_API exports and imports,
 *      Socket and DnsResolve have destructors in libzce, and the classes zce.dll exports with a
 *      pimpl delete their copy operations.
 * - 4: (ymwang78/libzce#265) SQLite comes from libzsql, SQLite3 Multiple Ciphers 2.6.1 on
 *      SQLite 3.54.0 where libzce had SQLite 3.12.2, and a shared libzce exports the sqlite3_*,
 *      sqlite3mc_* and zsql_* functions (zsql/zsql.h) for modules to use instead of a SQLite
 *      of their own.
 * - 5: (ymwang78/libzce#268) zce::ChildProcess (zce/zce_child_process.h): modules start
 *      programs of their own, with their process trees, through libzce, which a libzce of
 *      version 4 does not export (ymwang78/KeelTask runs each task that way).
 * - 6: (ymwang78/libzce#303) zce::IStream gains the virtual functions pending_write_bytes() and
 *      on_write_drained(), the write side of backpressure, which moves the vtable of every
 *      stream (Tcp, HttpStream, zce_ssl, ...); SyncStream overrides on_write_drained().
 * - 7: (zhidusoft/libzce#337) Machine::setBootFailure() / zce_vm_note_boot_failure(): a module
 *      reports why start() failed. An older libzce does not export that symbol.
 * - 8: zce::ChildProcess (zce/zce_child_process.h) gains Options::stdin_pipe,
 *      job_memory_limit_bytes, job_cpu_rate, max_pending_stdin_bytes and on_stdin_drained,
 *      together with ChildProcess::write(), pendingStdinBytes() and closeStdin() (stdin
 *      backpressure matching ABI-6's pending_write_bytes/on_write_drained pattern); zce_inc.h
 *      registers ZAP_ERROR_ZKSIM (0x83080000), ZAP_ERROR_ZKTASK (0x83090000) and
 *      ZAP_ERROR_ZKAGENT (0x830A0000); zdp_base_proto.h adds ZVM_STATUS_PROTECTED_SERVICE;
 *      SubProcessHost (zce/zce_process.h) adds HostContext::protected_service_vmtypes and
 *      overrides call_dblock_from_remote().
 */
#define ZCE_ABI_VERSION 8

#define ZCE_ABI_STR_(x) #x
#define ZCE_ABI_STR(x) ZCE_ABI_STR_(x)

/**
 * @brief The compiler, standard library and configuration this translation unit is compiled with.
 *
 * Two binaries may share C++ objects only if these are equal, so the comparison is strict on
 * purpose: modules are built in the same pipeline as the host, and a refused module says why
 * where a mismatched one would crash somewhere unrelated.
 * - MSVC: "msvc-<_MSC_VER>-idl<_ITERATOR_DEBUG_LEVEL>-<md|mt>-<dbg|rel>". md / mt is the dynamic
 *   or static CRT, dbg the debug CRT (_DEBUG), which also has a heap of its own.
 * - libstdc++: "gnu-<__GLIBCXX__>-cxx11abi<_GLIBCXX_USE_CXX11_ABI>-<dbg|rel>". dbg is the debug
 *   mode of the library (_GLIBCXX_DEBUG), which changes the layout of its containers; NDEBUG
 *   changes nothing that crosses the boundary.
 * - libc++: "libcxx-<_LIBCPP_VERSION>-abi<_LIBCPP_ABI_VERSION>".
 *
 * Each ends in "-om<0|1>-vm<0|1>-ssl<0|1>", the libzce options that change the layout of public
 * types: om0 when ZCE_OBJECT_NO_MONITOR drops object_proxy_ from the classes that count their
 * objects, vm0 when ZCE_SUPPORT_LUAVM / PYVM / CCVM are all off and zvm::Machine has no
 * modules_, ssl0 when ZCE_SUPPORT_SSL is undefined and the zce_md5 / sha1 / sha256 contexts are
 * arrays instead of an EVP_MD_CTX pointer. A new option of that kind gets a field here.
 */
#if defined(ZCE_OBJECT_NO_MONITOR)
#    define ZCE_BUILD_ID_OM_ "om0"
#else
#    define ZCE_BUILD_ID_OM_ "om1"
#endif
#if ZCE_SUPPORT_LUAVM || ZCE_SUPPORT_PYVM || ZCE_SUPPORT_CCVM
#    define ZCE_BUILD_ID_VM_ "vm1"
#else
#    define ZCE_BUILD_ID_VM_ "vm0"
#endif
#if defined(ZCE_SUPPORT_SSL)
#    define ZCE_BUILD_ID_SSL_ "ssl1"
#else
#    define ZCE_BUILD_ID_SSL_ "ssl0"
#endif
#define ZCE_BUILD_ID_LIB_ "-" ZCE_BUILD_ID_OM_ "-" ZCE_BUILD_ID_VM_ "-" ZCE_BUILD_ID_SSL_

#if defined(_MSC_VER)
#    if defined(_DLL)
#        define ZCE_BUILD_ID_CRT_ "md"
#    else
#        define ZCE_BUILD_ID_CRT_ "mt"
#    endif
#    if defined(_DEBUG)
#        define ZCE_BUILD_ID_CFG_ "dbg"
#    else
#        define ZCE_BUILD_ID_CFG_ "rel"
#    endif
#    define ZCE_BUILD_ID                                  \
        "msvc-" ZCE_ABI_STR(_MSC_VER) "-idl" ZCE_ABI_STR( \
            _ITERATOR_DEBUG_LEVEL) "-" ZCE_BUILD_ID_CRT_ "-" ZCE_BUILD_ID_CFG_ ZCE_BUILD_ID_LIB_
#elif defined(_LIBCPP_VERSION)
#    define ZCE_BUILD_ID                                                               \
        "libcxx-" ZCE_ABI_STR(_LIBCPP_VERSION) "-abi" ZCE_ABI_STR(_LIBCPP_ABI_VERSION) \
            ZCE_BUILD_ID_LIB_
#elif defined(__GLIBCXX__)
#    if defined(_GLIBCXX_DEBUG)
#        define ZCE_BUILD_ID_CFG_ "dbg"
#    else
#        define ZCE_BUILD_ID_CFG_ "rel"
#    endif
#    define ZCE_BUILD_ID                                         \
        "gnu-" ZCE_ABI_STR(__GLIBCXX__) "-cxx11abi" ZCE_ABI_STR( \
            _GLIBCXX_USE_CXX11_ABI) "-" ZCE_BUILD_ID_CFG_ ZCE_BUILD_ID_LIB_
#else
#    error "zce_abi.h: unknown C++ standard library, give it a ZCE_BUILD_ID"
#endif

extern "C" {
/** @brief ZCE_ABI_VERSION as libzce itself was compiled with it. */
ZCE_API unsigned zce_abi_version(void);

/** @brief ZCE_BUILD_ID as libzce itself was compiled with it. */
ZCE_API const char* zce_build_id(void);

/**
 * @brief Whether a module compiled with @p abi_version and @p build_id may run with this libzce.
 *
 * @param reason Where to write what differs and both values, for the host to log; may be null.
 * @param reason_size Size of @p reason in bytes; the text is cut to fit and always terminated.
 * @return 0 when both match, with @p reason empty; ZCE_ERROR_VERSION otherwise, for instance
 *         "build id: module msvc-1951-idl2-md-dbg-om1-vm1-ssl1,
 *         libzce msvc-1951-idl0-md-rel-om1-vm1-ssl1".
 */
ZCE_API int zce_abi_check(unsigned abi_version, const char* build_id, char* reason,
                          size_t reason_size);
}
