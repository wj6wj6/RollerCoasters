# ADR 0044　Vulkan 的 NVIDIA DLSS Frame Generation

狀態為實驗性功能，預設關閉。

## 決策

採用 [Streamline 2.14.16](https://github.com/NVIDIA-RTX/Streamline/releases/tag/v2.14.16) 處理 Windows x64 Vulkan 的 DLSS-G、Reflex、PCL 和非同步呈現。第一階段的 NGX 超解析度與 DLAA 仍能單獨使用。第一版每個遊戲影格額外產生一幀。加入 Multi Frame Generation 後，選單與命令列可設定 2× 到 6×。驅動可以暫停或略過插入的影格。

只有在啟動時要求影格生成，才會從執行檔目錄驗證並載入 interposer，在 GLFW 初始化前用它設定 volk。串接失敗時可改用原生 Vulkan loader。所有的 NGX feature 都與同一個 Vulkan 裝置共用生命週期，離開世界會釋放超解析度資源，裝置關閉時才結束 NGX。SDK、外掛及授權檔的來源見 [operations](../operations.md#frame-generation)。

## 固定倍率

依 [Streamline 2.14.16 DLSS-G 指南](https://github.com/NVIDIA-RTX/Streamline/blob/v2.14.16/docs/ProgrammingGuideDLSS_G.md) 使用固定倍率。此版 SDK 的動態倍率僅支援 D3D12。程式內以每個渲染影格要額外生成的幀數表示，0 表示關閉，舊存檔的 on 為 1。載入後先查詢裝置的 numFramesToGenerateMax，選單與提交的幀數均不超過這個上限。切換倍率時重新設定 Reflex 與 DLSS-G，重設歷史與呈現統計。只有開關改變且需要切換垂直同步時才重建交換鏈。選單暫停後的倍率來自最近一段實測，與選定的目標倍率分開顯示。

## 每幀流程

1. 在事件與場景更新之前取得 frame token、呼叫 Reflex Sleep，標記模擬、繪製提交和呈現。相同 token 用於相機資料和資源標籤。
2. 沒有選 DLSS 時僅建立運動向量通道，保留 Render Scale，投影不加入取樣偏移。將深度、運動向量翻轉成畫面方向，反向調整 Y 速度與取樣偏移。相機矩陣本身不含取樣偏移。
3. 色調映射後、GUI 繪製前複製場景。GUI 另畫一份到透明圖層並按覆蓋率混色。場景、GUI、深度和運動向量分別標記為呈現前有效，交由 DLSS-G 重組。
4. 使用 Streamline 預設的呈現佇列同步。只要交換鏈由 Streamline 代理，第一批 GPU 指令就等候 acquire semaphore，包含暫停和恢復的首幀，避免提早覆寫前一影格的輸入。外掛接管的代理影像以 transfer source layout 交給呈現佇列。設定啟用期間優先使用 IMMEDIATE。調整視窗、切換全螢幕、選單或沒有遊戲場景時暫停影格生成。
5. 呈現後讀取 `slDLSSGGetState`。呈現數超過遊戲影格數才會回報 active。F3 和 benchmark 的工作量統計仍按引擎影格計算。

## Windows 呈現同步

Streamline 2.14.16 的 pacer 會重複使用同一個二元 semaphore，遊戲交給代理交換鏈的每影像 semaphore 無法保護這一層。隨遊戲封裝的 `VK_LAYER_RollerCoasters_fg_sync` 在呈現佇列上多提交一次等待與訊號，消耗 pacer 的訊號，改用對應實體交換鏈影像的 semaphore 呈現。保留原有的 present ID、擴充鏈與結果。釋放交換鏈時一併回收。Reflex 的延遲標記與 `vkLatencySleepNV` 和 pacer 的 `vkAcquireNextImageKHR`、呈現操作共用鎖。即使 pacer 仍在為上一幀取得影像，下一幀的 Reflex Sleep 也不會同時存取交換鏈。

這個顯式層只適用於本遊戲的單實例、單裝置路徑。驗證層位於其下，新增的 GPU 作業同樣接受檢查。額外提交有 CPU 成本，升級 SDK 時需重測是否還需要這項修正。使用 [Khronos Vulkan-Headers v1.4.341 的 vk_layer.h](https://github.com/KhronosGroup/Vulkan-Headers/blob/v1.4.341/include/vulkan/vk_layer.h)（Apache-2.0），與既有 Vulkan C 標頭相同版本。

## DLSS-G 影像與緩衝區

建立代理交換鏈時開啟 `VK_EXT_debug_utils`，不需要啟用驗證層。使用 Streamline 與 NGX 設定的名稱辨認私有資源，銷毀時移除對應。初次寫入 `dlfg-output` 影像時，實際起始佈局為 `UNDEFINED`。後續複製、清除和再轉換時，把 transfer 存取納入既有的影像相依性。NGX 在同一段緩衝區重複填值時，使用指定範圍的寫入屏障。

上述條件只適用於目前 SDK 的命名、佈局與指令順序。資源若未命名或條件不符，原指令照常送出，驗證錯誤也會照常回報。更新外掛或驅動後應在前景驗證，檢查 `FG sync` 統計的初始轉換與 transfer 次數，並確認關閉驗證時仍生效。

## 驗證限制

前景穩定時和中途取得焦點時需分開測。RTX 5060 Laptop 開啟三項光追和 4× 補幀時，曾有一次以 `Benchmark focus: no` 啟動，補幀從 pending 轉為 active，同一輪出現 `VUID-vkQueueSubmit2-semaphore-03873`。遊戲等待的二元 semaphore 依賴 `nv.sl.dlss_g.fence.dlfg-signal`，當時對應的時間軸訊號尚未提交。交換鏈共用鎖只保護主機端存取，這個佇列相依問題仍待釐清。

常規截圖只能驗證引擎影格。實際補幀測試需使用前景視窗。額外載入 Vulkan 驗證層時，曾在 Streamline 的 pacer semaphore、內部 dlfg-output 初始 layout 及 Reflex latency marker 與非同步呈現的共用交換鏈操作上看到驗證錯誤。同步驗證另曾指出 NGX 內部清除影像及複製代理影像的存取衝突。可對照 [Streamline #112](https://github.com/NVIDIA-RTX/Streamline/issues/112) 的呈現 semaphore 問題。這些訊息仍計為錯誤。更新 SDK 後應重跑前景驗證。
