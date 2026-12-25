# ADR 0038：整個世界在自己的執行緒上載入

日期：2026-12-25
狀態：採用

## 背景

按 `Play Selected World` 後視窗會卡住。載入畫面與進度條（PR #17）當初只解決一件事：方塊世界改在背景執行緒建造。那時只有 OpenGL，其餘的準備都還小。Vulkan 變成預設之後（ADR 0022），進世界要做的事多了很多，而且都在視窗的執行緒上：

- **進度條出現之前**：`VulkanScene::start()` 建立太陽、海、島、軌道、木棧橋與會動景物的 pipeline（驅動程式在這時編譯 shader）、貼圖與陰影圖，接著是海床與海中生物。全部做完才畫第一張載入畫面。
- **載入中**：海床的頂點一次打包、一次上傳。
- **進度條消失之後**：島一次上傳，第一幀再建立海的各張圖、海面網格、波浪的高度圖，以及畫進 HDR 圖的 pipeline。

軟體繪圖（lavapipe）上量到開頭停 4.3 到 4.7 秒、最後一幀前再停約 1.7 秒。OpenGL 的情形小一點但同樣存在：光照與後製約二十個 shader 全在世界的第一幀編譯。

## 決策

- **Vulkan：從頭到尾都在一條載入執行緒上**。`VulkanGame::loadWorld(Order)` 立刻返回，執行緒跑 `VulkanScene::load()`：放掉上一座島、`start()`、`setTrack()`、`build()` 到完成，再做第一幀原本會做的事（`VulkanSea::ready()`、`Drawer::readyScene()`、光線追蹤的形狀）。`Order` 是複本（軌道、設定、視窗大小），視窗的執行緒之後怎麼改都不影響它；載完後 `drawVulkan()` 照常比對軌道、貼圖包與設定，有變才更新。
- **載完之前 `VulkanGame::world()` 是空的**，所以視窗的執行緒碰不到還在建的東西；只能讀進度（`loadProgress()`、`loadStage()`，都是 atomic）。島與海床的建造執行緒在 `beginLoad()` 就先開始，和 pipeline 同時進行。
- **佇列加鎖**：Vulkan 規定一個佇列同時只能有一條執行緒使用。`VulkanRenderer` 在每次 submit、present 與 `vkDeviceWaitIdle` 前後拿 `m_queueLock`。`runNow()` 每次用自己的 command pool（pool 不能跨執行緒共用），等自己的 fence 而不是 `vkQueueWaitIdle()`，等待時不佔鎖，視窗可以繼續送載入畫面。
- **光追反射與間接光（ADR 0037 第二、三階段）的 pipeline 與圖也在載入時建立**（`VulkanSea::ready()`），設定裡開著時才做；遊戲中才打開的話，仍在視窗的執行緒上建立一次。
- **離開**：`leaveWorld()`（關窗、換島）設取消旗標再等執行緒，最多等手上那一件做完。不保留方塊時（`keepWorld` 關），方塊等執行緒結束後由 `finishLoad()` 在視窗的執行緒上放掉，因為載入畫面還在讀它們的進度。出錯的訊息由 `worldError()` 帶回，和以前一樣退回 OpenGL。
- **載入畫面最多每秒 60 幀**（`TrainWindow::frameLimit()`），不管 `Max FPS` 選多少，也包括平常不設上限的自動模式：不限時 AMD 內顯在一次載入裡畫了約 27000 張載入畫面，和載入搶處理器與顯示卡，載入時間變成近兩倍。
- **`PerfStats::active()` 每條執行緒各一個**：載入執行緒不寫進 F3 正在記的那一幀。
- **OpenGL：每個載入幀編譯一個 shader**。一個 context 只屬於一條執行緒，所以不開執行緒；`AdvancedLighting::initStep()` 與 `PostEffects::initStep()` 一次做一步，`worldReady()` 先畫出一張載入畫面才開始，等它們做完才讓世界出現。

## 取捨

- `enterWorld()`（同步）保留給 Vulkan 預覽與檢查：它們要一步一步控制。
- 沒有用 `VkPipelineCache`：驅動程式自己有快取，而且問題不在總時間，在於誰在等。
- OpenGL 單一個大 shader 的編譯仍會佔住一幀，只是不再二十個連在一起：驅動程式沒有 shader 快取時（第一次執行），海面的 shader 在 GTX 1650 上要約 3.4 秒、AMD Renoir 約 1 秒；有快取時整個載入最長一幀不到 0.1 秒。用共享 context 的第二條執行緒可以再細分，但 OpenGL 現在是備用路徑。
- 遊戲中第一次把 `Water` 打開時，海床的 pipeline 與貼圖仍在視窗的執行緒上建立（`build()`）；從 `Water` 開著進入世界則沒有這個停頓。

## 實機（Arch 筆電，1280x720，Vulkan，`d3152ea` 對 `5de0113`）

| 按下後到第一張載入畫面；世界的第一幀（毫秒） | 改前 | 改後 |
|---|---|---|
| GTX 1650，沒有 shader 快取 | 5898；950 | 39；31 |
| GTX 1650，有快取 | 639；270 | 42；35 |
| AMD Renoir，沒有快取 | 3305；593 | 17；14 |
| AMD Renoir，有快取 | 532；195 | 18；14 |

## 驗證

- `VulkanGameCheck`：載入時持續畫出載入畫面、進度只增不減；載完後第一幀建立 0 個 pipeline、0 張圖；平坦島的畫面和同步載入的逐像素相同（門檻 1%）；載到一半離開；validation 0 錯誤。
- 同一個檢查以 ThreadSanitizer 建置跑過（不開 validation layer，略過 lavapipe、LLVM、libxcb、libgcc 內部的回報），專案的程式沒有回報。
