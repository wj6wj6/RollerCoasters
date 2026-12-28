# ADR 0043　Vulkan 的 DLSS Super Resolution 與 DLAA

狀態為採用，2026-12-28。

## 決策

透過 [NVIDIA DLSS SDK](https://github.com/NVIDIA/DLSS) 的 NGX Vulkan API 直接使用 Super Resolution 與 DLAA。現有渲染器自行建立裝置、提交指令、維護 HDR 圖與後製，這兩項功能可共用同一個 NGX feature，不必攔截交換鏈。本階段不做幀生成。

Windows x64 可選擇在建置時連結 SDK。建立 Vulkan instance 和 device 前先查詢可用性與擴充。實際啟用才建立 feature，依 NGX 建議的輸入尺寸配置場景，DLAA 使用原生解析度。缺少 SDK、裝置不支援或 NGX 失敗時保留原本的 Render Scale。OpenGL、Classic 與 Linux 仍走既有路徑。

## 畫面與歷史

1. 在場景投影套用 Halton 取樣偏移。地形和軌道使用額外的貼圖取樣器，依內外解析度比率調整 mip 層級。陰影與反射保留原本的貼圖取樣器。
2. 從深度把目前畫面的位置投回前一幀，天空只考慮旋轉。兩幀使用相同的取樣偏移，運動向量不含抖動。深度吻合的可見表面再覆寫自身的運動。列車和海中生物用部件的前後矩陣，陸地動物、熱氣球與花瓣等用兩幀的頂點，植被用兩幀的時間重算相同的風擺。
3. NGX 讀取 HDR、深度與運動向量。色調映射讀取重建結果並合成泛光與光束。選單與編輯介面仍在最後以視窗解析度繪製。
4. 切換鏡頭、世界、軌道、材質包或大幅移動時重設歷史。模式或輸出尺寸改變時等 GPU 完成再釋放舊資源。靜態 Path Tracing 累積期間沿用原本的取樣與平均流程。

NGX 在每幀運算前會用 `vkCmdFillBuffer` 重寫內部緩衝區。`VulkanDlss::evaluate()` 的跨幀記憶體屏障需包含清除階段與 transfer 寫入。只同步運算著色器與輸出影像時，DLSS Performance 在關閉光追與補幀的情況下仍會出現 `WRITE_AFTER_WRITE`。

## 限制

只重用相鄰幀的物件資料。批次無法配對、粒子重生或魚群瞬移時，退回相機運動。水波、透明特效、反射與突然露出的背景仍可能殘影。

`VulkanGameCheck` 固定視角讀回 GPU 上的運動向量，檢查首幀、靜止與切鏡時不殘留速度，熱氣球移動、魚群游動時有可量測的速度。畫質與效能須以目標顯卡與場景量測。
