# 開發規範

此 Git repository 的根目錄是 `RollerCoasters/`；上一層是課程素材。

## 工作流程

- 新分支一律從最新的 `main` 切出，PR 的 base 也是 `main`：`git fetch origin +refs/heads/main:refs/remotes/origin/main`（單分支 clone 也會更新 `origin/main`）後執行 `git switch -c <分支> --no-track origin/main`，不要從目前所在的分支直接切。只有工作明確屬於某個既有分支或 PR，或使用者指定其他 base 時例外，並在 PR 說明寫出 base 與原因。
- 開 PR 前以 `git log --oneline origin/main..HEAD`（例外時換成該 base）確認只含這件事的提交；混入其他工作時，從正確的 base 重切分支，只搬自己的提交。
- 一件事使用一個分支與一個 PR；後續修正沿用原 PR。提交標題遵循 Conventional Commits。
- 開始前檢查 `git status`，保留使用者尚未提交的變更。
- 開發設定與工具問題先讀 `docs/development.md`；UI 操作查 `README.md`。
- 修改模組責任、事件流程或資料流時，同步更新 `docs/architecture.md` 的 Mermaid 圖；改變重要技術決策時追加 `docs/adr/`。
- 修改建置、封裝或發布流程時，同步更新 `docs/operations.md`。
- 改變使用者看得到的行為時，同步更新 `.agents/skills/verify-app/references/features/` 中對應的功能檔；可自動化的情境加進 `scripts/control-app.ps1`。

## 必守規則

- 使用原生 CMake、clang-format 與 PowerShell 7.4+；工具版本以 `tools.json` 為準，透過 `scripts/setup-tools.ps1` 準備。
- Clang 建置使用 `clang-cl` 與 Ninja，先執行 `scripts/setup-tools.ps1 -WithClang`；保持 Windows x64／MSVC ABI。
- 程式同時支援 Windows 與 Linux（`linux` preset，[ADR 0033](docs/adr/0033-linux-build.md)）。Win32 專屬的程式碼放在 `#ifdef _WIN32` 裡並給 Linux 對應的做法（或說明為何沒有）；只在 Windows 的 `.cpp` 用 `target_sources` 加進 Windows 目標。
- 新檔放進 `src/` 底下符合用途的資料夾（見 `docs/architecture.md`「模組責任」），不要放在 `src/` 第一層；檔名不能與其他資料夾裡的重複。
- `src/` 與 `tests/` 使用 clang-format；第三方 `include/`、`lib/` 保留原始內容。
- 更新第三方檔案需說明來源與相容性，並用 `pwsh -File scripts/check.ps1 -Stage vendor-lock` 更新指紋。
- 編譯器警告視為錯誤。修正原因；新增抑制需在附近註解原因及範圍。
- 相機測試保留正式 `ArcBallCam`／`FlyCam`、`platform::` event loop 與 timer 呼叫路徑（`src/Utilities/Platform.H`），事件以 `InputEvent` 送入；軌道測試使用正式讀寫函式和隔離的暫存檔。
- 軌道格式變更維持舊檔可讀；先備份真實軌道資料，再驗證還原。
- 執行資料放 `data/`，備份放 `backups/`；金鑰、私密設定及執行產物留在版控之外。

## 完成條件

1. 執行 `pwsh -File scripts/check.ps1 -Stage all -Config Debug`。
2. 執行 `pwsh -File scripts/check.ps1 -Stage all -Config Release`。
3. 另以 `-Compiler clang` 執行相同兩個組態；MSVC、Clang 的編譯、CTest 與安裝後 `--version` 全部成功，格式與共用 MSVC 靜態分析成功。`pwsh -File scripts/check-all.ps1` 一次完成 1–3；PR 的 Windows CI 執行同一個腳本（見 `docs/operations.md`）。
   無法執行 Windows 建置時，至少跑 Linux 上的同一組檢查（`docs/development.md`「Linux 上的檢查」），並在 PR 說明 Windows 檢查尚未執行。
   改到前端（`main.cpp`、`TrainWindow`、`TrainView`、輸入）時，另以 `linux` preset 建置 Linux 版並跑 `--doctor`（CI 的 `linux-app` 也會跑）。
4. 涉及顯示或輸入的修改，依 `.agents/skills/verify-app/SKILL.md` 驗證：讀相關功能檔，以 `scripts/control-app.ps1` 取得 `doctor`、`smoke` 與截圖證據，再做該功能檔的手動檢查，記錄裝置與結果。「build 過了」不是畫面證據；無法在 Windows 上執行時如實寫明。
5. 文件與變更同步，說明改前改後、驗證及已知限制。未執行的檢查如實列出。
