#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace kano::process {

// Creation time is an opaque OS token; compare it only on the same OS/host.
// These fields do not establish user, peer, role or mutation authorization.
struct Identity {
    std::uint64_t pid = 0;
    std::uint64_t creation_time = 0;
    std::string executable;
};

struct SessionOptions {
    std::string executable;
    std::string working_dir;
    std::vector<std::string> arguments; // excludes executable
    // With inheritance, overrides replace keys and empty values remove them.
    // Without inheritance, these are exact values; empty values stay present.
    // Keys are case-insensitive on Windows and case-sensitive on POSIX.
    std::vector<std::pair<std::string, std::string>> environment;
    int startup_timeout_ms = 10000;
    int cleanup_timeout_ms = 5000;
    std::size_t stdout_max_bytes = 65536; // per operation, both must be positive
    std::size_t stderr_max_bytes = 65536;
    bool inherit_environment = true;
    // Windows contained Sessions and cleanup witnesses: disable extension
    // points at creation. Unsupported for other detached and POSIX launches.
    bool disable_extension_points = false;
    // Windows contained Sessions only. Limits committed memory across the Job.
    // Zero preserves the default with no Session-imposed commit limit.
    std::uint64_t max_job_commit_bytes = 0;
};

struct SessionResult {
    bool ok = false;
    bool running = false;
    bool cleanup_complete = false;
    int exit_code = -1;
    unsigned long system_error = 0;
    std::string message;
    std::string stdout_data;
    std::string stderr_data;
    bool stdout_truncated = false;
    bool stderr_truncated = false;
};

struct DetachedResult {
    bool ok = false;
    Identity identity;
    unsigned long system_error = 0;
    std::string message;
};

// Single-owner, single-thread API. No lifetime timeout. Explicit operation
// budgets are monotonic; kernel calls/scheduling can exceed a requested budget.
// Windows: child is suspended until a kill-on-close Job owns it. Child stdin,
// stdout and stderr are the only inherited handles. Owner death kills the Job
// through kernel last-close or an explicitly authorized cleanup witness.
// POSIX: executable is an absolute UTF-8 path; argv/cwd/environment pass as
// exact UTF-8 bytes through execve. A process group owns non-escaping children.
// Poll observes exit without reaping; Stop signals before reaping the root.
// The caller must retain normal SIGCHLD wait ownership for the Session.
class Session {
public:
    Session();
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    Session(Session&&) noexcept;
    Session& operator=(Session&&) noexcept;

    // Unconfirmed failed-launch cleanup is sticky: Stop/Close cannot later
    // claim completion without proof, and this Session cannot be reused.
    SessionResult Start(const SessionOptions& InOptions);
    // A partial/failed write is not retried internally; caller must stop or
    // recover its protocol. Cancellation has a separate cleanup budget; an
    // unconfirmed cancellation closes input and prevents successful cleanup.
    SessionResult Write(const std::string& InData, int InTimeoutMs);
    void CloseInput();
    // Returns bounded incremental raw bytes, draining both streams fairly.
    // A zero timeout performs one nonblocking drain; positive waits return
    // when output, EOF, process exit, or the operation deadline is observed.
    SessionResult Poll(int InTimeoutMs = 0);
    bool IsRunning() const;
    // Windows and running Darwin children have an observed exact identity.
    // A Darwin child that exits before observation may retain only its owned
    // PID (zero token, empty image). Other POSIX reports PID/requested executable
    // with creation_time=0; general identity queries cannot validate that token.
    Identity GetIdentity() const;
    // Immediately terminates only the owned Job/group and confirms its members,
    // root and capture writers have stopped within the cleanup budget.
    SessionResult Stop(int InTimeoutMs);
    SessionResult Close();

#ifdef _WIN32
    static constexpr std::size_t cleanup_witness_handle_count = 8;
    // Launches a witness outside this Session's Job and retains any ancestor
    // Job boundaries. Appends cleanup_witness_handle_count decimal handles to
    // the supplied arguments. Success requires the witness to authorize the
    // exact owner and worker before startup_timeout_ms expires.
    DetachedResult LaunchCleanupWitness(const SessionOptions& InOptions);
    // Consumes inherited handles in the witness process. InAuthorize receives
    // handle-derived owner and worker identities, in that order. True requires
    // verified cleanup of the original Job by the owner during normal Stop or
    // by the witness after exact owner exit. Interrupted Stop can leave proof
    // unavailable even when the witness succeeds in terminating the Job.
    static bool WaitForCleanupWitness(const std::vector<std::string>& InInheritedHandles,
        const std::function<bool(const Identity&, const Identity&)>& InAuthorize,
        int InCleanupTimeoutMs);
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> mImpl;
};

// No inherited handles or new per-launch owner Job. Survives immediate caller
// exit, while retaining any OS-imposed ancestor Job boundary. The detached
// executable must establish ownership of its own worker processes.
DetachedResult LaunchDetached(const SessionOptions& InOptions);
// Windows/Darwin only. A finite live observation; failure clears OutIdentity
// and means unavailable/ambiguous, not proven process absence. No argv fallback.
bool QueryIdentity(std::uint64_t InPid, Identity& OutIdentity, std::string& OutError);
Identity CurrentIdentity();
// False includes denied/unsupported/racing observations and is not absence proof.
bool IsAlive(const Identity& InIdentity);
// Read-only parent PID with exact child identity checked before/after snapshot.
bool QueryParent(const Identity& InIdentity, std::uint64_t& OutParent);

} // namespace kano::process
