#pragma once
// ***************************************************************
//  zce_process   version:  1.0   -  date:  2025/10/15
//  -------------------------------------------------------------
//  Yongming Wang(wangym@gmail.com)
//  -------------------------------------------------------------
//  This file is a part of project ZCE.
//  Copyright (C) 2025 - All Rights Reserved
// ***************************************************************
//
// ***************************************************************
#include <zce/zce_object.h>
#include <zce/zce_handler.h>
#include <zce/zdp_stream.h>
#include <zce/zdp_base_proto.h>
#include <zce/zvm.h>
#include <map>
#include <vector>
#include <functional>

namespace zce {
class Reactor;

namespace zdb {
class Database;
class Statement;
}  // namespace zdb

namespace zdp {
struct zdp_head;
}  // namespace zdp

}  // namespace zce

namespace zce {

enum PRECESS_MSGID {
    PROCESS_MBRD_LOGTEXT = 0x0000,
    PROCESS_MBRD_UPDATEVM = 0x0001,

    PROCESS_S2MQUEFYVM_REQ = 0x0040,
    PROCESS_S2MQUEFYVM_RES = 0x0041,
    PROCESS_S2MUPDATEVM_REQ = 0x0042,
    PROCESS_S2MUPDATEVM_RES = 0x0043,
    PROCESS_S2MHBEAT_REQ = 0x0044,
    PROCESS_S2MHBEAT_RES = 0x0045,
    PROCESS_S2MREGISTER_REQ = 0x0046,
    PROCESS_S2MREGISTER_RES = 0x0047,
    PROCESS_S2MUNREGISTER_REQ = 0x0048,
    PROCESS_S2MUNREGISTER_RES = 0x0049,

    PROCESS_M2SQUIT_REQ = 0x0080,
    PROCESS_M2SQUIT_RES = 0x0081,
    PROCESS_M2SHBEAT_REQ = 0x0082,
    PROCESS_M2SHBEAT_RES = 0x0083,
};

class SubProcessHost;

class ZCE_API Process : public zce::zdp::zdp_stream {
    // Closes the worker pipe of a Process it lets go of: stopSubProcess(), ~SubProcessHost().
    friend class SubProcessHost;
    struct Impl;
    Impl* pimpl_;

  public:
    struct ZCE_API ProcessInfo : public zdp_base::zvm_t {
        std::string exepath;
        unsigned int delayed;  // 延迟启动时间，单位秒
        unsigned int pid;
        zce_timestamp starttime;
        zce_timestamp endtime;
        zce::RefBlock dblock;
        std::string extra;
        int exitcode;
        unsigned int autoadd;  // 是否自动添加到数据库,例如从xml配置文件启动的子进程
    };

    using ExitCallback = std::function<void(int)>;

    Process(SubProcessHost* host, ProcessInfo info, bool debug = false,
            ExitCallback exit_cb = nullptr);

    ~Process();

    int startProcess();

    int upsert();

    int kill(int signum = 0);

    int pid() const;

    void setContextPtr(const zce::SmartPtr<zce::Object>& context_ptr);

    const zce::SmartPtr<zce::Object>& getContextPtr() const;

    /**
     * @brief The ProcessInfo itself, without synchronization.
     *
     * Meant for setting up a Process the host does not have yet: between
     * SubProcessHost::createSubProcess() and SubProcessHost::invoke(). Once the
     * host has the Process, its reactor thread and its task queue change these
     * fields (pid, vmstatus and the start and end times among them) under the
     * host's state lock, which a caller cannot take, so reading or writing through
     * this reference races them. Read with infoSnapshot() instead.
     *
     * SubProcessHost::HostContext::precheck_cb is the exception, and the one place
     * a hook is meant to use this: the host holds its state lock across that call,
     * so the hook reads and adjusts the instance's own fields through this
     * reference. It must not keep the reference after it returns.
     */
    const ProcessInfo& processInfo() const;

    /** @copydoc processInfo() const */
    ProcessInfo& processInfo();

    /**
     * @brief A copy of the ProcessInfo, taken under the host's state lock.
     *
     * Safe from any thread, the reactor thread and the host's callbacks included.
     * All fields are read at the same moment. The copy shares the content buffer
     * (dblock) rather than copying it.
     *
     * @return The fields as they were while the lock was held.
     */
    ProcessInfo infoSnapshot() const;

    bool isRunning() const;

    static bool isProcessExists(unsigned long process_id, const std::string& process_name);

    // override from IStream
    void on_open(bool passive, const zce_sockaddr_t& remote) override;

    void on_packet(const zce::zdp::zdp_head& head, const zce::RefBlock& dblock,
                   const zce::RefBlock& org_full, const zce::Any& ctx) override;

    void on_close() override;
};

class ZCE_API SubProcessHost : public ::zce::zvm::Machine {
    friend class Process;
    struct Impl;
    Impl* pimpl_;

  public:
    using ConnectCallback = std::function<void(const zce::SmartPtr<Process>&)>;
    using DisconnectCallback = std::function<void(const zce::SmartPtr<Process>&)>;
    using DataCallback = std::function<void(
        const zce::SmartPtr<Process>&, const zce::zdp::zdp_head&, zce::RefBlock, const zce::Any&)>;
    using ProcessPreCheckCallback = std::function<int(const zce::SmartPtr<zce::Process>&)>;

    struct HostContext {
        std::string metadb_path = "subvm.db";
        std::string table_name = "subvm0";
        bool debug_mode = false;
        // Asked before a managed worker is started, and before uploadVM() replaces an
        // instance's content. libzce's MANAGED_WORKER_LAUNCH.md (T-IN-1, T-IN-2, C-2) is the
        // contract; what matters at this declaration:
        //  - Two places ask, and only two. The start funnel (zce::Process::startProcess(), the
        //    one caller of the chain that owns the file's only uv_spawn()) asks before it
        //    decides between adopting a worker that is already running and spawning a new one,
        //    so every launch path goes through it. uploadVM(force_replace) asks once more
        //    before it stops the running worker, about the instance as it would be after the
        //    replacement, on a Process the host does not keep.
        //  - Three answers from the funnel. 0 lets the start go on. Below zero refuses this
        //    one start, and the answer itself leaves the instance and its row alone - the
        //    recoverable answer, for a condition that passes. Whether the start is asked about
        //    again depends on who asked for it. A start the host makes itself - recovering its
        //    instances in start(), a delayed start, a restart after a worker exits, the start
        //    restartVM or a force_replace upload leaves to the housekeeping tick, and a direct
        //    call to the public SubProcessHost::invoke() - is asked again at the next tick
        //    (about a second apart) and goes on once the answer is 0. A start an RPC asked for
        //    is not put in that retry: the RPC answers with the refusal. What else it takes
        //    back is its own, and only this much:
        //      - startVM puts back the restart entries and the stopped (run-once) state it
        //        changed, the row included, while the name is still that instance's.
        //      - uploadVM and newVM undo the instance they have just made, taking only what
        //        they created: its entry and row, the content file when the upload created
        //        it, the content version the upload wrote, and the instance directory when the
        //        upload created it and it is empty again. A content file of that name that was
        //        there before stays as the upload wrote it over: its old bytes are gone.
        //      - A Python test run (testPyEntry) is run-once, and is marked so before the hook
        //        is asked: run-once persisted in the row, its restart and delayed-start entries
        //        cleared, its restart backoff reset. A refusal leaves all of that as it is,
        //        which is also the state a finished test leaves.
        //    Above zero says the persisted record must not exist: the row is deleted and the
        //    host lets go of the instance. The content it holds stays. What goes with the row is
        //    only the host's own bookkeeping of it: the staged file of an upload that never
        //    finished (C-5) and its content versions (C-4), because the reclamations that would
        //    otherwise reach them walk the rows. An instance an RPC has just made is undone by
        //    that RPC as well, as above. A record whose name another instance has taken since
        //    its start was asked for - the host lets go of its state lock between the two -
        //    takes nothing keyed by the name with it: the row and the files under that name
        //    are the other instance's, and they stay.
        //  - The replacement query has two answers: 0 lets the replacement go on, and any
        //    other refuses that one replacement and changes nothing - the instance keeps its
        //    content, its worker and its row, and the upload has to be made again.
        //  - Not asked about an externally registered process (autoadd >= 2), which the host
        //    monitors rather than starts, or about an instance whose Process::isRunning() is
        //    true, which means its worker's IPC is connected to this host. A worker whose pid
        //    is alive but that has not connected to this host yet - the one a restarted host
        //    is about to adopt - is asked about like any other: asking before the branch
        //    between adopting and spawning is what C-2 is for. Nor is the funnel's question
        //    asked about an instance whose row names a content version the host could not put
        //    in place, or whose versions it could not read (C-4): every start of it is refused
        //    with ZCE_ERROR_WRITE before the hook is asked, since no answer could make a worker
        //    on that file safe. That lasts until a later force_replace upload has finished its
        //    publish, or until the next host's start() finds the row's versions in place,
        //    publishing first if they are not: a block a failed read put on an instance whose
        //    versions were in place all along is lifted that way with nothing published. The
        //    replacement query is asked about it as usual.
        //  - Asked with the host's state lock held, at both places and whatever the thread.
        //    That is what a hook can rely on: the two are serialized, so a hook is never asked
        //    by two threads at once, and the ProcessInfo it is handed cannot be read or written
        //    by another thread while it has it. The thread itself is not: the funnel asks on
        //    the reactor thread while the reactor runs and on the thread that asked for the
        //    start when it does not, and the replacement query asks on the host's queue. The
        //    hook may call back into the host on the thread that asked it, because that lock
        //    is recursive; it must not wait for another thread to work on this host, which
        //    deadlocks; and it must not block for long, because that lock is the one every RPC
        //    and every housekeeping tick needs. A hook with an expensive question - a licence
        //    server among them - caches its own answer.
        ProcessPreCheckCallback precheck_cb = nullptr;
        ConnectCallback connect_cb = nullptr;
        DisconnectCallback disconnect_cb = nullptr;
        DataCallback data_cb = nullptr;
        std::string vmname = "VMHost";
        std::string vmaddr = "0.0.0.0";
        unsigned short vmport = (unsigned short)~0;
        unsigned short stormport = (unsigned short)~0;
        std::string host_dir = ".";
        std::string host_topic;
        zce_uint32 version = 0x00040000u;
        // The processes start() creates and keeps running, saved as autoadd rows in the
        // instance table; a later entry replaces an earlier one with the same vmname. A host
        // booted through VirtualMachineStub::boot() runs start() on a Scheduler worker straight
        // away, so a list known up front belongs here rather than in addAutoCreateProcess()
        // calls made after the boot.
        std::vector<zdp_base::zvm_t> auto_create_processes;
        // Whether this host can start workers of a vmtype (HostVM: whether a module provides it,
        // ymwang78/HostVM#44). newVM() and uploadVM() refuse a vmtype it returns < 0 for, with
        // that error, before anything is written. Null: every vmtype is accepted.
        std::function<int(const std::string& vmtype)> vmtype_check_cb = nullptr;
        // listVM()'s protocol bit 1, host-managed Python projects (py_project.ptl): whether this
        // host runs py workers. HostVM clears it when no module provides vmtype py.
        bool python_projects = true;
        // Instance vmtypes always treated as protected host services (e.g. "KeelAgent"), in
        // addition to any instance whose zvm_t::vmstatus has ZVM_STATUS_PROTECTED_SERVICE set.
        // Remote deleteVM, renameVM, stopVM, restartVM, uploadVM(force_replace), and remote
        // creation (newVM/uploadVM) of protected service vmtypes are refused with
        // zdp_base::ZDP_ERRO_BADPRIV.
        std::vector<std::string> protected_service_vmtypes = {"KeelAgent"};
    };

    SubProcessHost(const zce::SmartPtr<zce::zvm::VirtualMachineStub>& stub_ptr,
                   const zce::SmartPtr<zce::Reactor>& reactor_ptr, HostContext context);

    ~SubProcessHost() noexcept override;

    // Adds to HostContext::auto_create_processes. Only an entry added before start() runs
    // counts; start() then drops the autoadd rows of every vmname not on the list. Afterwards
    // the list is final and this returns ZCE_ERROR_INVALID.
    int addAutoCreateProcess(const zdp_base::zvm_t& process_info);

    const zce::SmartPtr<zce::Reactor>& reactor_ptr() const noexcept;

    const HostContext& context() const noexcept;

    void checkDelayedStart();

    zce::SmartPtr<Process> createSubProcess(zdp_base::zvm_t process_info, bool debug_mode,
                                            zce::RefBlock content);

    int invoke(const zce::SmartPtr<Process>& subprocess_ptr);

    int stopSubProcess(const std::string& name);

    int querySubProcess(const std::string& name, zce::SmartPtr<Process>& subprocess_ptr);

    /**
     * @brief The host's processes, copied under its state lock.
     *
     * Safe from any thread. Each entry holds its Process, so it stays valid while the
     * caller goes through the list even if the host drops it meanwhile (an external
     * process that unregisters, or stopSubProcess()). Read each one's fields with
     * Process::infoSnapshot().
     *
     * @return One Process per instance, ordered by vmname.
     */
    std::vector<zce::SmartPtr<Process>> allSubProcesses() const;

    /**
     * @deprecated Use allSubProcesses(). This returns the host's own map, which its
     * reactor thread and its task queue insert into and erase from while the caller
     * goes through it.
     */
    [[deprecated("races the host's reactor thread and task queue; use allSubProcesses()")]]
    const std::map<std::string, zce::SmartPtr<Process>>& queryAllSubProcess() const;

    virtual int start() override;

    virtual void stop() override;

    virtual int call_dblock(zce_int64 objid, const std::string& method, zce::RefBlock& dblock,
                            int mstimetout,
                            const zce::zvm::VirtualMachineStub::response_cb& response) override;

    virtual int call_dblock_from_remote(
        zce_int64 objid, const std::string& method, zce::RefBlock& dblock,
        const zce::SmartPtr<zce::zvm::RpcStream>& stream_ptr,
        const zce::zvm::VirtualMachineStub::response_cb& response) override;
};

class SubProcess : virtual public Object {
    struct Impl;
    Impl* pimpl_;

  public:
    using ConnectCallback = std::function<void(zce::SmartPtr<SubProcess>)>;
    using DisconnectCallback = std::function<void(zce::SmartPtr<SubProcess>)>;
    using DataCallback = std::function<void(zce::SmartPtr<SubProcess>, const zce::zdp::zdp_head&,
                                            zce::RefBlock, const zce::Any&)>;

    explicit SubProcess(const SmartPtr<Reactor>& reactor);

    ~SubProcess() override;

    int connectProcess(const std::string& pipe_id, SmartPtr<IStream> process_istream);

    int connectProcess(const std::string& pipe_id, ConnectCallback connect_cb,
                       DisconnectCallback disconnect, DataCallback data_cb);

    void close();

    SmartPtr<IStream> getStreamPtr();
};

}  // namespace zce
