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
repository 規範另外檢查曾經漏掉過的同步：`src/`（含子目錄）的 `.cpp` 都在 `CMakeLists.txt` 的 Windows 目標（`Utilities`、`RollerCoastersCore`、`RollerCoasters`）清單裡（Linux 建置自動收集，抓不到這種漏列）、每個 `tests/*.cpp` 在 `tests/Checks.cmake` 都有一行 `check()` 並寫在下方「測試範圍」裡、每個 `src/` 模組（含子目錄）在功能地圖的對照表裡都有對應列、`src/` 第一層沒有程式檔、檔名不重複（不分大小寫）、生成世界的每個 `Land*.cpp`／`Sea*.cpp` 都有編譯時間戳並寫進 `buildStamps()`（世界存檔的 key）、`src/` 不留 `EXAMPLE_SOLUTION` 死巨集或過時 `TODO` 註解、`.githooks/` 的 hooks 與 `*.sh` 腳本在 git 裡是可執行檔（`git ls-files -s` 的 mode `100755`；Linux、macOS 的 git 會略過不可執行的 hook，Windows 上新增的檔案卻是 `100644`，修正用 `git update-index --chmod=+x <檔案>`）、repository 內所有 Markdown（內附函式庫除外）沒有超過 800 字的單行。名稱都整個比對（清單裡的路徑、`check(` 開頭的行、反引號裡的名稱），註解或包含它的較長名稱不算數。再犯同一種錯時，優先把它加成這裡的檢查，而不是在 AGENTS.md 多寫一條規則。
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
| Vulkan shader 轉 SPIR-V | `-Stage shaders`：把 `src/Render/shaders/*.vert`、`*.frag`（與它們 `#include` 的 `.glsl`）編進 `src/Render/shaders/SpirV.h`（需要 `glslc` 或 `glslangValidator`；建置本身不需要）。目前的 `SpirV.h` 用 glslang 15.3.0 的 `glslangValidator` 產生；16 之後的版本會輸出 renderer 沒有啟用的 `DemoteToHelperInvocation`，不要混用。改了 shader 沒重產，`-Stage quick` 會失敗 |

`check.ps1` 預設只用一個建置程序，避免筆電卡住；`-Jobs N` 改為 N 個，`-Jobs 0` 用上所有處理器（CI 使用）。

所有第一方 C++ 編譯使用 `/W3 /WX`，分析使用 `/analyze /analyze:external-`；第三方 GLAD、GLFW（`include/glfw-3.4/`，只編 Win32 後端）、stb_image（`include/stb-2.30/`，只開 PNG）與 volk（`include/volk-1.4.341/`，配 `include/vulkan-headers-1.4.341/` 的 C 標頭，見 [ADR 0022](adr/0022-vulkan-alongside-opengl.md)）分開建置，不套第一方的警告設定。
第三方程式碼都隨 repository 附上原始碼，沒有預先編好的第三方 `.lib`；`lib/` 只剩課程附的 `OpenGL32.Lib`、`GlU32.Lib` 匯入庫，所以任何 Visual Studio 2022 以上的 MSVC 或 clang-cl 都能連結（見 [ADR 0012](adr/0012-remove-fltk.md)）。
初次導入 clang-format 會建立全體 `src/`、`tests/` 的一致格式基準；第三方檔案不重排。

## Hooks

```powershell
git config core.hooksPath .githooks
```

hooks 在 git 裡必須是可執行檔（mode `100755`），否則 Linux、macOS 的 git 只印出「hook was ignored」的提示就略過；`quick` 會檢查這一點。
pre-commit 執行 `quick`；commit-msg 檢查 Conventional Commits（雲端環境不裝 hooks，所以 CI 在 PR 上以同一個 `scripts/commit-message.ps1 -Range` 檢查每個提交，見 [operations.md](operations.md#ci)）；pre-push 在 Windows 執行完整 Debug 檢查，在 Linux 執行 `tests/linux/check.sh`（有 MinGW 才含 `win32`），其他系統只跑 `quick`。
hooks 與 CI 使用同一個 PowerShell 入口與 `tools.json`。hooks 只檢查、不修改檔案。CI 的分工與觸發條件見 [operations.md](operations.md#ci)。

## Linux 上的檢查

沒有 Windows 時（例如雲端環境），可以先跑 Linux CI 的同一組檢查：

```sh
tests/linux/install-packages.sh   # Ubuntu 24.04：apt 套件、pipx 裝的 clang-format（tools.json 的版本），沒有 pwsh 時也裝 PowerShell
tests/linux/check.sh              # quick、build、test、win32 依序全跑；也可只給其中幾個，例如 check.sh build test
```

`check.sh` 的每個步驟就是 CI 的一個步驟：`quick` 是 `check.ps1 -Stage quick`；`build` 以 clang 把 `tests/linux` 建到 `out/build/linux`（與 CI 相同開 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON`，沒裝 validation layer 時設環境變數 `ROLLERCOASTERS_REQUIRE_VALIDATION=OFF`）；`test` 在 xvfb 下跑 CTest；`win32` 是 MinGW 語法檢查（`install-packages.sh --only core` 不裝 MinGW）。

`tests/linux/` 只用系統的 OpenGL／GLU、Vulkan loader（`libvulkan1`，lavapipe 當顯卡）與 `stubs/` 裡的 `<windows.h>` 替身，把 `main.cpp`、`TrainView.cpp`、`TrainWindow.cpp`、`TouchpadGestures.cpp`、`WindowsKey.cpp` 以外的原始碼編成 `RollerCoastersCore`，再編全部檢查程式（GLFW 另以 X11 建置一份，給開視窗的 `VulkanPreviewCheck`；需要 X11 標頭）。

程式本身在 Linux 上用根目錄的 `CMakeLists.txt` 建置（`linux` preset，見 README「在 Linux 上建置」與 [ADR 0033](adr/0033-linux-build.md)），`main.cpp`、`TrainView.cpp`、`TrainWindow.cpp` 也在那裡以 clang `-Wall -Werror` 編譯；`TouchpadGestures.cpp`、`WindowsKey.cpp` 與各檔案 `#ifdef _WIN32` 裡的部分只有 Windows 版，在 Linux 上只做 MinGW 語法檢查。改到前端（視窗、輸入、`main.cpp`）時，Linux 上再跑一次：

```sh
cmake --preset linux && cmake --build --preset linux-release
ctest --test-dir out/build/linux-app -C Release --output-on-failure      # VersionCheck
xvfb-run -a out/build/linux-app/Release/RollerCoasters --doctor          # 沒有螢幕時用 Xvfb
xvfb-run -a out/build/linux-app/Release/RollerCoasters --renderer vulkan --screenshot /tmp/vk.png --size 960x540
```

根目錄的 Linux 建置只加 `VersionCheck`；`tests/Checks.cmake` 的檢查在 Linux 上由 `tests/linux` 跑（它的替身 `windows.h` 也抓 Windows SDK 巨集會吃掉的名稱）。
Windows 的 `CMakeLists.txt` 也一樣：同一組原始碼編成靜態的 `RollerCoastersCore`，程式與每個檢查都連結它，所以每個檔案只編譯（與 `/analyze`）一次，檢查程式也都帶專案的警告設定。檢查只在 `tests/Checks.cmake` 宣告一次，兩邊共用；新增測試時寫好 `tests/<名稱>.cpp`，在那裡加一行 `check(<名稱>)`，再寫進下方「測試範圍」。
Linux 另外開 `-Wshadow` 與 `-Wframe-larger-than=16384`，MinGW 語法檢查開 `-Wshadow=local`，對應 MSVC `/analyze` 最常擋下的 C6246（區域變數遮住外層的同名變數）與 C6262（函式堆疊超過 16 KB），在雲端就能先發現。比 MSVC 稍嚴：lambda 參數與外層同名、或區域變數與成員同名也算，改名即可。
撤銷本機設定可執行 `git config --unset core.hooksPath`。

## 測試範圍

共用的寫法放在 `tests/` 的標頭檔，新的檢查直接 include，不要再抄一份：`Expect.h`（`expect()` 印出每一項並計數）、`PictureCheck.h`（畫圖比對的檢查：`--require`、`--require-validation`、`--save` 的解析，OpenGL 與 Vulkan 的隱藏視窗，讀回畫面、比較、存 PPM）、`TestTrack.h`（一圈小軌道）。

- `WaterWavesCheck`：海面波浪模式（`WaterWaves`）：模式輪替、atlas 切成影格與三軸重複的三線性取樣（與 GL 一致）、repo 內高度圖的影格數、無縫與循環、三層疊加後的波高與平均；波動方程網格的穩定條件、石頭只壓下落點、波前以約 c 的速度擴散且是圓的、漣漪會衰減且長時間不發散、網格跟著鏡頭整格移動時漣漪留在世界原處、跳太遠時清空；列車衝入／衝出海面、貼水面尾流、停著或在深水不擾動、瞬移不算；雨滴數量與範圍；視線與海面的交點。在 repo 根目錄執行（讀 `assets/heightmaps/waves.png`）。
- `GestureMotionCheck`：正式 `platform::` event loop／timer（`PlatformLoop.cpp`）與 `ArcBallCam`，以 `InputEvent` 送入事件，涵蓋手勢平滑度、總旋轉量、重設、水平線、縮放、俯仰限制、觸控板細小位移立即套用、空白處拖曳旋轉、旋轉與縮放同時作用及拖曳中縮放。
- `CameraMatrixCheck`：相機矩陣（`src/Render/Common/MatrixMath.h`，Vulkan 搬遷步驟 1）以「點落在哪裡」檢查而不是比對公式：perspective 的近、遠平面是深度 -1、1，視野上下緣是 y ±1、寬是高的 aspect 倍、w 是前方距離；lookAt 把眼睛放到原點、看的點放到正前方（-z）、上仍是上、斜的 up 會被扶正、三軸互相垂直且長度 1；ortho 的盒子角落是 -1..1、遠近不縮放、遠平面在相機後方時深度反過來（Top 視角）；rotationX、translation 與 glRotatef、glTranslatef 相同，`multiply(a, b)` 先做 b；Vulkan 形式 y 翻轉、深度 0..1。正式的 World（`ArcBallCam`）相機：環繞中心在正前方相機距離處、在畫面中央、view 只旋轉不縮放；Fly（`FlyCam`）相機：眼睛在原點、面向的方向在正前方、天空朝上、視野到畫面上緣。
- `EraLayerCheck`：遠征的三個時代（`src/World/EraLayer.*`，不需視窗）：過去、荒廢與甦醒時七個區域的窗光、煙、機械與植被，平順過渡而且與幀長無關，隧道最暗時一次換完並只回報一次，五座舊橋各自斷與修，存讀。
- `ExpeditionPlayCheck`：遠征玩起來的樣子（`src/App/ExpeditionCutscene.*`、`JourneyHud.*`、`JourneyGame.*`，不需視窗）：開場三幕與每個鏡頭的時間、隧道裡換軌道時全黑、每個鏡頭之內鏡頭與列車沒有跳動、列車只剪一次、交給玩家時停在同一處，任何時候按住都跳到同一個結尾；四種順序的五次重逢（規則仍在，遊戲裡先收起來）、每人的聲部，十處回聲，終章與之後的自由遊玩；步行、游泳與滑翔找到東西，人與列車的位置存讀，沒有人的列車不會自己開走，沙盒；斷橋上的海燈不亮、不算數也不畫光暈；四張教學卡片的順序、淡入淡出與存檔；各模式的文字、卡片與黑邊在 640×480 都不超出畫面。
- `ExpeditionPuzzlesCheck`：遠征的收集與謎題（`src/Track/ExpeditionPuzzles.*`，不需視窗）：五位旅人 120 種順序結果相同，藍圖各級的規則與沙盒，潮汐閘門對照 `WaveGrid` 的真實水波、連續幾道才會開，懷錶與三處限時景色，天氣，沒下雨時沒有雨聲、離停著的火車頭 15 單位以外聽不到爐火，57 張票券與它們的小加成，六樣找得到的東西各給什麼、只給一次，大鐘響過人影才出現、七分鐘後淡掉，剪貼簿，存讀、舊存檔與亂寫的內容。
- `FlyCamCheck`：正式 `platform::` event loop／timer 與 `FlyCam`，以 `InputEvent` 送入事件，涵蓋由 World 視圖矩陣接續、視角差補償、WASD／空白鍵／Shift／QE 依實際時間移動與放開即停、Ctrl 加速、方向鍵轉向與俯仰限制、拖曳看、滑鼠看、滾輪調速、觸控板捲動／捏合／平移、速度按鍵與失去焦點時停止、地面（含 `setGround()` 降低與升高後不跳動）與場景範圍限制、視野設定與上下限，以及 `lookAt()` 走短邊平滑轉向且使用者轉頭時立即讓出。
- `WaterFlowCheck`：水流規則（`src/World/WaterFlow.*`）：平地擴散 7 格、方向權重（999、落差在鄰格下方為 0、4 格內最短路徑）、只往最近落差流、超出 4 格時平均擴散、繞牆搜尋、落地後從水位 1 重新擴散、大海吸收。
- `FrustumCheck`：分塊剔除用的視錐判斷（`src/Render/Common/Frustum.*`）：透視視角前方的盒子看得到，後方、遠平面外、側邊外的看不到，跨過邊界的仍算看得到；正交（陰影 pass）視角移動後跟著移動。
- `ChaseRigCheck`：`Chase` 相機取景（`src/Edit/ChaseRig.*`）：不同列車長度、乘客高度與視野下，最後一位乘客的頭在畫面下半約一半處、列車前端在畫面內；列車越長退得越遠、乘客越高架得越高；有天花板時相機不高於天花板、不比下限更近，天花板比乘客頭高一格半以上時頭仍在畫面中線以下；平滑跟隨朝目標前進且不超過；以每秒 60 幀、每秒 20、60、150、300 單位（慢速到 Speed 10）各模擬一次穿過隧道與低懸崖：鏡頭每幀移動不超過 0.14、速度每幀變化不超過 0.02（不跳動、不頓一下）、抵達頂下時已經降好、不進岩壁、不比乘客身高 1.5 倍更近、出來後回到原本高度；繞列車轉動時不轉不動、往右拖視線往右、與轉軸距離不變、可繞到正前方往回看、視線傾斜停在 80 度。
- `MobsCheck`：島上動物的模型與皮膚（`src/World/Mobs.*`）：羊、豬、牛每個方塊的每一面都落在內建皮膚有上色的位置（材質包同樣配置的皮膚因此也對得上），站立方塊的大小與貼圖配置一致，各有四條腿；只接受方塊遊戲的皮膚尺寸（64 x 32 的倍數，或 64 x 64 配置）。步驟 10b 起也測 `square()`（64 x 32 補成 64 x 64，下半透明）與 `quads()`：每個方塊六面、落在矩陣放的位置、法線單位長、貼圖座標在正方形上半、只有腿隨步伐動、只有羊毛染色。
- `LandRideClearanceCheck`：三種 spline 下島上的方塊與植物不碰到列車，軌道左右 6、下方 6 到上方 10 單位內沒有水；島上的地標都還在（`LandWorld::landmarks()`：村莊 8 間房、教堂、風車、城堡、燈塔、營地、櫻花林、巨橡樹、叢林神殿），一棟建築讓位時不能佔掉另一個地標要的地（小屋往東讓開風車葉片時營地曾整個消失）。
- `LandWindingCheck`：兩座島（風景島與編輯用的平坦小島，`LandWorld::takePacked`）與海底（`OceanWorld::takePacked`，含格子外的海床），不需 OpenGL，方塊 mesh 中貼圖沒有鏤空（`PixelArt::solid()`）的每個面，從法線那一側看都是逆時針（四邊形拆成的兩個三角形都檢查），因為 `LandWorld::draw` 與 `OceanWorld::draw` 會剔除它們的背面；有鏤空的貼圖（樹葉、花、海草）保留兩面，不檢查；切成三角形的面（岩漿的側面）重複一個角，面積為零的那半不算反向。
  水面也要逆時針（鏡頭在水裡時兩面分開畫），同一個位置的水面頂點要一起動，否則面與面之間會有細縫。
- `LavaSeamCheck`：風景島（不需 OpenGL）岩漿附近每個面的每條邊，都要接上另一個面（沿它的邊或穿過它的面）或藏在岩漿表面下，否則就是會透出天空亮點的裂縫。
- `SceneCamerasCheck`：五個相機（`src/Edit/SceneCameras.*`）不開視窗：World 與 Top 切到 Fly 時從同一個地方接手、離開 Fly 放開滑鼠、`FOV` 傳到 Fly、Train 拖曳轉頭與 `R` 看回前方、Chase 在列車後上方，軌道上方有屋頂時降到屋頂下。
- `HeadLookCheck`：Train 視角轉頭（`src/Utilities/HeadLook.*`）：起始看正前方、yaw 正值往右、pitch 停在上下限、yaw 跨過 ±180 度回繞、可轉到正後方，視線上方始終與視線垂直且朝上。
- `GuiCheck`：方塊遊戲風介面（`src/Ui/*`）不需 OpenGL：像素字型的寬度、下伸與未知字元、atlas 內容與配置、自動 GUI 縮放，以及按鈕按下即觸發且只觸發一次、空白處不吃事件、停用的按鈕不觸發、開關翻轉、循環按鈕左鍵往後右鍵往前並回繞、滑桿按下設值、拖出範圍時夾住、放開後停止、清單滾輪捲動到底即停、滾輪換成整列（一次三格捲三列、兩個半格捲一列、反方向捲回，`wheelRows()`）、點選滑鼠下的列、清單與自畫區域（世界清單）的雙擊各回報一次，以及文字欄接收打字與 Backspace、只收可印的 ASCII、到長度上限為止；自畫清單（按鍵設定）只在滑鼠在上面時收到一次滾輪，固定文字顏色的按鈕同樣只觸發一次。
- `GlfwInputCheck`：GLFW 事件轉 `InputEvent`（`src/Utilities/GlfwInput.*`）：字母、數字、符號、F 鍵與數字鍵盤的鍵碼，修飾鍵與按住的滑鼠鍵，拖曳、雙擊的時間與距離、`forgetClick()` 之後不算雙擊，滾輪方向，失去焦點時清掉按住的狀態，打的字轉成 `Text` 事件（Unicode 碼位）。
- `EditKeysCheck`：控制點編輯鍵位對照正式 `FlyCam`：Fly 下沒有飛行鍵是編輯指令、Fly 的編輯鍵都是 `FlyCam` 不用的鍵、World／Top 的鍵位不變；在 `KeyBinds` 改鍵後指令跟著換到新鍵、舊鍵失效，沒改的指令不受影響。
- `PointEditorCheck`：控制點編輯（`src/Edit/PointEditor.*`）不開視窗，直接餵滑鼠鍵盤事件：點選並拖曳時點跟著滑鼠、只選取不算一步、`G` 移動後 `Esc` 放回、`G` 再 `X` 只沿 x 軸、`Shift` + `D` 點軌道新增並拖曳只算一步、坐車時不能編輯；Fly 建造的中鍵選取、右鍵放點、左鍵刪點（至少留四點），`G` 拿起的點跟著視角走、滾輪調遠近、`Esc` 放回、左鍵放下。
- `EditingAidsCheck`：Vulkan 搬遷步驟 10g 的編輯輔助（不需顯卡）：控制點的形狀（`src/Edit/ControlPointShape.*`：九個 quad、法線 1 長、`orient` 轉到哪尖端就在哪）、沿視線點選（打到尖端、側面、底面，兩點前後重疊選近的，旁邊 1 像素仍算、遠一點不算）、`EditOverlay::Painter` 的線寬與淡邊、穿過相機的線被切在近平面、全在相機後面的不畫、圓點與方點的大小、把手畫得出來，以及 `Gui::shapes()` 排在元件之前、新的一幀清空。
- `PerfStatsCheck`：效能統計（`src/Perf/PerfStats.*`、`src/Perf/PerfOverlay.*`）不需 OpenGL：關閉時不記錄、幀外的 Update 算進下一幀、階段巢狀自己只算一次、景物跨階段累加、CPU 工作不含 Swap、GPU timestamp 依打點順序配對且數量不符時忽略（`PerfMarks` 巢狀只打一次、`gpuTimes()` 只收一次）、幀成本取 CPU 與 GPU 較慢者、摘要的 fps／平均／最小／最大／95%、實際顯示的間隔（相鄰兩幀開始之間，平均與中位數，間隔不均時兩者不同，只有一幀時為 0）、`PerfScope` 回報給目前的 `PerfStats`、`--benchmark` 報告列出最大的成本、幀被驅動上限卡住時 `shown:` 一行註明（成本 8 ms、中位數 16.67 ms，或只有平均 12.2 ms 明顯較長），以及 F3 畫面在最小 GUI（320×240）時不超出視窗；程式的記憶體讀得到，`Mem:` 一行的格式，F3 左欄顯示它；鐵軌取樣數一行（`Rails:`，自適應或固定）的格式。
- `KeyBindsCheck`：可自訂按鍵（`src/Edit/KeyBinds.*`）：預設值就是原本的鍵、指令要修飾鍵完全相符（`Ctrl+Z` 不是 `Ctrl+Shift+Z`）而 Fly 自己的鍵不管修飾鍵、左右 Shift／Ctrl 視為同一鍵、預設沒有衝突而同一相機下共用的鍵算衝突（Train 的 R 與編輯的 R 不算）、`Reset`、單按修飾鍵當按鍵、所有鍵名讀回同一個鍵、`data/keybinds.txt` 存回讀回一致且跳過讀不懂的行、`Lock Windows Key` 預設開、關掉會存回讀回且 `Reset All` 不動它（舊檔沒有這行時是開），以及正式 `FlyCam` 用給它的鍵飛行。
- `WindowsKeyCheck`：遊戲中的 Windows 鍵（`src/App/WindowsKey.h` 的 `WindowsKeyGate`）：遊戲中按下、重複與放開都吃掉，選單中按下的放開也照樣傳給系統（就算中途回到遊戲），遊戲中按下的放開也照樣吃掉（就算中途開了選單），左右鍵各自成對，沒有按下的放開不吃。hook 本身（`WindowsKeyHook`）需要真的 Windows，不在測試裡。
- `GizmoDragCheck`：移動把手（`src/Edit/TransformGizmo.*`）找得到滑鼠下的把手，拖曳時點正好落在滑鼠下，且只沿把手允許的軸或平面移動。
- `TourAudioCheck`：離線取樣相同時刻，比較左右聲道、起訖靜音、重播及跳轉結果，不需要音訊裝置。
- `TourShowCheck`：以 60 Hz 取樣完整演出，確認路線只繞一次、視角有界、海底日照及結尾暮色，並確認各段有產生額外的 3D 物件。
- `RailNetworkCheck`：點亮群島的軌道網與列車的路（`src/Track/RailNetwork.*`、`RailRoute.*`，不需視窗）：落點就在指的地方，坡度、彎度與離地高度，從四面八方接回既有軌道，切開中段成岔路、拆掉後接回去，復原與重做，存檔；五個以上錨點、兩個岔路與一個環；列車在隨機鋪成的網上開 32 公里，選岔路、調頭，位置與方向沒有跳動，也不會卡死。
- `HandWorksCheck`：用手做的機關與自己掛的車（`src/Track/HandWorks.*`、`MachineShapes.*`、`src/World/WorkPlaces.*`，不需視窗）：做到一半放開會留著；列車從兩個方向都平順停在關著的地方前面，不能在另一邊上車或叫車，做完才過得去；三個調車場扳道岔、倒車掛上、開出去、留下與取回；自動玩家開很遠也不會多一節；存讀，舊存檔不會被切斷；盒子的數量與順序不變。
- `HandReachCheck`：用真的 `PlayerController` 走、游、潛、爬、滑翔到每個機關、道岔與擋住車的東西（不需視窗），以及岩柱從哪一面都爬不上去；六樣找得到的東西只有潛水或滑翔拿得到，用走的都到不了，鐘繩走路就拉得到。
- `JourneyCheck`：點亮群島（`src/Track/Journey*`、`src/World/Realm*`、`Archipelago.*`，不需視窗）：舊鐵路全線相通、沒有縫、處處有東西撐著、沒有方塊擋住列車；自動玩家把它整條騎過、經過每個車站與區域、點亮旁邊的六盞大燈，半路存檔再讀回來一樣；自己鋪的軌道上有坡更快更亮，行進中調頭；從車站旁岔出去亂走不會走到鋪不下去；挖開的地完全復原；快速移動時地圖每一刻剛好被蓋一次。遠征：舊鐵路剩 55–60%，五個斷口都能用第一級藍圖修好，修完後列車接到五位旅人；沒有遠征欄位的舊存檔照樣讀回；換軌道時列車不跳；沒有一個方塊碰到六節車的車身；開到軌道盡頭油門回到停，倒車時加油門先回到停，車廂數經過站名、小鎮與存檔都不變，接上軌道後停著的、滑行的、沒有人的與被叫來的列車都不自己開走（`checkWaits()`）；藍圖不夠時不能鋪；太陡會滑回前一個錨點；六層配樂的淡入淡出。
- `JourneyTestModeCheck`：點亮群島的測試面板（`src/App/JourneyTestMode.*`，不需視窗）：每個按鈕有自己的名字，每種事件、車站、斷橋、天氣與車廂數都找得到；用滑鼠與方向鍵都按得到，翻頁、開關；最小的畫面放得下，文字不超出按鈕。
- `PlayerControllerCheck`：點亮群島走路的人（`src/Edit/PlayerController.*`，不需視窗）：走與跑的速度、上一格、爬一格、擋牆與沿牆滑、跳的高度、跳車帶著速度、滑翔傘開收與下沉率、俯衝與減速、熱氣流上升、浮在水面、上岸、水波 callback、潛水（放開後深度不變、跟著視線往上下游、撞到海底與牆停住、深處不攪動海面、浮起後能上岸）、走在鐵軌與車廂上、被車推開、長短不一的影格結果相同。
- `DroneBuilderCheck`：工程無人機（`src/Edit/DroneBuilder.*`，不需視窗）：訊號半徑與升級、人與連通錨點的圓、單獨的錨點沒有訊號、輪廓、邊緣平順減速、預覽的顏色、終點或中途超出訊號時不能鋪並指出在哪裡、復原與重做的全額退回、叫車與把列車放到軌道上，而且點亮的燈、找到的地方、蒸汽與復原紀錄都還在。
- `TourStoryCheck`：Auto Ride 的故事（`src/Track/TourStory.*`）：光以 60 Hz 走完全程不跳動、不離開列車、在海裡不穿進岩石；五種顏色到了才有、熄滅時不發光、亮回來時全部都在、各自飛到同色火箭的發射點，光最後停在最後一顆星的中心；黑龍回來時頭朝前、離列車夠遠並跟在光後面；字幕一次一行、只用字型有的字元、最小的介面也放得下，最後一行留到停車；跳轉後畫面相同。
- `TrackSubdivisionCheck`：鐵軌的自適應細分（`src/Track/TrackSampling.*`）：B-spline 與 Cardinal 在起始軌道、長直線加急彎的跑道形與點分布不均的爬坡上，每一段直線離曲線不超過誤差上限、轉角不超過上限（已切到最細的尖點除外），彎道的取樣密度遠高於直線、總點數遠少於固定取樣；取樣從 u = 0 依序到整圈終點、都在曲線上、累積長度與細分量測差 0.2% 以內；Linear 只取控制點與轉角兩側的點；`TrackMesh` 依開關用自適應或固定取樣，切換時重算。
- `TrackInsertCheck`：新增控制點（`src/Edit/TrackInsert.*`）後軌道仍經過點擊處、新點插在前後兩點之間並內插傾斜、列車留在原位、螢幕上找得到滑鼠下的軌道位置。
- `TrackHistoryCheck`：上一步／下一步（`src/Edit/TrackHistory.*`）回到當時的軌道與選取、下一步能前進、新修改清掉下一步、點數不變時列車留在原位、只保留最近的步數。
- `TrackSpacingCheck`：弧長表讓枕木等距，控制點分佈很不平均時，以獨立的細分弧長量測誤差仍在 2% 以內；快取的軌道網格（`TrackMesh`）每根枕木六個面、每根枕木上兩組鐵墊板加道釘、24 條鐵軌 strip（每根鐵軌斷面 12 個面）長度相同、第一條從左軌軌頭頂面的左緣開始，枕木中心落在軌道上、法線為單位長，軌道不變時不重算，移動控制點、改樣條或加點時重算。
- `BlockMeshCheck`：方塊世界的分塊 mesh（`src/Render/Common/BlockMesh.*`）不需 OpenGL：每個頂點 44 bytes，依材質順序排、每個非空材質一段並帶它的材質名稱與特殊材質標記（同一張貼圖、標記不同時分成兩段畫），位置、材質座標與光照資料原樣保留，法線與顏色轉成 byte 後讀回的誤差在半格內（軸向法線完全相同），記住最後一個頂點，空的 mesh 什麼都不畫；`PixelArt::solid()` 以 alpha 128 為界判斷貼圖有沒有鏤空（石頭、泥土沒有，橡樹葉、高草有），沒上傳過的名稱不算沒有鏤空；`counterClockwiseFront()` 和三角形實際投影到螢幕上的繞向一致：一般相機保持逆時針，水面倒影的鏡像與 Top 視角（near 在 far 後面的 ortho）翻成順時針。
- `MaterialsCheck`：特殊材質（`src/Render/Common/Materials.*`）不需 OpenGL：材質標記與遮罩編碼後讀回相同，預設值合理（金屬的 metallic 為 1、寶石低粗糙度、只有岩漿發光），uniform 陣列的順序與 F0 = 0.16 r²，`data/materials.txt` 存了再讀回相同，看不懂的行、未知的名稱與超出範圍的數字略過（保留原值），`Reset` 回預設，檔案寫入與讀回。
- `RenderCacheCheck`：繪製快取（`src/Render/OpenGL/AdvancedLighting.*`、`src/Track/TrainModel.*`）不需 OpenGL：遠處粗陰影中心對齊粗格點與遲滯範圍（不因跨格邊來回重畫）、光源方向／靜態場景鍵／投射範圍改變或失效時重畫，列車只在從光看去超出細圖核心時才畫進粗圖；列車各節車廂位置與彎道資料在同幀多個 pass 重用，列車前進、換樣條或移動控制點時重算，`vehiclePositions()` 與快取的車廂位置相同。
- `RenderPlanCheck`：Video Settings 各級畫多少（`src/Render/Common/RenderPlan.*`，ADR 0032 第 3 期）不需顯卡：`Shadows` 每一級兩張陰影圖的邊長（Off 不畫、只留 Low 那張 1024、Low 只有 1024 細圖、Medium 1024＋2048、High 2048＋4096、Ultra 4096＋4096，第 4 期；Lighting Classic 時只留 Off 那張小圖），Low 以上每一級畫的 texel 比下一級多、不認得的級數照 High；`SunLight::plan()` 照每一級的大小算細圖的 texel，Low 沒有粗圖；級數名稱讀回、`on` 是 High、不認得的拒絕；預設檔給的級數，High 上改 Ultra 是 Custom、Classic 不管級數；`shadows:ultra` 寫入讀回、舊檔的 `shadows:on` 保留預設檔的級數；`--shadows low|on` 與拒絕不認得的值。
  第 3b 期：`Water Reflections` 每一級的倒影（Off 不畫、Low 1/8、Medium 與 High 1/4、Ultra 1/2，只有 High 與 Ultra 追蹤畫面反射）與 `SeaPlan::reflectionSize()` 的除法（無條件進位、至少 1、除數不對照 4）、`Underwater` 光柱的步數（Fancy 40、Fast 16）；預設檔給的兩項（Low 是 Off＋Fast，第 4 期），High 上改 Fast 是 Custom、Classic 不管；`waterReflections:`、`underwater:` 寫入讀回與拒絕不認得的值、F3 那一行；`--water-reflections`、`--underwater` 與拒絕不認得的值。
  第 3c 期：`SSAO` 每一級探的點數（Off 0、Low 8、Medium 12、High 16、Ultra 24，不認得照 High）、`Particles` 畫的比例（All 全部、Decreased 一半、Minimal 四分之一，四捨五入、有就至少 1）、`Clouds` 的雲（Off 都不畫、Fast 都簡化、Fancy 天空細緻，水面自己算的天空一律簡化）；預設檔給的三項，Classic 不管、High 上改 Ultra SSAO 是 Custom；`ssao:`、`particles:`、`clouds:` 寫入讀回，舊檔 `ssao:on` 是 High、`ssao:off` 是 Off，不認得的值保留預設檔的；F3 那一行；`--ssao`、`--particles`、`--clouds` 與拒絕不認得的值。
  第 3d 期：`Ultra` 預設檔（High 再把 Shadows、Water Reflections、SSAO 調到 Ultra；High 上把這三項調到 Ultra 就是 Ultra）、`RenderPlan::renderSize()`（四捨五入、至少 1，1–99 以外照視窗）、預設檔不動 Render Scale、`graphics:ultra` 與 `renderScale:` 寫入讀回（不在 50、60…100 的值不收）、F3 那一行、`--render-scale` 與 `--graphics ultra`，拒絕不認得的值。
- `OceanRideClearanceCheck`：三種 spline 下海底的方塊與植物不碰到列車，以正式 `CTrack` 取樣，與挖空景物的程式互相獨立。
- `TexturePackCheck`：zip 的三種 DEFLATE 區塊解碼與截斷資料、PNG 解碼與取動畫第一格、zip 與資料夾材質包的開啟、替代與染色、不是材質包的資料夾被拒絕、依名稱列出材質包。步驟 10i 起也檢查軌道的圖（`trackPictures()`：材質包的鐵塊、沒有木板時用內建）。
- `TwoFingerGestureCheck`：觸控板兩指濾波，驗證靜止不動、純捏合不轉動、純移動不縮放、兩者明顯時同時作用。
- `TrackRoundTripCheck`：正式 `CTrack::writePoints/readPoints` 與真實暫存檔，驗證座標、方向、控制點數與載入後列車位置歸零；只有 x y z 的舊檔仍可載入；點數不合法、空檔、點的行數少於宣告或某行缺 x y z 時，原軌道與列車位置不變，並且傳回說明原因的錯誤文字；不存在的檔案與寫進不存在的資料夾也回報失敗；中文檔名（UTF-8 路徑，Windows 上以 `_wfopen_s` 開啟）可存可讀。
- `SubdivisionSurfaceCheck`：Catmull-Clark 細分曲面（`src/Track/SubdivisionSurface.*`）：每一步的頂點、邊、面數量與 Euler 公式、網格封閉且朝外；立方體第一步與極限的頂點位置、法線越來越平滑；拉伸控制網格等於拉伸曲面；平面與規則網格不變形；開放邊界與摺痕的曲線規則、越銳利體積越大、法線不跨摺痕；貼圖座標平均切開；桶形控制網格的體積。圓滑的列車（`TrainModel::setSubdivision()`）每一級的部件、貼圖、材質與位置和方塊列車相同，不超出原本的盒子，每級三角形是前一級四倍，關掉後回到原本的範圍。`Cage` 疊圖：方塊列車不畫、最近的車在視窗外時改畫看得到的車、共用的邊與頂點不重複。
- `NvidiaSdkCheck`：CMake 指令稿，不是程式。用假的 SDK 驗證 `src/NvidiaSdk.cmake` 的尋找順序、缺檔略過、空值停用、相對路徑，以及從 git worktree 找到主要 checkout。
- `AppControlCheck`：Frame Generation 倍率與舊開關相容性、DLSS 模式、錯誤值與既有 Render Scale 的獨立性，命令列解析與錯誤（含 `--adaptive`、`--samples`、`--smooth-train`、`--cage`、`--menu`、`--waves`、`--fly`、`--headlight`）、`checkTrackFile()` 與正式 `CTrack::readPoints()` 對同一份檔案的結果一致、PNG 寫入後以材質包用的同一個解碼器讀回逐像素相同（RGB 與 RGBA）、空白畫面不被當成已畫出、`--doctor` 的資料夾檢查（隔離的暫存資料夾）。
- `FoldersCheck`：遊戲內軌道清單用的資料夾工具（`src/App/Folders.*`）以真實暫存資料夾驗證：只列出指定副檔名（不分大小寫）的檔案並依名稱排序、Windows 不能用的檔名（空白、`\ / : * ? " < > |`、結尾的點或空白、CON／NUL／COM1 等裝置名稱）被拒絕、補 `.txt` 時名稱裡的點不算副檔名、`exists()` 與 `make()`；拖進視窗時的 `copyInto()`：複製檔案與整個資料夾、從資料夾本身拖來或內容相同時不再複製、同名不同內容時取名 `loop (2).txt` 且原檔不變、不存在的檔案回報原因。
- `VulkanProbeCheck`：Vulkan 搬遷步驟 0（`src/Render/Vulkan/VulkanProbe.*`）的選卡：能畫圖且 Vulkan 1.3 以上的卡才算，獨顯優先於內顯、再優先於 CPU 繪製，同類比記憶體、再同取先列出的，只有舊卡時不選；有 Vulkan loader 時真的建立 instance、列出至少一張卡並選到能用的卡。Linux 以 `--require-loader` 執行（CI 裝 lavapipe），找不到 loader 就失敗；Windows 的 runner 沒有 loader 時只檢查選卡。
- `VulkanPreviewCheck`：Vulkan 搬遷步驟 2、3：真的開 Vulkan 預覽視窗（`src/Render/Vulkan/VulkanPreview.*`、`src/Render/Vulkan/VulkanRenderer.*`）畫 40 幀、中途把視窗縮小，要求每幀都呈現、swapchain 重建且尺寸跟上、validation layer 沒有錯誤，預設 2 幀在跑；再以 1 與 3 幀在跑、CPU 每幀忙 2 ms、GPU 約 2 ms、關 vsync 各畫 24 幀，每幀都呈現；有 layer 時（含 synchronization validation）全部 0 錯誤；`--require-timestamps`（`tests/linux` 一律帶）要求量到 GPU 時間；每幀都畫設定畫面（`VulkanGui` 的頂點數）並讀回第 5 幀（`--save <file.ppm>` 存下來看）；以及 G 的清除次數：模擬一次清除 6 µs、讀回的是兩幀前的時間，從 0 調到 4 ms 要停在約 666 次、不能衝過頭；以及標題時鐘的格式。最後的 swapchain 與視窗的實際大小相同（視窗管理員可能不讓視窗縮小，例如 2 倍縮放的螢幕上視窗一開始就被塞滿螢幕）。Linux CI 以 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON` 設定 `tests/linux`，測試帶 `--require-validation`，沒裝 layer 就失敗（lavapipe，CI 裝 `vulkan-validationlayers`）；本機沒開這個選項時有 layer 就用、沒有就只看其他項目，沒有 Vulkan 顯卡的電腦（Windows 的 runner）跳過。
  步驟 5 起多一段：預覽建好島後以 3 幀在跑畫 12 幀（不顯示介面），要有分塊畫出、讀回的畫面下半部至少八分之一是島、validation 0 錯誤；`--save-island <file.ppm>` 寫出那一幀。
  步驟 6 起：島那段也要畫了軌道與列車；再多一段關掉島、從跟車鏡頭畫 Grand Tour 12 幀，draw call 要等於 2 + 列車部件數、讀回畫面中下方有軌道、validation 0 錯誤；`--save-ride <file.ppm>` 存下那一幀。
  步驟 8a 起：島那段預設開太陽與海（`VulkanSea`），定在中午、時間不走（快的顯示卡在清晨就建好島，那時海是粉紅色），軌道與列車在反射與場景各畫一次，要求海畫了、讀回的畫面下半部有 1/4 以上是海、1/32 以上是島；那段也在第 6 幀後把視窗縮小，海的圖要重建（swapchain 做了 2 次以上、海照樣畫）。
  步驟 8b 起：另外不建島，Height Map 與 Wave Equation（第一幀丟一顆石頭）各畫 12 幀、3 幀在跑，要求海畫的是那一種、波動方程式有走步、validation 0 錯誤。
  步驟 8c 起：島的那一段也建海床，要求海床畫進海的圖、海中生物畫了 1000 個以上方塊（一個 instanced draw）。
- `GuiParityCheck`：Vulkan 搬遷步驟 4：同一個介面畫面（面板、文字、按鈕、停用按鈕、開關、滑桿、清單、文字框、圖示、格子、半透明色塊）分別用 OpenGL（`Ui/GuiGl`，`glReadPixels`）與 Vulkan（`VulkanGui`，`VulkanRenderer::captureNext()`）畫在同一個顏色上，逐像素比對，任何顏色差超過 2 就失敗；也檢查每個 quad 6 個頂點、頂點 20 bytes、投影矩陣把視窗四角放到 OpenGL 的四角，有 validation layer 時 0 錯誤（CI 另帶 `--require-validation`，沒有 layer 就失敗）。`tests/linux` 帶 `--require`（llvmpipe 與 lavapipe），沒有 Vulkan 顯卡或視窗的電腦跳過；`--save <prefix>` 寫出兩張 PPM。步驟 10h 起多一個載入畫面（`Gui::backdrop()` 的泥土加字與進度條）兩邊也要相同，OpenGL 再用 10h 之前自己的泥土貼圖畫一次，介面的泥土每個像素最多差 1；也檢查泥土鋪滿視窗、從左下角數、不吃滑鼠、atlas 的泥土就是島的。
- `TerrainParityCheck`：Vulkan 搬遷步驟 5：平坦的小島（`LandWorld::takePacked`）從固定相機畫三次：OpenGL 固定管線燈光、OpenGL 的方塊 shader（`BlockMesh::useShader`）、Vulkan（`VulkanTerrain`）。前兩張逐像素比（差超過 2 的像素不能多於 0.1%，實際 0），OpenGL 與 Vulkan 容許 0.5%（遠處草的透明邊），也檢查 `fixedLights()` 讀到的燈光等於 `basicLights()`、島佔滿畫面下方、validation 0 錯誤。步驟 10e 起島上多一個池塘與玻璃水箱（`tests/SeeThroughBlocks.h`，和 `SeaParityCheck` 共用），三次都最後混色畫上去；玻璃貼圖的 alpha 乘 0.6（像材質包裡更透的玻璃，低於 alpha 切除的 0.5），兩邊都另有一張不含水與玻璃的畫面，只比任一邊被它們改到的像素（GL vs VK 不能超過 5%，任一邊漏畫也會抓到）。`tests/linux` 帶 `--require`，沒有顯卡或視窗的電腦跳過；`--save <prefix>` 寫出三張 PPM。步驟 10l 起兩邊的島都剔除沒有鏤空的面的背面（OpenGL `Faces::CullSolidBacks`，Vulkan `setCullSolidBacks()`；`SunParityCheck`、`SeaParityCheck`、`SceneryParityCheck` 的島與海床也是），故意把 Vulkan 的正面方向弄反時這幾個檢查都差 14% 以上。
- `RideParityCheck`：Vulkan 搬遷步驟 6：一圈 8 個控制點的小軌道，從列車旁的相機在兩個時刻各畫一次 OpenGL（`TrackRenderer::draw`、`TrainModel::draw`）與 Vulkan（`VulkanRide`），逐像素比，容許 0.5% 的像素差超過 2（實際兩張各 8、3 個像素）；也檢查畫面上真的有軌道與列車、`MatrixMath::rotate` 等於 `glRotatef` 的矩陣、`TrackMesh::triangles()` 蓋到每個 quad 且木頭在前、`TrainModel::parts()` 每個部件都是整數個 quad 且貼圖存在、validation 0 錯誤；步驟 10g 起第三張是第二個時刻開 Edit：控制點 `ControlPoint::draw()` 對 `VulkanRide::setPoints()`，兩邊都要看得到點；步驟 10h 起也檢查每個部件帶著自己那節車的天光（`setSkyLight`）。`tests/linux` 帶 `--require`，沒有顯卡或視窗的電腦只做資料檢查；`--save <prefix>` 寫出每個時刻的兩張 PPM。
- `RayShadowCheck`：光線追蹤的陰影（ADR 0037）。一片地板、一塊石板與一片樹葉從上往下看：地板上每一點的明暗和太陽方向算出來的一致，樹葉後面逐 texel 檢查洞透光；平坦小島與列車：和陰影圖的影子同一個位置，列車移動後也是；關掉，或 `VulkanRenderer::allowRayTracing(false)` 當成不支援的卡時，和陰影圖的畫面逐位元組相同；validation layer 沒有錯誤；另外不用顯卡檢查 `VulkanRays::holes()`。要 `--save <前綴>` 看圖。顯卡不支援時只檢查退回的部分，lavapipe 支援，所以 CI 全部跑到。 另外：執行中換成沒有洞的樹葉材質、只有石頭的世界、以及太陽在背後的一面樹葉牆（樹葉不能擋住自己的光）；燈旁邊的植物搖向兩邊、不搖的植物，都不擋住自己；`setMoving()` 的板子搬走後影子跟著走；海中生物的方塊（`VulkanSeaLife::cubeMatrix`）和畫出來的同一個位置；搖動的植物影子跟著搖（`VulkanPlantRays`）；執行中換成各種大小的陰影圖（ADR 0041），包括切不成小格的大小，石板與低角度太陽下一格高的臺階影子都不變；水面在石板上下兩種高度時，影子落在折射後的位置、水底邊緣較柔和且隨時間變、影子裡不比外面亮。
- `RayReflectionCheck`：光線追蹤的反射（ADR 0037 第 2 期）。一面完美的鏡子，鏡頭背後有貼圖牆、石板與它的影子、有洞的板子、列車與一塊會動的方塊：鏡子裡的畫面和從鏡子往外看的相機拍到的左右相反、其他相同（邊緣容許差一個像素，差的像素少於 2%），方塊移動後也是；平坦小島的海面和反射圖的倒影逐格相近、隔 1/30 秒一樣平穩（往外海看時倒影裡的雲也是），而且不再畫反射圖（夜裡例外，水下不建光線用的場景）；淋濕的地板映出畫面外的牆，`Water Reflections: Off` 時地板與海面和沒開光追逐位元組相同；關掉或 `allowRayTracing(false)` 時逐位元組相同；validation layer 沒有錯誤。`--save <前綴>` 存圖。改 `rayReflection.glsl`、`sun.frag` 的光照或頂點格式時跑這個。
- `RayLightCheck`：光線追蹤的間接光（ADR 0037 第 3 期）。白色地板、太陽照著的紅牆、一面開口的房間，頂點都標成看得到整片天空：空曠處和沒開時一樣亮、牆前的地板被染紅且越遠越淡、影子在牆腳最暗、房間越裡面越暗、40 幀後沒有顆粒、相機移動後第一幀就接近穩定的結果；SSAO 開著時變暗的量比沒開間接光時少；相機在牆裡面（背面不畫，看得穿）看到的影子和在牆外看到的一樣暗；奇數寬度的畫面和偶數的一樣暗，水面下的地板與牆腳不變，換畫面大小後開著或馬上關掉都沒有 validation 錯誤；關掉或 `allowRayTracing(false)` 時逐位元組相同；validation layer 沒有錯誤。`--save <前綴>` 存圖。 `Path Tracing`（第 4 期）：同一個場景 4 張與 48 張的平均，空曠處一樣亮、紅牆與房間的光都在、越多張越平順、邊緣沒有鋸齒，同樣的張數結果逐位元組相同。
- `StillPictureCheck`：`Path Tracing` 什麼時候開始累積（`src/App/StillPicture.h`）：停住 6 幀後開始；時刻、世界、時間或相機變了就從頭來；相機慢慢移動也看得出來；每張的位移平均填滿一個像素。不用顯卡。
- `SunParityCheck`：Vulkan 搬遷步驟 7：平坦小島、一圈小軌道與列車，從列車旁的相機在 9:00 與 17:00 各畫一次 OpenGL（`AdvancedLighting`，兩張陰影圖、雨／水關掉，頭燈開（步驟 10a 起））與 Vulkan（`VulkanSun`、`VulkanTerrain`、`VulkanRide` 的 Sun pipeline），逐像素比，容許 1% 的像素差超過 2（實際約 20 個像素；兩個 API 選到不同廠牌的卡時 2%，步驟 10c 起，和 `SeaParityCheck` 一樣，廠牌由 `tests/CardMaker.h` 判斷）；Vulkan 再畫一次不開陰影，有陰影的那張要有 1/50 以上的像素比較暗；步驟 10a 起再畫一次 17:00 不開頭燈，開頭燈的要有 1/50 以上的像素比較亮。步驟 10c 起三張都開特殊材質（映出天空），多一張 15:00 平坦島北邊的材質展示台，Vulkan 再畫一次不開材質，要有 1/50 以上的像素不同；並確認 `sunData.glsl` 放得下每一種材質。步驟 10e 起多一張 12:00 從南邊看池塘與玻璃水箱（`tests/SeeThroughBlocks.h`）的圖，水與玻璃最後混色畫進視窗；Vulkan 再畫一次不畫它們，要有 1/100 以上的像素不同。 ADR 0032 第 3 期：9:00 那張再用 `Shadows` Low（一張 1024）與 Ultra（兩張 4096）各畫一次，執行中重做陰影圖（`setShadowSizes`），兩邊要一樣、也要和 High 不同，Vulkan 每次只重做一次、切回 High 後同樣大小不再重做。
  - 也檢查 validation 0 錯誤、細圖每幀畫、粗圖每個時刻各畫一次（步驟 10c 起 15:00、9:00、17:00 三個），不需顯卡的部分檢查 `SunLight::plan()`（細圖中心在 focus、粗圖只在太陽轉動或景物改變時重畫）與 `blocksSun.vert` 裡的 `LandWaterMotion.h` GLSL 一字不差（所以從 repo 根目錄跑；`sun.frag` 由 `SeaParityCheck` 檢查）。`tests/linux` 帶 `--require`；`--save <prefix>` 寫出每個時刻的兩張 PPM 與不開陰影的那張。
  - 步驟 10l 起要求 15:00 那張有一部分方塊用沒有 `discard` 的 pipeline 畫（ADR 0028：沒有鏤空的貼圖），其餘照舊。
  - 步驟 10m 起（ADR 0030 的遠處列車蓋印）：不需顯卡的部分照順序走 `SunLight::TrainStamp`（粗圖重畫時整張複製、列車移動或離開粗圖時才蓋、矩形包住列車）。Vulkan 再用 9:00 的相機、把陰影焦點移開到列車只在粗圖裡，列車在兩個位置各畫一次：畫進粗圖與蓋在副本上（`setStampFarTrain()`）兩種畫面要完全相同（舊的車影有擦掉），蓋印時列車移動只蓋印、不重畫粗圖，蓋上的車影要讓千分之一以上的像素變暗。故意不把舊矩形複製回去時這一項會失敗（差 7388 個像素）。
  - 步驟 10n 起兩邊都烤雲影圖（ADR 0030），也檢查 `src/Render/shaders/cloudMap.frag` 的 `SkyHorizon.h` GLSL 一字不差。Vulkan 再畫一次 9:00、雲改成逐像素算：差超過 2 的像素不能多於千分之一（lavapipe 0 個），但要有像素不同（2698 個：確實讀了圖），雲影圖有畫。
- `SeaUniformsCheck`：天空、海與後製的 uniform（`src/Render/Common/SeaUniforms.*`，ADR 0040）不需顯卡：`SeaGlsl` 的 16 支程式，shader 裡的每個 uniform 都剛好填一次、數字的個數對，也沒有填 shader 沒有的名稱（兩個 renderer 用同一份，漏填會一起錯，`SeaParityCheck` 看不出來）；Top 相機與 `Reflect: Sky` 時海面不做螢幕反射，陸上的水永遠不從水下看。
- `SeaParityCheck`：Vulkan 搬遷步驟 8a：平坦小島、一圈小軌道與列車，從水面上的相機在 9:00 與 17:00 各畫一次 OpenGL（`PostEffects`，Water 開：天空、反射、折射、海面、色調映射）與 Vulkan（`VulkanSea`），逐像素比，容許 1% 的像素差超過 2（實際 160 與 260 個像素，在反射裡的樹葉邊與波紋；OpenGL 與 Vulkan 選到不同廠牌的顯卡時容許 2%，例如雙顯卡筆電上 Vulkan 用 NVIDIA、OpenGL 用 radeonsi）；也檢查 `UnderwaterOptics.h` 的短波常數表等於照規則重算的值、`port()` 排的 uniform offset 等於另外照 std140 算的（不需要顯卡）、`VulkanSea` 寫的每個 uniform 名稱都在 block 裡且個數對、validation 0 錯誤。`tests/linux` 帶 `--require`；`--save <prefix>` 寫出 PPM。步驟 10f 起多一張 11:00 平坦島的 Top 相機圖（正交投影：OpenGL 不追蹤水面反射、沒有霧），另外只比池塘中間一塊，差超過 8 的像素不能多於 5%。 第 3 期：第一張用 Shadows Low 再畫三幀，兩邊一樣、和 High 不同，海的 set 只重寫一次。
  另一張相機在池塘的水裡往外看：畫面下面三分之一要是外面的草地（綠色），不是水面反射的天空；外面另一塊水也要看得到。
  Top 相機那張往旁邊移 1/4 像素：原本每 15 個像素就有一排的中心正好落在兩個 texel 的交界，取哪一個由驅動決定（AMD 的 OpenGL 與 Vulkan 不同）。不需顯卡的部分也檢查 `SeaPlan::gridCentre()`：離海 2 到 100 單位高，畫面裡最近的海面都在有浪的網格上，不落在外圈的平面裙邊；鏡頭轉過水平線（上下 0.012 弧度）或貼到水面時網格不跳動。
  步驟 8b 起多兩張圖：9:00 的 Height Map，與從 9:00 前一秒跑 16 幀、第一幀丟兩顆石頭的 Wave Equation（OpenGL 與 Vulkan 畫同樣的幀）；另把兩邊波動方程式的網格讀回來逐格比（compute shader 與 OpenGL 的 fragment shader 要算出同樣的高度，容許 10⁻⁴ 加最高浪的 10⁻⁴），也要求高度圖與網格都做出來了。
  步驟 8c 起兩邊都畫海床與海中生物（OpenGL 用 `OceanWorld::draw()`，Vulkan 用第二個 `VulkanTerrain` 與 `VulkanSeaLife`），多一張 11:00 從海面往下看魚群的圖。
  步驟 9a 起兩邊都開 Bloom（泛光與 god rays），多一張 22:00 往下看魚群的圖（夜裡海面下的微光 `uMurk`）；`bright.frag`、`blur.frag`、`murk.frag`、`rays.frag` 也要等於 `port()` 的輸出、共用 `seaQuad.vert`；要求每張都畫了泛光的 7 個 pass、17:00 有 god rays、水下沒有、微光只在夜裡做；最後再畫一幀關掉 Bloom 的，要求沒有泛光的 pass 但仍有 god rays（ADR 0032 第 2 期起兩者分開），再關掉 God Rays 畫一幀，兩者都沒有。
  步驟 9b 起兩邊都開 SSAO，池塘那張淋濕（濕地面），多第 9 張 Water 關的圖（只為泛光與 SSAO 畫 HDR）；`ssao.frag`、`aoApply.frag`、`wet.frag` 也要等於 `port()` 的輸出；要求每張都畫了 SSAO 的 4 個 pass、濕地面只在雨裡、Water 關時沒有海；最後再畫一幀水下關掉 SSAO 的，要求沒有 SSAO 的 pass、微粒照畫。雨那張（濕地面的反射斑點）與高度圖那張容許加倍。步驟 9c 起島的東岸多一座玻璃水箱（第 1 張看得到它與它的倒影），兩邊都畫雨絲；要求雨絲只在雨那張畫、玻璃在場景與反射都畫了（反射那張連水一起）。
  步驟 10d 起兩邊的特殊材質都用 Reflections Screen（螢幕空間追蹤）；`materials.frag` 也要等於 `port()` 的輸出、共用 `seaQuad.vert`；要求水下那張以外每張都畫了一次追蹤 pass，最後再畫一幀第一張的 Reflections Sky，要求沒有追蹤、畫面有像素不同。
  OpenGL 的倒影和 `TrainView` 一樣帶 `clipBelowY`（只畫水面以上的海床與生物），Vulkan 全畫，所以比對也檢查略過的部分本來就看不到；不需顯卡的部分另外檢查 `OceanWorld::lifeVertices()`：每個方塊 24 個角、每個面的四個角是方塊在那一側的角乘上矩陣（這裡另外算一次）、從外面看逆時針、法線長度 1 並貼平在面上朝外、顏色與發光，以及回傳的最高點。
  步驟 10l 起要求第一張圖（倒影與場景）有一部分方塊用沒有 `discard` 的 pipeline 畫（倒影的水下部分改由 `gl_ClipDistance` 切掉，顯卡不支援時保留 `discard`），其餘（樹葉、植物）照舊切鏤空。
  步驟 10n 起 Vulkan 也烤雲影圖，場景的天空在島、海床與海中生物之後才畫（`setDrawers(…, 3)`，和 `renderAdvancedFrame()` 一樣）；第一張再畫一次天空先畫，要 0 個像素不同。
  材質包的魚與海龜：在 Top 相機那張之後，多第 12 張 11:00 貼近魚群的圖（與第 13 張同一鏡頭不套材質包的圖，兩邊各自要求兩張有 1/200 以上的像素差超過 8；看魚的三個鏡頭用 `fishSpot()` 從 `seaLife()` 找熱帶魚最密處對準，不寫死座標（水下那張從旁邊的魚往上看，礁的細邊只佔畫面下緣）；22:00 那張看海下微光，用島北深水處固定的第 6 個鏡頭，免得對到淺處的海鞘光——兩個 API 畫海鞘的光暈略有差異），魚穿上測試自己畫的合成材質包（`makePack()` 寫在系統暫存資料夾裡、結束時刪掉；不含任何遊戲原版的圖），OpenGL 用 `OceanWorld::setTexturePack()`、Vulkan 用 `VulkanSeaLife::setPictures()`；要求每種生物都讀到圖、Vulkan 每張圖一個 draw（方塊數與 draw 數等於 `seaLife()` 依圖分段的結果）。不需顯卡的部分另檢查：沒有圖時每個方塊都是純色、有圖時每張圖都有生物穿、同一張圖的方塊相連、鰭只有 0.1 遊戲像素厚、看得到的面都在圖內、發光魷魚穿不穿圖都發光（眼睛不發光），`VulkanSeaLife::instance()` 帶著 box UV。
  第 3b 期：第一張再用 Water Reflections Off、Low、Ultra 各畫兩幀，水下那張用 Underwater Fast：兩邊一樣、和 High／Fancy 不同，Vulkan 的倒影圖寬度照該級（`reflectionSize`）、Off 與水下不畫倒影，Fast 仍走水下六趟且平均亮度和 Fancy 差不到 15%（光柱帶著水裡散射的光，不畫會整片變暗）。有 `glslangValidator` 時（Linux 的 `glslang-tools`），每個 program 的 OpenGL GLSL 1.20 原文（`Port::openGlVertex`／`openGlFragment`）也用它嚴格編譯一次：AMD 的驅動和它一樣不收 1.20 沒有的寫法（例如整數的 `clamp()`），NVIDIA 與 Mesa 卻會放過；沒有時印 skipped。
  第 3c 期：第一張再用 SSAO Off、Low、Ultra 與 Clouds Off、Fast 各畫兩幀，水下那張與雨中那張用 Particles Minimal：兩邊一樣（雨中那張和它的原圖一樣容許兩倍）、和 High／All／Fancy 不同；Vulkan 的 SSAO 趟數（Off 0、其他 4）、雲影圖烤了幾次（Off 0）、微粒與氣泡數、雨絲數都等於該級算的（`particleCount()` 各自取四分之一）。uniform block 的大小表也跟著改（天空與濕面多一個 `uCloudQuality`）。
  第 3d 期：第一張再用 Render Scale 50% 畫兩幀：場景與後製的圖都畫成一半大（Vulkan 的場景圖 320×240、倒影圖也照縮小後的寬算），色調映射拉滿 640×480 的視窗，兩邊一樣、和 100% 不同。第 4 期：池塘下雨那張關掉 Water，用 Water Reflections High 與 Medium 各畫兩幀，兩邊一樣；池塘前方的濕草地（畫面下三分之一）High 與 Medium 不同（High 追蹤畫面、Medium 只反射天空，兩邊都漏掉 `uSsrOn` 時這裡是 0）。
  從 Fly 最高處（600）看海面盡頭再三張：16:36 朝太陽（要有 god rays）、12:00 與 22:00 朝另一邊（22:00 月亮在左上）。兩邊一樣；左右各八分之一（朝太陽那張只看右邊）每列的平均亮度：白天的海要在地平線那幾列才開始，比天空暗 4 以上；其他列（天空接霧的水平線那列也算，夜裡則是每一列）與上一列差不到 2.5，不能有別的橫線，水平線上方 8 列合計變化不到 1.8（以前相機只看到 3000 單位遠，海在地平線下 12 度就沒了，中間補一條霧；god rays 又把 2300 單位外的海當成天空）。再一張是 12:00 同一個方向、往旁邊移 500 單位：地平線以上的天空要有五分之一以上的像素不同（以前雲只看視線方向，跟著相機走，兩張一模一樣）。
  - 玻璃隧道（ADR 0045）：在 OpenGL 用實際的霧 uniform 和共用 GLSL 畫一個像素，檢查過去與荒廢時代的海面缺口、站廳、管內短視線、穿窗視線與管外潛水。Vulkan 畫面另跑 `control-app.ps1 smoke -Only dry`。
  - 不需要顯卡的部分：`src/Render/shaders/` 裡海的 shader 等於 `SeaGlsl::port()` 現在的輸出、`sun.frag`（與 `skyHorizon.glsl`、`materialOptics.glsl`）等於 `SunGlsl` 的（改了這些 GLSL 就帶 `--write-shaders` 重寫，再跑 `-Stage shaders`）、兩者的 OpenGL 原文過得了 `glslangValidator`。
- `SeaCreaturesCheck`：材質包的魚、海龜、魷魚與海豚（`src/World/SeaCreatures.*`、`OceanWorld::lifePictures`），不需顯卡：圖的尺寸（魚 32×32、海龜 128×64、魷魚與發光魷魚 64×32、海豚 64×64 的整數倍）與檔名（海龜新舊兩個檔名）；`kCube` 每面朝外、從外面看逆時針、每面切在 box UV 展開圖的正確位置且大小相同不變形；每個模型的部位在父部位之後、看得到的面都在圖內（鰭的兩面至少一面）、中心在方塊之間、魚的鰭沒有厚度；鮭魚的尾巴跟著後半身擺、鱈魚的右鰭繞 z 轉 -45°；熱帶魚底圖與花紋（拉伸到同尺寸）各自染色。再寫一個合成材質包到隔離的暫存資料夾（測試自己畫的花紋）：讀到兩倍大的鱈魚、河豚、用新版檔名（`turtle/turtle`）的兩倍大海龜、魷魚、兩倍大的海豚（沒有發光魷魚的圖，它維持純色）與每個熱帶魚品種（各品種顏色不同），尺寸不對的鮭魚不採用、在 `seaLife()` 裡維持純色；一張圖都沒有時每個方塊與原本相同。
- `ClassicParityCheck`：Vulkan 搬遷步驟 10h：Lighting 關的平坦島（`ClassicFrame.h`），一圈軌道與列車，OpenGL 照 `TrainView::drawFrame()` 的順序（Fly 的地平線、`setupFloor`、島、`setupObjects`、軌道與列車、水，再在 `setupShadows`／`unsetupShadows` 之間畫一次，視窗 8 位元 stencil），Vulkan 用 `VulkanScene`（視窗的深度與 stencil）；開陰影、關陰影、Fly 往地平線看三張，逐像素比，容許 1%（兩張不同廠牌的卡 2%）；陰影兩邊都要讓 1/100 以上的像素變暗且數量差 1/20 以內，地平線的綠兩邊都要 1/20 以上；ADR 0032 第 2 期起多第四張：Fly 加 `Water`，Classic 的半透明平面海（`ClassicFrame::kSeaColour`）與底下固定光源的海床（OpenGL `OceanWorld::draw()`、Vulkan `VulkanScene` 的海床；水草與珊瑚要切掉透明處，沒切時差 2.7%）兩邊都要改到 1/20 以上的像素並蓋住地平線的綠，只在 Water 開時畫；再多兩張：第 0、1 張開 Water，平坦島的平面陰影要和沒開 Water 時一樣多（海在島下面，不能蓋掉地面的 stencil）；
  第 3e 期再三張：從列車後上方順著頭燈看，不開與開頭燈（`BlockMesh::setSpotLight`／`Lights::spot`），兩邊都要讓 1/20 以上的像素變亮且數量差 1/10 以內；第 0 張下雨（`ClassicFrame::rainLines()` 的線），兩邊都要改到 500 個以上的像素、差 1/5 以內，Vulkan 畫的雨絲條數要和算出來的一樣、沒下雨時 0；也檢查頭燈與雨何時畫、雨絲都在鏡頭的範圍內、腳在水面上、頭比腳高 1.5；也檢查規則（何時畫）、壓平矩陣、視窗深度格式有 stencil、陰影只在 Shadows 開時畫、validation 0 錯誤。從 repo 根目錄跑；`tests/linux` 帶 `--require`；`--save <prefix>` 寫出 PPM。
- `SceneryParityCheck`：Vulkan 搬遷步驟 10：大島（`LandWorld` 的 scenery）、Grand Tour 與列車，Water 關，從叢林東邊沙灘的上空看最高的一段木棧橋，在 9:00 與 22:00 各畫一次 OpenGL（TrainView 的真實路徑：`LandWorld::prepare`／`draw`／`drawSupports`、`AdvancedLighting`，頭燈開）與 Vulkan（島與木棧橋各一個 `VulkanTerrain`，後者吃 `LandWorld::supportsPacked()`），逐像素比，容許 1% 的像素差超過 2（兩個 API 選到不同廠牌的卡時 2%，和 `SeaParityCheck` 一樣）；Vulkan 再畫一次 9:00 不畫木棧橋，要有 1/50 以上的像素不同。步驟 10b 起多一張 9:00 從村子上空看風車、羊與豬的圖（Vulkan 用第四個 `VulkanTerrain` 的 `setMoving()` 畫 `LandWorld::movingPacked()`），Vulkan 再畫一次不畫會動的景物，要有 1/200 以上的像素不同；也檢查 `moving()` 在島卸載後仍可用、半秒後頂點一樣多但位置變了。步驟 10h 起多一張 9:00 每節車只看到 1/10 天空（`TrainModel::setSkyLight`）的圖，兩邊的列車都要變暗（各 300 個像素以上）。也檢查 validation 0 錯誤。`tests/linux` 帶 `--require`；`--save <prefix>` 寫出 PPM。步驟 10i 起最後一張換上測試用材質包（`tests/TestPack.h` 寫進暫存資料夾），兩邊都要改到一半以上的像素。
- `VulkanGameCheck`：同一個世界依序切換 Quality、DLAA、Off，驗證支援的裝置真的經過 NGX、其他裝置保留 70% Render Scale。在支援的裝置固定相機，讀回熱氣球與魚群移動前後的運動向量，確認靜止和切鏡時歸零。Vulkan 搬遷步驟 10f：遊戲視窗用的 `VulkanGame`（`TrainView` 是 Windows 程式碼，這裡照 `TrainViewVulkan.cpp` 的呼叫順序走）：標題畫面（沒有世界，清除色加按鈕）、載入畫面、平坦島與一圈小軌道 Lighting 關（有與沒有列車；ADR 0032 第 2 期起從島的南邊往海看再開 `Water`：平面海與海床、不走後製，要改到 1/50 以上的像素）、Lighting 開（照 `fillLightingFrame()` 的 `LightingFrame`）加 Water／Bloom／SSAO（經過海的圖）與只有太陽（ADR 0032 第 2 期起仍經過海的圖：天空與色調映射，但沒有海）、開 Edit（步驟 10g：控制點與選取點的移動把手，把手中心的白點在最上面；隱藏軌道時只畫控制點、不把軌道一起畫出來）、遊戲中直接換大島再換回來（每次 `worldGeneration()` 加一）、回標題（同一張標題畫面）；平坦島的方塊留給 Chase 相機（`solidAt()`）、沒有木棧橋與會動的景物；每張用 `captureNext()` 讀回，要求島佔畫面三分之一以上、列車與太陽、海與後製都改到該改的像素，validation 0 錯誤。`tests/linux` 帶 `--require`；`--save <prefix>` 寫出 PPM。
- `VulkanGameCheck`（續，ADR 0038）：在載入執行緒上進入世界（`loadWorld()`）：載完前 `world()` 是空的、載入畫面一直在畫、進度只增不減；載完後平坦島和同步載入的畫面相差不到 1%，第一幀不建立任何 pipeline 或圖（把 volk 的函式指標換成會計數的）；大島（木棧橋、會動的景物、能用時加光線追蹤的陰影、反射與間接光）也一樣；`Path Tracing` 開著載入，停住時間後的前幾張也不建立任何圖；載到一半離開。輸出印出載入時間與最長的載入幀。
  步驟 10i 起遊戲中換材質包（`setTexturePack()`）要改到四分之一以上，換回內建要和之前一樣，新世界帶著給它的材質包；海中生物也換上測試材質包的鱈魚（`lifePicturesWorn()`），換回內建時沒有。步驟 10j 起 F3 的 GPU 時間：經過海的幀每個階段與景物都要量到，Lighting 關的幀只有場景、島與列車，沒要求的幀不給時間；步驟 10k 起 F3 開著時處理器時間也分到各階段與景物，等待算在 Swap / wait。
- `SavedOptionsCheck`：`data/options.txt`（`src/App/SavedOptions.*`）：沒有設定時是 Vulkan（步驟 10 起的預設）、`renderer:opengl` 與 `renderer:vulkan` 寫入再讀回、空白與 Windows 換行可接受、不認得的 renderer 或空檔都是預設的 Vulkan、不認得的行原樣保留、存兩次內容相同。
- `GraphicsSettingsCheck`：Video Settings（`src/App/GraphicsSettings.*`）不需顯卡：預設是 High（等於加入預設檔前的畫面）、每個預設檔從任何其他預設檔套用後都認得回來且彼此細項不同、Classic／Low／Medium 的細項（ADR 0032 第 2 期起含 God Rays，只有 High 開）、改了細項顯示 Custom 而改回去恢復原預設檔（改成另一個預設檔的細項就顯示那一個，第 3b 期起含水面反射級數與水下 Fast／Fancy）、Classic 不管只有 shader 路徑用到的細項與陰影的級數、但陰影開關算數、第 3e 期起 Particles 也算數（Classic 的雨，F3 寫 `minimal particles`）、頭燈與特殊材質不受預設檔影響、套用 Custom 不改任何東西；
  預設檔名稱讀回、`custom` 與不認得的名稱不是預設檔；`data/options.txt` 的 `graphics:`、`lighting:shader|classic`、`blockReflections:` 等行寫入讀回（每個預設檔與 Custom）、只有預設檔一行時得到它的細項、之後的細項行改掉它（Custom）、細項行寫在預設檔那一行之前（手改的檔）也算數、#147 存的舊檔沒有 `godRays:` 時有預設檔照預設檔、Custom 跟著 Bloom、顯示的預設檔看細項而不是那一行、不認得的值保留預設、加入預設檔前的舊檔沒有 Video Settings 且其他行保留；整份檔案的每一行一字不差（High 與改過的 Low）、`on` 只對以前是開關的 Shadows／SSAO 有意義；設定表（`GraphicsDetail`）每列的成員與名稱不重複、每個預設檔都有值、每個選項從檔案與命令列都讀得回來、`--help` 列出每個參數；第一次執行的預設檔（內顯 Medium，其他 High）；F3 那一行（如 `high shadows`）；命令列 `--graphics`、拒絕 `--graphics custom`、`--menu video` 與舊的 `--menu lighting`。
- `SceneClockCheck`：場景的時間（`src/App/SceneClock.h`，`World` 的 `Freeze Time`）：平常跟著真實時間，停住時不管多久都不動，恢復後從同一刻繼續、不跳動，停幾次都一樣，重複要求同一狀態沒有作用；`real()` 不會停。
- `FramePacerCheck`：幀率上限（`src/App/FramePacer.*`）：沒有上限時從不等待；有上限時第一幀立刻畫、下一幀等一個週期，晚 3 ms 畫的幀仍維持均勻節奏，一幀卡了半秒後不連畫補幀，拖曳或縮放視窗時提前重畫（`WM_PAINT`）不會把下一幀越推越遠、放開後一個週期內就再畫，上限 120 時一秒剛好 120 幀，改回 `Display` 或負值就沒有上限；選單的選項以 `Display` 結尾，檔案裡的值不是選項就用預設。
- `VersionCheck`：啟動正式 executable 的 `--version`，不建立 GUI。

測試有明確 timeout，找不到測試時視為失敗；Release 的檢查不用會被移除的 `assert`。
相機測試使用真實時間；忙碌機器可能受排程影響，失敗時檢查 CTest 日誌，保留原失敗證據。
這些測試未涵蓋實際 GPU 畫面與 Windows 觸控訊息，也未涵蓋數字以外的文字（例如 `a b c` 仍讀成 0）等其他損壞軌道檔。實際畫面用 `scripts/control-app.ps1` 在 Windows 上截圖驗證，觸控與手感仍需手動檢查；兩者都依 [驗證流程](../.agents/skills/verify-app/SKILL.md)。
