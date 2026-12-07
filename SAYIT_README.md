# sayit-weasel (说吧输入法 TSF 极薄外壳)

本仓库 Fork 自官方 [rime/weasel](https://github.com/rime/weasel)（`GPL-3.0`，基于上游提交 `78ca35b4d2bacd8066ac4379b8ba5b2182b5ada7`），遵循 `GPL-3.0` 开源协议，为「说吧！」（`henjicc/say-it`）提供极薄的 Windows TSF 输入法外壳。

## 核心改动边界

1. **独立身份（与原版小狼毫 100% 和平共存）**
   - 独立 CLSID：`{7C4A91E2-8D35-4F0B-9A6E-2E5B1C8D4A10}`
   - 独立 Profile GUID：`{D2E8F4A1-6C73-49B2-8E15-9A3C7B6E2F04}`
   - 独立显示名：`说吧输入法` / `SayIt IME`
   - 独立 Named Pipe：`\\.\pipe\SayItImePipe_<session_id>`
2. **精简产物**
   - 仅通过 `CMakeLists.txt` 编译 `sayit-tsf-x64.dll` 与 `sayit-tsf-x86.dll`（静态 CRT，零 Boost / 零 `WeaselServer.exe` / 零 `WeaselUI`）。
3. **快速超时与断连静默直通**
   - 重叠 I/O 请求硬超时 `<= 80 ms`（按键 `60 ms`），断连冷却 `1500 ms`，主进程未启动或关闭时立即英文直通且不拉起任何外部进程。
4. **密码框保护与语音流式上屏**
   - 检测 `ES_PASSWORD` 与 `GUID_PROP_INPUTSCOPE`（`IS_PASSWORD` / `IS_NUMERIC_PASSWORD` / PIN），密码框内静默放行并上报受保护态；
   - 支持服务端通过全双工 Named Pipe 主动推送 `set_composition`、`commit_text`、`cancel_composition` 与 `update_status`，在宿主 STA 线程安全执行原生 TSF 上屏。

## 构建命令

```powershell
cmake -S . -B build-x64 -G "Visual Studio 17 2022" -A x64
cmake --build build-x64 --config Release --target sayit_tsf

cmake -S . -B build-x86 -G "Visual Studio 17 2022" -A Win32
cmake --build build-x86 --config Release --target sayit_tsf
```
