#pragma once

#include <windows.h>
#include <KeyEvent.h>
#include <WeaselIPCData.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace sayit {

constexpr uint32_t kIpcProtocolVersion = 1;
constexpr uint32_t kMaxFrameBytes = 65536;
constexpr DWORD kPipeConnectWaitMs = 30;
constexpr DWORD kKeyRequestTimeoutMs = 60;
constexpr DWORD kControlRequestTimeoutMs = 80;
constexpr ULONGLONG kDisconnectCooldownMs = 1500;
constexpr ULONGLONG kFocusRetryCooldownMs = 200;

struct FocusInfo {
  uint64_t hwnd = 0;
  uint32_t pid = 0;
  uint32_t tid = 0;
  bool is_password = false;
  bool is_readonly = false;
  bool is_immersive = false;
};

struct SessionConfig {
  bool inline_preedit = true;
  bool enhanced_position = false;
};

struct KeyResponse {
  bool valid = false;
  bool eaten = false;
  std::wstring commit;
  weasel::Context context;
  weasel::Status status;
  SessionConfig config;
};

enum class PushOp {
  None = 0,
  SetComposition,
  CommitText,
  CancelComposition,
  UpdateStatus,
};

struct PushCommand {
  PushOp op = PushOp::None;
  uint64_t session_id = 0;
  std::wstring text;
  int32_t cursor = -1;
  weasel::Status status;
};

using PushCallback = std::function<void(const PushCommand&)>;

class IpcClient {
 public:
  IpcClient();
  ~IpcClient();

  IpcClient(const IpcClient&) = delete;
  IpcClient& operator=(const IpcClient&) = delete;

  void SetPushCallback(PushCallback cb);

  bool Connect(bool force_probe = false);
  void Disconnect();
  bool IsConnected() const;
  uint64_t SessionId() const;

  bool StartSession(const FocusInfo& focus);
  void EndSession();
  bool Echo();

  bool ProcessKeyEvent(const weasel::KeyEvent& key_event,
                       uint32_t vkey,
                       uint32_t scan_code,
                       bool is_key_up);
  bool CommitComposition();
  bool ClearComposition();
  bool SelectCandidateOnCurrentPage(size_t index);
  bool HighlightCandidateOnCurrentPage(size_t index);
  bool ChangePage(bool backward);
  void UpdateInputPosition(const RECT& rc,
                           uint64_t hwnd,
                           const std::wstring& before_caret = L"");
  bool FocusIn(const FocusInfo& focus);
  void FocusOut(uint64_t hwnd);
  bool SetMode(bool ascii_mode);

  bool ConsumeLastResponse(KeyResponse& out);
  SessionConfig GetConfig() const;
  weasel::Status GetStatus() const;

 private:
  struct PendingRequest {
    std::mutex mu;
    std::condition_variable cv;
    bool done = false;
    bool ok = false;
    int32_t code = 0;
    std::string raw_json;
  };

  bool EnsureConnected(bool allow_focus_probe = false);
  void ClosePipeUnlocked(HANDLE expected_pipe = INVALID_HANDLE_VALUE);
  void RecordFailure();
  void ReaderLoop(HANDLE pipe, HANDLE stop_event);
  bool WriteFrame(HANDLE pipe, const std::string& json_utf8, DWORD timeout_ms);
  bool ReadExact(HANDLE pipe,
                 HANDLE stop_event,
                 void* buf,
                 size_t len,
                 HANDLE read_event);
  bool Transact(const std::string& op,
                const std::string& payload_json,
                DWORD timeout_ms,
                std::string& response_json,
                bool require_session = true);
  bool SendFireAndForget(const std::string& op,
                         const std::string& payload_json,
                         DWORD timeout_ms);
  void HandleIncomingFrame(const std::string& frame_utf8);
  bool ParseKeyLikeResponse(const std::string& resp_json, KeyResponse& out);

  std::wstring pipe_name_;
  std::wstring app_name_;
  std::string arch_;

  mutable std::mutex conn_mu_;
  HANDLE pipe_ = INVALID_HANDLE_VALUE;
  HANDLE stop_event_ = NULL;
  std::thread reader_thread_;
  std::atomic<uint64_t> session_id_{0};
  std::atomic<uint32_t> next_req_id_{1};
  std::atomic<ULONGLONG> last_fail_tick_{0};

  std::mutex write_mu_;

  std::mutex pending_mu_;
  std::unordered_map<uint32_t, std::shared_ptr<PendingRequest>> pending_;

  std::mutex push_cb_mu_;
  PushCallback push_cb_;

  mutable std::mutex state_mu_;
  KeyResponse last_response_;
  SessionConfig config_;
  weasel::Status status_;
};

}  // namespace sayit
