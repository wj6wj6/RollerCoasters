# ADR 0030：遠處列車蓋印在粗陰影上、雲影一幀算一次、天空畫在地面之後

日期：2026-12-10
狀態：採用

## 背景

目標是 RTX 5060 Laptop 在 1475×900、Light+ 全開時每個視角都到 120 fps（一幀 8.33 ms 以內）。[ADR 0029](0029-cull-solid-backs.md) 之後 `island-chase` 約 7.45 ms，但 Fly 約 10.2 ms、World 約 10.1 ms。用暫時的 GPU timestamp 逐段量 Fly（一幀約 9.8 ms）：

- **陰影 1.6 ms，其中粗陰影約 1.1 ms**：Fly 與 World 看得到遠處行駛中的列車，它的影子超出細陰影，照 [ADR 0023](0023-render-caches-across-passes.md) 會進粗陰影並把車廂位置混進 key，所以 4096² 的粗陰影每一幀都把整座島重畫一次。ADR 0023 當時已經提到「保留一張只有靜態景物的粗陰影，每幀複製一份再畫上列車」，但因為要每幀複製整張圖而沒有做。
- **雲影約 0.5 ms**：`skyCloudShadow()` 每個像素查五次 noise，光照 shader 在倒影、主場景的島與海底每個 pass 的每個像素都重算一次（把它換成 1 的實驗：島 2.40 → 2.05 ms、海底 0.95 → 0.82 ms）。它只跟世界座標的 x、z、太陽方向、時間與陰天程度有關，與高度、法線、鏡頭都無關；最小的 noise 格約 90 單位寬，格內是三次平滑曲線。
- 其他量過但沒有採用的：細陰影 PCF 從 12 個 tap 降到 1 個只省 0.16 ms；水下焦散約 0.37 ms，但它跟深度與模糊程度有關，不能存成一張平面的圖；海底深處的水吸收太弱（藍光每單位 0.042），沒有看不到而可以不畫的海底；海底剔除背面只省約 0.05 ms。

## 決策

- **遠處列車蓋印在快取的粗陰影上**（`AdvancedLighting::setStampFarTrain()`，`renderAdvancedFrame()` 打開；預設關，`SunParityCheck`、`SceneryParityCheck` 走原本的路）：
  - `SunLight::plan(..., trainApart)` 為真時，粗陰影的 key 不混入列車位置；`farTrain` 照舊判斷列車要不要出現在粗陰影上。
  - 粗陰影的靜態部分（cascade 1，不含列車）畫進另一張 4096² 深度圖 `m_farBaseTexture`，只有換中心、光的方向或靜態景物改變時才重畫。
  - 新增 cascade 2「蓋印」：只在靜態部分重畫、列車移動、或列車離開粗陰影時執行。它先把列車上一次所在的矩形從 `m_farBaseTexture` 複製回 shader 讀的 `m_farTexture`（擦掉舊的車影），再把 scissor 設在列車這一幀的矩形，只畫列車（`SceneCallbacks::drawTrainShadow()`）。靜態部分重畫的那一幀整張複製。
  - 矩形由列車的影子球（`TrainModel::shadowSphere()`）經粗陰影的矩陣算出，外加 2 個 texel（`sphereRect()`）；scissor 保證列車就算畫出球外，也不會留下擦不掉的殘影。
  - 複製用 `glCopyImageSubData`。先試的 `glBlitFramebuffer` 只複製一小塊深度也要 1.18 ms（驅動似乎要把整張壓縮的深度圖解開），`glCopyImageSubData` 只要 0.01 ms。
- **雲影一幀算一次**（`AdvancedLighting::setBakeCloudShadows()`，`renderAdvancedFrame()` 打開；預設關）：`prepare()` 在焦點周圍畫一張 512×512、每個 texel 4 單位（共 2048 單位）的 `GL_R16F` 圖，每個 texel 存它中心的 `skyCloudShadow()`；圖的角對齊 texel 格線，鏡頭移動時同一塊地讀到同一個 texel。光照 shader 的 `cloudShadowAt()` 在圖的範圍內雙線性讀圖，範圍外照舊算。雙線性內插與原本算出來的差在千分之一以下。
- 海的水面 shader（`kWaterFragment`）也有一次 `skyCloudShadow()`，但這段 GLSL 同時是 Vulkan 海的來源，這次不改。
- **主場景的天空畫在島與海底之後**（`PostEffects::drawSky(..., behind = true)`）：用 `glDepthRange(1, 1)` 把全螢幕的四邊形放在遠平面，`GL_LEQUAL` 測深度、不寫深度，只在深度還是清除值的地方跑天空 shader；只寫場景的顏色（不寫材質的第二個 target），畫完換回原本的光照 program。在列車、軌道等物體之前畫，玻璃仍疊在天空上。Fly 的天空從約 0.2 ms 降到約 0.12 ms。倒影的鏡像畫面大半是天空，維持先畫天空。
- **海底也剔除背面**：把 [ADR 0029](0029-cull-solid-backs.md) 的 `CullSolidBacks` 用到 `OceanWorld::draw()` 的 solid mesh，`LandWindingCheck` 也檢查海底（91615 面，全部是逆時針）。只省約 0.05 ms，但沒有缺點。

## 實測

使用者筆電：RTX 5060 Laptop、驅動 621.47、Release、1475×900、600 幀。改前（ADR 0029 之後）與改後交替執行，每次之間冷卻 15 秒。

| 情境 | 次數 | 改前平均 | 改後平均 | 改前 95% | 改後 95% | Shadows GPU | Scene GPU | Land GPU |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Fly | 4 | 11.82 ms | 9.25 ms | 15.62 | 11.46 | 2.16 → 0.70 | 4.73 → 3.92 | 5.70 → 4.16 |
| World | 4 | 10.91 ms | 8.90 ms | 13.56 | 10.71 | 1.76 → 0.61 | 4.49 → 3.79 | 5.13 → 3.92 |
| `island-chase` | 4 | 7.39 ms | 6.84 ms | 9.91 | 9.02 | 0.69 → 0.69 | 3.59 → 3.14 | 3.25 → 3.03 |

每一輪都是改後比較快：Fly 快約 22%、World 約 18%、`island-chase` 約 7%（列車在鏡頭附近，粗陰影本來就沒有每幀重畫）。這台筆電的 GPU 時脈會變：同一個改前的版本，較早量的 Fly 約 10.2 ms、這次約 11.8 ms，所以要看同一次交替執行裡的差，不要跨次比較絕對值。較早、較快的狀態下，改後的 Fly 量到 8.0–8.7 ms、World 8.1–8.3 ms：120 fps（8.33 ms）在 World 與 Chase 達到，Fly 還差一點，且 95 百分位都還在 9–11 ms。

截圖比對（960×600，13 個情境，改前跑兩次看本身的差異）：大部分情境的差異和改前自己跑兩次差不多。Train 視角約 1100 個像素，集中在水面倒影裡的島；把雲影圖關掉後一樣約 1000 個，新版自己跑兩次也差 3600 個，是動畫時間（真實時間）不同造成的。Top 視角島的西岸多了約 150 個像素的細線，和 ADR 0029 的岸邊一樣：海底方塊的側面在正上方的 ortho 裡面積為零，剔除後不再寫深度。

## 取捨

- 多一張 4096² 深度圖（約 64 MB 顯示記憶體）與一張 512² 的 `GL_R16F`（0.5 MB）。
- 蓋印需要 OpenGL 4.3 的 `glCopyImageSubData`；沒有時不建 `m_farBaseTexture`，列車照舊畫進粗陰影（ADR 0023 的做法）。
- 雲影圖每幀都重算（約 0.04 ms），沒有再快取：雲會隨時間漂移。
- Vulkan（`VulkanSun`、`VulkanSea`）仍是原本的做法：Vulkan 版的 `--benchmark` 還沒有 GPU 時間，量不出效果。（遠處列車蓋印在 Vulkan 搬遷步驟 10m 補上：規則抽成共用的 `SunLight::TrainStamp`，`VulkanSun` 用 `vkCmdCopyImage` 與 scissor 做同樣的事，見 [ADR 0022](0022-vulkan-alongside-opengl.md)。雲影圖與天空後畫在步驟 10n 補上：`VulkanSun` 用 `cloudMap.frag` 烤同樣的 512² 圖，`VulkanSea` 的場景在島與海床之後才畫天空。）
- `SunParityCheck` 檢查 `trainApart`：遠處列車出現在粗陰影，蓋印時列車移動不讓粗陰影重畫，畫進粗陰影時會重畫。蓋印本身（矩形複製與 scissor）要有 OpenGL 才能測，這次靠截圖與 Fly 實測確認。
