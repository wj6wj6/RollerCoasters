# ADR 0029：剔除方塊島上沒有鏤空的面的背面

日期：2026-12-10
狀態：採用

## 背景

[ADR 0028](0028-lighting-without-discard.md) 之後，`island-chase`（1475×900、Light+ 全開，RTX 5060 Laptop、Release）一幀約 7.8 ms，仍然受 GPU 限制。逐項拆解：

- 每幀 252 次 `glMultiDrawArrays`、4262 段、約 350 萬個頂點，島每畫一次約 65 萬個頂點。
- 解析度降到 480×300（像素約九分之一）時，一幀從 8.4 ms 降到 3.4 ms，所以大部分成本跟像素數成正比，不是 draw call 或頂點。
- 把 `GL_QUADS` 換成 indexed triangles（`glMultiDrawElementsBaseVertex`）反而慢了約 0.8 ms，所以 `GL_QUADS` 不是問題。
- 主場景的 depth pre-pass（先只寫深度，再用 `GL_LEQUAL` 跑光照）沒有變快。
- 倒影 pass（1.28 ms）裡，陰影只佔 0.09 ms、島約 0.8 ms。
- 整個程式從來沒有打開 `GL_CULL_FACE`：每個方塊面的背面也要光柵化，被擋住之前常常已經先跑完光照 shader。

上限實驗：方塊島的 solid mesh 一律剔除背面，`island-chase` 從 7.50 降到 6.88 ms，但畫面有兩個問題：

- 樹葉的鏤空裡原本看得到後面葉子的背面，剔除後少掉了。
- Top 視角整張圖幾乎都不見了：它的 ortho 是 near 230、far −400，深度方向反過來，繞向也跟著反過來。水面倒影用鏡像的 modelview，繞向也一樣反過來。

## 決策

- **只剔除沒有鏤空的貼圖**：`BlockMesh::Faces::CullSolidBacks` 讓 `Arena::draw()` 對 `PixelArt::uploadedSolid()` 的貼圖打開 `GL_CULL_FACE`，有鏤空的貼圖（樹葉、花、植物）保留兩面。判斷和 ADR 0028 選 `kOpaque` program 的是同一個，換材質包時跟著重新判斷。
- **正面方向依矩陣決定**：`counterClockwiseFront(modelview, projection)` 看兩個矩陣行列式乘積的正負。OpenGL 自己的 projection 行列式是負的，相機的 modelview 是正的，乘起來是負的，繞向不變（`GL_CCW`）。倒影的鏡像或 Top 視角反向的深度會讓乘積變正，這時改用 `GL_CW`。
- **範圍**：`LandWorld::draw()` 與 `OceanWorld::draw()`（海底，[ADR 0030](0030-far-train-stamp-and-cloud-map.md) 時加上）的 solid mesh 在非陰影 pass（主場景、倒影，Light+ 開或關都算）傳 `CullSolidBacks`。陰影 map 仍畫兩面（深度偏移是照兩面調的）。植物、水與玻璃、會動的景物、木棧橋都不變。`Arena::draw()` 畫完把 `GL_CULL_FACE`、`glFrontFace`、`glCullFace` 還原。
- **測試**：`LandWindingCheck` 不用 OpenGL 建出兩座島與海底，檢查每個沒有鏤空的面從法線那一側看都是逆時針（風景島 161553 面、平坦小島 7372 面，全部通過；故意把 +X 面的繞向反過來時抓到 25776 面）。`BlockMeshCheck` 把 `counterClockwiseFront()` 和三角形實際投影到螢幕上的繞向對照：一般相機、倒影的鏡像、Top 視角，以及一般的 ortho。

## 實測

使用者筆電：RTX 5060 Laptop、驅動 621.47、Release、1475×900、600 幀。改前與改後交替執行，每次之間冷卻 20 秒。

| 情境 | 次數 | 改前平均 | 改後平均 | Scene GPU | Reflection GPU | Land GPU |
| --- | --- | --- | --- | --- | --- | --- |
| `island-chase` | 3 | 7.84 ms | 7.45 ms | 3.89 → 3.62 | 1.27 → 1.22 | 3.53 → 3.27 |
| Fly | 2 | 10.61 ms | 10.19 ms | 4.42 → 4.21 | 1.88 → 1.71 | 5.12 → 4.79 |
| World | 2 | 10.45 ms | 10.11 ms | 4.33 → 4.17 | 1.86 → 1.71 | 5.04 → 4.74 |

約快 3–5%。每一輪都是改後比較快。

截圖比對（960×600，13 個情境，每個情境改前跑兩次以了解本身的差異）：大部分情境的差異和改前自己跑兩次差不多。改變的地方有三種：

- **雪山與岩壁上原本的雜點不見了**：Light+ 關的 Fly 共 125 個像素。原本在相鄰的面之間的縫隙裡，看得到後面方塊的背面（黃綠色的點），剔除後就沒有了，算是改善。
- **熱氣球、瀑布的水紋、夜裡發光的魚**：這些會隨時間動，而動畫時間是真實時間（`secondsSinceStart()`），改後每幀較快，截圖時的時間點就不一樣。
- **Top 視角的岸邊白浪細了約一個像素**（約 2950 個像素）：Top 是正上方的 ortho，島的側面剛好正對視線、面積為零。原本這些面的邊緣會寫進深度，海浪的岸邊效果有用到它；剔除後就沒有了。

## 取捨

- 樹葉仍然畫兩面，所以森林多的畫面省得比較少（拿掉這個限制可以再省約 0.2 ms，但葉子的鏤空裡會少掉東西）。
- 陰影 pass 沒有剔除；如果要剔除，需要重新調整深度偏移，這次沒有做。
- Vulkan 的 `VulkanTerrain` 仍是 `VK_CULL_MODE_NONE`。Vulkan 版的 `--benchmark` 還沒有 GPU 時間，量不出效果，所以這次沒有改。（Vulkan 搬遷步驟 10l 補上：島與海床的 `VulkanTerrain` 用 `setCullSolidBacks()`，見 [ADR 0022](0022-vulkan-alongside-opengl.md)。）
- 以後新增方塊形狀（門、柵欄、燈籠一類寫進 solid mesh 的東西）時，要照法線那一側逆時針的方向繞，否則 `LandWindingCheck` 會失敗。
