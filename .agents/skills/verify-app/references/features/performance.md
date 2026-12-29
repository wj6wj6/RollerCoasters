# 效能畫面（F3）與 --benchmark

## Vulkan 運動向量與影格生成

- 固定 Vulkan High、1920×1080、Chase、`--u 44 --dlss quality --frame-generation 4x --frames 360`，用 [前景測試](startup-and-panel.md#frame-generation) 的可見 benchmark。計時時關閉驗證層，另跑 `fg-4x-validation` 檢查同步。
- 同一顯卡交錯測量修改前後的版本。看 `Post effects` 的 CPU 時間、`frame cost` 與 P95、含等待的 `shown` 間隔和實際呈現倍率。切勿把 `could run at` 當作顯示器 FPS。
- `VulkanSeaLife::recordMotion` 在 CPU 暫存區算好前後矩陣再寫入映射記憶體。若後製 CPU 耗時隨魚群數量明顯增加，檢查矩陣計算是否又讀取了映射記憶體。跑 `VulkanGameCheck --require-validation` 確認魚群移動有速度，靜止與切鏡時歸零。

## Auto Ride 開場與巨龍陰影

以 Classic Faithful 32x 執行 `smoke -Only ride-cost`，對照 Vulkan High 1920×1080 修改前後的地面、橋墩、樹葉孔隙與巨龍投影。再以 `smoke -Only light-rt-garden` 檢查光追相機深度與花草遮蔽。靜態不透明方塊可只寫陰影深度，換包後有透明孔洞的材質仍須裁切。交錯量測同一鏡位的 Shadow maps 和整幀 GPU 時間，另跑完整圈記錄幀間隔 P95、P99 和超過 33.3 ms 的次數。

## Vulkan 軌道效能

以 Classic Faithful 32x、Vulkan High 執行 `benchmark -Name ride-track`，比較報告中 Track 的 GPU 毫秒與整幀成本。在 Auto Ride 開場、雪山彎道、海底與海灣確認軌道兩側、鏡面倒影和陰影沒有缺段。保留解析度與特效，分段繪製時 draw calls 可能增加。

## 有什麼

- F3（`Controls` 的 `Performance Screen`，可改鍵）切換效能畫面，像方塊遊戲的 F3 除錯畫面，灰底白字蓋在場景上，取代左上角按鍵提示：
  - 左上：版本、最近一秒畫了幾幀（`T: vsync`：`Run` 或 Lighting 是 `Shader` 時每次螢幕更新都畫一幀，其他時候只在需要時重畫，所以完全靜止時這個數字很低；顯示卡能跑多快看 `Frame cost` 的可達 fps）、`Frame cost`（CPU 與 GPU 較慢者，不含等螢幕；60 fps 內綠、30 fps 內黃、更慢紅）與可達 fps、CPU／GPU 毫秒、最小／平均／最大、瓶頸與 1% low（見下）、視窗大小、DLSS 或 Render Scale 的內部解析度、記憶體（`Mem:` 工作集，括號內是 committed，Windows 的 private bytes；`--benchmark` 報告也有）、顯示卡記憶體（`GPU mem:` 本程式用量與系統允許的上限，只有 Vulkan）、相機、Graphics 預設檔與細項、世界（海、雨）與列車狀態、顯示卡與 OpenGL 版本。
  - 右上：每個階段（Update、Setup、Shadow maps、Ray tracing、Reflection、Scene、Post effects、Overlay、Interface、Swap / wait）與每種景物（Land、Ocean、Track、Supports、Train、Water & glass，跨所有 pass 加總）的 CPU 與 GPU 毫秒，右邊比例條是佔一幀成本的比例。
  - 左下：最近幀的長條圖。彩色是成本，後面的灰色是到下一幀開始的間隔（多出來的就是等待），所以成本低但畫面頓住時也看得到。白線是 120、60 與 30 FPS，頂端依最慢的一幀在 12.5、25、50… 400 ms 之間換。
- `Limited by:` 說明幀率卡在哪裡：`Max FPS`、`the screen (vsync)`、`the driver`、`Frame Generation or the driver`、`GPU`、`CPU`，或 `nothing moving`（畫面靜止，需要時才畫）。
- `1% low:` 是最近 10 秒（最多 600 幀）最慢的百分之一間隔換算的 fps，滿 100 個間隔才顯示。畫面靜止、關掉 F3 的時間不算間隔。
- Frame Generation 有補幀時多一行 `216 fps shown (4.0x Frame Generation)`：螢幕實際收到的張數，第一行的 fps 與 1% low 仍是遊戲自己畫的幀。還沒補幀時改寫狀態，例如 `Frame Generation: Warming up`。
- 開著時至少每 0.25 秒重畫一次，數字才會更新；關閉時不計時（零成本）。
- 幀率上限：`Video Settings` 的 `Max FPS`（在 `Graphics` 旁，不受預設檔影響）（30、60、90、120、144、`Display`，預設 60，立刻生效並存在 `data/options.txt` 的 `maxFps`）。`Run` 開著或 Lighting 是 `Shader` 時，畫面不再跟著螢幕更新率一直畫，依固定週期安排下一幀；選 `Display` 回到改前（每次螢幕更新都畫）。F3 第二行顯示 `(T: 60 max, vsync)`。自動模式（`smoke`、截圖、`--benchmark`）不設上限。
- `RollerCoasters.exe --benchmark <report.txt>`：列車行駛、不等 vsync，先畫 30 幀暖機，再量 300 幀（`--frames` 可改，最多 600），把報告寫到檔案並印出；可配合所有場景參數（`--camera`、`--light`、`--water`、`--size`…）。

## 怎麼到達

進入世界後按 F3；Esc 選單開著時不顯示。

## 怎麼用 CLI 驅動

- `pwsh -File scripts/control-app.ps1 benchmark`：預設情境（Train、Graphics: High）；`-AppArgs` 加場景參數，例如 `-AppArgs '--camera','world','--light','off'`。報告在 `out/verify/<Name>.txt`。
- 報告在 `shown:` 後面列 `1% low:`；有補幀時再列 `frame generation: 716 pictures for 179 frames (4.00x), 96 fps on the screen`。開頭列出 `GPU mem:`、`DLSS:` 或 `Render Scale`、`Frame Generation:`（有才寫）。
- 固定情境（`control-app.ps1` 的 `$Benchmarks`，`list` 會列出）：`benchmark -Name island-chase` 是 Chase 相機跟著列車沿島東側往海邊下坡，Graphics: High（陰影、bloom、god rays、SSAO）加水面與倒影，15:00，1475×900。比較改前改後都用它，報告貼前五大成本與各階段、Land、Ocean 的 CPU／GPU。
- 比較前後時固定 `--size`，因為成本和像素數成正比。

## 容易騙過檢查的假象

- 上限比螢幕更新率低時，實際 fps 也受 vsync 影響：144 Hz 螢幕選 60 時，幀間隔在 2 與 3 次更新之間交替（平均 60），想要最平順就選螢幕的更新率或它的約數；60 Hz 螢幕選 120 或 144 等於 `Display`。
- F3 的 fps 是「實際畫了幾幀」，不是最快能跑幾幀：列車靜止又Lighting 是 Classic 時，畫面只有重畫提示時才畫，fps 很低是正常的。要看能力看 `Frame cost` 與 `could run`。
- `Swap / wait` 包含等 vsync 的時間，不算成本；`--benchmark` 關掉 vsync。驅動的幀率上限也算在這裡：筆電的 Radeon 860M 開著 Radeon Chill（AMD Software 的 60 fps 上限）時，Vulkan 跑幾秒後每幀在 present 睡到 16.67 ms，Swap / wait 就比 `Frame cost` 長。`--benchmark` 報告的 `shown:` 一行是實際的幀間隔，被卡住時寫「held back by the screen or the driver」；比較顯示卡時先關掉 Radeon Chill，或只看成本。
- GPU 時間要 OpenGL 3.3 的 timestamp query；沒有時 GPU 欄顯示 `-`，`Frame cost` 只剩 CPU。GPU 時間晚三幀才回來。Renderer 選 Vulkan 時（步驟 10j 起）也有每個階段與景物的 GPU 時間，由 Vulkan 的 timestamp 量；Lighting 關時只有 Scene、Interface 與島、軌道、列車、水。Vulkan 的 CPU 欄是錄命令的時間，等顯卡與畫面的時間在 Swap / wait（步驟 10k 起），所以 CPU 欄的各段可以和 OpenGL 對照。
- `Ray tracing` 一行（只有 Vulkan、`RT …` 開關開著時不是 0）是光線追蹤自己的 pass：重建光線的場景、陰影圖的 tile、相機深度與間接光。`RT Shadows` 的光線在畫場景的 shader 裡射，算在 Scene；`RT Reflections` 的算在 Post effects。要看它們花多少，開關各量一次相減。
- Frame Generation 補幀花的 GPU 時間不在各階段裡（Streamline 自己送出），所以開著時 `Frame cost` 與 `could run` 偏樂觀，`Limited by` 也只能寫「Frame Generation or the driver」。
- `GPU mem` 是驅動給的估計值（`VK_EXT_memory_budget`），上限會隨其他程式的用量改變；驅動沒有這個擴充時不顯示。
- 景物時間（Land 等）巢狀在階段裡，加總會超過一幀，不要和階段相加。
- Debug 組態的 CPU 時間比 Release 慢很多倍，量效能用 Release。
- 有內顯與獨顯的筆電，exe 匯出 `NvOptimusEnablement`、`AmdPowerXpressRequestHighPerformance` 要求用獨顯（`src/App/main.cpp`）；看 F3 或報告的顯示卡行確認實際用哪張。Windows「圖形設定」對這支 exe 選了省電時仍可能用內顯。內顯（AMD 860M）在 Quit to Title 後不會把刪掉的 buffer 還給系統，量記憶體時要記下是哪張卡。

## 手動檢查

- 幀率上限：Lighting 是 `Shader`、列車停著，F3 的 fps 在 `Max FPS: 60` 時約 60（不是螢幕的 120／144）；依序改成 30、90、120、144，fps 跟著變（不超過螢幕更新率），`Display` 時回到螢幕更新率；工作管理員的 GPU 使用率在 60 時比 `Display` 低。關掉程式再開，`Max FPS` 仍是上次選的值。`Run` 開著時列車速度不受上限影響（30 時一樣快，只是比較不平順）。滑鼠拖曳視角時仍不超過上限。`Max FPS: 30` 時拖曳視窗邊緣縮放幾秒再放開，畫面要立刻繼續動，不會停一兩秒。記錄螢幕更新率、各上限的 F3 fps 與 GPU 使用率。
- Windows 限幀等待：以 Classic Faithful 32x、High、60 FPS 跑 Auto Ride，比較前景及被遮住時的幀間隔 P95 和超過 25 ms 次數。確認輸入可提前喚醒、F5／F6 與關窗有回應。請用一般播放路徑量測，截圖與 benchmark 會略過限幀。
- 進入世界按 F3：左上、右上、左下三塊出現，不擋住快捷欄；再按 F3 消失，左上角按鍵提示回來；F1 隱藏全部。
- Lighting 是 Shader、列車行駛：fps 接近 30 或更高，右上 Shadow maps、Scene、Post effects 有 CPU 與 GPU 數字；Lighting 是 Classic：Shadow maps、Reflection、Post effects 變 0。
- `Max FPS: 60` 時 `Limited by: Max FPS`；改成 `Display` 後 Vulkan 顯示 `the screen (vsync)`，顯示卡跟不上時是 `GPU`。開 DLSS 與 Frame Generation 重開遊戲：第二行變成 `no vsync`，出現 `fps shown` 與 `DLSS: 1573x960 -> 2360x1440` 這種解析度；開選單時補幀暫停，關閉後恢復。把視窗縮到最小，左欄不能蓋到左下的圖表。
- 拖曳視角時圖表長條變密；全螢幕（F11）後 `Window` 跟著變，成本變大。
- 在 `Controls` 把 `Performance Screen` 改成別的鍵，新鍵有效、F3 失效。
- 測試影格生成時依[前景驗證](startup-and-panel.md#frame-generation)核對 Windows 視窗焦點與呈現倍率。記錄顯示卡、驅動、視窗大小，以及 `benchmark` 報告中的前五大成本與 `Mem`。
- 海中生物與倒影（[ADR 0025](../../../../../docs/adr/0025-sea-life-in-one-draw.md)）：`island-chase` 的 Ocean CPU 應遠低於改前的約 7 ms（F3 在同一個位置也一樣）；`Reflection` 的 GPU 也應下降。外觀不變：Chase 在海面上看魚群、水母（`smoke -Only cameras-chase-bridge` 與夜晚的 `smoke -Only world-reef-night`），魚的顏色、明暗、發光與改前相同，倒影裡沒有少掉露出水面的東西（小島、棧橋）。
- `Mem` 與工作管理員的「記憶體」欄相近（工作集包含共用的 DLL，略大一些）。
- 遠處列車蓋印在粗陰影上、雲影一幀算一次（[ADR 0030](../../../../../docs/adr/0030-far-train-stamp-and-cloud-map.md)）：Fly、World 的 Shadow maps GPU 應約 0.5 ms（改前約 1.6 ms）。外觀：Fly 遠看行駛中的列車，地上的車影跟著列車走、身後沒有殘影；Chase 開到細陰影外再回來，車影不會留在原處；晴天的雲影與改前一樣緩緩飄過島與海底，沒有方塊狀的邊。
- 倒影四分之一、材質反射一條光線（[ADR 0031](../../../../../docs/adr/0031-quarter-reflection-one-material-ray.md)）：Reflection 的 GPU 應比改前少約三成、Post effects 少約 15–20%，`island-chase` 一幀約少 8%、Fly 約少 11%。外觀：Chase 在海邊看水裡的島與棧橋倒影，位置正確、只是稍軟，沒有方塊狀的鋸齒或閃爍；平坦島北邊展示台的金、鐵、冰映出旁邊的景物，沒有雜訊或顆粒；F3 記錄 Fly 的平均與 95% 幀時間。
- 陸上的水只在畫面裡看得到時才複製畫面（`PostEffects::drawSurfaceWater()`、Vulkan 的步驟 5）：Fly 或 Chase 只看海與天空、看不到任何池塘、小溪、瀑布時，F3 的 `Water & glass` 應比改前少（改前每幀都複製一次整張畫面）；`--benchmark` 以 `--camera world` 對著天空比較前後。外觀：池塘、小溪、瀑布一進畫面邊緣就畫出來，沒有晚一幀才出現或在畫面邊緣閃爍；看得到水時與改前完全一樣。
- 方塊背面剔除（[ADR 0029](../../../../../docs/adr/0029-cull-solid-backs.md)）：`island-chase` 的 Scene、Land GPU 應比改前低約 0.2–0.3 ms。外觀：Top 視角整座島都在（沒有只剩樹葉）、Chase 在海邊看倒影裡的島完整、樹葉的鏤空裡仍看得到後面的葉子、Lighting 是 Classic 時雪山上沒有新的破洞。
