# RollerCoasters

電腦圖學課程的桌面過山車編輯器，支援 Windows 與 Linux，使用 C++、GLFW 3.4、OpenGL 與 Vulkan；介面是自己畫的方塊遊戲風選單與快捷欄；軌道的載入儲存、提示與確認都在遊戲內的畫面裡，不跳出系統視窗。

## 建置與啟動

安裝 Visual Studio 2022 或更新版本（例如 2026）的 **使用 C++ 的桌面開發**（MSVC、Windows SDK、C++ CMake tools），以及 PowerShell 7.4 以上版本。

最簡單的方式：clone 後在 Visual Studio 選「開啟資料夾」（或在檔案總管對資料夾按右鍵「使用 Visual Studio 開啟」），
Visual Studio 會讀取 `CMakePresets.json`，選 `Visual Studio (any version) / x64` 與 `Debug`，啟動項目選 `RollerCoasters.exe` 後按 F5。
VS Code 搭配 CMake Tools 擴充也一樣選這個 preset。
程式啟動時先進入方塊遊戲風的標題畫面：大字的 `RollerCoasters`、`Play`、`Load Track...`、`Options...`、`Quit`，背景是深色泥土。`Play` 像方塊遊戲的 Singleplayer 一樣先列出世界：`Grand Tour Island`（島、海與繞行的軌道）或 `Flat Island`（平坦草地，用來蓋自己的軌道），選一個按 `Play Selected World`（或雙擊、Enter）。自己的軌道會跟著帶到任一個世界；只有各世界原本的軌道（Grand Tour 與四點的起始軌道）會換成另一個世界的。像方塊遊戲一樣，世界（約 1000 萬格方塊）在進入時才載入：有存檔時從存檔讀入，第一次則生成並存檔，期間顯示載入畫面與進度條；`Quit to Title` 會放掉整個世界，切換 `Scenery` 時也只留正在玩的那個島，所以記憶體只有一個世界的份量。Release 約一兩秒（依電腦而定），Debug 沒有最佳化又有執行期檢查，會慢上數倍到十幾倍，只想看效果或展示時改選 `Release`。
第一次生成後，島與海床會像方塊遊戲的存檔一樣存到 exe 旁的 `data\saves\`（`island.world`、`flat.world`、`ocean.world`，各約 2 MB），之後啟動顯示 `Loading world` 直接讀檔，不再重新生成。重新建置任何會影響世界的原始檔（`LandWorld`、`OceanWorld` 與生成它們的 `Land*.cpp`、`Sea*.cpp`，以及 `GrandTour`、`WorldShape`、`WaterFlow`、`PixelArt`）後存檔自動失效並重新生成；想強制重新生成就刪掉 `data\saves\`。這個 preset 不綁定 Visual Studio 版本，由 IDE 自行載入已安裝的 x64 編譯器。

命令列建置與完整檢查，以下命令均在此 repository 根目錄執行：

```powershell
pwsh -File scripts/setup-tools.ps1
pwsh -File scripts/check.ps1 -Stage build -Config Debug
./out/build/windows/Debug/RollerCoasters.exe
```

Windows 支援 x64 的 MSVC 與 clang-cl（隨附的 `.lib` 不支援 MinGW 或 ARM）；Linux 見下方「在 Linux 上建置」。
工具版本與官方下載的 SHA256 固定於 `tools.json`；檢查腳本使用原生 CMake／clang-format。

### 在 Linux 上建置

支援 X11 桌面；Wayland 桌面（GNOME、KDE Plasma 等）經 XWayland 執行。需要 CMake 3.25 以上、Ninja、clang、OpenGL／GLU 與 X11 的開發標頭；Vulkan 不是必要的（沒有 Vulkan loader 時 Renderer 自動改回 OpenGL），要用 Vulkan 就裝 loader 與顯示卡的 Vulkan 驅動。

```sh
# Ubuntu / Debian
sudo apt install cmake ninja-build clang libglu1-mesa-dev libx11-dev libxrandr-dev \
    libxinerama-dev libxcursor-dev libxi-dev libvulkan1 mesa-vulkan-drivers xdg-utils
# Arch
sudo pacman -S cmake ninja clang glu libx11 libxrandr libxinerama libxcursor libxi \
    vulkan-icd-loader xdg-utils   # 再加顯示卡的 Vulkan 驅動：nvidia-utils、vulkan-radeon 或 vulkan-intel

cmake --preset linux
cmake --build --preset linux-release
./out/build/linux-app/Release/RollerCoasters
```

和 Windows 一樣，`TrackFiles/`、`data/`（設定與世界存檔）、`assets/` 都在程式旁邊；`cmake --install out/build/linux-app --config Release --prefix ~/RollerCoasters` 可裝成一個可攜資料夾（要裝在自己可寫的地方）。
`Debug` 改用 `--preset linux-debug`，輸出在 `out/build/linux-app/Debug/`。用 GCC 建置也可以（`CC=gcc CXX=g++ cmake -S . -B out/build/gcc -G Ninja`）；別的編譯器版本若多出新的警告，加 `-DROLLERCOASTERS_WARNINGS_AS_ERRORS=OFF`。

發行版的 Vulkan validation layer 套件（`vulkan-validation-layers`）裝著也沒關係：遊玩與 `--benchmark` 時不開，只有 `--doctor`、`--screenshot` 與檢查程式會用；想在遊玩時開，設 `ROLLERCOASTERS_VULKAN_VALIDATION=1`。

筆電有兩張顯示卡時，Vulkan 會自己選獨立顯卡；OpenGL 要用 NVIDIA 獨顯時以 PRIME 啟動：`__NV_PRIME_RENDER_OFFLOAD=1 __GLX_VENDOR_LIBRARY_NAME=nvidia ./RollerCoasters`（AMD 是 `DRI_PRIME=1`）。

和 Windows 版的差別：觸控板捲動以整格滾輪送進來，沒有 Windows 上同時旋轉加縮放的雙指手勢（拖曳旋轉與鍵盤照常）；`Controls` 沒有 `Lock Windows Key`（Linux 桌面在任何視窗之前就拿走 Super 鍵）；F11 全螢幕是視窗管理器的全螢幕視窗，不換解析度，切走時不縮小；遊戲啟動時會關掉這個程式的輸入法（等同 Windows 關 IME，注音不會攔 W A S D）。

### 使用 Clang

同樣需要 Visual Studio C++ 工具與 Windows SDK；檢查腳本會自動載入 x64 開發環境。

```powershell
pwsh -File scripts/setup-tools.ps1 -WithClang
pwsh -File scripts/check.ps1 -Stage all -Compiler clang -Config Debug
pwsh -File scripts/check.ps1 -Stage all -Compiler clang -Config Release
./out/build/clang/Release/RollerCoasters.exe
```

只編譯可將 `-Stage all` 改為 `-Stage build`。MSVC 與 Clang 使用獨立的建置目錄。

## 點亮群島

上車後按 **P** 開啟群島 Auto Ride，列車沿現有軌道行駛，在岔路與斷軌前減速。**A/D** 選路、**V 或 F5** 接管鏡頭，**X** 煞車。到斷橋會停下等你鋪軌，修好後再按 **P** 出發。

標題畫面的 **Light the Archipelago**（需要 Vulkan）是一張 6,400×6,400 單位、可以自由探索的世界。約三分鐘的開場坐在昔日滿載的列車上，出了隧道已是多年以後：老鐵路斷了五處，五位旅人各在一個小鎮等著。修好斷口、開車過去，人就上車，列車多一節，配樂多一種樂器，也帶來一級新的鋪軌能力，順序不限。五人到齊後把軌道鋪上雲端的天文台，就是終章，之後自由遊玩。

可以下車走路、跳車開滑翔傘、游泳，或派出工程無人機鋪軌；路上有 38 個地方、57 張票券、潮汐閘門、只在特定時刻看得到的景色與昔日的回聲。暫停選單的 **Sandbox Unlock** 直接開放全部能力。光照過的地方會永遠恢復顏色，進度連同人在哪裡自動保存。按鍵見[使用手冊](docs/user-manual.md)第 11 節。

## 技術展示

標題畫面的 **Tech Showcase**（Esc 選單也有）把技術文件放進遊戲：27 頁，每頁右邊是說明、公式與程式位置，左邊是同一個技術正在跑的畫面。**左右鍵**或簡報筆換頁，**上下鍵**切換比較（例如陰影開關、四種海浪），**Enter** 直接試玩，**Esc** 離開並恢復原本的軌道與設定。`--showcase 9` 可以直接開到第 9 頁。做法見 [ADR 0049](docs/adr/0049-tech-showcase.md)，加一頁只要在 `src/App/ShowcasePages.cpp` 加一筆。

## Grand Tour 展示

Auto Ride 的原創配樂依場景換樂句。開場以鋼琴分解和弦起步，山頂加入弦樂，火山的低音在左右聲道交替，海底的玻璃音色帶著高音回應。回到海灣時，鋼琴、弦樂和節奏逐層疊合。巨龍撞拱與鯨鳴時留出空間，最後在煙火下回應開場旋律。

展示音效會在第一幀世界畫面出現後開始。按 **M** 靜音或恢復，設定保留至程式結束。暫停、最小化、離開展示時停止，F5／F6 切換鏡頭不中斷。音訊裝置無法開啟時仍可乘車。Linux 建置音效需要 PulseAudio 開發套件。

現場展示建議在標題畫面選黃色的 **Auto Ride**，一圈內自動切換車頭與追車視角。展示列只保留 Auto Ride，這條路線一圈約 3 分 15 秒（含 4 秒片尾）。自動模式在礦山出口後抬升到車尾，雙足黑龍撞開石拱、拍翼平飛掠過車頂後回到車頭，保留海底視野，離開海上石門後再拉遠看煙火。在原版 Grand Tour 的 Esc 選單按 **Cinematic** 時，一律從車頭開始自動運鏡。演出中按 **F5** 接手並立即切換車頭與追車，按 **F6** 恢復當下的自動取景。暫停時也能切換。

**現場自由飛行**　演出中按數字 **5**（Play 的 Fly 快捷鍵）從目前鏡頭飛離列車。按住 **Space + D** 往右上方飛，放開再按 **F** 看向列車。WASD、Space、Shift、滾輪和滑鼠轉頭沿用 Fly 操作。左鍵鎖定滑鼠，或按住右鍵拖曳轉頭。按 **F6**、再按一次 **5** 或在 Fly 按 **Esc** 都會回到當下的自動鏡頭。按 **P** 可暫停列車後繼續飛。Fly 期間無法編輯軌道或丟石頭。

等世界載入完成後自動出發。山頂收速再俯衝，越過火山。轉過海灣時，黑龍從右側樹林飛出，撞開石拱後快速斜穿軌道，往左側海面飛去。轉彎時兩翼錯開，頭部與上顎平直相連，翼膜後緣伸出三根翼指，三趾後足向腹下收攏。深灰雙角下方是斜金眼，張嘴時能看到上下兩排牙齒，齒列間能看見背景。列車潛入海底、跟巨鯨擦身而過，穿過藍紫晶簇、衝破礦牆後，在海灣看火箭升空，綻放成球形和五角星煙火。展示依軌道坡度與距離調速，上坡減速、下坡加速、平地逐漸回穩。入水後放慢欣賞魚群。

- Auto Ride 及 Cinematic 可用 **J** 倒退 5 秒、**L** 前進 5 秒、**K** 暫停或繼續。跳轉按實際播放時間計算，保留暫停、靜音與視角。到兩端會停在邊界，不會繞圈。停在片尾時，按 J 再按 K 可回看最後 5 秒。
- 預設 P 也能暫停或繼續演出，到站時輪軌與行車風聲收盡，最後的煙火落下後五色光點依序亮起，海灣淡入片尾。看到 Replay 後按 P 或 K 重播。Esc 結束，回到起點並恢復原來的相機與畫質設定，列車停車。水和一般生物仍會動。
- 只在原版 Grand Tour 開放，避免覆寫自己的軌道。一般 Play 和 Grand Tour 操作照舊。可用 `--tour-at 0 --director` 直接進入自動運鏡，或用 `--tour-elapsed 135.5 --director` 從實際播放約 135.5 秒的珊瑚礁開始。`--tour-at` 使用 0–124 的演出位置，120 到站，124 顯示片尾。

### 演出的故事：帶光回家

一顆小小的光從車站出發，在車頭前面帶路，每段一行字幕：

| 演出位置 | 發生的事 | 字幕 |
| --- | --- | --- |
| 1 | 小光從枕木升起，鋼軌接合、燈籠點亮、花朵綻放，蜜蜂靠近小光 | One small light lit the way home. |
| 15.6 | 雪山給它雪白 | The mountain gave it stillness. |
| 33 | 火山給它橘色 | The fire gave it courage. |
| 41 | 黑龍撞開石拱，光縮小躲到車邊 | Then it learned to be afraid. |
| 58 | 櫻花林給它粉紅 | The falling petals taught it to let go. |
| 81.7 | 巨鯨給它青色 | The deep sang to it, and it was not alone. |
| 94 | 魷魚閉眼後光熄滅，配樂變輕但持續播放 | In the darkest place, it went out. |
| 95.8 | 衝破礦牆，收過的顏色一起亮回來，96.2 再得到晶石的紫色 | And all it had been given shone back. |
| 105 | 顏色一個個飛過海灣，成為同色的煙火 | It brought every colour home, |
| 113 | 黑龍回來，這次閉著嘴跟在光後面 | even the shadow it once feared. |
| 119.3 | 光升空，成為最後那顆白色的星 | One small light can fill a whole sky. |

寓意是一路得到的東西，連同害怕過的，最後都成為照亮回家路的光。每得到一種顏色，配樂就多一個音，光升空時五個音奏完整。按 **F1** 隱藏或顯示字幕。

## 操作

程式一開啟就是展示模式：自動載入 `Grand Tour` 路線並切到 `Train` 相機，列車停在上岸處，按 `P` 開始行駛（`Run` 預設不開）。
想自己編輯軌道時按 Esc →`Track`→`Reset Track`（回到平坦草地島、顯示控制點、World 相機），想回到展示按 Esc →`Grand Tour`。

介面照方塊遊戲的樣子：畫面全是場景，左上角列出主要按鍵，下方是九格快捷欄，Esc 打開選單。

| 按鍵 | 作用 |
|---|---|
| Esc | 打開／關閉選單（子畫面按 Esc 回上一層）；正在移動、傾斜或放置控制點時先取消那個動作 |
| `P` | 列車開始／停止（`Run`） |
| `T` | 時間停止開關（`World` 的 `Freeze Time`，像方塊遊戲的 `/tick freeze`）：按一下，列車、海浪、雲、雨、動物與煙全部定格，相機照常移動，適合取景截圖（F1 隱藏介面）；再按一次從停住的那一刻繼續。停住時仍可改 `Time`、`Rain` 等設定，立刻生效 |
| `[`／`]` | 速度減少／增加 0.5（0–10） |
| `1`–`9` | 快捷欄：`1` World、`2` Train、`3` Chase、`4` Top、`5` Fly 相機，`6` Edit 開關，`7` 新增控制點，`8` 刪除控制點，`9` Run；也可以直接點格子 |
| F1 | 隱藏／顯示左上角提示與快捷欄 |
| F3 | 效能畫面開關（像方塊遊戲的 F3 除錯畫面）：每秒畫幾幀、一幀花多少毫秒、CPU 與 GPU 各花多少，右上角列出每個階段（Shadow maps、Ray tracing、Reflection、Scene、Post effects…）與每種景物（Land、Ocean、Track…）的時間，左下角是最近幾百幀的時間圖（灰色是等待）。也會顯示瓶頸在哪（`Limited by`）、最慢 1% 的幀率（`1% low`）、DLSS 或 Render Scale 的內部解析度、補幀後螢幕實際收到的 fps，以及顯示卡記憶體（Vulkan） |
| `V` | 海面波浪模式輪替：`Gerstner` → `Height Map` → `Wave Equation` → `Blend`（同 `World` 的 `Waves`，任何相機都可以按） |
| `B` | 丟一顆石頭到滑鼠指到的海面（Fly 鎖定滑鼠時是準心）；波浪不是 `Wave Equation` 或 `Blend` 時會切到 `Wave Equation`。Fly 關閉 `Edit` 時按右鍵也一樣，像方塊遊戲右鍵使用手上的東西 |
| F11 | 全螢幕開關（任何畫面都可以按，包括標題與選單）；再按一次回到原本的視窗位置與大小。全螢幕時 Alt+Tab 或點另一個螢幕，遊戲留在原處不會縮到工作列 |
| Windows 鍵 | （僅 Windows）`Controls` 的 `Lock Windows Key` 開著時（預設），遊戲中（視窗在前面、沒有開選單）沒有作用，不會跳出開始功能表把遊戲換到後面；按 Esc 打開選單後照常可用，Alt+Tab 隨時可用 |

上表與下面各相機、編輯的按鍵都是預設值，可以在 Esc →`Controls...`（或標題的 `Options...`→`Controls...`）改，照方塊遊戲的 `Controls`→`Key Binds`：每個指令一列，有主要按鍵與第二個按鍵；點按鍵後按新的鍵（可以加 Ctrl／Shift／Alt，例如 `Ctrl+Z`；只按 Ctrl 等修飾鍵再放開就是那個鍵本身），按 Esc 清成 `None`，點別處取消。同一個相機下兩個指令用到同一個鍵時顯示成紅字（例如 Train 相機的 `Look Ahead Again` 和編輯的 `Tilt Point` 都是 R，但不會同時能用，所以不算衝突）。每列的 `Reset` 回到預設，`Reset All` 全部回到預設。設定存在 exe 旁的 `data/keybinds.txt`，下次開啟沿用；左上角提示、快捷欄格子角落與 `Camera` 畫面的說明會顯示改過的鍵。Esc 本身不能改。Fly 相機的移動鍵按住時不管修飾鍵（按 Ctrl 加速時 W 照樣前進）；Fly 上升／下降原本還有 Page Up／Page Down，現在每個指令最多兩個鍵，預設保留 Space／E 與 Shift／Q。

選單（Esc）：`Back to Ride`、`Ride`（Run、Arc Length、Speed、前後步進）、`Camera`（相機、FOV、Fly 速度）、`Track`（Spline、Edit、新增／刪除、Undo／Redo、Load／Save、R±X／R±Z、選取控制點的 X／Y／Z 微調、Reset Track、Adaptive 自適應細分、Samples 顯示取樣點）、`Video Settings`（畫質預設檔與細項，見下方「畫質」；Max FPS：`Run` 或 Lighting 是 `Shader` 讓畫面一直動時每秒最多畫幾幀，預設 60，`Display` 跟著螢幕更新率，存在 `data/options.txt`；Fullscreen、Renderer：OpenGL 或 Vulkan，也存在 `data/options.txt`，選了問要不要重開；Vulkan 畫的是同一個遊戲（標題、選單、兩座島、相機、光影、海與後製，也能編輯軌道），預設是 Vulkan（旁邊顯示 `The default`），開不起來或畫到一半失敗時自動改回 OpenGL；`--renderer vulkan --doctor` 另開 Vulkan 預覽視窗做檢查；`Materials...` 特殊材質）、`World`（Water、Reflect 水面光學：`Scene` 多 pass 場景反射折射或 `Sky` 只用天空環境貼圖、Rain、Scenery、Grand Tour、Freeze Time、Waves 海面波浪模式、Time 時間、材質包、Open Pack Folder）、`Controls`（自訂按鍵）、`Grand Tour`、`Quit to Title`（回標題畫面，從標題畫面的 `Quit` 結束程式）。開關按一下切換，滑桿可拖曳或點；按鈕按下就生效。

`Ride` 的 `Smooth Train` 用 Catmull-Clark 細分曲面把方塊礦車、熔爐與乘客變圓滑（預設關）；`Level` 是細分 1–3 次，`Cage` 畫出控制網格（黃）與細分後的網格線（青）。命令列是 `--smooth-train off|1|2|3` 與 `--cage on|off`。

在 Windows x64 上使用有整合 NVIDIA SDK 的版本、RTX 顯卡、`Vulkan` 和 `Lighting: Shader` 時，可在 `Esc → Video Settings → DLSS & Scaling` 的 `DLSS` 選 `DLAA` 做原生解析度抗鋸齒，或選 `Quality`、`Balanced`、`Performance`、`Ultra Performance` 做超解析度重建。預設是 `Off`。進入世界後右欄會顯示內部解析度與輸出解析度，啟用期間會保留原本的 `Render Scale` 設定。建置方法見 [operations](docs/operations.md#nvidia-dlss-與-dlaa)。

同一頁的 `Frame Generation` 可以在 Windows、支援的 RTX 顯卡和整合 Streamline 的版本上開啟 2× 影格生成或 3× 到 6× Multi Frame Generation，並同時啟用 Reflex。倍率上限由顯卡與驅動決定。預設關閉，第一次啟用需重啟。可搭配原生畫面、DLAA 或 DLSS。詳見[操作說明](docs/user-manual.md#frame-generation)及[建置與驗證](docs/operations.md#frame-generation)。

`Video Settings` 的 `Style` 是非寫實畫風：`Natural`、`Toon` 色階描邊、`Sketch` 鉛筆素描、`Painterly` 油畫筆觸（在 `Renderer` 右邊；只有 OpenGL；以 Vulkan 畫時顯示灰色的 `Style: OpenGL only`）。

- `Grand Tour` 是一條 62 個控制點的長路線（每個轉彎的夾角都不小於 90 度，沒有銳角的急彎或髮夾彎），繞行整座方塊風島嶼與東北新大陸後潛入海底再回來：
  從海上飛向村莊（風車、小屋、麥田、路燈）→ 沿雪山岩壁螺旋爬升，跨過從山上一路跌進海裡的溪流瀑布 →
  從山頂俯衝，掠過漂浮島與它的長瀑布 → 鑽進彩色黏土地層的峽谷，貼著海水從瀑布旁穿過 →
  越過熔岩河，爬上火山並從火山口的熔岩湖上方飛過 → 高架橋跨過自己的軌道 → 穿過有礦石、燈籠與水晶的岩山 →
  經過巨大蘑菇與櫻花林回到草原，接著出海入水走完海底段。
- 相機：`World`（自由環繞）、`Train`（第一人稱，視角略微朝下，爬坡時仍看得到地面）、
  `Chase`（第三人稱追車鏡頭：沿軌道跟在最後一節礦車後上方，看得到整列礦車和前方的軌道，最後一位乘客只在畫面下方；距離與高度依列車長度與乘客高度計算，鏡頭會先看前方要經過的軌道，快到隧道或懸崖下時提早慢慢降低、拉近，不會被岩壁一下子頂下來，也不穿進岩壁；最近只到乘客身高的 1.5 倍，不會貼在最後一節車上；移動像有阻尼的彈簧，起步與停下都是漸進的，不會跳動）、`Top`（正上方，主島與東北陸地都完整放進畫面，不畫雲）、`Fly`（觀察者模式，見下）。
- World：觸控板雙指移動旋轉（滑鼠滾輪左右傾斜也可）；在空白處單指（左鍵）拖曳、Shift + 左鍵拖曳或右鍵拖曳也可旋轉。
- 平移：Alt 或 Shift + 雙指捲動；Alt + 在空白處左鍵拖曳或 Alt + 右鍵拖曳。
- 縮放：滑鼠滾輪向上放大、向下縮小；觸控板雙指張開放大、捏合縮小。觸控板可以一邊移動雙指旋轉、一邊捏合縮放；拖曳旋轉或平移時也能用滾輪縮放。
- 重設：Shift + 左鍵雙擊或右鍵雙擊。
- Train（坐在列車上）：可以轉頭看四周，視線跟著列車前進與轉彎。
  - 轉頭：在畫面上用左鍵或右鍵拖曳（往右拖看右邊、往上拖看上面），觸控板單指按住拖曳或雙指移動也可以（雙指時畫面跟著手指走，和 World、Fly 一樣，放開就停）。左右可以轉一整圈往後看，上下最多 85 度。
  - 回到正前方：雙擊畫面，或按 R／Home（R 依實體按鍵位置讀取，開著注音也有效）。每次切換到 Train 都從正前方開始。
- Chase（追車鏡頭）：可以把鏡頭繞著列車轉，像方塊遊戲按 F5 的第三人稱視角，鏡頭仍跟著列車前進。
  - 轉動：和 Train 轉頭一樣，左鍵或右鍵拖曳（往右拖視線往右、鏡頭繞到列車左側；往上拖視線往上、鏡頭降低），觸控板雙指移動也可以；左右可以繞一整圈到車頭前面往回看，視線上下最多傾斜 80 度。
  - 鏡頭繞著列車中段轉；轉到方塊後面（隧道壁、山壁、地面下）時會拉近到方塊前面，不穿進去。
  - 回到車尾後方：雙擊畫面，或按 R／Home。每次切換到 Chase 都從車尾後方開始。
- Fly（觀察者模式，操作仿照方塊遊戲的觀察者模式）：每次切換到 Fly，都從當下的畫面接續，畫面不跳動；World、Train、Chase 都一樣（Train 的傾斜會擺正，因為 Fly 保持水平線），從 Top 切換則在 Top 畫面中央上方往下看。
  - 滑鼠看：在畫面空白處點一下，滑鼠游標隱藏，移動滑鼠（或在觸控板上滑一根手指）直接轉視角；按 Esc 放開滑鼠並打開選單（和方塊遊戲一樣）。點到控制點仍是選取與拖曳；滑鼠鎖定且 `Edit` 開啟時，滑鼠鍵照 Minecraft 的方式建造（見下方「在 Fly 相機下建造」）。
  - 移動：按住 W／A／S／D 水平前後左右（低頭時也不會鑽進地面）、空白鍵上升、Shift 下降（E／Q、Page Up／Page Down 也可以）；按住 Ctrl 加速 2.5 倍。
  - 輸入法：這個視窗沒有文字輸入，所以不使用輸入法（例如注音）；所有按鍵依實體按鍵位置讀取，中文輸入法或其他鍵盤配置下也能飛。
  - 速度：滑鼠滾輪往上變快、往下變慢；也可用 +／- 鍵或選單 `Camera` 的 `Fly Speed` 滑桿（每秒移動單位）。
  - 視野：選單 `Camera` 的 `FOV` 滑桿調整垂直視野（30–120 度，預設 70 度），同時套用到 World、Train、Chase 與 Fly；Top 是正交投影，不受影響。
  - 其他看法：右鍵拖曳、方向鍵、觸控板雙指移動（放開手指就停，不會慣性旋轉）。
  - 觸控板：雙指張開／捏合（或 Ctrl + 捲動）沿視線前進後退，可以一邊轉頭一邊前進；Alt + 雙指移動左右、上下平移。
  - 找方向：畫面中央有準星；地面延伸到地平線。按 F 平滑轉向列車，按 `Home` 回到 World 視角位置（`R` 留給傾斜控制點）。
  - 範圍：相機最低可以飛到 y = −200（可以鑽到地面以下看潛入地底或海底的軌道，從下方也看得到地面），最高 600，且不會離場景中心超過 1000 單位。
- Load／Save（選單 `Track`）像方塊遊戲的世界清單一樣，列出 exe 旁 `TrackFiles\` 裡的 `.txt` 軌道檔（build 與安裝時建立；不論從 Visual Studio、雙擊或終端機啟動都是同一個資料夾）。`Load Track` 點一個再按 `Load`（或雙擊、Enter）；要用別處的軌道檔，直接把 `.txt` 拖進遊戲視窗（任何畫面都可以），它會複製進 `TrackFiles\` 並在 `Load Track` 選好，按 `Load` 就載入；同名但內容不同的檔案會取名 `loop (2).txt`，不會蓋掉原檔。`Open Folder` 用檔案總管打開這個資料夾，可以從那裡拖檔案進來，放進資料夾的檔案切回遊戲視窗時就會出現在清單。`Save Track` 輸入名稱（自動補上 `.txt`，不能用 `\ / : * ? " < > |`），或點清單裡的檔案沿用它的名稱，按 `Save` 或 Enter；同名檔案會先問 `Replace ...?`。點數不合法、行數少於宣告或某行缺 x y z 的檔案會顯示原因並保留目前軌道。
- 編輯控制點（先開啟 `Edit`：快捷欄 `6` 或 `F4`，像方塊遊戲切換遊戲模式；World、Top 與 Fly 相機）：`Edit` 關閉時控制點不顯示也不能選取。左鍵點選，選到的控制點變橘色並出現移動把手；中鍵也能選取（只選不拖），沒有中鍵的觸控板按 `C` 選游標下的點（Fly 鎖定滑鼠時選準心對到的點）。
  - 拖紅／綠／藍箭頭沿 X／Y／Z 軸移動，拖小方塊在該平面內移動，直接拖控制點則平行於畫面移動。
  - 鍵盤操作與 3D 建模軟體相同：`G` 移動、`R` 傾斜（改變控制點的上方向），之後按 `X`／`Y`／`Z` 鎖定軸，`Shift` + `X`／`Y`／`Z` 鎖定另外兩軸的平面；
    左鍵或 Enter 確定，右鍵或 Esc 取消並還原。按住 `Ctrl` 以 1 單位（傾斜時 5 度）吸附。
  - 新增控制點：快捷欄 `7`（或 `Shift` + `D`），把滑鼠移到軌道上會出現黃色預覽點，左鍵點下就插在那裡，新點自動選取，按住不放可直接拖曳；
    `Esc` 或右鍵取消，點到軌道以外的地方仍可照常旋轉相機。新點插在點擊處前後兩個控制點之間，軌道仍經過點擊處，所以形狀幾乎不變；
    傾斜方向取前後兩點的內插，列車留在原本的位置。`Edit` 關閉或正在坐車時新增會自動開啟 `Edit` 並切到 World 相機。
  - 在 Fly 相機下建造（滑鼠鎖定、`Edit` 開啟；快捷欄 `7` 或 `Alt` + `D` 會直接鎖定滑鼠），操作照 Minecraft：
    - 準心對到的控制點外圍出現白框；左鍵敲掉（刪除）它，中鍵或 `C` 選取它，右鍵在準心處放一個新點。
    - 搬動：按 `G` 拿起準心對到的點（沒對到就是已選取的點）並直接拉到準心上、保持原本的距離，畫面不會停，照常轉視角、飛行，點固定在畫面同一處跟著走，滾輪調遠近；再按 `G` 或左鍵放下（一步 `Ctrl` + `Z`），`Esc` 放回原位。（World／Top 的 `G` 仍是跟著游標移動。）
    - 準心前方的黃點是右鍵會放的位置，黃線連到它會接上的軌道段；滾輪調遠近（往上推遠、往下拉近），快捷欄上方顯示距離。建造時滾輪不改飛行速度，速度用 `+`／`-` 或 `Fly Speed` 滑桿。
    - 新點放在黃點那個位置，插在離它最近那段軌道的前後兩點之間；刪點時列車留在原處附近。每次放、敲都是一步，`Ctrl` + `Z` 可復原。`Edit` 關閉時滑鼠鍵不做事、滾輪照常調速度。
  - `Delete`、`X` 或快捷欄 `8` 刪除。
  - 上一步／下一步：`Ctrl` + `Z` 或選單 `Track` 的 `Undo` 回到上一步，`Ctrl` + `Y`、`Ctrl` + `Shift` + `Z` 或 `Redo` 到下一步，可以連續往回、往前（最多 200 步）。
    新增、刪除、移動、傾斜控制點，X／Y／Z 微調、R±X／R±Z，以及 `Load`、`Reset`、`Grand Tour` 都算一步；新增後直接拖曳算同一步。
    復原時選取也一起回到當時的點；列車留在原處，只有點數改變時（新增、刪除、載入）才回到當時的位置。做了新的修改後就不能再到下一步。
  - 在 Fly 相機下編輯：飛行鍵（W／A／S／D、空白鍵、Shift、Ctrl、E／Q）一律用來飛行，不會觸發編輯。`G`、`R`、`Ctrl` + `Z`／`Ctrl` + `Y` 照常；
    新增改用 `Alt` + `D`（`Shift` + `D` 是下降加右移，`Ctrl` + `D` 是加速右移），刪除只用 `Delete`（`X` 在 Fly 下不刪點，避免飛行時誤按）。
    按 `G`／`R` 開始編輯時相機會停住、滑鼠鎖定解除，讓控制點跟著滑鼠走，`Shift` + `X`／`Y`／`Z` 也能鎖定平面；結束後仍按著的飛行鍵會繼續飛。
  - 數字鍵盤 `1`／`7`／`0` 切換 World／Top／Train 相機。快捷欄上方會顯示目前相機、選取的控制點與操作中的數值。
  - 控制點是編輯輔助，不投射陰影。
- 畫質（`Video Settings`，照方塊遊戲的 Video Settings）：最上面 `Graphics` 選預設檔，一次設好光影、水與天空的細項，之後改任何一項就顯示 `Custom`。細項依用途分頁：`Light & Shadows...`、`Water & Sky...`、`DLSS & Scaling...`、`Ray Tracing...`、`Materials...`。預設檔決定畫得多精細，不決定世界裡有什麼（海、雨、景物在 `World`）。
  滑鼠移到按鈕上時下方說明它做什麼，`Classic` 用不到的項目變灰。全部存在 `data/options.txt`，下次開啟沿用；第一次開啟是 `High`，只有內顯時是 `Medium`。

  | 細項 | Classic | Low | Medium | High（預設） | Ultra |
  | --- | --- | --- | --- | --- | --- |
  | Lighting | Classic（課程原本的固定管線） | Shader | Shader | Shader | Shader |
  | Shadows | 平坦島的平面陰影 | Off | Medium | High | Ultra |
  | Water Reflections（水面倒影） | － | Off | Medium | High | Ultra |
  | Underwater（水下光柱） | － | Fast | Fancy | Fancy | Fancy |
  | Bloom（泛光） | － | Off | On | On | On |
  | God Rays（太陽光束） | － | Off | Off | On | On |
  | SSAO | － | Off | Off | High | Ultra |
  | Particles（雨絲、水下微粒與氣泡） | All（雨絲） | Decreased | All | All | All |
  | Clouds（雲與雲影） | － | Fast | Fancy | Fancy | Fancy |
  | Block Reflections | － | Off | Sky | Screen | Screen |

  `Classic` 也看得到海：`World > Water` 開著時畫海床與一層半透明的平面海（OpenGL 與 Vulkan 一樣）；也會下雨（一像素寬的半透明雨絲，數量看 `Particles`），`Headlight` 開著時列車頭燈在前方地面與方塊照出一圈暖光。`Shader` 不管後製開哪些都有天空。`Headlight`（列車頭燈）、`Materials` 與 `Render Scale` 不受預設檔影響。`Shadows` 有 `Off`／`Low`／`Medium`／`High`／`Ultra` 五級，越高陰影越清楚、越吃顯示記憶體：`Low` 只有鏡頭附近一張 1024 陰影圖（遠處的影子淡出）、`Medium` 近處 1024 加遠處 2048、`High` 近處 2048 加遠處 4096、`Ultra` 兩張都 4096（`Off` 不畫陰影，只留 Low 那張小圖）；`Classic` 的平面陰影只有開關。`Water Reflections` 也有五級：`Off` 水面只反射天空、`Low` 倒影用 1/8 解析度、`Medium` 1/4、`High` 1/4 再加畫面上的反射（SSR）、`Ultra` 1/2 加 SSR；下雨時地上的水窪與濕牆也照這一項，`High` 以下只反射天空。`Underwater` 的 `Fast` 光柱少算幾步，較省但光束邊緣較糊。
  `SSAO` 也有 `Off`…`Ultra` 五級（每個像素探 8、12、16、24 個點，越高角落的陰影越平滑）；`Particles` 的 `Decreased` 畫一半的雨絲與水下微粒、氣泡，`Minimal` 四分之一；`Clouds` 的 `Fast` 雲層較平、細節較少，`Off` 不畫雲也沒有雲影。`Render Scale`（50%–100%）把 3D 畫面畫小一點再拉滿視窗，較快但較糊，介面文字仍然清楚。命令列 `--graphics classic|low|medium|high|ultra` 選預設檔，之後的 `--light`、`--shadows off|low|medium|high|ultra`、`--water-reflections off|low|medium|high|ultra`、`--underwater fast|fancy`、`--ssao off|low|medium|high|ultra`、`--particles minimal|decreased|all`、`--clouds off|fast|fancy`、`--render-scale 50|60|70|80|90|100`、`--headlight on|off`、`--materials` 再改細項。
  `RT Shadows`（`Video Settings` →`Ray Tracing...`，預設關，不受預設檔影響）用光線追蹤算太陽的影子：多遠都一樣準，靠近物體時銳利、越遠越柔和，樹葉的洞也透光；動物、風車、氣球與海中生物也有影子（陰影圖沒有），花草的影子跟著搖；水底的影子離物體越遠越糊，邊緣隨水波晃動。要 Vulkan 與支援光線追蹤的顯卡（例如 GeForce RTX、Radeon RX 6000 以後與 860M）；不支援時按鈕變灰、畫面照舊。
  `RT Reflections`（同樣預設關、要支援的顯卡）讓海面、池塘、雨天的水窪與金屬、冰、玻璃反射真正的場景：鏡頭背後、畫面外、被擋住的東西和動物、風車都照得到，不再只有畫面上看得見的。哪些東西會反射照舊看 `Water Reflections` 與 `Block Reflections`。
  `RT Indirect Light`（同樣預設關、要支援的顯卡）算出每個地方真正收到多少天空的光，和旁邊東西反射過來的陽光：牆角、樹下與山洞自然變暗，紅牆旁的地面帶一點紅。開著時 `SSAO` 會變淡。命令列 `--ray-shadows on|off`、`--ray-reflections on|off`、`--ray-light on|off`。
  `Path Tracing`（同樣預設關、要支援的顯卡）給截圖用：按 `T` 停住時間、相機不動，畫面就一張一張重算並平均，光會在場景裡彈好幾次，邊緣沒有鋸齒，越等越乾淨；`F1` 隱藏介面。相機一動就重新開始。命令列 `--path-tracing on`（同時停住時間，平均 `--frames` 那麼多張）。
- 光影：Lighting 是 `Shader` 時用 shader 逐像素光照與 shadow map 陰影，`Classic` 回到原本固定管線畫面。
  `Water`（島外海面波浪、反射與折射，在 `World`）；
  `World` 的 `Time` 滑桿 0–24 時移動太陽與月亮：日出、日落時陽光轉成金橘色，天空是深紅色、往上轉成暗酒紅，太陽周圍是一團明顯的橘紅色光暈，朝太陽看時畫面像對著太陽測光一樣變暗，只剩這團光暈和海上的光帶最亮，遠處的海與島也淡進同一方向的天空顏色，沒有一條硬邊，雲底被染色，海面有金色倒影；夜晚有方形月亮與星空，場景由偏藍的月光照亮，最容易看到頭燈、窗戶與燈籠。太陽低垂時是暖金色的方塊，不是刺眼的白色。天上只有一種柔和、會飄動的雲層（沒有方塊雲），跟著時間染色，下雨時轉灰。顯卡不支援時自動退回原本畫法。
- 特殊材質（`Video Settings` →`Materials...`，需要 Lighting: `Shader`）：各種材質用自己的參數決定反光，照物理的 GGX 高光與 Fresnel 反射：
  - 鋼軌與墊板是柔和反光的霧面鋼、礦車與燈籠框是鐵、金塊與金礦裡的金點是黃金：金屬沒有自己的漫射色，用自己的顏色映出天空與景物（金塊映出金色的天空）。
  - 水晶與鑽石：低粗糙度，表面有一格格小切面在太陽方向閃光，閃光帶彩色的「火光」；玻璃與海燈籠：Fresnel 反射，斜看比正看亮；冰：上面一層水膜（clear coat）；雪：霧面但會細細閃爍；海晶石：隨角度變色的薄膜；熔岩與岩漿塊：光的強度。礦石只有彩色的礦點有材質，周圍的石頭不變；雪土只有雪的部分。
  - 每種材質都有 `Roughness`、`Metallic`、`Reflectance`、`Clear Coat`、`Sparkle`、`Iridescence`、`Emissive` 七個滑桿，拖動立即生效，`Reset` 回預設；數值存在 exe 旁的 `data/materials.txt`。
  - `Reflections`（就是 `Video Settings` →`Light & Shadows...` 的 `Block Reflections`）：`Off` 只有太陽高光，`Sky` 只映天空，`Screen`（預設）再加上螢幕空間追蹤（SSR）映出畫面上的景物，粗糙的材質多追幾條抖動的光線讓倒影變模糊，沒打中的光線退回天空。螢幕外與鏡頭後面的東西映不出來（同水面 SSR）。
  - 平坦編輯島（`Scenery` 關）北邊有一排展示台：金、鐵、鑽石、水晶、玻璃、冰、雪、岩漿，站在冰地板上。
  - `--materials sky|screen` 從命令列開啟材質並選反射方式，`--materials off` 整個關掉特殊材質（`Reflections: Off` 只能從選單選），`--menu materials` 直接打開設定畫面。
- 列車：方塊遊戲的礦車列車：最前面是燃燒中的熔爐礦車（爐口發光），後面五節礦車，每節各自沿軌道轉向；每節坐一位方塊遊戲玩家，大小、比例與坐姿都和遊戲裡坐在礦車上一樣（雙腳往前），動作跟著軌道：爬坡時雙手向前扶著車緣、往上看，下坡時大多高舉雙手、身體後仰（約三分之一的人仍扶著車緣），彎道時身體往外側傾，平路時轉頭張望、偶爾揮手。套用材質包時，乘客換成材質包裡的玩家外觀（steve、alex 等，每人不同），礦車與熔爐也用材質包的圖。
- 場景（`Scenery` 開啟）：約 500 單位寬的方塊島嶼，內建貼圖全在程式裡畫出，不附帶外部材質包。
  - 地形：尖峭雪山與雲杉林、惡地峽谷、火山與熔岩河、有礦石與燈籠隧道的岩山、草原與櫻花湖、西方外海小島、東北方隔著海峽的紅樹林沼澤與竹林丘陵。
  - 地標：村莊、教堂與鐘樓、城堡、燈塔、雪山腳下的營地、叢林神殿、風車、熱氣球、漂浮島與瀑布、軌道懸空處自動架設的木棧橋（每座都不一樣，間距也不完全相等：柱子用當地的木頭，雪山是雲杉、紅樹林是紅樹林木、火山、惡地與竹林丘陵是深色木頭，其他是橡木，每根深淺略有不同；柱間一道道橫樑，橫樑之間各一根斜撐、左右交替成鋸齒狀（最下面一格也斜撐到地面）（只有一根柱子時是柱頂的角撐）；柱子直接插進地面或海床，沒有石墩，站在水裡的柱子在水面附近顏色變深、略帶青苔的綠、斜看有水光，上緣有一圈水漬，往上逐漸變乾，柱子周圍的水面有一圈淡淡的白沫；雪山的橫樑上積雪；每個生態區有自己的小點綴：竹林與紅樹林零星垂著彎曲的小藤蔓，草原的柱腳旁長著草與小花，岩山有蕨類，惡地與火山有枯灌木，雪山的橫樑上積雪，這些點綴成群出現，中間留一段段光禿的棧橋；藤蔓不會垂到地面、水面或下方的另一段軌道；燈籠掛在軌道離地與落地處兩側、棧橋從陸地走到海上處，長的跨海段每七座一盞、左右輪流，不會連著好幾座都掛，夜晚會亮並照亮自己那座棧橋）；軌道經過的樹林偶爾有燈籠吊在樹冠下，白天是裝飾，夜晚照亮周圍的樹。
  - 水：溪流、瀑布與池塘照方塊遊戲的規則從泉水流開；島西側有一片從岸上看得到的淺海珊瑚礁。
  - 光源白天像裝飾、夜晚與隧道裡才照亮四周；樹葉有鏤空，玻璃半透明。
  - 軌道周圍會挖空並鋪碎石，三種 spline 下方塊、植物與水都不會碰到列車。
  - 內建軌道使用深棕枕木與中性灰鋼軌。Java 材質包優先讀取 `block/rail.png` 或舊版 `blocks/rail_normal.png`，分開取樣枕木和鋼軌，預留受光亮度。缺圖或取樣區透明時改用木板與鐵塊，再回退到內建貼圖。鋼軌照真的鐵軌做出軌頭、軌腰與較寬的軌底，只有車輪磨亮的軌頭頂面是亮的；每塊枕木上，鋼軌底下有鐵墊板與兩顆道釘。
- `Scenery` 關閉時是原本的平坦草地島，用來編輯自己的軌道。
- `Grand Tour` 的海底段：環形閘門、珊瑚礁、海藻林、岩拱、遺跡、沉船與水晶隧道；珊瑚礁間有各式各樣的魚各自游動（每隻走自己的路線，不成群），沙地與海藻林上有零散的鱈魚與鮭魚，水中層有魷魚，遺跡與沉船之間有發光魷魚，海面下有海龜與成對的海豚（不時躍出水面）；全是方塊遊戲裡有的生物。鏡頭在水下時有 caustics、光束、頭燈光錐、微粒與氣泡，抬頭看得到水面的 Snell 窗。
- 水面：Gerstner 波加上捲動噪點，白浪只在部分區域出現；岸邊的捲浪只在面向外海的海岸、最靠岸的一兩道，峽谷與內灣的水較平靜，正午也不會整條反白；倒影先做螢幕空間反射，沒打中時退回平面反射，隨柔和的長波紋輕輕彎曲，看得出倒映的東西。開闊的海是深藍色，看幾格就看不到海底，岸邊淺沙與珊瑚礁仍是清澈的青綠色；太陽反光是一個溫和偏暖的亮點加寬的柔和光暈，倒映的白雲也不會變成一塊塊死白；夕陽時是一片被波浪打碎、從亮金漸層到暖橘的寬光帶，不是筆直的白色光柱。太陽反光裡波光粼粼：朝太陽看時光帶兩側的海暗成深藍，光帶由浪上朝太陽那面的小波紋閃光組成，是橫向的短條、月牙與碎片（不是圓點），一層柔和的閃光加上少數更亮、帶 bloom 光暈的尖峰；越靠近地平線越密、在海平線融成最亮的一道，近處只剩零星幾片、之間是深藍的海；閃光邊緣隨畫面上的波紋變化放寬一點（specular anti-aliasing），放大看也不是一格格的白色鋸齒；陰影裡、雨天沒有，夜晚很淡。池塘與河是偏暗、不容易見底的灰青綠色（不是飽和的藍，只有岸邊最淺處隱約看得到水底），倒影柔和模糊、邊緣漸淡，順著風向的長波紋有緩慢明顯的起伏，倒影被拉成彎曲的光帶，水底隨波紋折射晃動，晴天淺處水底有焦散光紋。
- 海面波浪模式（P4 的 Water surface 三項，加上三者合一的 `Blend`；`World` →`Waves` 或 `V` 切換，`--waves gerstner|heightmap|equation|blend` 也可以指定）：
  - `Blend`（預設）：三種合在一起，比單一種自然。Gerstner 波是長浪的骨架（推動網格）；高度圖的中間一層減半高度也推動網格，最小一層與中間一層只拿來算每個像素的法線，成為長浪上細碎的風浪；波動方程的漣漪（石頭、列車、雨）疊在最上面。效能：用 Gerstner 的網格（不是高度圖與波動方程用的細網格）；高度圖只取兩層；沒有任何擾動 12 秒後波動方程停止計算、shader 也不讀它，下一個擾動時從平靜的水面重新開始。
  - `Gerstner`（P4 Sine waves）：8 組 Gerstner 波，vertex shader 推動網格。
  - `Height Map`（P4 Height maps）：課程附的 200 張 `HeightMap` 序列圖做成 3D 貼圖（x、z 在一張圖裡，第三軸是時間，三軸都重複，所以圖會無縫鋪滿、序列會循環），分三層疊加：`H(x, z, t) = Σ aᵢ (b(Aᵢ(x, z) + Bᵢ, Atᵢ t + Btᵢ) − 平均)`。三層各自的大小（52、23、9.5 單位一張）、方向、速度（9、6.3、4.1 秒播一輪）與振幅不同，不會排成格子。vertex shader 依高度推動頂點（依網格大小取對應的 mip，不抖動），fragment shader 用相鄰三點的高度差算法線。
  - `Wave Equation`（P4 Wave equation）：在 GPU 上解二維波動方程式 ∂²h/∂t² = c²(∂²h/∂x² + ∂²h/∂z²)，1024 × 1024 格、每格 0.5 單位，五點 Laplacian 與 Verlet 積分 `h(t+Δt) = h + d·(h − h(t−Δt)) + k·(四鄰之和 − 4h)`，`k = (cΔt/Δx)²`（c = 7 單位／秒，每秒 60 步）；兩張 RG32F 貼圖輪流當輸入輸出（ping-pong FBO），網格跟著鏡頭以整格移動，漣漪留在世界中原處，邊緣有吸收層不反彈。激起漣漪的方式：`B` 丟石頭、Fly 右鍵、列車衝進或衝出海面時濺起一圈、礦車貼著水面跑時拖出尾流、下雨時雨滴落在鏡頭附近。
  - 高度圖預設用 repo 內的 `assets/heightmaps/waves.png`（課程序列每隔一張、縮成 256 × 256 拼成一張，約 2.2 MB，來源見該資料夾的 README）；把課程的 `HeightMap` 資料夾（`000.png`…`199.png`）放在 exe 旁就改用原始 512 × 512 全部 200 張。
- `Rain` 開啟下雨：天空轉陰、出現雨絲與水面漣漪，雨淋得到的地方逐漸變濕，地面水窪會反射景物；屋簷下、樹下較乾，隧道與屋內不濕。關閉後慢慢變乾。

### 材質包

島上的方塊與植物貼圖可以在執行中切換，像方塊遊戲換資源包一樣：選單 `World` 的 `Texture Pack` 清單裡點 `Built-in`（內建）或一個材質包，畫面立刻換上，不需要重新建島。

- 放材質包的位置：`RollerCoasters.exe` 旁的 `texturepacks/` 資料夾（建置與安裝時會建立空的資料夾），或 exe 旁的 `data/texturepacks/`。每個 `.zip` 或資料夾就是一個材質包，清單依名稱列出，每次打開 `World` 畫面都會重新讀資料夾，所以程式開著時放進去的材質包也會出現。`Open Pack Folder` 會用檔案總管打開這個資料夾（沒有就先建立），直接把下載的 zip 拖進去；也可以把 zip 或資料夾直接拖進遊戲視窗，它會複製進 `texturepacks/` 並出現在 `World` 的清單，和方塊遊戲一樣；放在其他地方的材質包可以用 `--pack <zip 或資料夾>` 啟動時套用。
- 讀得懂兩種格式：
  - 方塊遊戲的資源包（Java 版格式）：`assets/minecraft/textures/block/*.png`，較舊的資源包是 `textures/blocks/`；包在 zip 裡多一層資料夾也可以。依方塊名稱對應到島上的方塊（草地、泥土、石頭、圓石、沙、礫石、雪、原木與樹葉、木板、陶土、礦石、花草等），灰階的草地、樹葉、蕨類和藤蔓會照方塊遊戲的方式染成綠色；動畫材質（熔岩等）取第一格；16×、32×、64× 等解析度都可以，最大用到 256×256。
  - 本程式自己的格式：`textures/<名稱>.png`，名稱見 `src/World/TexturePack.cpp` 的對照表（例如 `grass_top`、`stone`、`leaves_oak`），每一種貼圖都能換，包含方塊遊戲沒有對應的（窗戶、門、水晶、秋色樹葉、竹子）。
- 島上、海底、軌道（枕木與鋼軌）、風車與熱氣球、列車，以及海裡的魚、海龜、魷魚、發光魷魚與海豚都會換成材質包的圖；雲與天空不換。
- 只含陸地動物的 Java 材質包也能使用。ZIP 或資料夾內從 `assets/minecraft/textures/entity/` 起算，鸚鵡用 `parrot/parrot_red_blue.png`、`parrot/parrot_blue.png`、`parrot/parrot_green.png`（32×32 的整數倍），蜜蜂用 `bee/bee.png`，雞用 `chicken/chicken_temperate.png`、`chicken/chicken.png` 或 `chicken.png`（64×32 或 64×64 的整數倍）。缺圖或尺寸錯誤的種類會保留內建外觀。支援 PNG 貼圖，不載入自訂模型或動畫腳本。
- Auto Ride 的 TNT 礦車與熔爐礦車共用車斗側板和車身材質（`entity/minecart/minecart.png` 或 `entity/minecart.png`）。TNT 和陸地方塊一樣大，使用 `assets/minecraft/textures/block/` 下的 `tnt_side.png`、`tnt_top.png`、`tnt_bottom.png`，缺少的面使用內建貼圖。
- Auto Ride 約 15 秒看右側雪坡山羊，32 秒看火山橋兩側各一隻熔岩行者，46 秒看左側竹林熊貓，51 秒看紅樹林泥岸跳蛙。以下路徑相對於 `assets/minecraft/textures/entity/`，尺寸可用整數倍數。依列出順序取第一張尺寸合適的 PNG。

  | 生物 | PNG 路徑 | 基準尺寸 |
  |---|---|---|
  | 熊貓 | `panda/panda.png`、`panda/playful_panda.png`、`panda/brown_panda.png` | 64×64 |
  | 山羊 | `goat/goat.png` | 64×64 |
  | 青蛙 | `frog/warm_frog.png`、`frog/temperate_frog.png`、`frog/cold_frog.png` | 48×48 |
  | 熔岩行者 | `strider/strider.png` | 64×128 |

- 島上的羊、豬、牛、雞、蜜蜂、三色鸚鵡、熊貓、山羊、青蛙與熔岩行者是照方塊遊戲比例做的方塊模型，皮膚用材質包 `entity` 資料夾裡的圖（新版的 `pig_temperate`、`cow_temperate`、`sheep_wool` 與舊版的 `pig`、`cow`、`sheep_fur` 都認得），沒有時用同樣配置的內建皮膚；少數羊的羊毛是灰、黑或棕色。
- 海裡的魚、海龜、魷魚與海豚：材質包有 `entity/fish/` 的 `cod`、`salmon`、`pufferfish`、`tropical_a`、`tropical_b`（與花紋 `tropical_a_pattern_1`～`6`、`tropical_b_pattern_1`～`6`）、`entity/turtle/big_sea_turtle`（新版叫 `entity/turtle/turtle`）、`entity/squid/squid`、`entity/squid/glow_squid` 或海豚（新版 26.1 起是 `entity/dolphin/dolphin`，舊版是 `entity/dolphin`）時，那種生物換成照方塊遊戲做的模型、貼上材質包的圖：珊瑚礁上的熱帶魚有 22 個品種（兩種體型 × 六種花紋，底色與花紋各染一種顏色），礁石間還有河豚（鼓起的樣子），開闊的沙地上有鱈魚與鮭魚，礁石與海藻上方有魷魚（西邊的晶洞一帶是會微微發光的發光魷魚），開闊海域有成群游過、偶爾躍出水面的海豚。材質包沒有那張圖（或尺寸不是 32×32、海龜 128×64、魷魚 64×32、海豚 64×64 的整數倍）時，那種生物維持原本的純色方塊；沒有材質包時全部是純色方塊，和以前一樣。程式只讀材質包裡的圖，本身不含任何遊戲原版的圖。
- 材質包缺某種方塊時，改用最接近的方塊代替（例如秋色樹改用染橘的橡樹葉、窗戶用玻璃），所以用完整的材質包時不會留下內建畫風的方塊；材質包真的沒有的貼圖（例如有些材質包沒有水）才維持內建。替代規則見 [ADR 0005](docs/adr/0005-texture-packs.md)。
- 清單右上方顯示目前的材質包換了幾種貼圖。讀不到任何可用貼圖的材質包會顯示 `Not a texture pack`，清單回到原本的選擇。材質包的 PNG 以 stb_image 2.30（public domain，`include/stb-2.30/`）解碼。
- 材質包是使用者自己的檔案，不納入版控，也不隨程式散布；請遵守各材質包的授權。

個人軌道請存 `data/`，備份存 `backups/`，兩者均不納入版控。

## 開發入口

```powershell
pwsh -File scripts/check.ps1 -Stage all -Config Debug
pwsh -File scripts/check.ps1 -Stage all -Config Release
```

- [開發設定與品質檢查](docs/development.md)
- [貢獻流程](CONTRIBUTING.md)
- [架構與資料流](docs/architecture.md)
- [P3 / P4 開發清單與禁忌](docs/p3-p4-checklist.md)
- [使用手冊（交件用）](docs/user-manual.md)
- [技術文件（交件用，草稿）](docs/tech-document.md)
- [期末評分對照：每個評分項的功能、展示方式與程式位置](docs/grading-map.md)
- [發布、備份與手動驗證](docs/operations.md)
- [驗證流程與功能地圖](.agents/skills/verify-app/SKILL.md)（`scripts/control-app.ps1`）
- [AI 開發規範](AGENTS.md)
