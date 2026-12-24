# ADR 0037：Vulkan 光線追蹤（第 1 期：陰影）

日期：2026-12-25
狀態：採用（第 1 期）

## 背景

使用者要光線追蹤，遊戲中即時的效果與漂亮的截圖都要。目前的陰影、反射與環境光遮蔽都是近似：陰影圖有解析度與範圍（遠處較粗、範圍外沒有），邊緣一律一樣模糊；反射只看得到畫面上有的東西；SSAO 只看深度。Vulkan 已是預設 renderer，OpenGL 沒有光線追蹤的標準擴充。

## 決策

分四期，每期一個 PR，各是 `Video Settings` 裡自己的開關，預設關，不受 `Graphics` 預設檔影響：

1. `RT Shadows`：太陽（月亮）的陰影（本期）
2. 反射（水面與特殊材質）
3. 環境光遮蔽與一次反彈的間接光
4. 截圖用的 path tracing，畫面凍結時逐幀累積

共同的做法：

- **只用 `VK_KHR_ray_query`**：在現有的 fragment shader 裡直接射光線，不用 ray tracing pipeline（不需要 shader binding table，改動集中在原本算陰影的那一行）。`VulkanRenderer` 建 device 時檢查 `VK_KHR_acceleration_structure`、`VK_KHR_ray_query`、`VK_KHR_deferred_host_operations` 與對應的 feature、`bufferDeviceAddress`，都有才打開，`rayTracing()` 說有沒有。沒有的顯卡一切照舊：buffer 用途、descriptor set 與 shader 都和以前一樣，選項變灰並寫原因。
- **`VulkanRays`（`src/VulkanRays.*`）**：兩層加速結構。底層（`Shape`）每件東西一個，直接用畫圖的 vertex buffer 建一次，建完壓縮到實際大小；頂層每幀重建，只有幾十到幾百個 instance，所以列車移動幾乎不花時間。每個 instance 有一格 `Object`（vertex buffer 的位址、每個 quad 的貼圖、樹葉的洞），shader 用 `instanceCustomIndex` 找到它。
- **`VulkanSun` 擁有 `VulkanRays`**，投影的物體（`Caster`）多兩個函式：`makeRays()` 建自己的 `Shape`，`addRays()` 每幀把它放進場景。島分兩個 `Shape`：方塊（沒有洞的在前，標成 opaque，由硬體自己決定）與植物（自己的 mask）。
- **樹葉的洞**：硬體只認得三角形，碰到樹葉時由 shader 查 `VulkanRays::holes()`：每個 texel 一個 bit，不必把所有貼圖綁成陣列。

第 1 期的陰影：

- `sun.frag` 四種編法各再編一次（`SUN_RAYS`），`VulkanSun::lightShader()` 給對的那一份；開關切換時重做 pipeline，和格式改變時一樣。沒開時用的 SPIR-V 與以前相同（只有版本字組不同）。
- 每個像素朝太陽圓盤射光線：先射圓盤邊緣 4 條，這 4 條和左右、上下相鄰像素的 4 條都一致就用（畫面大部分是這樣），不一致才射滿 16 條。只看自己的 4 條不夠：遠處的細支架可能剛好全部錯過，影子裡會有一點一點的顆粒（實機測試時發現）。靠近物體的影子邊緣銳利，越遠越柔和。圓盤半徑 0.007 弧度，比真的太陽（0.0047）大一點，柔邊看得出來，支架的格子影子也還在（0.012 時糊掉）。
- 植物自己的像素不問植物（畫出來的在搖、加速結構裡的不搖）。90 到 160 單位之間植物的影子逐漸消失：那麼遠的花草縮小後畫不出來，只剩影子會像憑空的黑點。
- 陰影圖照樣畫：海面（`sea.frag`）與水下光柱還要讀。

## 取捨

- 預設關：陰影圖已經夠快夠好，光線追蹤的費用隨畫面大小與樹葉多寡變動。實機（1080p、High）：RTX 5060 每幀多 4 到 11 ms，還有 52 到 105 fps；Radeon 860M 變成 4 到 10 倍，不能即時玩。
- 不用 opacity micromap：只有 RTX 40 以後的卡有，RDNA 沒有；bit 表各家都能用。
- 會動的景物（風車、動物、氣球）與海中生物和陰影圖一樣不投影；第 2 期反射需要它們時再加。
- 花草的影子不跟著搖。
- 透明的東西（玻璃、水）不擋光，和陰影圖一樣。
- 光線追蹤的雜訊用固定的螢幕雜訊旋轉，沒有跨幀累積。

## 驗證

- `RayShadowCheck`：小場景裡地板上每一點的明暗和太陽方向算出來的一致、樹葉的洞逐 texel 正確；平坦小島上和陰影圖的影子同一個位置、列車移動時跟著走；關掉或顯卡不支援時和陰影圖的畫面逐位元組相同；validation layer 沒有錯誤。Mesa 的 lavapipe 支援 ray query，所以 CI 也跑得到。
- 支援的卡（2026-12-24 在實機查 `vulkaninfo`）：GeForce RTX 5060 Laptop、Radeon 860M 支援；GTX 1650（Linux 驅動 610.57）不支援。
