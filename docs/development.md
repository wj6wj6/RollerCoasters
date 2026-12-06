# 開發設定與品質檢查

## 環境

安裝 Visual Studio 2022 或更新版本的 C++ 桌面開發工具（MSVC、Windows SDK、C++ CMake tools）與 PowerShell 7.4+。
CMake、clang-format 的版本與官方下載 SHA256 固定在 `tools.json`。
Clang 建置所用的 clang-cl 與 Ninja 也記錄於同一個檔案。

```powershell
pwsh -File scripts/setup-tools.ps1
```

準備腳本先檢查現有原生工具的版本；缺少指定版本時，從官方 release 下載至 `out/`，驗證 SHA256 後解壓縮。只影響專案目錄，不修改系統 PATH，也不需要系統管理員權限。
檢查腳本優先使用 `out/tools/`，其次使用 PATH 上版本相符的工具；版本不符即失敗。
CMake 官方套件：[4.3.0 release](https://github.com/Kitware/CMake/releases/tag/v4.3.0)；clang-format 官方套件：[LLVM 22.1.8 release](https://github.com/llvm/llvm-project/releases/tag/llvmorg-22.1.8)。
LLVM 官方封存檔約 822 MB，首次下載較久，僅解出 clang-format.exe。解壓縮固定使用 Windows 內建的 `tar.exe`；若該版本不支援 `.xz`，改用 7-Zip 先解壓一次。Windows CI 快取解壓後的工具；Linux CI 從 PyPI 安裝同版本的 clang-format（`check.ps1` 在 Linux 上從 PATH 找不帶 `.exe` 的工具）。

需要 Clang 時，使用 `pwsh -File scripts/setup-tools.ps1 -WithClang`，會額外準備 Ninja、Clang 編譯器、原生 DLL 與 builtin headers。
[clang-cl](https://clang.llvm.org/docs/UsersManual.html#clang-cl) 使用 MSVC 相容的命令列與 ABI，仍需要 Visual Studio C++ 標頭、連結器、執行期與 Windows SDK。
此模式不使用 MinGW 的 C++ ABI。檢查腳本會透過 `vswhere`／`VsDevCmd.bat` 載入 x64 環境，設定只作用於該次腳本程序。

尚未做到整個 Windows 工具鏈位元一致。CI 固定 `windows-2022` runner 系列，實際 runner image、PowerShell 與 MSVC 修訂版由 GitHub 維護。
CMake preset 不寫死 Visual Studio 版本（見 [ADR 0004](adr/0004-any-visual-studio-version.md)）：
- `vs`：給 Visual Studio「開啟資料夾」與 VS Code CMake Tools 用。Ninja Multi-Config＋`cl.exe`，`architecture`／`toolset` 設為 `external`，由 IDE 依已安裝的 Visual Studio 載入 x64 環境；輸出到 `out/build/vs/`，build preset `vs-debug`／`vs-release`。
- `windows`：命令列與 CI 用，不指定 generator，CMake 自動選用已安裝的最新 Visual Studio（MSBuild），固定 x64、C++17、Debug／Release。
- `analyze` 繼承 `windows` 並開啟 MSVC `/analyze`。
- 個人化設定（例如指定某一版 Visual Studio）放在未納入版控的 `CMakeUserPresets.json`。
`clang` preset 使用 clang-cl 與 Ninja Multi-Config，輸出到獨立的 `out/build/clang/`。
若直接執行 `cmake --preset clang`，請先進入 x64 Native Tools shell，並將指定版本的 clang-cl 與 Ninja 加入 PATH；一般開發可直接使用下方腳本。

`include/` 與 `lib/` 是已入版控的第三方依賴，指紋記錄於 `vendor-lock.json`。
指紋按相對路徑的 ordinal 順序與內容計算；文字 CRLF 正規化為 LF，`.lib` 使用原始 bytes。
這可偵測檔案增刪改；它記錄的是本 repository 現況，不能證明原始供應鏈來源。

## 同一套檢查

合併前一次跑完下面四個組態（格式與 `/analyze` 只跑一次），並把結果表寫到 `out/check-summary.md`：

```powershell
pwsh -File scripts/check-all.ps1          # 加 -Jobs 0 用上所有核心；-Compiler／-Config 只跑其中幾組，-NoShared 略過格式與 /analyze（CI 的 matrix job 用）
```

也可以逐一執行：

```powershell
pwsh -File scripts/check.ps1 -Stage all -Config Debug
pwsh -File scripts/check.ps1 -Stage all -Config Release
pwsh -File scripts/check.ps1 -Stage all -Compiler clang -Config Debug
pwsh -File scripts/check.ps1 -Stage all -Compiler clang -Config Release
```

`all` 依序執行格式、repository 規範與腳本語法、MSVC 靜態分析、一般編譯、CTest、安裝與已安裝程式的版本檢查。任一步驟失敗立即停止。
repository 規範另外檢查曾經漏掉過的同步：`src/`（含子目錄）的每個 `.cpp` 都在 `CMakeLists.txt` 的 Windows 目標清單裡（Linux 建置自動收集，抓不到漏列）；每個 `tests/*.cpp` 在 `tests/Checks.cmake` 有一行 `check()`、寫在下方「測試範圍」；每個 `src/` 模組在功能地圖的對照表有一列；`src/` 不留 `EXAMPLE_SOLUTION` 死巨集或 `TODO` 註解；Markdown（內附函式庫除外）沒有超過 800 字的單行，表格每一格不超過 300 字（格子寫現在負責什麼，演進放在 ADR 與提交訊息）。名稱都整個比對，註解或較長的名稱不算數。再犯同一種錯時，優先加成這裡的檢查，而不是在 AGENTS.md 多寫一條規則。
`-Compiler` 預設為 `msvc`；設為 `clang` 時，編譯、測試與封裝都使用 clang-cl 的產物。`lint` 仍執行共用 MSVC `/analyze`，不將它當成 Clang Static Analyzer。
MSVC 發布目錄是 `out/package/<Config>/`，Clang 是 `out/package/clang/<Config>/`。

| 檢查 | 單獨命令（前綴均為 `pwsh -File scripts/check.ps1`） |
| --- | --- |
| C++ 格式 | `-Stage format`；自動修正加 `-Fix` |
| 依賴／資料政策、腳本語法與 MSVC 靜態分析 | `-Stage lint -Config Debug` |
| C++ 型別、警告與連結 | `-Stage build -Config Debug` |
| 正式元件整合與 smoke tests | `-Stage test -Config Debug`（先 build） |
| 安裝與版本驗證 | `-Stage package -Config Debug`（先 build） |
| 快速檢查 | `-Stage quick`（格式、repository 政策與腳本語法） |
| Vulkan shader 轉 SPIR-V | `-Stage shaders`：把 `src/shaders/*.vert`、`*.frag` 編進 `src/shaders/SpirV.h`（需要 `glslc` 或 `glslangValidator`；建置本身不需要）。改了 shader 沒重產，`-Stage quick` 會失敗 |

`check.ps1` 預設只用一個建置程序，避免筆電卡住；`-Jobs N` 改為 N 個，`-Jobs 0` 用上所有處理器（CI 使用）。

所有第一方 C++ 編譯使用 `/W3 /WX`，分析使用 `/analyze /analyze:external-`；第三方 GLAD、GLFW（`include/glfw-3.4/`，只編 Win32 後端）、stb_image（`include/stb-2.30/`，只開 PNG）與 volk（`include/volk-1.4.341/`，配 `include/vulkan-headers-1.4.341/` 的 C 標頭，見 [ADR 0022](adr/0022-vulkan-alongside-opengl.md)）分開建置，不套第一方的警告設定。
第三方程式碼都隨 repository 附上原始碼，沒有預先編好的第三方 `.lib`；`lib/` 只剩課程附的 `OpenGL32.Lib`、`GlU32.Lib` 匯入庫，所以任何 Visual Studio 2022 以上的 MSVC 或 clang-cl 都能連結（見 [ADR 0012](adr/0012-remove-fltk.md)）。
初次導入 clang-format 會建立全體 `src/`、`tests/` 的一致格式基準；第三方檔案不重排。

## Hooks

```powershell
git config core.hooksPath .githooks
```

pre-commit 執行 `quick`；commit-msg 檢查 Conventional Commits（雲端環境不裝 hooks，所以 CI 在 PR 上以同一個 `scripts/commit-message.ps1 -Range` 檢查每個提交，見 [operations.md](operations.md#ci)）；pre-push 在 Windows 執行完整 Debug 檢查，在 Linux 執行 `tests/linux/check.sh`（有 MinGW 才含 `win32`），其他系統只跑 `quick`。
hooks 與 CI 使用同一個 PowerShell 入口與 `tools.json`。hooks 只檢查、不修改檔案。CI 的分工與觸發條件見 [operations.md](operations.md#ci)。

## Linux 上的檢查

沒有 Windows 時（例如雲端環境），可以先跑 Linux CI 的同一組檢查：

```sh
tests/linux/install-packages.sh   # Ubuntu 24.04：apt 套件、pipx 裝的 clang-format（tools.json 的版本），沒有 pwsh 時也裝 PowerShell
tests/linux/check.sh              # quick、build、test、win32 依序全跑；也可只給其中幾個，例如 check.sh build test
```

`check.sh` 的每個步驟就是 CI 的一個步驟：`quick` 是 `check.ps1 -Stage quick`；`build` 以 clang 把 `tests/linux` 建到 `out/build/linux`（與 CI 相同開 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON`，沒裝 validation layer 時設環境變數 `ROLLERCOASTERS_REQUIRE_VALIDATION=OFF`）；`test` 在 xvfb 下跑 CTest；`win32` 是 MinGW 語法檢查（`install-packages.sh --only core` 不裝 MinGW）。

`tests/linux/` 只用系統的 OpenGL／GLU、Vulkan loader（`libvulkan1`，lavapipe 當顯卡）與 `stubs/` 裡的 `<windows.h>` 替身，把 `main.cpp`、`TrainView.cpp`、`TrainWindow.cpp`、`TouchpadGestures.cpp`、`WindowsKey.cpp` 以外的原始碼編成 `RollerCoastersCore`，再編全部檢查程式（GLFW 另以 X11 建置一份，給開視窗的 `VulkanPreviewCheck`；需要 X11 標頭）；這五個檔案只做 MinGW 語法檢查。
Windows 的 `CMakeLists.txt` 也一樣：同一組原始碼編成靜態的 `RollerCoastersCore`，程式與每個檢查都連結它，所以每個檔案只編譯（與 `/analyze`）一次，檢查程式也都帶專案的警告設定。檢查只在 `tests/Checks.cmake` 宣告一次，兩邊共用；新增測試時寫好 `tests/<名稱>.cpp`，在那裡加一行 `check(<名稱>)`，再寫進下方「測試範圍」。
Linux 另外開 `-Wshadow` 與 `-Wframe-larger-than=16384`，MinGW 語法檢查開 `-Wshadow=local`，對應 MSVC `/analyze` 最常擋下的 C6246（區域變數遮住外層的同名變數）與 C6262（函式堆疊超過 16 KB），在雲端就能先發現。比 MSVC 稍嚴：lambda 參數與外層同名、或區域變數與成員同名也算，改名即可。
撤銷本機設定可執行 `git config --unset core.hooksPath`。

## 測試範圍

每個檢查開頭的註解寫著它驗證的每一項，這裡只列範圍。

- `WaterWavesCheck`：海面波浪（`WaterWaves`）：模式輪替、高度圖 atlas 的取樣、影格、無縫與疊加；波動方程網格的穩定、擴散、衰減與跟著鏡頭移動；列車入水與尾流、雨滴、視線與海面的交點。從 repo 根目錄執行（讀 `assets/heightmaps/waves.png`）。
- `GestureMotionCheck`：正式 `platform::` event loop／timer（`PlatformLoop.cpp`）與 `ArcBallCam`，以 `InputEvent` 送入事件：手勢平滑、旋轉總量、重設、縮放、俯仰限制、觸控板細小位移、拖曳旋轉與同時縮放。
- `CameraMatrixCheck`：`src/MatrixMath.h` 的矩陣以「點落在哪裡」檢查（perspective、lookAt、ortho、與 `glRotatef`／`glTranslatef` 相同的旋轉與平移、Vulkan 形式），以及正式 `ArcBallCam`、`FlyCam` 算出的視角。
- `FlyCamCheck`：正式 `platform::` event loop／timer 與 `FlyCam`，以 `InputEvent` 送入事件：接續 World 視角、依實際時間移動與放開即停、加速、轉向與俯仰限制、滑鼠與觸控板、調速、失去焦點、地面與場景範圍、視野、`lookAt()` 的平滑轉向。
- `WaterFlowCheck`：水流規則（`src/WaterFlow.*`）：平地擴散 7 格、方向權重、往最近的落差流、繞牆、落地後重新擴散、大海吸收。
- `FrustumCheck`：分塊剔除用的視錐（`src/Frustum.*`）：透視與正交（陰影 pass）視角下哪些盒子看得到。
- `ChaseRigCheck`：`Chase` 相機取景（`src/ChaseRig.*`）：不同列車長度、乘客高度與視野下的構圖、天花板下降低、平滑跟隨；以不同車速模擬穿過隧道與低懸崖（不跳動、不進岩壁、出來後回到原高度），以及繞列車轉動。
- `MobsCheck`：島上動物（`src/Mobs.*`）：每個方塊的每一面都落在皮膚上色的位置、方塊大小與貼圖配置一致、四條腿、可接受的皮膚尺寸。
- `LandRideClearanceCheck`：三種 spline 下島上的方塊與植物不碰到列車，軌道附近沒有水。
- `HeadLookCheck`：Train 視角轉頭（`src/Utilities/HeadLook.*`）：方向、上下限、yaw 回繞、視線上方與視線垂直且朝上。
- `GuiCheck`：方塊遊戲風介面（`src/Ui/*`），不需 OpenGL：像素字型、atlas、GUI 縮放，以及按鈕、開關、循環按鈕、滑桿、清單、自畫區域與文字欄的事件處理。
- `GlfwInputCheck`：GLFW 事件轉 `InputEvent`（`src/Utilities/GlfwInput.*`）：鍵碼、修飾鍵與按住的滑鼠鍵、拖曳、雙擊、滾輪、失去焦點、打字轉成 `Text` 事件。
- `EditKeysCheck`：控制點編輯鍵對照正式 `FlyCam`：Fly 的編輯鍵不與飛行鍵衝突、World／Top 的鍵位不變、在 `KeyBinds` 改鍵後跟著換。
- `PerfStatsCheck`：效能統計（`src/PerfStats.*`、`src/PerfOverlay.*`），不需 OpenGL：階段與景物的計時與累加、GPU timestamp 配對、摘要與 `--benchmark` 報告、F3 畫面在最小 GUI 不超出視窗、記憶體與鐵軌取樣數的顯示。
- `KeyBindsCheck`：可自訂按鍵（`src/KeyBinds.*`）：預設值、修飾鍵比對、衝突判斷、鍵名往返、`data/keybinds.txt` 存讀（含 `Lock Windows Key`），以及正式 `FlyCam` 用給它的鍵飛行。
- `WindowsKeyCheck`：`src/WindowsKey.h` 的 `WindowsKeyGate`：遊戲中吃掉 Windows 鍵、放開跟按下走同一邊、左右鍵各自成對。hook 本身（`WindowsKeyHook`）需要真的 Windows，不在測試裡。
- `GizmoDragCheck`：移動把手（`src/TransformGizmo.*`）找得到滑鼠下的把手，拖曳時點落在滑鼠下，且只沿允許的軸或平面移動。
- `TrackSubdivisionCheck`：鐵軌的自適應細分（`src/TrackSampling.*`）：各種軌道上離曲線與轉角不超過上限、彎道比直線密、點數遠少於固定取樣、順序與弧長正確；`TrackMesh` 依開關切換取樣。
- `TrackInsertCheck`：新增控制點（`src/TrackInsert.*`）後軌道仍經過點擊處、新點的位置與傾斜、列車留在原位、螢幕上找得到滑鼠下的軌道位置。
- `TrackHistoryCheck`：上一步／下一步（`src/TrackHistory.*`）：回到當時的軌道與選取、新修改清掉下一步、只保留最近的步數。
- `TrackSpacingCheck`：弧長表讓枕木等距（控制點很不平均時誤差 2% 內）；快取的軌道網格（`TrackMesh`）的枕木、墊板、道釘與鐵軌結構，軌道不變時不重算、改變時重算。
- `BlockMeshCheck`：分塊 mesh（`src/BlockMesh.*`），不需 OpenGL：44 bytes 頂點的打包與讀回誤差、依材質分段、空的 mesh。
- `RenderCacheCheck`：繪製快取（`src/AdvancedLighting.*`、`src/TrainModel.*`），不需 OpenGL：粗陰影圖何時重畫、列車何時畫進粗圖；車廂位置跨 pass 重用與何時重算。
- `OceanRideClearanceCheck`：三種 spline 下海底的方塊與植物不碰到列車，以正式 `CTrack` 取樣，與挖空景物的程式互相獨立。
- `TexturePackCheck`：zip 的 DEFLATE 解碼與截斷資料、PNG 解碼、zip 與資料夾材質包的開啟、替代與染色、依名稱列出材質包。
- `TwoFingerGestureCheck`：觸控板兩指濾波：靜止不動、純捏合不轉動、純移動不縮放、兩者明顯時同時作用。
- `TrackRoundTripCheck`：正式 `CTrack::writePoints/readPoints` 與真實暫存檔：座標、方向、點數與列車位置歸零；只有 x y z 的舊檔可讀；壞檔時原軌道不變並回報原因；不存在的檔案或資料夾回報失敗；中文檔名可存可讀。
- `AppControlCheck`：命令列解析與錯誤、`checkTrackFile()` 與 `CTrack::readPoints()` 結果一致、PNG 寫入後讀回逐像素相同、空白畫面不算畫出、`--doctor` 的資料夾檢查（隔離的暫存資料夾）。
- `FoldersCheck`：資料夾工具（`src/Folders.*`）以真實暫存資料夾驗證：依副檔名列出與排序、Windows 不能用的檔名、補 `.txt`、`exists()`／`make()`，以及拖進視窗時 `copyInto()` 的複製、略過與改名。
- `VulkanProbeCheck`：選卡（`src/VulkanProbe.*`）：只選能畫圖且 Vulkan 1.3 以上的卡與其優先順序；有 loader 時真的建立 instance 並選到卡（Linux 帶 `--require-loader`，找不到 loader 就失敗）。
- `VulkanPreviewCheck`：真的開 Vulkan 預覽視窗（`src/VulkanPreview.*`、`src/VulkanRenderer.*`）：每幀呈現、縮小視窗時重建 swapchain、1–3 幀在跑與 CPU／GPU 負載、GPU timestamp（Linux 帶 `--require-timestamps`）、設定介面、G 的清除次數調整；島、軌道與列車、海、海床、海中生物與另外兩種海浪都要畫出。`--save`、`--save-island`、`--save-ride` 存圖。
- `GuiParityCheck`：同一個介面畫面分別用 OpenGL（`Ui/GuiGl`）與 Vulkan（`VulkanGui`）畫，逐像素比對，任何顏色差超過 2 就失敗；也檢查頂點格式與投影矩陣。
- `TerrainParityCheck`：平坦小島分別用 OpenGL 固定管線燈光、OpenGL 方塊 shader 與 Vulkan（`VulkanTerrain`）畫：前兩張差超過 2 的像素不多於 0.1%，OpenGL 與 Vulkan 不多於 0.5%（遠處草的透明邊）；`fixedLights()` 的燈光等於 `basicLights()`。
- `RideParityCheck`：小軌道與列車在兩個時刻分別用 OpenGL 與 Vulkan（`VulkanRide`）畫，差超過 2 的像素不多於 0.5%；也檢查 `MatrixMath::rotate` 等於 `glRotatef`，以及 `TrackMesh::triangles()` 與 `TrainModel::parts()` 的資料。
- `SunParityCheck`：小島、軌道與列車在 9:00 與 17:00 分別用 OpenGL（`AdvancedLighting`）與 Vulkan（`VulkanSun`）畫，差超過 2 的像素不多於 1%，且看得到陰影；也檢查陰影圖何時重畫、`SunLight::plan()`，以及 `sun.frag` 裡的 `SkyHorizon.h` GLSL 一字不差（從 repo 根目錄執行）。
- `SeaParityCheck`：從水面上看島的四張（Gerstner 9:00 與 17:00、Height Map、Wave Equation）與往下看魚群的一張，分別用 OpenGL（`PostEffects`）與 Vulkan（`VulkanSea`）畫，差超過 2 的像素不多於 1%（Height Map 與兩個 API 選到不同廠牌的卡時加倍），兩邊的波動方程網格逐格比對。從 repo 根目錄執行。
  也檢查 `src/shaders/` 裡六個海的 shader 等於 `SeaGlsl::port()` 的輸出（改了 `SeaGlsl` 的 GLSL 就帶 `--write-shaders` 重寫，再跑 `-Stage shaders`）、`sun.frag` 的焦散 GLSL 與 `UnderwaterOptics.h` 一致、uniform 的排列。
- `SavedOptionsCheck`：`data/options.txt`（`src/SavedOptions.*`）：寫入讀回、空白與 Windows 換行、不認得的 renderer 與行、存兩次內容相同。
- `VersionCheck`：啟動正式 executable 的 `--version`，不建立 GUI。

Vulkan 的檢查在 `tests/linux` 帶 `--require`（llvmpipe 與 lavapipe）與 `--require-validation`（CI 以 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON` 設定，沒裝 validation layer 就失敗），validation layer 要 0 錯誤；沒有 Vulkan 顯卡或視窗的電腦（Windows 的 runner）跳過。parity 測試的 `--save <prefix>` 寫出比對的 PPM。
五個 parity 測試共用 `tests/ParityCheckSupport.h`：640×480 的畫面、`expect()` 與失敗計數、OpenGL 讀回、`--save` 寫的 PPM 與差異像素的計數。除了 `GuiParityCheck`（要求 0 個差異像素），另有第二個條件：任何位置的 8×8 方塊裡，差超過 16 個色階的像素不能多於 48 個，否則視為一邊漏畫了小東西（遠處的列車、一群魚只佔畫面不到 1%，比例條件抓不到）。lavapipe 上最密的方塊是 13 個；在其他顯示卡上跑時看測試印出的數字。
測試有明確 timeout，找不到測試時視為失敗；Release 的檢查不用會被移除的 `assert`。
相機測試使用真實時間；忙碌機器可能受排程影響，失敗時檢查 CTest 日誌，保留原失敗證據。
這些測試未涵蓋實際 GPU 畫面與 Windows 觸控訊息，也未涵蓋數字以外的文字（例如 `a b c` 仍讀成 0）等其他損壞軌道檔。實際畫面用 `scripts/control-app.ps1` 在 Windows 上截圖驗證，觸控與手感仍需手動檢查；兩者都依 [驗證流程](../.agents/skills/verify-app/SKILL.md)。
