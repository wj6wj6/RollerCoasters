# RollerCoasters 技術文件（Tech Document，草稿）

本文件說明專案的整體架構，以及評分表各項背後的演算法、資料結構與實作位置。
操作方式見 [使用手冊](user-manual.md)，評分項與展示方式見 [評分對照](grading-map.md)，模組之間的資料流見 [架構與資料流](architecture.md)，每個重要決策的理由見 [ADR](adr/)。

> 草稿狀態：數字（取樣密度、效能）取自目前 `main` 的程式碼與 PR 量測；交件前再確認一次。

## 1. 概要

- 語言與工具：C++17、CMake、GLFW 3.4、OpenGL（GLSL 1.20 相容 shader，經 glad 載入）與 Vulkan 1.x（經 volk），stb_image 解碼 PNG，glm 數學庫。
- 平台：Windows x64（MSVC、clang-cl）與 Linux（clang／GCC，[ADR 0033](adr/0033-linux-build.md)）。
- 起點是課程的 FLTK 框架（`TrainView`、`CTrack`、`ControlPoint`、`ArcBallCam`），之後改成 GLFW 視窗與自己畫的方塊遊戲風介面（[ADR 0010](adr/0010-glfw-window-and-game-menu.md)、[ADR 0012](adr/0012-remove-fltk.md)），框架的所有基本功能（環視與俯視、地面、新增／刪除／移動控制點、存讀軌道、光源、Run／Stop 與手動前後）都保留。
- 兩套繪圖後端畫同一個遊戲：OpenGL（課程要求，評分時使用）與 Vulkan（預設，失敗時自動退回 OpenGL，[ADR 0022](adr/0022-vulkan-alongside-opengl.md)）。

### 1.1 主要模組

| 模組 | 責任 |
|---|---|
| `main.cpp`、`AppControl` | 啟動、命令列參數、自動截圖與 `--doctor` 檢查 |
| `TrainWindow` | 視窗、設定、每幀更新（列車前進、相機、輸入分派） |
| `TrainView`、`TrainViewEffects`、`TrainViewControl` | OpenGL 繪製流程、輸入分派 |
| `SceneCameras`、`ChaseRig` | 五個相機的矩陣，Chase 的取景與跟隨 |
| `PointEditor`、`TransformGizmo`、`TrackInsert`、`TrackHistory` | 控制點的選取、拖曳、新增、刪除與復原 |
| `Track`、`ControlPoint` | 控制點資料、樣條求值、軌道檔讀寫 |
| `TrackRenderer`、`TrackSampling` | 弧長表、自適應細分、枕木與鋼軌 mesh（VBO） |
| `TrainModel` | 列車、車廂、乘客動作 |
| `LandWorld`、`OceanWorld`（`Land*.cpp`、`Sea*.cpp`）、`WorldShape`、`WaterFlow` | 程序生成的方塊島、海床、隧道淨空、流水規則 |
| `GrandTour`、`TourShow`、`TourScenes`（`Tour*.cpp`） | 展示軌道、演出時間表、Auto Ride 的演出物件 |
| `BlockMesh`、`Frustum`、`WorldSave` | 世界 mesh 打包、視錐剔除、世界存檔 |
| `AdvancedLighting`、`PostEffects`、`SeaGlsl`、`SunGlsl`、`UnderwaterOptics.h` | 陰影、SSAO、bloom、god rays、海面、水下光學、後製 |
| `WaterSurface`、`WaterWaves` | 高度圖 3D 貼圖、GPU 波動方程、列車與雨的漣漪 |
| `Materials`、`MaterialOptics.h` | 特殊材質（GGX、clear coat、薄膜干涉） |
| `Ui/`、`GameMenu`、`KeyBinds` | 方塊遊戲風介面、選單、自訂按鍵 |
| `PerfStats`、`PerfGpu`、`PerfOverlay` | F3 效能畫面（CPU 計時與 GPU timestamp query） |
| `Vulkan*` | Vulkan 後端（同一套場景與 shader 轉成 SPIR-V） |

## 2. 軌道曲線（Basic：C1／G1 track）

控制點 `P_0 … P_{n-1}` 形成閉合迴圈。參數 `u ∈ [0, n)`，整數部分 `i` 是第幾段，小數部分 `t` 是段內參數；第 `i` 段使用 `P_{i-1}, P_i, P_{i+1}, P_{i+2}`（索引取模 n）。實作：`Track.cpp` 的 `evaluateSplineComponent()`、`CTrack::evaluatePosition()`。

| `Spline` 選項 | 公式（每個座標分量） | 連續性 |
|---|---|---|
| `Linear` | `p(t) = P_i + (P_{i+1} − P_i) t` | C0 |
| `Cardinal Cubic`（張力 0.5，即 Catmull-Rom） | `p(t) = ½ [2P_i + (−P_{i-1} + P_{i+1}) t + (2P_{i-1} − 5P_i + 4P_{i+1} − P_{i+2}) t² + (−P_{i-1} + 3P_i − 3P_{i+1} + P_{i+2}) t³]` | C1，通過控制點 |
| `Cubic B-Spline`（預設） | `p(t) = [(1−t)³ P_{i-1} + (3t³ − 6t² + 4) P_i + (−3t³ + 3t² + 3t + 1) P_{i+1} + t³ P_{i+2}] / 6` | C2，不通過控制點 |

切線用中央差分：`T(u) = normalize(p(u + 0.001) − p(u − 0.001))`（`CTrack::evaluateTangent()`）。

## 3. 弧長參數化（Basic：Arc-Length Parameterization）

1. **弧長表**（`TrackArcTable::build()`）：每段等距取 `kUniformSamplesPerSegment` 個 u，累加相鄰樣本的弦長，得到單調遞增的 `(u_k, s_k)` 表，`s_last` 就是整圈長度 L。
2. **反查**（`TrackArcTable::parameterAtDistance()`）：距離先對 L 取模，以二分搜尋（`std::upper_bound`）找到 `s_k ≤ s < s_{k+1}`，在兩筆之間線性內插 u。
3. **列車前進**（`TrainWindow::advanceTrain()`）：
   - `Arc Length` 開：每次更新要前進的距離 = 速度，`advanceByArcLength()` 以 Δu = 0.005 沿曲線行進、累加弦長，直到用完該距離（最後一小步按比例內插），所以不論控制點疏密都是等速。
   - `Arc Length` 關：`u += 速度 × 0.01`，控制點疏的段落跑得快，展示時可直接對照。
4. **枕木等距**：枕木數 = `round(L / 1.5)`，間距 = L / 枕木數，第 k 根放在 `parameterAtDistance(k × 間距)`，所以整圈間距完全相同，接縫處也一樣。
5. **多節車廂**：`TrainModel` 的 `stepBack()` 從車頭的 u 以 Δu = 0.004 沿曲線往回走、累加弦長，走滿固定距離（車頭到第一節 `kEngineToCart`、車廂之間 `kCartToCart`）就是下一節的位置，所以車廂間距固定。

## 4. 軌道座標框架與方向

`makeTrackFrame()`（`TrackRenderer.cpp`）由前進方向 `F` 建立正交框架：側向 `S = normalize(F_z, 0, −F_x)`（水平），上方向 `U = F × S`。`F` 幾乎垂直時改用 `S = (−F_y, F_x, 0)` 避免退化。列車、車廂、枕木與鋼軌都使用同一個框架，所以車頭的朝向（前方明顯、上方正確）與軌道一致。

已知限制：控制點的上方向（`orient`，以 `R` 傾斜）會存進軌道檔、顯示在控制點上、插點時也會內插，但目前框架以世界上方向為準，還沒有把 `orient` 用來做側傾；垂直大迴圈需要改成平行傳輸框架。

## 5. 自適應細分（Track > Adaptive）

`sampleTrackAdaptive()`（`TrackSampling.cpp`，[ADR 0020](adr/0020-adaptive-track-subdivision.md)）對每段遞迴二分：在一段 `[a, b]` 的 1/4、1/2、3/4 處取三個內點，算它們到弦的最大距離；方向的轉角則把四段四分之一弦相鄰的夾角加起來再乘 4/3（這樣中點剛好落在弦上的 S 彎也抓得到）。距離 > 0.02 單位或轉角 > 2 度就再切一半，最多 9 層（一段 512 片）。直線部分只留少數樣本、急彎部分很密。Linear 軌道的尖角在角落兩側各補一個近樣本，讓斜接框架只影響很短的一段。`Samples` 把樣本畫成點，方便對照固定取樣。

## 6. 模型

### 6.1 Sweep：鋼軌
鋼軌是真實鐵軌的斷面（軌頭、軌腰、較寬的軌底）沿著樣本框架掃掠：每個樣本把斷面的頂點以 `position + x·S + y·U` 放到世界座標，相鄰兩個斷面接成 quad strip，貼圖座標 s 用弧長，所以紋理不會拉伸（`TrackMesh::build()`）。

### 6.2 Parametric instancing
- 木棧橋：軌道懸空處依地形高度與所在生態區自動生成（柱子的木種、間距、斜撐、燈籠、藤蔓都是參數），每座都不一樣（`LandSupports.cpp` `planSupports()`、`supportBatches()`、`drawSupports()`）。
- 動物、魚群、乘客：同一個方塊模型依參數（種類、皮膚、大小、動作相位）重複擺放（`Mobs.*`、`SeaCreatures.*`、`TrainModel.*`）。

### 6.3 Subdivision：Catmull-Clark 細分曲面（Ride > Smooth Train）
方塊礦車、熔爐與乘客本身就是控制網格，`SubdivisionSurface.cpp` 把它們細分 1–3 次（[ADR 0036](adr/0036-catmull-clark-smooth-train.md)）。每一步把每個四邊形切成四個：

- 面點 `F` = 四個角的平均。
- 邊點 `E` = （兩端 + 兩側面點）/ 4。
- 舊頂點 `P' = (Q + 2R + (n − 3)P) / n`，n 是周圍的面數，Q 是那些面點的平均，R 是周圍邊中點的平均。
- 摺痕（semi-sharp crease）：銳利度 s > 0 的邊在那幾步改用曲線規則 `E = (a + b)/2`、`P' = (a + 6P + b)/8`，每步 s 減 1，小數部分在兩種規則間內插；熔爐用 s = 1.5，所以是圓角方塊而不是球。開放邊界視為永遠的摺痕。

礦車是一張封閉的桶形控制網格（外壁、桶緣、內壁、地板），乘客的手腳切成三段，細分後是膠囊形。曲面會縮在控制網格裡面；因為每一步都是加權平均，拉伸控制網格等於拉伸結果，所以把結果拉回原本的盒子，大小與坐姿不變。貼圖座標逐面平分，臉與衣服的像素圖留在原本的面上；法線是周圍各面依面積加權的平均。每一級都預先放在同一個 vertex buffer，切換只換頂點範圍，OpenGL 與 Vulkan 共用。整列車的三角形數：方塊 1,396，細分 1–3 次為 10,656、42,624、170,496。

### 6.4 其他建模
- 程序生成的體素地形：多種生態區（雪山、峽谷、火山、紅樹林、竹林、櫻花林、海床），以雜湊雜訊決定高度與方塊（`LandWorld`、`OceanWorld`、`WorldShape`）。
- 流水：泉水依方塊遊戲規則向下、向四周擴散，形成溪流、瀑布與池塘（`WaterFlow`）。
- 隧道與淨空：沿三種樣條的列車掃掠體挖空方塊並鋪碎石，測試 `LandRideClearanceCheck`、`OceanRideClearanceCheck` 保證不碰撞。

## 7. 世界繪製與效能技巧

| 技巧 | 說明 | 位置 |
|---|---|---|
| 一個世界一個 vertex buffer | 所有分塊的 mesh 放進同一個 buffer，依材質一次 `glMultiDrawArrays`；NVIDIA 整個世界一次，AMD 依分塊 | `BlockMesh`、ADR 0017／0018 |
| 視錐剔除 | 分塊的包圍盒對六個平面測試 | `Frustum`，測試 `FrustumCheck` |
| 軌道 VBO | 軌道 mesh 只在控制點改變時重建 | `TrackMesh`，ADR 0016 |
| 渲染快取 | 外圍粗陰影圖只在太陽或世界改變時重畫；遠處列車蓋印在快取上 | ADR 0023、0030 |
| 不用 discard、剔除背面 | 不透明方塊走沒有 discard 的 shader，提早深度測試 | ADR 0028、0029 |
| 降解析度 | 反射預設 1/4 解析度（依 `Water Reflections` 畫質 1/8～1/2）、光柱半解析度 | ADR 0031 |
| 世界存檔與背景執行緒 | 生成在背景執行緒，結果存檔，之後直接讀 | `WorldSave.h` |
| 畫質預設檔 | Classic／Low／Medium／High／Ultra，依實測調整 | ADR 0032 |
| F3 效能畫面 | 每階段 CPU 時間與 GPU timestamp | `PerfStats`、`PerfGpu`、ADR 0015 |

實測（RTX 筆電，PR #62）：合併 buffer 與 multi-draw 後 118 → 195 fps。

## 8. 光影

- 光照：逐像素 Lambert + Blinn-Phong；太陽與月亮隨 `Time` 移動，天空漸層與霧色由同一組參數決定（`SunLight`、`SkyHorizon.h`）。
- 陰影：兩層 shadow map（近處細、外圍粗），PCF 軟陰影（旋轉取樣螺旋）。
- SSAO、Bloom、god rays（螢幕空間徑向模糊）、HDR 與 ACES 色調映射。
- 樹葉透光（次表面近似）、雨天濕地：雨淋得到的地方逐漸變暗、變亮滑，水窪用 SSR 反射。
- 特殊材質（[ADR 0024](adr/0024-special-materials.md)）：每種材質有 roughness、metallic、reflectance，GGX 法線分布 + Smith 遮蔽 + Schlick Fresnel；clear coat 第二層高光、sparkle 閃點、iridescence 薄膜干涉；反射用 SSR，沒打中退回天空。

### 8.1 光線追蹤（Vulkan，[ADR 0037](adr/0037-vulkan-ray-tracing.md)）

用 `VK_KHR_acceleration_structure` 與 `VK_KHR_ray_query`：光線直接在 fragment shader 裡射，不需要另一套 ray tracing pipeline。每個分塊與列車零件各有一個 bottom-level 結構，建一次；會搖的花草與會動的動物每幀更新，top-level 每幀重建。四項各有開關，預設關；OpenGL 與不支援的顯卡維持上面的做法。

| 開關 | 演算法 |
|---|---|
| `RT Shadows` | 往太陽圓盤上的點射 4 條光線，相鄰的 2×2 個像素不一致（影子邊緣）才再射 4 條並共用結果，擋住的比例就是陰影；離遮擋物越遠半影越寬。水下的光線在水面折射，圓盤放大 7 倍，影子隨深度變糊並跟著波浪晃。水面上先查陰影圖：整塊亮或整塊暗的地方不對整座島射光線，只有影子邊緣才射（[ADR 0041](adr/0041-shadow-maps-before-rays.md)） |
| `RT Reflections` | 水面、濕地與金屬從反射方向射一條光線，命中點以同一套光照上色；沒打中看天空 |
| `RT Indirect Light` | 每個半解析度像素依 cosine 分布射 2 條光線，命中點有沒有曬到太陽查陰影圖，命中點的反射光加上天空光；和前幾幀同一個世界座標的結果累積（最多 32 幀）、沿表面模糊、放大 |
| `Path Tracing` | 時間停住、相機不動時逐幀累積：每像素 2 條路徑，cosine 取樣、每個命中點直接取太陽光，最多彈 8 次，Russian roulette 提早結束弱的路徑；相機以 Halton 數列抖動不到一個像素，平均後沒有鋸齒。平均在 HDR 空間做，第 n 張佔 1/n。RTX 5060 上 1080p 每張約 25 ms，256 張（約 6 秒）就看不出顆粒 |

`Path Tracing` 解的是漫射的 rendering equation：`L = ρ/π ∫ L_i cosθ dω`。依 cosθ/π 取樣時，每條路徑的權重剛好是反照率 ρ，所以路徑每彈一次只要把剩下的光乘上 ρ。

## 9. 水面（Water Surface）

海面是跟著相機移動的格網，vertex shader 位移、fragment shader 算法線與光學（`SeaGlsl.cpp`、`UnderwaterOptics.h`）。

### 9.1 Sine waves：Gerstner
8 組方向與波長互不相關的 Gerstner 波：對每組，`k = 2π/λ`、`ω = 0.85·√(g k)`、相位 `φ = k (D·p) − ω t + φ₀`，位移 `Δxz += D · Q A cos φ`、`Δy += A sin φ`，法線由解析斜率累加。比純正弦波的波峰尖、波谷平。

### 9.2 Height maps
課程的 200 張 `HeightMap` 序列做成 3D 貼圖（x、z、時間三軸都重複），三層疊加：`H(x, z, t) = Σ aᵢ (b(Aᵢ(x, z) + Bᵢ, Atᵢ t + Btᵢ) − 平均)`，三層的大小（52、23、9.5 單位）、方向、播放速度不同，避免重複感（`WaterSurface`，[ADR 0021](adr/0021-height-map-and-wave-equation-water.md)）。

### 9.3 Wave equation
在 GPU 上解 `∂²h/∂t² = c² ∇²h`：1024 × 1024 格、每格 0.5 單位，五點 Laplacian、Verlet 積分 `h(t+Δt) = h + d·(h − h(t−Δt)) + k·(四鄰和 − 4h)`，`k = (cΔt/Δx)²`，c = 7 單位／秒、每秒 60 步；兩張 RG32F 貼圖 ping-pong。邊界吸收，格網跟著相機平移。石頭（`B`）、列車進出海面、雨滴把餘弦凸塊 `strength·(0.5 + 0.5 cos(π d))`（d = 距中心／半徑 < 1）加進格網（`WaterWaves.cpp` `TrainSplash`、`WaveGrid`）。

### 9.4 Blend（預設）
Gerstner 是長浪骨架；高度圖中層減半推動網格，細層只用在法線；波動方程的漣漪疊在最上面（[ADR 0027](adr/0027-blended-waves.md)）。

### 9.5 Sky mapping 反射與折射（`Reflect: Sky`）
只用天空環境函數 `skyEnv(d)`（天空漸層 + 太陽光暈，地平線下是暗藍底，相當於程序式 sky box）：反射方向 `reflect(−V, N)`、折射方向 `refract(−V, N, 0.75)` 都查這個環境，配合 Schlick Fresnel 混合；不畫反射 pass，也不看到水下場景。

### 9.6 Multi-pass 場景反射與折射（`Reflect: Scene`）
1. 反射 pass：以水面為鏡面把相機鏡射，加上裁切面只畫水面以上的場景，畫到降解析度的貼圖（預設 1/4，依畫質 1/8～1/2）。
2. 場景 pass：畫不含水面的場景，複製一份顏色與深度當折射來源。
3. 水面 pass：先做 SSR，沒打中退回平面反射貼圖（依法線擾動取樣）；折射依法線偏移取樣場景複本，用兩個深度差算水深，Beer-Lambert `exp(−σ·depth)` 吸收；兩者以 Schlick Fresnel `F = F₀ + (1 − F₀)(1 − cosθ)⁵` 混合。

### 9.7 Caustics
從海面波浪的斜率與曲率估計折射光線的聚散（Jacobian）：光線在波峰下聚焦成亮帶、波谷下發散變暗，深處只保留長波的焦散，太陽大小使其柔化。投射到海底、水下物體與岸邊淺水（`UnderwaterOptics.h` `causticsRgb()`）。

### 9.8 水下光學
Snell 窗（約 97° 的圓錐內看得到天空，外面是全反射）、體積光柱（預先畫好的光柱圖、半解析度）、水色吸收與散射、海雪與氣泡。

## 10. 動畫與粒子

- **解析式粒子**（Auto Ride 演出，`TourSparks.cpp` `tourSparks()`、`craterBurst()`、`tourSpray()`）：每顆粒子由編號雜湊出發射時間、方向、速度、大小與壽命，位置用封閉式 `p(t) = p₀ + v t − ½ g t² ĵ` 算出，所以可以直接跳到任何時間點（`--tour-elapsed`）而結果相同。
  - 煙火：火箭上升的拖尾 → 爆炸閃光 → 球形、五角星、扇形三種爆開形狀，每顆火花各自壽命並在後段閃爍熄滅。
  - 火山噴發：兩波熔岩噴發，先低沸再噴射，粒子越高越小、到頂冷卻變暗並翻轉，落入熔岩湖再濺起小水花。
  - 列車入水的水花、TNT 礦車爆炸的閃光。
- **Shader 粒子**：雨絲、水下海雪與上升氣泡（`kParticleVertex`、`SeaPlan::bubbles()`）；`Particles` 畫質控制數量。
- **角色動畫**：乘客依坡度與轉彎做動作（上坡扶車、下坡舉手、彎道側傾）；羊、豬、牛、熊貓、山羊、青蛙等依列車距離反應；巨龍拍翼飛行、撞碎石拱。
- **物理**：Auto Ride 的車速以軌道弧長與高差積分 `v²` 的變化（重力、牽引、阻力），限制彎道側向加速度；軌道闖關的試車以固定步長積分每節車的重力、摩擦與阻力，算垂直與側向 g 力決定成敗，出軌的車廂是會彈跳翻滾的剛體方塊（`RidePhysics`，[ADR 0042](adr/0042-track-trials.md)）；海草隨水流擺動；波動方程水面。

## 11. 介面與輸入

- 自己畫的方塊遊戲風介面（像素字、按鈕、滑桿、清單），OpenGL 與 Vulkan 共用同一套 `Gui`（[ADR 0009](adr/0009-own-block-game-style-ui.md)）。
- 輸入層統一成 `InputEvent`，支援觸控板手勢（[ADR 0003](adr/0003-touchpad-direct-manipulation.md)）、自訂按鍵（[ADR 0014](adr/0014-key-binds.md)）、拖放檔案（[ADR 0013](adr/0013-drop-files-on-the-window.md)）。
- 編輯：3D 移動把手（`TransformGizmo`）、Blender 式 `G`／`R` 鍵盤操作、在軌道上插點（`TrackInsert`）、200 步 Undo（`TrackHistory`）。

## 12. 驗證

- CTest 約 50 個檢查程式（`tests/`），包括軌道檔讀寫往返、弧長間距、自適應細分、細分曲面、列車淨空、相機、編輯、GPU 畫面比對（OpenGL／Vulkan parity）。
- CI：Linux 快速檢查與 Linux 版建置，Windows 上 MSVC 與 clang-cl 的 Debug／Release 建置、CTest、格式與靜態分析（`docs/operations.md`）。
- `scripts/control-app.ps1` 自動開程式、截圖、比對（smoke 情境）。

## 13. 非標準修改與外部函式庫

| 項目 | 說明 |
|---|---|
| 移除 FLTK，改 GLFW 3.4 | 課程 PDF 允許的框架（glut、glfw + nanogui、Qt）；介面自己畫，沒有 nanogui |
| glad、volk、Vulkan headers | 載入 OpenGL／Vulkan 函式 |
| stb_image 2.30 | 讀材質包 PNG（public domain） |
| glm 0.9.8.5 | 框架原本附的數學庫 |

## 14. 已知限制

- 控制點 `orient` 尚未用於軌道側傾（第 4 節）。
- Sky mapping 用程序式天空函數當環境，不是 cube map 圖片。
- 細分曲面取的是第 n 次細分的網格，不是極限曲面的精確位置；只用在列車，方塊地形維持方塊。
- 一般遊玩的車速是固定速度，能量物理只用在 Auto Ride。
- NPR 畫風（`Style`）只支援 OpenGL；光線追蹤只支援 Vulkan。
- Path tracing 的天空光是上下兩色，燈的光用方塊裡預先算好的；反射裡看到的東西只算一層光。
