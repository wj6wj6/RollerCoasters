# ADR 0037：Vulkan 光線追蹤（第 1 期：陰影；第 2 期：反射）

日期：2026-12-25
狀態：採用（第 1、2 期）

## 背景

使用者要光線追蹤，遊戲中即時的效果與漂亮的截圖都要。目前的陰影、反射與環境光遮蔽都是近似：陰影圖有解析度與範圍（遠處較粗、範圍外沒有），邊緣一律一樣模糊；反射只看得到畫面上有的東西；SSAO 只看深度。Vulkan 已是預設 renderer，OpenGL 沒有光線追蹤的標準擴充。

## 決策

分四期，每期一個 PR，各是 `Video Settings` 裡自己的開關，預設關，不受 `Graphics` 預設檔影響：

1. `RT Shadows`：太陽（月亮）的陰影
2. `RT Reflections`：水面、特殊材質與雨天濕地的反射
3. 環境光遮蔽與一次反彈的間接光
4. 截圖用的 path tracing，畫面凍結時逐幀累積

共同的做法：

- **只用 `VK_KHR_ray_query`**：在現有的 fragment shader 裡直接射光線，不用 ray tracing pipeline（不需要 shader binding table，改動集中在原本算陰影的那一行）。`VulkanRenderer` 建 device 時檢查 `VK_KHR_acceleration_structure`、`VK_KHR_ray_query`、`VK_KHR_deferred_host_operations` 與對應的 feature、`bufferDeviceAddress`，都有才打開，`rayTracing()` 說有沒有。沒有的顯卡一切照舊：buffer 用途、descriptor set 與 shader 都和以前一樣，選項變灰並寫原因。
- **`VulkanRays`（`src/VulkanRays.*`）**：兩層加速結構。底層（`Shape`）每件東西一個，直接用畫圖的 vertex buffer 建一次，建完壓縮到實際大小；頂層每幀重建，只有幾十到幾百個 instance（加上海中生物是幾千個），所以列車移動幾乎不花時間。每個 instance 有一格 `Object`（vertex buffer 的位址、每個 quad 的貼圖、樹葉的洞），shader 用 `instanceCustomIndex` 找到它。
- **`VulkanSun` 擁有 `VulkanRays`**，投影的物體（`Caster`）多兩個函式：`makeRays()` 建自己的 `Shape`，`addRays()` 每幀把它放進場景。島分兩個 `Shape`：方塊（沒有洞的在前，標成 opaque，由硬體自己決定）與植物（自己的 mask）。
- **樹葉的洞**：硬體只認得三角形，碰到樹葉時由 shader 查 `VulkanRays::holes()`：每個 texel 一個 bit，不必把所有貼圖綁成陣列。

第 1 期的陰影：

- `sun.frag` 四種編法各再編一次（`SUN_RAYS`），`VulkanSun::lightShader()` 給對的那一份；開關切換時重做 pipeline，和格式改變時一樣。沒開時用的版本算的和以前一樣。
- 每個像素朝太陽圓盤射光線：先射圓盤邊緣 4 條，這 4 條和左右、上下相鄰像素的 4 條都一致就用（畫面大部分是這樣），不一致才射滿 16 條。只看自己的 4 條不夠：遠處的細支架可能剛好全部錯過，影子裡會有一點一點的顆粒（實機測試時發現）。靠近物體的影子邊緣銳利，越遠越柔和。圓盤半徑 0.007 弧度，比真的太陽（0.0047）大一點，柔邊看得出來，支架的格子影子也還在（0.012 時糊掉）。
- 植物自己的像素不問植物（畫出來的在搖、加速結構裡的不搖）。頂點 shader 另外給一個 `swaying` 說這是不是會搖的植物；不能從 `extra.y` 的正負看，燈旁邊的草根部存的是燈光（負的），下半截會被當成方塊，草一搖就整片忽明忽暗。
- 光線從表面外一點點出發，免得打到自己。植物的法線一律朝上（打光用），沿著它走不會離開直立的葉面，不搖的珊瑚與竹子會滿是雜點；所以兩者不一致時改用三角形真正的面（`dFdx`、`dFdy` 算）。
- **會動的東西也投影**：動物、風車葉片、氣球（`VulkanTerrain::setMoving()`）的頂點每幀都不同，`VulkanRays::makeNow()` 在當幀的指令裡重建它們的 `Shape`，每個 frame in flight 各一份。海中生物是六千多個方塊，共用一個立方體 `Shape`，每個方塊一個 instance；火光、玻璃與沒有厚度的魚鰭貼圖不擋光（`OceanWorld::castsShadow()`）。它們由 `VulkanSun::setRayMovers()` 交給場景，不畫進陰影圖。90 到 160 單位之間植物的影子逐漸消失：那麼遠的花草縮小後畫不出來，只剩影子會像憑空的黑點。
- 陰影圖照樣畫：海面（`sea.frag`）與水下光柱還要讀。

第 2 期的反射：

- 海面、陸上的水、特殊材質與濕地原本就在自己的 pass 裡沿反射方向找東西（SSR），那一步換成射一條光線（`shaders/rayReflection.glsl` 的 `traceReflectionRays()`），前後的 Fresnel、粗糙度與混色都不動。`SeaGlsl::port()` 只在 Vulkan 的文字裡加 `REFLECT_RAYS` 那一段，OpenGL 的 shader 一字不變；沒開時的 pipeline 也不變。
- **命中點自己算顏色**：從 vertex buffer 讀出那個 quad 的法線、貼圖座標、顏色與亮度，貼圖從一個 1024 格的貼圖陣列拿（bindless），LOD 照光線走多遠估；再用 `sun.frag` 的光照簡化版上太陽、天光與霧，往太陽多射一條陰影光線。
- **能用畫面上的就用**：命中點剛好也在畫面上、沒被擋住時，直接拿畫好的顏色，貼圖過濾與光影都和看到的一樣，靠近畫面邊緣時淡入自己算的。
- 開著時不再畫鏡射的場景（反射圖），省下那個 pass。水下、俯視（Top）相機與 `Water Reflections: Off` 維持原樣。
- 會動的景物（風車、動物、氣球）是第 1 期每幀重建的那些，反射裡看得到；`RT Shadows` 沒開時反射裡的它們也不投影，和畫面一致。海中生物的方塊沒有給 shader 讀的資料，不在反射裡。
- 多要求 `shaderSampledImageArrayNonUniformIndexing`、`descriptorBindingPartiallyBound` 與夠大的貼圖陣列；少了任何一個就當作不支援光線追蹤。

## 取捨

- 預設關：陰影圖已經夠快夠好，光線追蹤的費用隨畫面大小與樹葉多寡變動。實機（1080p、High）：RTX 5060 每幀多 4 到 11 ms，還有 52 到 105 fps；Radeon 860M 變成 4 到 10 倍，不能即時玩。
- 不用 opacity micromap：只有 RTX 40 以後的卡有，RDNA 沒有；bit 表各家都能用。
- 動物、風車、氣球與海中生物只在 `RT Shadows` 開時有影子：陰影圖從來不畫它們，遠的那張又只在需要時重畫，會留下殘影。
- 花草的影子不跟著搖。
- 透明的東西（玻璃、水）不擋光，和陰影圖一樣。
- 光線追蹤的雜訊用固定的螢幕雜訊旋轉，沒有跨幀累積。
- 反射裡的命中點不算特殊材質的高光，也不再往下反射：鏡子裡的鏡子只看到天空色。光線也不追玻璃與水。
- 反射每個像素一條光線，不散開：粗糙的材質照原本的做法淡掉，不是模糊。海浪照每個像素的法線反射，遠處比原本的反射圖碎一點，也更接近真的水面。

## 驗證

- `RayShadowCheck`：小場景裡地板上每一點的明暗和太陽方向算出來的一致、樹葉的洞逐 texel 正確；平坦小島上和陰影圖的影子同一個位置、列車移動時跟著走；會動的板子影子在現在的位置，原位置沒有殘影；燈旁邊的植物往兩邊搖時都不會擋住自己；海中生物的每個方塊和畫出來的在同一個地方；關掉或顯卡不支援時和陰影圖的畫面逐位元組相同；validation layer 沒有錯誤。Mesa 的 lavapipe 支援 ray query，所以 CI 也跑得到。
- `RayReflectionCheck`：一面完美的鏡子，鏡子裡的畫面必須等於站在鏡子裡往外看的相機拍到的（左右相反）：牆上的貼圖、樹葉的洞、影子、列車與會動的方塊都在鏡頭背後，螢幕空間反射一樣也找不到。海面的倒影和反射圖逐格相近；關掉或顯卡不支援時和原本的畫面逐位元組相同。
- 支援的卡（2026-12-24 在實機查 `vulkaninfo`）：GeForce RTX 5060 Laptop、Radeon 860M 支援；GTX 1650（Linux 驅動 610.57）不支援。
