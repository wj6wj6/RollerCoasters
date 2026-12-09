# ADR 0027：三種海浪合成預設的 Blend

日期：2026-12-07
狀態：採用

## 背景

[ADR 0021](0021-height-map-and-wave-equation-water.md) 做了 P4 的三種海面：`Gerstner`（預設）、`Height Map`、`Wave Equation`，一次只能選一種。單看每一種都不夠自然：Gerstner 只有規律的長浪；高度圖的波浪大小交錯，但沒有長浪；波動方程只有被擾動的地方才有漣漪，其他地方是平靜的。使用者希望三種合成更真實的水，同時兼顧效能。

## 決策

- 新增第 4 種 `WaveModel::Blend`，設為預設（`SceneSettings::waves`）。三種原本的模式保留，給 P4 評分與比較。
- **長浪**：Gerstner 波，和 `Gerstner` 模式一樣推動網格。
- **細浪**：高度圖只取比較小的兩層（23 與 9.5 單位一張），高度減半。中間一層也推動網格（讀與網格格子相同粗的 mip，不抖動）；兩層都拿來算每個像素的法線，疊在 Gerstner 的法線上（`blendSlope()`）。最大的一層（52 單位）和 Gerstner 的長浪重複，不用。
- **漣漪**：波動方程的網格照常被石頭、列車、雨擾動，漣漪的斜率加進法線。`B` 丟石頭時 `Blend` 不切換模式。
- **效能**：
  - 用 Gerstner 的網格（160 × 160 格、每格 3 單位），不用高度圖與波動方程的細網格（256 × 256、中間 0.85 單位）；細浪與漣漪只影響法線，不需要細網格。
  - 每個像素讀 6 次高度圖（兩層 × 三點，`Height Map` 是 9 次），網格醒著時再讀 5 次。
  - 網格會睡著（`GridSchedule::setSleeps`）：一開始就是睡著的，醒著時 12 秒（`kQuietSeconds`）沒有任何擾動就睡著，不再計算，shader 也不讀它（`uWaveGrid.z` 為 0）。漣漪每步衰減 0.996，12 秒後只剩約 6%，加上向外擴散早就看不出來。下一個擾動時從平靜的水面重新開始。`Wave Equation` 模式不睡，維持原本的行為與檢查。
- OpenGL 與 Vulkan 共用同一份 GLSL 與 `GridSchedule`；高度圖缺圖時 `Blend` 退回 `Gerstner`，波動方程無法建立時沒有漣漪。

## 取捨

- 雨天或列車常常入水時網格一直醒著，成本和 `Wave Equation` 的計算相同（每幀最多 4 步）。
- 細浪不推動網格，從很低的角度看海面的輪廓仍是 Gerstner 的長浪。
- 網格睡著時殘留的微弱漣漪直接消失；12 秒後幅度已經很小。
- 原本預設是 `Gerstner`，所以預設的畫面改變了。截圖比較（`smoke -Only world-waves-gerstner`、`world-waves-blend`）用指定的模式。
