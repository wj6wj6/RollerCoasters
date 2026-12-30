# 發布、備份與驗證

## 發布前

1. `pwsh -File scripts/check-all.ps1` 全部成功（等同 MSVC 與 Clang 各自 Debug／Release 的 `scripts/check.ps1 -Stage all`）。
2. 在實際 Windows 裝置上執行 `pwsh -File scripts/control-app.ps1 smoke`，再依 [驗證流程](../.agents/skills/verify-app/SKILL.md) 完成改動相關的手動檢查，於 PR 記錄結果。
3. 備份重要軌道檔並做一次還原驗證。
4. 需要發布新版本時先修改 `CMakeLists.txt` 的 `project(... VERSION ...)`，合併後再建立對應 `v*` tag。

## CI

repository 是公開的，GitHub 提供的標準 runner（含 Windows）不計費。CI 分成兩個 workflow，每個非 draft PR 的 push 都會兩個一起跑，所以 `linux`、`linux-app`、`win32-syntax`、`windows` 一定會回報，可以設成必要檢查（不用 `paths-ignore`：被略過的 workflow 不回報，必要檢查會一直等）。`.github/code-changed.sh` 比對 PR（或 push）改了哪些檔案：只改文件（`*.md`、`docs/`、issue 範本）時，`linux` 只跑 `quick`，`linux-app`、`win32-syntax` 與 Windows 的建置略過，`windows` 直接通過；只改 Linux 專用的檔案（`tests/linux/`、`ci.yml`）時同樣不跑 Windows 建置：

| Workflow | 何時執行 | 內容 |
| --- | --- | --- |
| `Linux quality`（`ci.yml`，ubuntu-24.04，三個平行的 job） | PR push、main push、手動 | 快速回饋。步驟與 `tests/linux/check.sh` 相同。`linux`：`check.ps1 -Stage quick`（clang-format 22.1.8、依賴指紋、repository 規範與腳本語法）；`tests/linux/` 以 clang `-Wall -Wshadow -Wframe-larger-than=16384 -Werror` 編譯平台無關的原始碼並跑 `VersionCheck` 以外的全部 CTest 檢查（xvfb）。`linux-app`：以 `linux` preset 建置 Linux 版程式（Release），跑 `VersionCheck`，在 Xvfb 下以 Mesa 軟體驅動跑 `--doctor` 與 OpenGL（llvmpipe）、Vulkan（lavapipe）各一張截圖，截圖上傳為 `linux-app-screenshots`（7 天）。`win32-syntax`：`tests/linux/win32-syntax.sh` 用 MinGW-w64 對真正的 Windows SDK 標頭檢查所有檔案的語法與區域變數遮蔽（`-Wshadow=local`） |
| `Windows build`（`windows.yml`，windows-2022，平行的 job） | PR push、main push、`v*` tag、手動 Run workflow | 完整把關，內容與 `scripts/check-all.ps1` 相同，拆成同時執行的 job：`changes`（ubuntu）先判斷有沒有要建置的變更；`tools` 準備並快取工具鏈；`shared` 跑一次格式、repository 規範與 MSVC `/analyze`；`build` 的四個 matrix job（MSVC／Clang × Debug／Release）各自執行 `check-all.ps1 -NoShared`，即編譯、CTest、安裝與 `--version`；最後的 `windows` job 在全部通過時才通過（必要檢查設這個名稱即可） |

- 同一個 PR 或分支的新 push 會取消舊的執行，draft PR 不執行。
- PR 上的 `linux` 最後檢查 PR 新增的每個提交標題（`scripts/commit-message.ps1 -Range <base>..<head>`，與 commit-msg hook 同一條 Conventional Commits 規則，`Merge `、`Revert ` 開頭的也可以）；前面的步驟失敗也照樣檢查，所以一次執行就看得到全部問題。只看 PR 自己的提交，不回頭檢查 main 的舊提交；checkout 抓完整歷史（`fetch-depth: 0`）才分得出哪些提交屬於 PR。標題不合格時改寫那個提交（`git rebase -i` 的 `reword`）再推送，或用 squash merge 讓 PR 標題成為唯一的提交標題。
- Ubuntu 套件鏡像站有時慢到讓安裝逾時，所以兩個 Linux job 各自快取下載過的 `.deb`（`install-packages.sh --only core`／`--only mingw`，快取鍵含腳本的雜湊）。安裝一成功就存檔（不必等整個 job 成功），之後的執行不經網路直接安裝。PR 讀得到 main 存的快取，所以 main 跑過一次後 PR 都不必再下載。
- MinGW 佔下載量的大半，所以獨立成 `win32-syntax` job，`linux` 不必等它。
- 第一次（沒有快取）的下載仍可能很慢（曾遇到鏡像站每秒約 100 KB，MinGW 77 MB），所以安裝步驟的時限放寬（`linux` 20 分鐘、`win32-syntax` 25 分鐘），讓它至少完整下載一次並存成快取。
- `tests/linux/stubs/windows.h` 定義了 Windows SDK 會吃掉的 `far`、`near`、`DUPLICATE` 等巨集，所以這類名稱在 Linux 檢查就會失敗；沒有 Windows 的雲端環境也能在推送前跑這組檢查（見 [development.md](development.md#linux-上的檢查)）。
Linux 檢查不是 MSVC 建置：MSVC 專屬警告、`/analyze`、連結 Win32 程式與封裝只有 Windows build 或本機 `check-all.ps1` 會驗證；Linux 版程式的建置與啟動由 `linux-app` 驗證（見 [ADR 0033](adr/0033-linux-build.md)），真正顯示卡上的操作仍要在 Linux 電腦上手動檢查。

在 Windows 電腦上執行 `pwsh -File scripts/check-all.ps1` 等同 Windows build，結果表寫在 `out/check-summary.md`，可貼進 PR。
若 repository 改回私有，Actions 會依分鐘計費（Windows 比 Linux 貴數倍，額度用完時連 Linux job 都不會開始）；那時應讓 Windows build 只在 main 與手動時執行，PR 以本機 `check-all.ps1` 驗證。
Windows build 的每個 matrix job 保存自己的 `out/check-summary.md` 與 JUnit／CTest 日誌（`test-results-windows-<編譯器>-<組態>`，14 天），Release 的兩個 job 另存已執行 `--version` 的安裝目錄（`RollerCoasters-windows-x64-msvc`／`-clang`，14 天）。拆成平行的 job 後，一次 Windows build 約 4–5 分鐘（單一 job 依序跑四個組態時約 6–7 分鐘）。Linux 檢查只在失敗時保存日誌（7 天）。
這是桌面應用程式，以 executable 的版本 smoke test 取代服務 healthcheck；沒有 Docker 或伺服器部署。

## 建立可交付目錄

```powershell
pwsh -File scripts/check.ps1 -Stage all -Config Release
./out/package/Release/RollerCoasters.exe --version | Out-Host
```

交付 `out/package/Release/`。目標機器需 Windows x64、支援 OpenGL 的顯示驅動，以及 Microsoft Visual C++ x64 Runtime（2015 之後的 v14 系列，需不舊於建置所用的 Visual Studio 版本）。
使用 Clang 封裝時加上 `-Compiler clang`，交付目錄改為 `out/package/clang/Release/`，執行期前置需求相同。
交付目錄只有程式、它要讀的檔案、`licenses/`（NVIDIA 元件的授權）與一頁 `使用說明.txt`（來源是 `docs/player-guide.txt`，啟動方式、按鍵或 DLSS 訊息改變時一起改）。README、`docs/` 與其他開發文件不會放進去。安裝不會刪掉舊檔，以前封裝過的 `out/package/` 可能還留著舊文件；要發布時安裝到新的空資料夾。
目前未包含安裝程式、程式簽章與自動更新；正式對外發布前應另行規劃。
交付目錄不含任何材質包，只有空的 `texturepacks/` 資料夾，使用者把自己的材質包放進去（見 README「材質包」）。
`assets/` 隨建置（post-build 複製到 exe 旁）與安裝一起交付，目前只有海面 `Height Map` 模式的 `assets/heightmaps/waves.png`；少了它程式仍可執行，只是 `Height Map` 改用程式產生的替代圖並在 stderr 說明。
`--version` 驗證程式與執行期可啟動，無法驗證 GPU 呈現；在目標機器上用 `RollerCoasters.exe --doctor` 檢查 OpenGL、shader 路徑與資料夾。
Windows 版是視窗程式，點兩下只開遊戲視窗，不會另外出現終端。從終端執行時，文字仍印在那個終端，但 PowerShell 與 cmd 不會等它結束；要等它跑完並取得 `$LASTEXITCODE` 時，在 PowerShell 裡要接管線，例如後面加上 `| Out-Host`；只用 `>` 或 `*>` 導向檔案一樣不會等（`control-app.ps1` 與 `check.ps1` 都接管線）。

Linux 版的可攜目錄：

```sh
cmake --preset linux && cmake --build --preset linux-release
cmake --install out/build/linux-app --config Release --prefix out/package/linux/Release
./out/package/linux/Release/RollerCoasters --version
```

目標機器需要 x86_64 Linux、X11 或 XWayland、支援 OpenGL 的驅動（libGL／libOpenGL 與 libGLU），要用 Vulkan 再加 Vulkan loader（`libvulkan.so.1`）與顯示卡的驅動；程式自己不連結 X11 與 Vulkan，執行時才開。要放在使用者可寫的位置（程式會在旁邊寫 `data/`）。用較新的發行版建置的程式不一定能在較舊的 glibc 上跑，交付時以目標發行版或較舊的版本建置。

## 自動驗證（control-app）

`screenshot` 與 `smoke` 的截圖優先採用指定的 `--pack`，其次為 `-ReviewPack <路徑>`，否則依序在執行檔旁、專案的 `data/` 和 `out/build/vs/Debug/` 下找 `texturepacks/Classic Faithful 32x - java-snapshot.zip`。找不到時使用內建貼圖。`-BuiltIn` 可停用自動選包和 `-ReviewPack`，不影響場景指定的 `--pack`。一般遊戲啟動與效能量測不變。

自動化模式（`--doctor`、`--screenshot`、`--benchmark`，包含 `smoke` 與 `VulkanPreview` 的固定幀檢查）會維持隱藏視窗於背景繪製，不會彈出視窗或搶走目前工作視窗的焦點；CTest 的七個 ParityCheck 與 VulkanGameCheck 也使用隱藏的 GLFW 視窗，仍會執行 GPU 繪製與讀回。`start` 與一般互動啟動維持顯示並取得焦點。

`scripts/control-app.ps1` 驅動已建置的程式（預設找 `out/` 下最新的 Release 建置，`-Exe` 可指定），證據寫到 `out/verify/`（不納入版控）：

| 指令 | 作用 |
| --- | --- |
| `doctor` | `--doctor`：TrackFiles 可寫入、材質包可開啟、OpenGL 與 GLSL 版本、shader 光影與後製是否可用（失敗時程式會靜默退回固定管線，畫面仍「看起來正常」）。 |
| `screenshot -Name <n> -AppArgs ...` | `--screenshot`：設定場景、畫完指定幀數後存 `out/verify/<n>.png`，並判斷畫面是否真的畫出東西（不是一片底色）。 |
| `smoke [-Only <前綴>]` | 依序跑全部情境（`list` 列出），包含預期失敗的壞軌道檔、缺檔與命令列錯誤；結果表寫在 `out/verify/smoke.txt`。 |
| `start -AppArgs ...`／`stop` | 以指定場景開啟視窗做手動檢查，之後關閉。 |
| `clean` | 關閉 `start` 開的程式並刪除 `out/verify/`。 |

程式本身的結束碼：0 通過、1 檢查失敗、2 命令列錯誤。場景參數見 `RollerCoasters.exe --help`；`--fly <x>,<y>,<z>,<yaw>,<pitch>` 把 Fly 相機放在指定位置與朝向（同時選 Fly 相機，與其他 `--camera` 衝突），用來拍高空俯瞰海面這類其他相機到不了的視角。
限制：截圖只能證明畫面不是空白、OpenGL 路徑正確，不能判斷景物是否擺對；這部分仍要看截圖或手動檢查。CI 的 Windows runner 沒有 GPU（只有 OpenGL 1.1），所以 `smoke` 目前不在 CI 執行，需要在有顯示卡的 Windows 電腦上跑。

## GUI 驗證

手動檢查項目依功能拆在 [功能地圖](../.agents/skills/verify-app/references/features/README.md)，每份功能檔也列出可自動化的情境與容易騙過檢查的假象；流程見 [verify-app](../.agents/skills/verify-app/SKILL.md)。
日常改動只做相關功能檔的檢查；發布前把全部功能檔都做一遍，並記錄 Windows 版本、GPU／驅動與輸入裝置。

## 軌道備份與還原

Load／Save 讀寫 exe 旁 `TrackFiles\` 裡的檔案，存到已有的名稱時會先詢問再覆蓋。儲存前保留原檔，尤其不要用唯一的資料副本測試新版本。

```powershell
New-Item -ItemType Directory -Force backups | Out-Null
Copy-Item -LiteralPath data/my-track.txt -Destination backups/my-track-before-change.txt
Get-FileHash -Algorithm SHA256 data/my-track.txt, backups/my-track-before-change.txt
Copy-Item -LiteralPath backups/my-track-before-change.txt -Destination data/my-track-restored.txt
Get-FileHash -Algorithm SHA256 backups/my-track-before-change.txt, data/my-track-restored.txt
```

確認雜湊相同，再於程式載入 `my-track-restored.txt`，確認控制點和畫面。
還原使用新檔名，驗證後才決定是否替換工作檔。重要備份另存其他磁碟；repository 的 ignore 不能代替備份。
若未來增加格式版本，以追加且相容舊資料的方式處理，先加入舊格式讀取與新格式往返測試。

## 回復版本與排錯

保留前一版可用的發布目錄；新版本異常時關閉程式，使用前一版 executable 與已驗證的軌道備份。
建置失敗先確認使用 x64 MSVC／clang-cl 與 `tools.json` 指定的原生工具版本。第三方程式庫都從原始碼編譯，不需要特定版本的 Visual Studio。Clang 模式先執行 `scripts/setup-tools.ps1 -WithClang`。不要混用 MinGW 或其他架構的 libraries。
CI 失敗保留 test-results artifact；日誌與 issue 附件避免包含使用者私密路徑與軌道內容。

## 重現展示片段

`--tour-at 0 --director` 啟用自動運鏡，不可同時指定 `--camera`。用 `smoke -Only show-auto` 檢查轉場。

`--tour-elapsed` 接 0 到 3600 的實際播放秒數，超過一圈固定在終點。用 `smoke -Only pace` 檢查雪山、竹林、珊瑚礁與煙火。兩種定位參數互斥，皆可搭配 `--director`。

`--tour-at` 接 0 到 120 的演出座標，搭配 `--screenshot` 固定演出時間，互動模式則從該時刻開始。與自訂軌道、手動車位、手動時間及 benchmark 互斥。用 `pwsh -File scripts/control-app.ps1 smoke -Only show` 擷取各演出場景。以 `--tour-at 0 --camera chase` 從第三人稱開始，展示模式只接受 train 或 chase，`smoke -Only show-chase` 檢查第三人稱四個場景。

## 重現點亮群島

`--journey <0-3600>` 開啟點亮群島，由程式內的自動玩家先玩這麼多秒，之後照實際時間繼續玩。搭配 `--screenshot` 時停在那一刻，搭配 `--benchmark` 時邊玩邊量。只能用 Vulkan，和自訂軌道、相機、時間、選單及 `--tour-at` 互斥。用 `pwsh -File scripts/control-app.ps1 smoke -Only journey` 擷取各段。

要直接看某個車站、斷橋、時代或天氣，用 `--test-steps`：依序按測試面板（遊戲中的 `F9`）的按鈕，逗號分開，數字是玩幾秒，`w` `a` `s` `d` `_` 是按住與放開方向鍵。例如 `--test-steps past,station-harbour,2`。`--test-mode` 讓面板一開始就開著。兩者都只能用 Vulkan，互斥的參數和 `--journey` 相同，而且不讀寫玩家的存檔。用 `smoke -Only journey-test` 擷取。

燈塔島第一次載入時生成並存到 `data/saves/`，刪掉存檔只會重新生成。

## 展示音效

Windows 直接連結系統 winmm。Linux 若安裝 libpulse-dev，CMake 會連結 libpulse-simple，使用 PulseAudio 或 PipeWire 的相容服務。無開發套件時仍可建置無聲版本。打包有聲版時，目標 Linux 主機須有 libpulse-simple.so.0。配樂及事件由程式即時合成，無額外音訊檔。自動驗證不播放聲音。

## NVIDIA DLSS 與 DLAA

Windows x64 的可選套件使用 [NVIDIA 官方 DLSS SDK](https://github.com/NVIDIA/DLSS/tree/9981c6350dc58c0ce21f024fd65e31e851c31689)。本次測試的版本為 310.9.16。一般建置不需網路或 SDK。要建置有 DLSS 的程式，先閱讀 SDK 的 LICENSE.txt，將該版 SDK 放到主要 checkout 的 `out/ngx`，再重新設定 CMake。

CMake 依序尋找 SDK，使用第一個檔案齊全的位置。Streamline 的 `ROLLERCOASTERS_SL_DIR` 與 `out/sl` 規則相同。

1. CMake 變數 `ROLLERCOASTERS_NGX_DIR` 指定的其他資料夾。設成空字串會停用。
2. 同名的環境變數。另外 clone 的資料夾可用它共用同一份 SDK。
3. 目前資料夾的 `out/ngx`。
4. 目前資料夾是 git worktree 時，主要 checkout 的 `out/ngx`。因此新 worktree 不必再放一份。

設定時會印出 `ROLLERCOASTERS_NGX_DIR: using ...`。全都找不到時會警告並列出找過的位置，建置照常完成，但沒有 DLSS。執行檔是否支援 DLSS 在建置時就決定，事後把 DLL 放到旁邊沒有用，需重新設定並建置。GitHub Actions 上沒有 SDK，下載的產物不含 DLSS。

```powershell
git clone --filter=blob:none --no-checkout https://github.com/NVIDIA/DLSS.git out/ngx
git -C out/ngx sparse-checkout set include lib/Windows_x86_64/x64 lib/Windows_x86_64/rel
git -C out/ngx checkout --detach 9981c6350dc58c0ce21f024fd65e31e851c31689
pwsh -File scripts/check.ps1 -Stage build -Config Release
pwsh -File scripts/control-app.ps1 smoke -Only dlss
```

CMake 在 Windows 使用 `nvsdk_ngx_d.lib` 或 Debug 的 `nvsdk_ngx_d_dbg.lib`，自動把 `rel/nvngx_dlss.dll` 複製到主程式旁，安裝包另附 SDK 授權文件。SDK 與執行檔都留在 out，沒有更新版本庫的 include 或 lib。正式對外散布前請核對 NVIDIA 的授權與發行要求。

`--dlss off|dlaa|quality|balanced|performance|ultra-performance` 與 `--renderer vulkan --light on` 合用。設定檔的欄位是 `dlss`，預設 off。在世界裡成功重建後，日誌會有 `DLSS active` 及實際解析度。只看到 `PASS screenshot` 無法確認 NGX 生效。沒有 SDK 時可看到 `DLSS Fallback: Built without NGX SDK`，選單右欄也會顯示原因：`Built without NGX SDK` 是建置時沒找到 SDK，`nvngx_dlss.dll missing` 是執行檔旁少了 DLL，`Needs RTX + driver` 是顯卡或驅動不支援。

## Frame Generation

在上述 NGX 版本基礎上，將 [NVIDIA Streamline 2.14.16 的 x64 發行包](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) 解壓到 `out/sl`，或給 CMake 設定 `ROLLERCOASTERS_SL_DIR`。不需要此功能時可將它設成空字串。變更 SDK 後請重新設定 CMake 並重新連結主程式。封裝時使用乾淨的安裝目錄。勿使用 development DLL 散布。

```powershell
$zip = 'out/sl.zip'
Invoke-WebRequest 'https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip' -OutFile $zip
if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne '32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b') { throw 'Streamline checksum mismatch' }
Expand-Archive $zip out/sl
cmake --preset windows
pwsh -File scripts/check.ps1 -Stage build -Config Release
pwsh -File scripts/check.ps1 -Stage package -Config Release
pwsh -File scripts/control-app.ps1 smoke -Only fg -Exe out/package/Release/RollerCoasters.exe
```

CMake 同時封裝 `fgsync/FgSync.json` 和 `fgsync/RollerCoastersFgSync.dll`，兩者要一起放在執行檔旁的 `fgsync` 目錄。這個遊戲專用的顯式 Vulkan 層只在建立 Streamline instance 時加入搜尋路徑，無須登錄到系統。缺少元件時沿用無補幀路徑。

Windows 套件使用 `bin/x64` 的 `sl.interposer.dll`、`sl.common.dll`、`sl.dlss_g.dll`、`sl.pcl.dll`、`sl.reflex.dll`、`NvLowLatencyVk.dll` 和 `nvngx_dlssg.dll`，附上 Streamline、第三方、DLSS 和 Reflex 授權文件。自建程式啟動時會驗證 interposer 簽章。預設值和存檔欄位為 `frameGeneration:off`，命令列可用 `--frame-generation off|2x|3x|4x|5x|6x`。舊的 `on` 仍等同 `2x`。上限取自 `numFramesToGenerateMax` 加一，超過上限時日誌會顯示 `Frame Generation limited`。缺少執行檔、顯卡不支援或 HAGS 停用時應回報 fallback。

### 前景驗證

Windows 上有 Khronos 驗證層與可用的 4× 硬體時，執行 `pwsh -File scripts/control-app.ps1 benchmark -Name fg-4x-validation -Exe out/package/Release/RollerCoasters.exe`，讓遊戲維持在前景。腳本開啟同步驗證，檢查 DLSS Quality、4×、同步層計數、驗證摘要和實際倍率。至少渲染 180 幀，容許暖機和偶爾跳過補幀使倍率降至 3.8×。紀錄在 `out/verify/fg-4x-validation.log`。這是實機測試，不加入無人值守的 smoke。

`--screenshot` 只會讀取已渲染的真實影格。驗證 [DLSS-G](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md) 時，使用下列測試，並在視窗出現時切換到遊戲。可見的 benchmark 會等候焦點至多 30 秒。選擇 `--dlss off` 或 `--dlss dlaa` 重複測試。一般自動化維持隱藏視窗。

```powershell
$env:ROLLERCOASTERS_VISIBLE_BENCHMARK = '1'
try {
    & ./out/package/Release/RollerCoasters.exe --renderer vulkan --graphics high --camera chase --u 44 --dlss quality --frame-generation 4x --size 1920x1080 --frames 480 --benchmark out/fg.txt | Out-Host
} finally {
    Remove-Item Env:ROLLERCOASTERS_VISIBLE_BENCHMARK
}
```

檢查 `Benchmark focus: yes` 與 `Frame Generation configured`。以 `Frame Generation session` 的 presented 除以 rendered，確認接近目標倍率。兩者包含暖機，單純大於 1 無法證明多幀生成有生效。Windows 前景測試會比對實際前景視窗。它們是 SDK 呈現計數，螢幕的更新率和實際遊戲 FPS 仍要另測。開啟 `ROLLERCOASTERS_VULKAN_VALIDATION=1` 可搭配 Vulkan 驗證層，Streamline 路徑另設 `$env:VK_LAYER_VALIDATE_SYNC = "1"` 啟用同步驗證。驗證模式下，`control-app.ps1` 偵測到 `Vulkan validation error` 時會保留紀錄並回報失敗。已知限制見 [ADR 0044](adr/0044-vulkan-frame-generation.md)。
