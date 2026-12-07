#include <SayItIPC.h>
#include <WeaselUtility.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <variant>
#include <vector>

namespace sayit {
namespace {

std::string WideToUtf8(const std::wstring& w) {
  if (w.empty())
    return {};
  int len = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                nullptr, 0, nullptr, nullptr);
  if (len <= 0)
    return {};
  std::string out(static_cast<size_t>(len), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                      out.data(), len, nullptr, nullptr);
  return out;
}

std::wstring Utf8ToWide(const std::string& s) {
  if (s.empty())
    return {};
  int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                nullptr, 0);
  if (len <= 0)
    return {};
  std::wstring out(static_cast<size_t>(len), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                      out.data(), len);
  return out;
}

std::string JsonEscape(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  out.push_back('"');
  for (unsigned char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
  return out;
}

// Minimal self-contained JSON value & parser for sayit-ime-ipc v1.
struct JsonValue {
  using Object = std::unordered_map<std::string, JsonValue>;
  using Array = std::vector<JsonValue>;
  std::variant<std::nullptr_t, bool, int64_t, double, std::string, Array, Object>
      data = nullptr;

  bool is_object() const { return std::holds_alternative<Object>(data); }
  bool is_array() const { return std::holds_alternative<Array>(data); }
  bool is_string() const { return std::holds_alternative<std::string>(data); }
  bool is_bool() const { return std::holds_alternative<bool>(data); }
  bool is_int() const { return std::holds_alternative<int64_t>(data); }

  const JsonValue* get(const std::string& key) const {
    if (!is_object())
      return nullptr;
    const auto& obj = std::get<Object>(data);
    auto it = obj.find(key);
    return it == obj.end() ? nullptr : &it->second;
  }

  std::string str_or(const std::string& key, const std::string& def = "") const {
    const auto* v = get(key);
    if (v && v->is_string())
      return std::get<std::string>(v->data);
    return def;
  }

  bool bool_or(const std::string& key, bool def = false) const {
    const auto* v = get(key);
    if (v && v->is_bool())
      return std::get<bool>(v->data);
    return def;
  }

  int64_t int_or(const std::string& key, int64_t def = 0) const {
    const auto* v = get(key);
    if (!v)
      return def;
    if (v->is_int())
      return std::get<int64_t>(v->data);
    if (std::holds_alternative<double>(v->data))
      return static_cast<int64_t>(std::get<double>(v->data));
    return def;
  }
};

class JsonParser {
 public:
  explicit JsonParser(const std::string& src) : s_(src), pos_(0) {}

  bool Parse(JsonValue& out) {
    SkipWs();
    if (!ParseValue(out, 0))
      return false;
    SkipWs();
    return pos_ == s_.size();
  }

 private:
  static constexpr int kMaxDepth = 16;

  void SkipWs() {
    while (pos_ < s_.size()) {
      char c = s_[pos_];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        ++pos_;
      else
        break;
    }
  }

  bool ParseValue(JsonValue& out, int depth) {
    if (depth > kMaxDepth || pos_ >= s_.size())
      return false;
    SkipWs();
    if (pos_ >= s_.size())
      return false;
    char c = s_[pos_];
    if (c == '{')
      return ParseObject(out, depth + 1);
    if (c == '[')
      return ParseArray(out, depth + 1);
    if (c == '"') {
      std::string str;
      if (!ParseString(str))
        return false;
      out.data = std::move(str);
      return true;
    }
    if (c == 't') {
      if (s_.compare(pos_, 4, "true") == 0) {
        pos_ += 4;
        out.data = true;
        return true;
      }
      return false;
    }
    if (c == 'f') {
      if (s_.compare(pos_, 5, "false") == 0) {
        pos_ += 5;
        out.data = false;
        return true;
      }
      return false;
    }
    if (c == 'n') {
      if (s_.compare(pos_, 4, "null") == 0) {
        pos_ += 4;
        out.data = nullptr;
        return true;
      }
      return false;
    }
    if (c == '-' || (c >= '0' && c <= '9'))
      return ParseNumber(out);
    return false;
  }

  bool ParseObject(JsonValue& out, int depth) {
    ++pos_;  // '{'
    JsonValue::Object obj;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      out.data = std::move(obj);
      return true;
    }
    while (pos_ < s_.size()) {
      SkipWs();
      std::string key;
      if (!ParseString(key))
        return false;
      SkipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':')
        return false;
      ++pos_;
      JsonValue val;
      if (!ParseValue(val, depth))
        return false;
      obj[std::move(key)] = std::move(val);
      SkipWs();
      if (pos_ >= s_.size())
        return false;
      if (s_[pos_] == '}') {
        ++pos_;
        out.data = std::move(obj);
        return true;
      }
      if (s_[pos_] != ',')
        return false;
      ++pos_;
    }
    return false;
  }

  bool ParseArray(JsonValue& out, int depth) {
    ++pos_;  // '['
    JsonValue::Array arr;
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      out.data = std::move(arr);
      return true;
    }
    while (pos_ < s_.size()) {
      JsonValue val;
      if (!ParseValue(val, depth))
        return false;
      arr.push_back(std::move(val));
      SkipWs();
      if (pos_ >= s_.size())
        return false;
      if (s_[pos_] == ']') {
        ++pos_;
        out.data = std::move(arr);
        return true;
      }
      if (s_[pos_] != ',')
        return false;
      ++pos_;
    }
    return false;
  }

  static void AppendUtf8CodePoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7F) {
      out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
      out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
      out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
      out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }

  bool ParseHex4(uint16_t& out) {
    if (pos_ + 4 > s_.size())
      return false;
    uint16_t v = 0;
    for (int i = 0; i < 4; ++i) {
      char c = s_[pos_++];
      v <<= 4;
      if (c >= '0' && c <= '9')
        v |= static_cast<uint16_t>(c - '0');
      else if (c >= 'a' && c <= 'f')
        v |= static_cast<uint16_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F')
        v |= static_cast<uint16_t>(c - 'A' + 10);
      else
        return false;
    }
    out = v;
    return true;
  }

  bool ParseString(std::string& out) {
    if (pos_ >= s_.size() || s_[pos_] != '"')
      return false;
    ++pos_;
    out.clear();
    while (pos_ < s_.size()) {
      char c = s_[pos_++];
      if (c == '"')
        return true;
      if (c == '\\') {
        if (pos_ >= s_.size())
          return false;
        char e = s_[pos_++];
        switch (e) {
          case '"':
            out.push_back('"');
            break;
          case '\\':
            out.push_back('\\');
            break;
          case '/':
            out.push_back('/');
            break;
          case 'b':
            out.push_back('\b');
            break;
          case 'f':
            out.push_back('\f');
            break;
          case 'n':
            out.push_back('\n');
            break;
          case 'r':
            out.push_back('\r');
            break;
          case 't':
            out.push_back('\t');
            break;
          case 'u': {
            uint16_t hi = 0;
            if (!ParseHex4(hi))
              return false;
            uint32_t cp = hi;
            if (hi >= 0xD800 && hi <= 0xDBFF) {
              if (pos_ + 2 <= s_.size() && s_[pos_] == '\\' &&
                  s_[pos_ + 1] == 'u') {
                pos_ += 2;
                uint16_t lo = 0;
                if (!ParseHex4(lo))
                  return false;
                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                  cp = 0x10000 +
                       ((static_cast<uint32_t>(hi - 0xD800) << 10) |
                        static_cast<uint32_t>(lo - 0xDC00));
                }
              }
            }
            AppendUtf8CodePoint(out, cp);
            break;
          }
          default:
            return false;
        }
      } else {
        out.push_back(c);
      }
    }
    return false;
  }

  bool ParseNumber(JsonValue& out) {
    size_t start = pos_;
    if (s_[pos_] == '-')
      ++pos_;
    if (pos_ >= s_.size() || s_[pos_] < '0' || s_[pos_] > '9')
      return false;
    while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9')
      ++pos_;
    bool is_float = false;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      is_float = true;
      ++pos_;
      while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9')
        ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      is_float = true;
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-'))
        ++pos_;
      while (pos_ < s_.size() && s_[pos_] >= '0' && s_[pos_] <= '9')
        ++pos_;
    }
    std::string token = s_.substr(start, pos_ - start);
    try {
      if (is_float) {
        out.data = std::stod(token);
      } else {
        out.data = static_cast<int64_t>(std::stoll(token));
      }
    } catch (...) {
      return false;
    }
    return true;
  }

  const std::string& s_;
  size_t pos_;
};

void ParseStatusObject(const JsonValue* obj, weasel::Status& status) {
  if (!obj || !obj->is_object())
    return;
  status.ascii_mode = obj->bool_or("ascii_mode", status.ascii_mode);
  status.composing = obj->bool_or("composing", status.composing);
  status.disabled = obj->bool_or("disabled", status.disabled);
  status.full_shape = obj->bool_or("full_shape", status.full_shape);
  if (obj->get("schema_id"))
    status.schema_id = Utf8ToWide(obj->str_or("schema_id"));
  if (obj->get("schema_name"))
    status.schema_name = Utf8ToWide(obj->str_or("schema_name"));
}

void ParseConfigObject(const JsonValue* obj, SessionConfig& cfg) {
  if (!obj || !obj->is_object())
    return;
  cfg.inline_preedit = obj->bool_or("inline_preedit", cfg.inline_preedit);
  cfg.enhanced_position =
      obj->bool_or("enhanced_position", cfg.enhanced_position);
}

std::wstring GetCurrentAppName() {
  WCHAR exe_path[MAX_PATH] = {0};
  DWORD len = GetModuleFileNameW(NULL, exe_path, MAX_PATH);
  if (len == 0)
    return L"unknown.exe";
  std::wstring path(exe_path, len);
  size_t pos = path.find_last_of(L"\\/");
  std::wstring name = (pos == std::wstring::npos) ? path : path.substr(pos + 1);
  std::transform(name.begin(), name.end(), name.begin(), ::towlower);
  return name;
}

}  // namespace

IpcClient::IpcClient()
    : pipe_name_(get_sayit_pipe_name()),
      app_name_(GetCurrentAppName()),
#if defined(_M_X64) || defined(__x86_64__)
      arch_("x64")
#elif defined(_M_ARM64)
      arch_("arm64")
#else
      arch_("x86")
#endif
{
}

IpcClient::~IpcClient() {
  Disconnect();
}

void IpcClient::SetPushCallback(PushCallback cb) {
  std::lock_guard<std::mutex> lock(push_cb_mu_);
  push_cb_ = std::move(cb);
}

bool IpcClient::IsConnected() const {
  std::lock_guard<std::mutex> lock(conn_mu_);
  return pipe_ != INVALID_HANDLE_VALUE;
}

uint64_t IpcClient::SessionId() const {
  return session_id_.load(std::memory_order_acquire);
}

void IpcClient::RecordFailure() {
  last_fail_tick_.store(GetTickCount64(), std::memory_order_release);
}

bool IpcClient::EnsureConnected(bool allow_focus_probe) {
  {
    std::lock_guard<std::mutex> lock(conn_mu_);
    if (pipe_ != INVALID_HANDLE_VALUE)
      return true;
  }

  ULONGLONG last_fail = last_fail_tick_.load(std::memory_order_acquire);
  if (last_fail != 0) {
    ULONGLONG now = GetTickCount64();
    ULONGLONG cooldown =
        allow_focus_probe ? kFocusRetryCooldownMs : kDisconnectCooldownMs;
    if (now >= last_fail && (now - last_fail) < cooldown) {
      return false;
    }
  }

  return Connect(allow_focus_probe);
}

bool IpcClient::Connect(bool force_probe) {
  std::lock_guard<std::mutex> lock(conn_mu_);
  if (pipe_ != INVALID_HANDLE_VALUE)
    return true;

  if (!force_probe) {
    ULONGLONG last_fail = last_fail_tick_.load(std::memory_order_acquire);
    if (last_fail != 0) {
      ULONGLONG now = GetTickCount64();
      if (now >= last_fail && (now - last_fail) < kDisconnectCooldownMs) {
        return false;
      }
    }
  }

  auto try_open = [&]() -> HANDLE {
    // Request explicit client read/write/attribute rights (0x0012019B) instead of
    // GENERIC_WRITE, because GENERIC_WRITE expands to include
    // FILE_CREATE_PIPE_INSTANCE (0x0004) which is intentionally withheld from
    // AppContainer (AC) clients on the server pipe DACL.
    constexpr DWORD kPipeClientAccess =
        FILE_READ_DATA | FILE_WRITE_DATA | FILE_READ_ATTRIBUTES |
        FILE_WRITE_ATTRIBUTES | FILE_READ_EA | FILE_WRITE_EA |
        SYNCHRONIZE | READ_CONTROL;
    return CreateFileW(
        pipe_name_.c_str(), kPipeClientAccess, 0, NULL, OPEN_EXISTING,
        FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION,
        NULL);
  };

  HANDLE h = try_open();
  if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_PIPE_BUSY) {
    if (WaitNamedPipeW(pipe_name_.c_str(), kPipeConnectWaitMs)) {
      h = try_open();
    }
  }

  if (h == INVALID_HANDLE_VALUE) {
    RecordFailure();
    return false;
  }

  DWORD mode = PIPE_READMODE_BYTE;
  SetNamedPipeHandleState(h, &mode, NULL, NULL);

  HANDLE stop_ev = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (stop_ev == NULL) {
    CloseHandle(h);
    RecordFailure();
    return false;
  }

  pipe_ = h;
  stop_event_ = stop_ev;
  last_fail_tick_.store(0, std::memory_order_release);
  reader_thread_ = std::thread(&IpcClient::ReaderLoop, this, h, stop_ev);
  return true;
}

void IpcClient::ClosePipeUnlocked(HANDLE expected_pipe) {
  HANDLE h = INVALID_HANDLE_VALUE;
  HANDLE stop_ev = NULL;
  std::thread th;

  {
    std::lock_guard<std::mutex> lock(conn_mu_);
    if (expected_pipe != INVALID_HANDLE_VALUE && pipe_ != expected_pipe) {
      return;
    }
    h = pipe_;
    stop_ev = stop_event_;
    pipe_ = INVALID_HANDLE_VALUE;
    stop_event_ = NULL;
    session_id_.store(0, std::memory_order_release);
    th = std::move(reader_thread_);
  }

  if (stop_ev != NULL) {
    SetEvent(stop_ev);
  }
  if (h != INVALID_HANDLE_VALUE) {
    CancelIoEx(h, NULL);
  }

  // Fail all in-flight synchronous requests immediately.
  {
    std::lock_guard<std::mutex> plock(pending_mu_);
    for (auto& kv : pending_) {
      auto& req = kv.second;
      std::lock_guard<std::mutex> rlock(req->mu);
      req->done = true;
      req->ok = false;
      req->cv.notify_all();
    }
    pending_.clear();
  }

  if (th.joinable()) {
    if (th.get_id() == std::this_thread::get_id()) {
      th.detach();
    } else {
      th.join();
    }
  }

  if (h != INVALID_HANDLE_VALUE) {
    std::lock_guard<std::mutex> wlock(write_mu_);
    CloseHandle(h);
  }
  if (stop_ev != NULL) {
    CloseHandle(stop_ev);
  }
}

void IpcClient::Disconnect() {
  if (session_id_.load(std::memory_order_acquire) != 0 && IsConnected()) {
    EndSession();
  }
  ClosePipeUnlocked();
}

bool IpcClient::ReadExact(HANDLE pipe,
                          HANDLE stop_event,
                          void* buf,
                          size_t len,
                          HANDLE read_event) {
  uint8_t* ptr = static_cast<uint8_t*>(buf);
  size_t total = 0;
  while (total < len) {
    ResetEvent(read_event);
    OVERLAPPED ov{};
    ov.hEvent = read_event;
    DWORD got = 0;
    BOOL ok = ReadFile(pipe, ptr + total, static_cast<DWORD>(len - total), &got,
                       &ov);
    if (!ok) {
      DWORD err = GetLastError();
      if (err != ERROR_IO_PENDING) {
        return false;
      }
      HANDLE handles[2] = {read_event, stop_event};
      DWORD wait = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
      if (wait != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &ov);
        return false;
      }
      if (!GetOverlappedResult(pipe, &ov, &got, FALSE)) {
        return false;
      }
    }
    if (got == 0) {
      return false;
    }
    total += got;
  }
  return true;
}

void IpcClient::ReaderLoop(HANDLE pipe, HANDLE stop_event) {
  HANDLE read_event = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (read_event == NULL) {
    return;
  }

  while (true) {
    uint8_t header[4] = {0};
    if (!ReadExact(pipe, stop_event, header, 4, read_event)) {
      break;
    }
    uint32_t frame_len = static_cast<uint32_t>(header[0]) |
                         (static_cast<uint32_t>(header[1]) << 8) |
                         (static_cast<uint32_t>(header[2]) << 16) |
                         (static_cast<uint32_t>(header[3]) << 24);
    if (frame_len == 0 || frame_len > kMaxFrameBytes) {
      break;
    }
    std::string payload(frame_len, '\0');
    if (!ReadExact(pipe, stop_event, payload.data(), frame_len, read_event)) {
      break;
    }
    HandleIncomingFrame(payload);
  }

  CloseHandle(read_event);

  // If connection broke unexpectedly (stop_event not signaled), mark failure
  // and wake pending callers.
  if (WaitForSingleObject(stop_event, 0) != WAIT_OBJECT_0) {
    RecordFailure();
    ClosePipeUnlocked(pipe);
  }
}

void IpcClient::HandleIncomingFrame(const std::string& frame_utf8) {
  JsonValue root;
  JsonParser parser(frame_utf8);
  if (!parser.Parse(root) || !root.is_object()) {
    return;
  }

  std::string kind = root.str_or("kind");
  if (kind == "resp") {
    uint32_t id = static_cast<uint32_t>(root.int_or("id", 0));
    std::shared_ptr<PendingRequest> req;
    {
      std::lock_guard<std::mutex> lock(pending_mu_);
      auto it = pending_.find(id);
      if (it != pending_.end()) {
        req = it->second;
        pending_.erase(it);
      }
    }
    if (req) {
      std::lock_guard<std::mutex> rlock(req->mu);
      req->ok = root.bool_or("ok", false);
      req->code = static_cast<int32_t>(root.int_or("code", 0));
      req->raw_json = frame_utf8;
      req->done = true;
      req->cv.notify_all();
    }
  } else if (kind == "push") {
    PushCommand cmd;
    cmd.session_id = static_cast<uint64_t>(root.int_or("session_id", 0));
    std::string op = root.str_or("op");
    const JsonValue* payload = root.get("payload");
    if (op == "set_composition") {
      cmd.op = PushOp::SetComposition;
      if (payload) {
        cmd.text = Utf8ToWide(payload->str_or("text"));
        cmd.cursor = static_cast<int32_t>(payload->int_or("cursor", -1));
      }
    } else if (op == "commit_text") {
      cmd.op = PushOp::CommitText;
      if (payload) {
        cmd.text = Utf8ToWide(payload->str_or("text"));
      }
    } else if (op == "cancel_composition") {
      cmd.op = PushOp::CancelComposition;
    } else if (op == "update_status") {
      cmd.op = PushOp::UpdateStatus;
      {
        std::lock_guard<std::mutex> slock(state_mu_);
        cmd.status = status_;
        ParseStatusObject(payload, cmd.status);
        status_ = cmd.status;
      }
    }
    if (cmd.op != PushOp::None) {
      PushCallback cb;
      {
        std::lock_guard<std::mutex> lock(push_cb_mu_);
        cb = push_cb_;
      }
      if (cb) {
        cb(cmd);
      }
    }
  }
}

bool IpcClient::WriteFrame(HANDLE pipe,
                           const std::string& json_utf8,
                           DWORD timeout_ms) {
  if (json_utf8.empty() || json_utf8.size() > kMaxFrameBytes)
    return false;

  std::vector<uint8_t> buf(4 + json_utf8.size());
  uint32_t len = static_cast<uint32_t>(json_utf8.size());
  buf[0] = static_cast<uint8_t>(len & 0xFF);
  buf[1] = static_cast<uint8_t>((len >> 8) & 0xFF);
  buf[2] = static_cast<uint8_t>((len >> 16) & 0xFF);
  buf[3] = static_cast<uint8_t>((len >> 24) & 0xFF);
  std::memcpy(buf.data() + 4, json_utf8.data(), json_utf8.size());

  std::lock_guard<std::mutex> wlock(write_mu_);
  HANDLE ev = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (ev == NULL)
    return false;

  size_t written_total = 0;
  bool ok_all = true;
  while (written_total < buf.size()) {
    ResetEvent(ev);
    OVERLAPPED ov{};
    ov.hEvent = ev;
    DWORD written = 0;
    BOOL ok = WriteFile(pipe, buf.data() + written_total,
                        static_cast<DWORD>(buf.size() - written_total),
                        &written, &ov);
    if (!ok) {
      DWORD err = GetLastError();
      if (err != ERROR_IO_PENDING) {
        ok_all = false;
        break;
      }
      DWORD wait = WaitForSingleObject(ev, timeout_ms);
      if (wait != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &ov);
        ok_all = false;
        break;
      }
      if (!GetOverlappedResult(pipe, &ov, &written, FALSE)) {
        ok_all = false;
        break;
      }
    }
    if (written == 0) {
      ok_all = false;
      break;
    }
    written_total += written;
  }

  CloseHandle(ev);
  return ok_all;
}

bool IpcClient::Transact(const std::string& op,
                         const std::string& payload_json,
                         DWORD timeout_ms,
                         std::string& response_json,
                         bool require_session) {
  uint64_t sid = session_id_.load(std::memory_order_acquire);
  if (require_session && sid == 0)
    return false;

  HANDLE pipe_handle = INVALID_HANDLE_VALUE;
  {
    std::lock_guard<std::mutex> lock(conn_mu_);
    pipe_handle = pipe_;
  }
  if (pipe_handle == INVALID_HANDLE_VALUE)
    return false;

  uint32_t req_id = next_req_id_.fetch_add(1, std::memory_order_relaxed);
  auto pending = std::make_shared<PendingRequest>();
  {
    std::lock_guard<std::mutex> lock(pending_mu_);
    pending_[req_id] = pending;
  }

  std::ostringstream oss;
  oss << "{\"v\":" << kIpcProtocolVersion << ",\"kind\":\"req\",\"id\":"
      << req_id << ",\"session_id\":" << sid << ",\"op\":" << JsonEscape(op)
      << ",\"payload\":" << payload_json << "}";

  if (!WriteFrame(pipe_handle, oss.str(), timeout_ms)) {
    {
      std::lock_guard<std::mutex> lock(pending_mu_);
      pending_.erase(req_id);
    }
    RecordFailure();
    ClosePipeUnlocked(pipe_handle);
    return false;
  }

  std::unique_lock<std::mutex> rlock(pending->mu);
  bool finished = pending->cv.wait_for(
      rlock, std::chrono::milliseconds(timeout_ms),
      [&]() { return pending->done; });

  if (!finished) {
    rlock.unlock();
    {
      std::lock_guard<std::mutex> lock(pending_mu_);
      pending_.erase(req_id);
    }
    RecordFailure();
    ClosePipeUnlocked(pipe_handle);
    return false;
  }

  if (!pending->ok) {
    return false;
  }
  response_json = std::move(pending->raw_json);
  return true;
}

bool IpcClient::SendFireAndForget(const std::string& op,
                                  const std::string& payload_json,
                                  DWORD timeout_ms) {
  std::string ignored;
  return Transact(op, payload_json, timeout_ms, ignored, true);
}

bool IpcClient::StartSession(const FocusInfo& focus) {
  if (!EnsureConnected(true))
    return false;

  std::ostringstream payload;
  payload << "{\"app_name\":" << JsonEscape(WideToUtf8(app_name_))
          << ",\"pid\":" << focus.pid << ",\"tid\":" << focus.tid
          << ",\"hwnd\":" << focus.hwnd
          << ",\"is_immersive\":" << (focus.is_immersive ? "true" : "false")
          << ",\"is_password\":" << (focus.is_password ? "true" : "false")
          << ",\"arch\":" << JsonEscape(arch_) << "}";

  std::string resp;
  if (!Transact("start_session", payload.str(), kControlRequestTimeoutMs, resp,
                false)) {
    return false;
  }

  JsonValue root;
  JsonParser parser(resp);
  if (!parser.Parse(root) || !root.bool_or("ok", false))
    return false;

  const JsonValue* data = root.get("data");
  if (!data || !data->is_object())
    return false;

  uint64_t sid = static_cast<uint64_t>(data->int_or("session_id", 0));
  if (sid == 0)
    return false;

  session_id_.store(sid, std::memory_order_release);

  {
    std::lock_guard<std::mutex> slock(state_mu_);
    ParseStatusObject(data->get("status"), status_);
    ParseConfigObject(data->get("config"), config_);
  }
  return true;
}

void IpcClient::EndSession() {
  uint64_t sid = session_id_.load(std::memory_order_acquire);
  if (sid == 0)
    return;
  SendFireAndForget("end_session", "{}", kControlRequestTimeoutMs);
  session_id_.store(0, std::memory_order_release);
}

bool IpcClient::Echo() {
  if (session_id_.load(std::memory_order_acquire) == 0 || !IsConnected())
    return false;

  std::string resp;
  if (!Transact("echo", "{}", kControlRequestTimeoutMs, resp, true)) {
    return false;
  }

  JsonValue root;
  JsonParser parser(resp);
  if (!parser.Parse(root) || !root.bool_or("ok", false))
    return false;
  const JsonValue* data = root.get("data");
  if (!data)
    return false;
  if (!data->bool_or("enabled", true))
    return false;
  return static_cast<uint64_t>(data->int_or("session_id", 0)) ==
         session_id_.load(std::memory_order_acquire);
}

bool IpcClient::ParseKeyLikeResponse(const std::string& resp_json,
                                     KeyResponse& out) {
  JsonValue root;
  JsonParser parser(resp_json);
  if (!parser.Parse(root) || !root.bool_or("ok", false))
    return false;

  const JsonValue* data = root.get("data");
  if (!data || !data->is_object())
    return false;

  out.valid = true;
  out.eaten = data->bool_or("eaten", false);
  out.commit = Utf8ToWide(data->str_or("commit"));

  std::wstring preedit_str = Utf8ToWide(data->str_or("preedit"));
  int32_t cursor = static_cast<int32_t>(data->int_or("cursor", -1));
  out.context.clear();
  out.context.preedit.str = preedit_str;
  if (!preedit_str.empty()) {
    weasel::TextAttribute attr;
    attr.type = weasel::HIGHLIGHTED;
    attr.range.start = 0;
    attr.range.end = static_cast<int>(preedit_str.size());
    attr.range.cursor = cursor;
    out.context.preedit.attributes.push_back(attr);
  }

  out.context.cinfo.currentPage =
      static_cast<int>(data->int_or("page", 0));
  out.context.cinfo.highlighted =
      static_cast<int>(data->int_or("highlighted", 0));
  out.context.cinfo.is_last_page = data->bool_or("is_last_page", true);
  if (const JsonValue* cands = data->get("candidates");
      cands && cands->is_array()) {
    const auto& arr = std::get<JsonValue::Array>(cands->data);
    for (size_t i = 0; i < arr.size(); ++i) {
      const auto& item = arr[i];
      out.context.cinfo.candies.emplace_back(Utf8ToWide(item.str_or("text")));
      out.context.cinfo.comments.emplace_back(
          Utf8ToWide(item.str_or("comment")));
      std::string lbl = item.str_or("label");
      if (lbl.empty())
        lbl = std::to_string(i + 1);
      out.context.cinfo.labels.emplace_back(Utf8ToWide(lbl));
    }
  }

  {
    std::lock_guard<std::mutex> slock(state_mu_);
    out.status = status_;
    out.config = config_;
    ParseStatusObject(data->get("status"), out.status);
    if (data->get("composing")) {
      out.status.composing = data->bool_or("composing", out.status.composing);
    }
    ParseConfigObject(data->get("config"), out.config);
    status_ = out.status;
    config_ = out.config;
    last_response_ = out;
  }
  return true;
}

bool IpcClient::ProcessKeyEvent(const weasel::KeyEvent& key_event,
                                uint32_t vkey,
                                uint32_t scan_code,
                                bool is_key_up) {
  if (session_id_.load(std::memory_order_acquire) == 0 || !IsConnected())
    return false;

  std::ostringstream payload;
  payload << "{\"keycode\":" << static_cast<uint32_t>(key_event.keycode)
          << ",\"mask\":" << static_cast<uint32_t>(key_event.mask)
          << ",\"vkey\":" << vkey << ",\"scan_code\":" << scan_code
          << ",\"is_key_up\":" << (is_key_up ? "true" : "false") << "}";

  std::string resp;
  if (!Transact("key_event", payload.str(), kKeyRequestTimeoutMs, resp, true)) {
    return false;
  }

  KeyResponse parsed;
  if (!ParseKeyLikeResponse(resp, parsed))
    return false;
  return parsed.eaten;
}

bool IpcClient::CommitComposition() {
  std::string resp;
  if (!Transact("commit_composition", "{}", kControlRequestTimeoutMs, resp,
                true)) {
    return false;
  }
  KeyResponse parsed;
  return ParseKeyLikeResponse(resp, parsed);
}

bool IpcClient::ClearComposition() {
  std::string resp;
  if (!Transact("clear_composition", "{}", kControlRequestTimeoutMs, resp,
                true)) {
    return false;
  }
  KeyResponse parsed;
  return ParseKeyLikeResponse(resp, parsed);
}

bool IpcClient::SelectCandidateOnCurrentPage(size_t index) {
  std::ostringstream payload;
  payload << "{\"index\":" << index << "}";
  std::string resp;
  if (!Transact("select_candidate", payload.str(), kKeyRequestTimeoutMs, resp,
                true)) {
    return false;
  }
  KeyResponse parsed;
  return ParseKeyLikeResponse(resp, parsed);
}

bool IpcClient::HighlightCandidateOnCurrentPage(size_t index) {
  std::ostringstream payload;
  payload << "{\"index\":" << index << "}";
  std::string resp;
  if (!Transact("highlight_candidate", payload.str(), kKeyRequestTimeoutMs,
                resp, true)) {
    return false;
  }
  KeyResponse parsed;
  return ParseKeyLikeResponse(resp, parsed);
}

bool IpcClient::ChangePage(bool backward) {
  std::ostringstream payload;
  payload << "{\"backward\":" << (backward ? "true" : "false") << "}";
  std::string resp;
  if (!Transact("change_page", payload.str(), kKeyRequestTimeoutMs, resp,
                true)) {
    return false;
  }
  KeyResponse parsed;
  return ParseKeyLikeResponse(resp, parsed);
}

void IpcClient::UpdateInputPosition(const RECT& rc,
                                    uint64_t hwnd,
                                    const std::wstring& before_caret) {
  if (session_id_.load(std::memory_order_acquire) == 0 || !IsConnected())
    return;
  std::ostringstream payload;
  payload << "{\"left\":" << rc.left << ",\"top\":" << rc.top
          << ",\"right\":" << rc.right << ",\"bottom\":" << rc.bottom
          << ",\"hwnd\":" << hwnd;
  if (!before_caret.empty()) {
    payload << ",\"before_caret\":" << JsonEscape(WideToUtf8(before_caret));
  }
  payload << "}";
  SendFireAndForget("update_input_pos", payload.str(), kControlRequestTimeoutMs);
}

bool IpcClient::FocusIn(const FocusInfo& focus) {
  if (!EnsureConnected(true))
    return false;
  if (session_id_.load(std::memory_order_acquire) == 0) {
    if (!StartSession(focus))
      return false;
  }

  std::ostringstream payload;
  payload << "{\"hwnd\":" << focus.hwnd << ",\"pid\":" << focus.pid
          << ",\"tid\":" << focus.tid
          << ",\"is_password\":" << (focus.is_password ? "true" : "false")
          << ",\"is_readonly\":" << (focus.is_readonly ? "true" : "false")
          << ",\"is_immersive\":" << (focus.is_immersive ? "true" : "false")
          << "}";

  std::string resp;
  if (!Transact("focus_in", payload.str(), kControlRequestTimeoutMs, resp,
                true)) {
    return false;
  }

  JsonValue root;
  JsonParser parser(resp);
  if (!parser.Parse(root) || !root.bool_or("ok", false))
    return false;
  if (const JsonValue* data = root.get("data")) {
    std::lock_guard<std::mutex> slock(state_mu_);
    ParseStatusObject(data->get("status"), status_);
    ParseConfigObject(data->get("config"), config_);
  }
  return true;
}

void IpcClient::FocusOut(uint64_t hwnd) {
  if (session_id_.load(std::memory_order_acquire) == 0 || !IsConnected())
    return;
  std::ostringstream payload;
  payload << "{\"hwnd\":" << hwnd << "}";
  SendFireAndForget("focus_out", payload.str(), kControlRequestTimeoutMs);
}

bool IpcClient::SetMode(bool ascii_mode) {
  if (session_id_.load(std::memory_order_acquire) == 0 || !IsConnected())
    return false;
  std::ostringstream payload;
  payload << "{\"ascii_mode\":" << (ascii_mode ? "true" : "false") << "}";
  std::string resp;
  if (!Transact("set_mode", payload.str(), kControlRequestTimeoutMs, resp,
                true)) {
    return false;
  }
  JsonValue root;
  JsonParser parser(resp);
  if (!parser.Parse(root) || !root.bool_or("ok", false))
    return false;
  if (const JsonValue* data = root.get("data")) {
    std::lock_guard<std::mutex> slock(state_mu_);
    ParseStatusObject(data->get("status"), status_);
  }
  return true;
}

bool IpcClient::ConsumeLastResponse(KeyResponse& out) {
  std::lock_guard<std::mutex> slock(state_mu_);
  if (!last_response_.valid)
    return false;
  out = last_response_;
  last_response_.valid = false;
  return true;
}

SessionConfig IpcClient::GetConfig() const {
  std::lock_guard<std::mutex> slock(state_mu_);
  return config_;
}

weasel::Status IpcClient::GetStatus() const {
  std::lock_guard<std::mutex> slock(state_mu_);
  return status_;
}

}  // namespace sayit
