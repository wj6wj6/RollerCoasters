# ADR 0033：程式本身也在 Linux 上建置與執行

日期：2026-12-21
狀態：採用

## 背景

到這之前只有 Windows 版：根目錄的 `CMakeLists.txt` 一開頭就拒絕 Windows x64／MSVC 以外的環境。Linux 上只有 CI 的 `tests/linux`，把 `main.cpp`、`TrainView.cpp`、`TrainWindow.cpp`、`TouchpadGestures.cpp`、`WindowsKey.cpp` 以外的原始碼和檢查程式編起來。之前在 Arch 測試機（GTX 1650 + AMD 內顯）上跑整個遊戲，是靠一個沒合併的測試分支把 Win32 呼叫先墊掉；使用者希望遊戲正式支援 Linux。

實際上平台無關的部分早已能在 Linux 編譯（`tests/linux` 每個 PR 都在跑），Win32 專屬的只剩前端的視窗與輸入，以及四個檔案無條件 `#include <windows.h>` 與大寫的 `GL/GL.h`。

## 決策

- 同一份根目錄 `CMakeLists.txt` 支援兩個平台：Windows 照舊（MSVC／clang-cl x64、`/W3 /WX`），Linux 用 `linux` preset（clang、Ninja Multi-Config、輸出到 `out/build/linux-app/`）。Linux 固定 C++17（新版 GCC 預設 C++20，`path::u8string()` 會變成 `std::u8string`），`-Wall -Werror`；換別的編譯器遇到新警告時可用 `-DROLLERCOASTERS_WARNINGS_AS_ERRORS=OFF`。macOS 等其他系統仍在設定時就停下。
- 依賴：GLFW 3.4 照樣從 `include/` 編，Linux 編 X11 後端（執行時才開 libX11 等，建置只要標頭）；OpenGL 與 GLU 用系統的（`find_package(OpenGL)`，GLVND 的 libOpenGL）；Vulkan 照舊經 volk 在執行時開 `libvulkan.so.1`，沒有 Vulkan 也能啟動。不另裝系統 GLFW，兩個平台用同一版。
- Wayland 桌面經 XWayland 執行（GLFW 的 X11 後端）；Wayland 原生後端需要 wayland-scanner 與協定檔，先不做。
- 平台分支只放在必要的地方，用 `#ifdef _WIN32`：
  - `Utilities/SystemGL.h`：系統的 OpenGL 1.1／GLU 標頭（Windows 的 `GL/GL.h` 前面要 `windows.h`，Linux 是 Mesa 的 `GL/gl.h`、`GL/glu.h`），取代四個檔案裡的 `windows.h`。
  - `main.cpp`：exe 所在資料夾由 `/proc/self/exe` 得到（`TrackFiles/`、`data/`、`assets/` 跟 Windows 一樣放在程式旁邊）；命令列本來就是 UTF-8；重新啟動用 `posix_spawn`；錯誤訊息印到 stderr（Windows 是訊息框）；選快的顯示卡的 `NvOptimusEnablement` 等匯出名稱只在 Windows（Linux 的 Vulkan 本來就挑獨立顯卡，OpenGL 依 PRIME 環境變數）。
  - `TrainWindow.cpp`：Windows 的滾輪 subclass、IME 關閉與 Windows 鍵 hook 只在 Windows。Linux 在 `glfwInit()` 前設 `XMODIFIERS=@im=none`，不連輸入法（IBus、Fcitx 的注音會攔 W A S D），等同 Windows 的 `ImmAssociateContextEx`。F11 全螢幕用 `glfwSetWindowMonitor()` 的目前解析度，GLFW 在 X11 上向視窗管理器要 `_NET_WM_STATE_FULLSCREEN`，不換解析度、蓋住面板；`GLFW_AUTO_ICONIFY` 關掉，切走時不縮小（與 Windows 的無邊框視窗同一個效果，見 [ADR 0019](0019-windows-key-while-playing.md)）。
  - `TrainView.cpp`：Windows 的精確觸控板（`TouchpadGestures`、`systemWheel()`）只在 Windows；Linux 的滾輪與觸控板捲動經 GLFW 的 scroll 事件，以整格送給相機。Fly 鎖滑鼠在 Linux 用 `GLFW_CURSOR_DISABLED`（X11 抓住游標並留在視窗內，XWayland 也行），代替 `ClipCursor`。
  - `Folders::show()`：Linux 用 `xdg-open` 打開資料夾（經 `/bin/sh` 在背景啟動，遊戲不等檔案管理員）。
  - `Controls` 的 `Lock Windows Key` 只在 Windows 顯示：Linux 的桌面在任何視窗之前就拿走 Super 鍵，程式攔不到。
- Vulkan 的 validation layer 只在檢查時開：以前裝了 layer（Vulkan SDK，或 Arch 的 `vulkan-validation-layers`、Ubuntu 的 `vulkan-validationlayers`）就連玩的時候也開著，連同步檢查在內每個呼叫都在處理器上驗一次。Arch 測試機上 Vulkan 的 `--benchmark` 處理器每幀 49–73 ms（約 9–14 fps），OpenGL 只要 6–10 ms；雲端 lavapipe 上關掉後處理器從 31 ms 降到 3.9 ms。現在 `VulkanRenderer::start(window, error, validate)`：`--doctor`、`--screenshot`、Vulkan 預覽與 CTest 檢查照舊開（裝了才開），一般遊玩與 `--benchmark` 關；要在遊玩時開，設環境變數 `ROLLERCOASTERS_VULKAN_VALIDATION=1`。Windows 也一樣適用（裝了 Vulkan SDK 的電腦以前同樣變慢）。
- 檢查：`tests/linux` 照舊建 `RollerCoastersCore` 與全部 CTest 檢查（替身 `windows.h` 繼續抓 Windows SDK 巨集會吃掉的名稱）；根目錄的 Linux 建置只加程式本身的 smoke test（`VersionCheck`）。CI 新增 `linux-app` job：用 `linux` preset 建 Release、跑 `VersionCheck`，在 Xvfb 下以 Mesa 的軟體驅動跑 `--doctor` 與 OpenGL（llvmpipe）、Vulkan（lavapipe）各一張截圖並上傳。`TouchpadGestures.cpp`、`WindowsKey.cpp` 與各檔案的 Windows 分支仍由 MinGW 語法檢查與 Windows build 把關。

## 取捨

- 兩條建置（根目錄與 `tests/linux`）並存：Linux 開發者用 `linux` preset 玩、用 `tests/linux/check.sh` 跑檢查。把檢查併進根目錄建置需要讓測試程式不靠替身 `windows.h`，而替身正是抓巨集衝突的工具，所以先不合。
- Linux 的觸控板只有整格捲動，沒有 Windows 上同時旋轉加縮放的手勢；拖曳旋轉與鍵盤操作不受影響。
- X11 以外的輸入法設定不受 `XMODIFIERS` 影響；遊戲裡只有存軌道的檔名會打字，本來就只收 ASCII，與 Windows 相同。
- `install` 照 Windows 的可攜目錄（程式、`assets/`、`TrackFiles/` 同一層），因為程式會在自己旁邊寫 `data/`；要安裝到使用者可寫的資料夾（例如 `cmake --install out/build/linux-app --config Release --prefix ~/RollerCoasters`），不適合 `/usr/local`。
- 驗證：雲端以 Xvfb + llvmpipe／lavapipe 跑過 `--doctor`（OpenGL 與 Vulkan 全部 PASS、validation 0 錯誤）、截圖，以及標題畫面 → 選世界 → 載入 → F11 全螢幕進出 → Fly 鎖滑鼠轉向與 W 前進 → Esc 選單 → Controls → 回標題 → Quit 正常結束；GCC 13 也能以 `-Werror` 建置（修掉三個 GCC 才有的警告）。真正的顯示卡在 Arch 測試機上驗證。
