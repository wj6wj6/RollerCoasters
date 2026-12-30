# 期末評分對照（Final Project Grading）

這份文件把評分表的每一項對到專案裡的功能、展示方式與程式位置，方便評分時逐項展示，也方便組員知道還缺什麼。
最後核對：2026-12-23，對照 `main`（#190 之後）；2026-12-26 補上光線追蹤（#199、#202、#203、#204）。評分表每格要填的名稱整理在最後的「評分表填寫建議」。
評分時建議用 OpenGL（Esc →`Video Settings`→`Renderer: OpenGL` 或 `--renderer opengl`）：課程要求 OpenGL，且畫風（NPR）只有 OpenGL。
「展示」欄寫的是按鍵、選單路徑（Esc 打開選單）或命令列參數；命令列參數可以直接接在 `RollerCoasters.exe` 後面，`smoke` 情境名稱見 `scripts/control-app.ps1`。

狀態：✅ 已在 `main`；🔀 在開著的 PR，合併後才有；⚠️ 只做到一部分；❌ 尚未做。

## 上傳（沒交不計分）

| 項目 | 狀態 | 對應 |
|---|---|---|
| Source code | ✅ | 整個 repository；建置見 README「建置與啟動」 |
| User manual | ✅ | [使用手冊](user-manual.md)（交件用的精簡版）；完整說明在 [README](../README.md)「操作」 |
| Tech document | ✅ 草稿 | [技術文件](tech-document.md)（演算法與各評分項的實作）、[架構與資料流](architecture.md)、[ADR](adr/)（38 份技術決策）、本文件 |
| 3 snap shots | ❌ 要自己截 | 建議畫面見最後「要自己錄的截圖與影片」 |
| 1.5～3 分鐘介紹影片 | ❌ 要自己錄 | 建議分鏡見最後「要自己錄的截圖與影片」 |

## Basic Spline system（15）

| 評分項 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| UI：top-down view | ✅ | 快捷欄 `4` Top 相機（正交投影） | `SceneCameras.cpp` `cameraMatrices()` |
| UI：train view | ✅ | 快捷欄 `2` Train 相機（第一人稱，可轉頭）；`3` Chase 追車鏡頭 | `SceneCameras.*`、`Utilities/HeadLook.*`、`ChaseRig.*` |
| 新增、移動、刪除控制點 | ✅ | `6` 開 Edit；`7` 在軌道上點一下新增；拖箭頭或 `G` 移動；`8`／`Delete` 刪除；`Ctrl+Z` 復原 | `PointEditor.*`、`TrackInsert.*`、`TransformGizmo.*`、`TrackHistory.*` |
| 存讀控制點 | ✅ | Esc →`Track`→`Save...`／`Load...`（`TrackFiles\*.txt`）；拖 `.txt` 進視窗 | `Track.cpp`；測試 `TrackRoundTripCheck` |
| C1／G1 軌道 | ✅ | Esc →`Track`→`Spline`：`Linear`（C0）、`Cardinal Cubic`（C1）、`Cubic B-Spline`（C2，預設） | `Track.cpp` `evaluatePosition()` |
| 有火車 | ✅ | 熔爐車頭加 5 節礦車，乘客依坡度做動作；`P` 開始 | `TrainModel.*` |
| 有地面 | ✅ | 方塊島嶼；`--scenery off` 是平坦草地島 | `LandWorld.*` |
| 速度滑桿 | ✅ | Esc →`Ride`→`Speed`（0–10）；`[`／`]` | `GameMenu.cpp` |
| Arc-Length Parameterization | ✅ | Esc →`Ride`→`Arc Length` 開關對照（關掉時速度隨控制點疏密忽快忽慢）；枕木依弧長等距 | `TrackRenderer.*`（弧長表）、`TrackSampling.*` |

## Water Surface（15）

| 評分項 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| Height maps | ✅ | `V` 切到 `Height Map`（課程 200 張高度圖做成 3D 貼圖、三層疊加）；`smoke -Only world-waves-heightmap` | `WaterSurface.*`、`WaterWaves.*`、[ADR 0021](adr/0021-height-map-and-wave-equation-water.md) |
| Sine waves | ✅ | `V` 切到 `Gerstner`（8 組 Gerstner 波；預設是三者合一的 `Blend`） | `UnderwaterOptics.h` `oceanWaves()`、`SeaGlsl.cpp` `kWaterVertex` |
| Wave equation | ✅ | `V` 切到 `Wave Equation`；`B` 丟石頭；列車穿過海面、下雨都激起漣漪；`smoke -Only world-waves-equation` | `WaterSurface.*`（GPU ping-pong FBO）、`WaterWaves.*` `WaveGrid` |
| Sky mapping refraction and reflection | ✅ #91 | Esc →`World`→`Reflect: Sky`（或 `--reflect sky`）：只用天空環境反射與折射；`smoke -Only world-water-sky`。⚠️ 環境是程序式天空函數，不是 cube map 圖片 | `SeaGlsl.cpp` `skyEnv()` |
| Multi-passed scenic refraction and reflection | ✅ | `Reflect: Scene`（預設）：反射 pass（鏡射相機與裁切面）、SSR、水下場景的折射與深度、Beer-Lambert 吸收、Fresnel | `PostEffects.cpp` `renderAdvancedFrame()`、`SeaGlsl.cpp` `kWaterFragment` |
| Caustics effect | ✅ | 白天潛到水下（`--u 14 --camera chase`）或從岸邊看淺海的海底 | `UnderwaterOptics.h` `causticsRgb()`、`AdvancedLighting.cpp` |

## Advance：Rendering techniques

### Really cool shaders（5～15）

| 項目 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| 海面 shader：Gerstner 波、海岸 SDF 碎浪與泡沫、GGX 日光反射、Fresnel、波光粼粼的閃光點 | ✅ | 正午與黃昏從 Chase 看海（`--u 22 --time 18`） | `SeaGlsl.cpp` `kWaterFragment`、`kWaterFragmentTail` |
| 水下光學：Snell 窗、體積光柱、Jacobian 焦散、水色吸收（#87 調成較自然的水下色調） | ✅ | `smoke -Only world-underwater`；在水下往上看 | `UnderwaterOptics.h`、`SeaGlsl.cpp` `kShaftsFragment`、`kUnderwaterFragment` |
| 光影：兩層 shadow map 與 PCF 軟陰影、SSAO、Bloom、god rays、樹葉透光 | ✅ | Esc →`Video Settings`→`Light & Shadows...` 逐項切換對照（`Shadows`、`SSAO`…） | `AdvancedLighting.*`、`PostEffects.cpp` |
| 下雨濕地與水窪反射、天空與日夜 | ✅ | `--rain on`；`World`→`Time` 拉到 18–22 | `SeaGlsl.cpp` `kWetFragment`、`SkyHorizon.h` |
| 多層雲與雲影、晴夜極光、大氣霧 | ✅ #89 #125 #128 | `World`→`Time` 拉到 12、18、22；`smoke -Only light-sky-night` | `SkyHorizon.h`、`PostEffects.cpp` |
| 特殊材質：GGX、clear coat、閃光、薄膜干涉、螢幕空間材質反射 | ✅ #88 | Esc →`Video Settings`→`Materials...`；平坦島北邊的展示台 | `Materials.*`、`MaterialOptics.h` |

### Hack rendering and performance tricks（5～25）

| 項目 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| 世界 mesh 放進同一個 vertex buffer，依材質 `glMultiDrawArrays` | ✅ | F3 效能畫面看 draw 時間 | `BlockMesh.*`、[ADR 0017](adr/0017-block-meshes-in-vertex-buffers.md)、[ADR 0018](adr/0018-one-buffer-per-world.md) |
| 視錐剔除（frustum culling）分塊 | ✅ | F3 | `Frustum.*`；測試 `FrustumCheck` |
| 渲染快取：外圍粗 shadow map 只在需要時重畫、跨 pass 共用 | ✅ | F3 的 `Shadow maps` 時間 | [ADR 0023](adr/0023-render-caches-across-passes.md)；測試 `RenderCacheCheck` |
| 軌道自適應細分（依曲率取樣） | ✅ | Esc →`Track`→`Adaptive`、`Samples` 顯示取樣點 | `TrackSampling.*`、[ADR 0020](adr/0020-adaptive-track-subdivision.md) |
| 降解析度反射（預設 1/4，依畫質 1/8～1/2）、光柱場預先畫成兩張圖、海岸 SDF 貼圖 | ✅ | F3 的 `Reflection`、`Post effects` | `PostEffects.cpp` |
| 世界存檔與背景執行緒生成 | ✅ | 第二次啟動直接讀 `data\saves\*.world` | `WorldSave.h`、`LandWorld::Build`、`OceanWorld::Build` |
| F3 效能畫面（CPU／GPU 各階段時間） | ✅ | F3 | `PerfStats.*`、`PerfGpu.*`、`PerfOverlay.*`、[ADR 0015](adr/0015-performance-screen.md) |
| 不透明方塊不用 discard、剔除背面、遠處列車蓋印在快取陰影 | ✅ | F3 對照 | [ADR 0028](adr/0028-lighting-without-discard.md)、[0029](adr/0029-cull-solid-backs.md)、[0030](adr/0030-far-train-stamp-and-cloud-map.md) |
| 畫質預設檔與 Render Scale（依實測調整） | ✅ | Esc →`Video Settings`→`Graphics` | `GraphicsSettings.*`、[ADR 0032](adr/0032-video-settings-presets.md) |

### Non-photorealistic rendering（10～20）

| 項目 | 狀態 | 說明 |
|---|---|---|
| NPR 風格（描邊、色階、手繪感） | ✅ #93 | `Video Settings`→`Style`：Toon（色階＋描邊）、Sketch（鉛筆排線）、Painterly（Kuwahara 油畫），只有 OpenGL |

### Very Advanced Texturing（5～25）

| 項目 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| 材質包熱切換（方塊遊戲材質包 zip 或資料夾，拖進視窗即用） | ✅ | Esc →`World`→`Texture Pack` | `TexturePack.*`、[ADR 0005](adr/0005-texture-packs.md) |
| 海裡的魚與海龜穿上材質包的圖（方塊遊戲的模型與 box UV） | ✅ | 套用材質包後坐 `Grand Tour` 經過海底 | `SeaCreatures.*`、`SeaLife.cpp` `lifePictures()`、[ADR 0026](adr/0026-sea-life-in-texture-pack-pictures.md)；測試 `SeaCreaturesCheck`、`SeaParityCheck` |
| 高度圖序列做成 3D 貼圖，三層動態疊加 | ✅ | `V` 切到 `Height Map` | `WaterSurface.*` |
| 程式產生的方塊貼圖與陰影貼圖（projective shadow map） | ✅ | `--pack` 不給時的內建外觀；`Video Settings`→`Light & Shadows...`→`Shadows` | `PixelArt.*`、`LandTextures.*`、`AdvancedLighting.*` |

## Advance：Modeling techniques

| 評分項 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| Parametric Instancing | ✅ | 木棧橋依地形與生態區自動生成（木頭、間距、燈籠、藤蔓）；樹、燈籠、乘客與動物模型 | `LandSupports.cpp` `planSupports()`、`supportBatches()`、`drawSupports()`；`TrainModel.*`、`Mobs.*` |
| Sweep Objects | ✅ | 鋼軌是真實的鋼軌斷面沿樣條掃出；`smoke -Only track-rails-close` | `TrackRenderer.cpp`（rail cross-section） |
| Subdivision | ✅ | Catmull-Clark 細分曲面：Esc →`Ride`→`Smooth Train` 把方塊礦車、熔爐與乘客變圓滑，`Level` 切 1–3 次（下方寫出三角形數），`Cage` 畫出控制網格與細分後的網格線；`--smooth-train 2 --cage on --camera chase`、`smoke -Only track-smooth-train`。另有軌道曲線的自適應細分（`Track`→`Adaptive`、`Samples`） | `SubdivisionSurface.*`、`TrainModel.cpp`、[ADR 0036](adr/0036-catmull-clark-smooth-train.md)；測試 `SubdivisionSurfaceCheck`、`RideParityCheck`；`TrackSampling.*` |
| Other Modeling Methods | ✅ | 程式生成的方塊地形與多生態區、依方塊遊戲規則流動的水、沿軌道挖出的隧道與淨空 | `LandBuild.h` 與它列出的 `Land*.cpp`、`SeaBuild.*`、`WorldShape.*`、`WaterFlow.*`；測試 `LandRideClearanceCheck`、`OceanRideClearanceCheck` |

## Animation Techniques（5～55）

| 項目 | 狀態 | 展示 | 程式位置 |
|---|---|---|---|
| 粒子 1：煙火（火箭拖尾、球形／五角星／扇形爆開、每顆火花各自壽命） | ✅ | Auto Ride 終段海灣；`--tour-at 113.5 --director`、`smoke -Only show-finale` | `TourSparks.cpp` `tourSparks()` |
| 粒子 2：火山兩波熔岩噴發（拋物線、冷卻變暗、落湖再濺起） | ✅ | `--tour-at 32.55 --director`；`smoke -Only show-eruption` | `TourSparks.cpp` `craterBurst()` |
| 粒子 3：雨絲、水下海雪與氣泡、列車入水水花、TNT 爆炸 | ✅ | `--rain on`；`smoke -Only show-spray`、`show-mine-blast` | `SeaGlsl.cpp` `kParticleVertex`、`PostEffects.cpp` `drawRain()`；`TourSparks.cpp` `tourSpray()` |
| 角色動畫 | ✅ | 乘客依坡度與轉彎做動作（上坡扶車、下坡舉手、彎道側傾）；島上動物依列車距離反應；巨龍拍翼、撞碎石拱 | `TrainModel.*`、`Mobs.*`、`TourDragon.cpp` `flyDragon()` |
| 物理模擬 | ✅ | 波動方程水面；Auto Ride 車速依高差與慣性（重力、牽引、阻力、彎道側向加速度上限）；海草隨水流擺動 | `WaterSurface.*`、`TourShow`（#186）、`AdvancedLighting.cpp` |

## Something cool（5～20）

| 項目 | 狀態 | 展示 |
|---|---|---|
| Vulkan renderer（與 OpenGL 並存，畫同一個遊戲，預設 Vulkan、失敗退回 OpenGL） | ✅ #146 | `--renderer vulkan`；Esc →`Video Settings`→`Renderer`；[ADR 0022](adr/0022-vulkan-alongside-opengl.md) |
| 硬體光線追蹤（Vulkan）：影子、反射、間接光可以即時玩，`Path Tracing` 逐幀累積成乾淨的截圖 | ✅ #199 #202 #203 #204 | 要支援的顯卡，並用 `--renderer vulkan`；Esc →`Video Settings`→`Ray Tracing...` 四個開關；`--path-tracing on`、`smoke -Only light-path-tracing`；[ADR 0037](adr/0037-vulkan-ray-tracing.md)。展示完再換回 OpenGL |
| Fly 相機下像方塊遊戲一樣建造軌道 | ✅ | `5` Fly，`6` Edit，滑鼠鎖定後左鍵敲掉、右鍵放點、`G` 搬動 |
| 觸控板手勢（旋轉、縮放、平移） | ✅ | World 相機；[ADR 0003](adr/0003-touchpad-direct-manipulation.md) |
| 62 點 `Grand Tour`：繞島、穿隧道、潛入海底 | ✅ | Esc →`Grand Tour`，`P` 開車 |
| Auto Ride 的故事「帶光回家」：帶路的光、五種顏色變成煙火、黑龍回來、字幕與配樂 | ✅ | 標題畫面 `Auto Ride`；`smoke -Only story` |
| Auto Ride 自動運鏡展示：巨龍撞門、鯨魚、海底玻璃觀景廊、TNT 礦車並行、煙火 | ✅ | 標題畫面 `Auto Ride`；F5 接手、F6 恢復 |
| 同時支援 Windows 與 Linux | ✅ #188 | `cmake --preset linux` |

## Artistic Points（5～25）

| 項目 | 狀態 | 展示 |
|---|---|---|
| 日夜循環與黃昏、夜空 | ✅ | `World`→`Time`；`smoke -Only light-sky-dusk`、`light-sky-night` |
| 多生態區島嶼與地標（村莊、雪山、火山、峽谷、紅樹林、竹林） | ✅ | `smoke -Only cameras-world` |
| 夜晚燈籠、棧橋與森林的暖光 | ✅ #96 | `smoke -Only world-trestles-night`、`world-forest-night` |
| 海底珊瑚礁與夜晚的珊瑚礁光 | ✅ #85 | `smoke -Only world-underwater`、`world-reef-night` |
| 方塊遊戲材質包上的生物與 TNT（熊貓、山羊、鸚鵡、魚群、海龜） | ✅ #115 #167 #190 | 套用 Java 版材質包後看 Auto Ride |

## Make it a game（5～25）

| 項目 | 狀態 | 說明 |
|---|---|---|
| 遊戲目標：沿著舊時代的鐵路與自己鋪的軌道探索七個區域，叫醒六個小鎮、找到 38 個地方，最後在雲上看極光（點亮群島，只有 Vulkan） | ✅ | 標題畫面 `Light the Archipelago`；`smoke -Only journey`；`JourneyGame.*`、`RailNetwork.*`、`RailRoute.*`、`Archipelago.*` |

## 評分表填寫建議

評分表（Final Project Grading.doc）每一格要自己填項目名稱。下面是建議填法（英文短名稱，括號內是補充說明）。填好的 Word 檔不在 repo 裡，放在專題的共用檔案（`final-deliverables/Final-Project-Grading-filled.docx`）。

| 欄位 | 建議填寫 |
|---|---|
| Shader 1 | Ocean surface: Gerstner waves, shoreline breakers and foam, GGX sun glint and glitter |
| Shader 2 | Underwater optics: Snell's window, volumetric light shafts, caustics, absorption |
| Shader 3 | Two-level shadow maps with PCF, SSAO, bloom, god rays, HDR tone mapping, wet ground |
| Shader 4 | Special materials: GGX/Fresnel, clear coat, sparkle, thin-film iridescence, SSR |
| Trick 1 | One vertex buffer per world + glMultiDrawArrays + frustum culling (118 → 195 fps) |
| Trick 2 | Render caches across passes (cached far shadow map, far-train stamp, cloud map) |
| Trick 3 | No-discard opaque path, back-face culling, quarter-res reflection, half-res light shafts |
| Trick 4 | Adaptive track subdivision, track VBO, background world generation + save, F3 profiler |
| NPR 1–3 | Toon、Sketch、Painterly |
| Texturing 1 | Hot-swappable Minecraft texture packs (blocks, rails, minecarts, mobs, sea life) |
| Texturing 2 | Height-map sequence as an animated 3D texture, three layers |
| Texturing 3 | Procedural pixel-art textures and projective shadow mapping |
| Parametric Instancing | Biome-aware trestles, mobs, fish schools, riders |
| Sweep Objects | Real rail cross-section swept along the spline |
| Subdivision | Catmull-Clark subdivision surfaces with semi-sharp creases (smooth train), adaptive track subdivision |
| Other Modeling 1 | Procedural voxel island with biomes |
| Other Modeling 2 | Water flowing by block-game rules (streams, falls, ponds) |
| Other Modeling 3 | Tunnels and clearance carved along the ride |
| Particle Technique 1 | Fireworks: rocket trails, ball / star / fan bursts, per-spark lifetime |
| Particle Technique 2 | Volcano eruption: ballistic lava that cools and splashes back |
| Particle Technique 3 | Rain streaks, marine snow and bubbles, train splash, TNT blast |
| Animation Techniques 2 | Character animation: riders react to slope and turns, mobs react to the train, dragon flight |
| Animation Techniques 3 | Physics: GPU wave equation, gravity- and inertia-based ride speed (Auto Ride) |
| Cool point 1 | Vulkan renderer with hardware ray tracing (shadows, reflections, indirect light) and a path-traced photo mode |
| Cool point 2 | Auto Ride: cinematic director camera show |
| Cool point 3 | Minecraft-style UI, Fly build mode, key binds |
| Cool point 4 | Windows and Linux builds, touchpad gestures |
| Artistic point 1 | Day–night cycle, golden hour, clouds, aurora |
| Artistic point 2 | Multi-biome island with landmarks (village, volcano, canyon, mangrove) |
| Artistic point 3 | Night lanterns and warm light |
| Artistic point 4 | Coral reef, undersea glass gallery and sea life |
| Make it a game | Light the Archipelago: lay track wherever you look, explore seven regions along an old railway and wake them with light |

## 要自己錄的截圖與影片

雲端環境沒有顯示卡，截圖與影片要在自己的電腦上用 Release 版錄。先按 F1 隱藏提示與快捷欄。

**3 張截圖**（建議）：

1. 海與光影：`--renderer opengl --u 22 --camera chase --time 18.5`（黃昏海面、反射、雲）。
2. 水下：`--renderer opengl --u 10 --camera train`（焦散、光柱、珊瑚礁與魚）。
3. 編輯：`--renderer opengl --scenery off --camera world`，按 `6` 開 Edit、選一個控制點出現移動把手，`Track`→`Samples` 開。

**1.5～3 分鐘影片**（建議分鏡，約 2 分 30 秒）：

| 時間 | 內容 |
|---|---|
| 0:00–0:15 | 標題畫面 → `Play` → 選世界 |
| 0:15–0:45 | 基本功能：Top／Train 相機、`6` 編輯、新增／移動／刪除控制點、`Save...`／`Load...`、`Spline` 三種、`Arc Length` 開關對照、`Speed` 滑桿 |
| 0:45–1:15 | 水面：`V` 輪替 Gerstner → Height Map → Wave Equation（按 `B` 丟石頭）、`Reflect` Scene／Sky 對照、潛到水下看焦散 |
| 1:15–1:35 | 光影與畫質：`Time` 拉到黃昏與夜晚、`Rain`、`Video Settings` 切預設檔、F3 效能畫面 |
| 1:35–2:30 | Auto Ride 精華：火山噴發（`--tour-at 32.55 --director`）、巨龍撞門、海底、煙火（`--tour-at 113.5 --director`） |
