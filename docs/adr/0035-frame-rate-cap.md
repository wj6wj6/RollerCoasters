# ADR 0035：幀率上限（Max FPS）

日期：2026-12-12
狀態：採用

## 背景

`TrainWindow::run()` 在 `Run` 開著或 Lighting 是 `Shader`（當時叫 `Light+`）、視窗沒有縮小時不等待，每次螢幕能顯示就畫一幀，由 vsync 控制節奏。Lighting 是 `Shader` 時水、雲與植物一直在動，所以即使列車停著，120／144 Hz 的筆電螢幕也一秒畫 120／144 幀，顯示卡一直滿載、發熱、耗電；沒有辦法讓它少畫一點。

## 決策

- **`FramePacer`（`src/App/FramePacer.*`）**：只算時間。`wait(now)` 是離下一幀可畫還有幾秒，`drew(now)` 把下一幀排在上一個排定時間再加一個週期：晚一點畫（Windows 的等待常晚約 1 ms）仍維持均勻節奏；落後超過一個週期時從現在算起，不連畫補幀；還沒到時間就畫了（拖曳或縮放視窗時 Windows 的 `WM_PAINT` 經 `refreshCallback()` 直接畫）也從現在算起，下一幀不會越推越遠、放開後畫面立刻繼續。`FramePacerCheck` 直接測。
- **主迴圈**：原本「不等待」的情況改成「等到下一幀可畫」（`min(timer, pacer.wait)`），畫之前再確認 `wait <= 0`。滑鼠拖曳、F3 重畫等要求的幀也一樣受上限限制；timer 與 `Fullscreen` 切換不受影響。列車按真實經過的時間前進，所以上限低時速度不變、只是比較不平順。
- **選項**：`Video Settings` 的 `Max FPS`（在 `Graphics` 旁，像方塊遊戲的 Max Framerate；30、60、90、120、144、`Display`），預設 60，不受預設檔影響（只管畫多常，不管畫得多精細），立刻生效，存在 `data/options.txt` 的 `maxFps:<n>` 或 `maxFps:display`（`SavedOptions`），不是選項的值用預設。`Display` 等於改前。
- **Windows 的計時器**：`glfwWaitEventsTimeout()` 用 `MsgWaitForMultipleObjects`，預設在 15.6 ms 的時鐘刻度才醒，120 的 8.3 ms 等待會變成 15.6 ms。`run()` 期間 `timeBeginPeriod(1)`（`winmm`），結束時 `timeEndPeriod(1)`。
- **自動模式不設上限**：截圖、`smoke`、`--benchmark` 照舊盡快畫，量到的仍是能跑多快。
- F3 第二行顯示上限：`(T: 60 max, vsync)`。

## 取捨

- 預設 60 而不是 `Display`：展示多半是看列車與景色，60 已經平順，省下的 GPU 時間在筆電上換成溫度與電池。想要高更新率的人選 120／144 或 `Display`。
- 上限低於螢幕更新率又開著 vsync 時，幀間隔是更新間隔的整數倍：144 Hz 選 60 會在 2、3 次更新之間交替。選螢幕更新率的約數（144 Hz 選 72 不在選項裡，選 144 或 `Display`）才完全均勻；選項維持常見的幾個值。
- 等待時間向上取整到 1 ms（`TrainWindow::pumpEvents`）：Windows 的等待是 `(DWORD)(秒 × 1000)`，截掉零頭會讓離下一幀不到 1 ms 時一直等 0 ms、迴圈空轉滿一個核心。取整後最多晚不到 1 ms 畫，`drew()` 從排定時間往後排，平均幀率不變。不做 busy-wait 補這最後一點。

## 驗證

- `FramePacerCheck`、`SavedOptionsCheck`（`maxFps`）、`PerfStatsCheck`（F3 那一行）。
- 手動：`.agents/skills/verify-app/references/features/performance.md` 的幀率上限一項（F3 fps 跟著選項、重開後保留、GPU 使用率）。
