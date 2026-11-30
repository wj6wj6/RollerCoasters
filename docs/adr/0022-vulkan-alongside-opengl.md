# ADR 0022：Vulkan 與 OpenGL 並存，逐步搬遷

日期：2026-11-30
狀態：採用

## 背景

畫面全部是 OpenGL：`src/` 約 1,200 個 GL 呼叫，其中約 500 個是固定管線（`glBegin`/`glEnd`、`glPushMatrix`、`glLightfv`），shader 是 GLSL 1.20。助教同意換圖形 API。在 Vulkan 與 WebGPU 之間選 Vulkan：文件與範例多、C API 穩定；WebGPU 的 C/C++ 標頭（Dawn、wgpu-native）仍常變動。

換 API 本身不會讓 Radeon 860M 變快：那裡的 10 fps 是陰影圖（約 22 ms）與地形（約 27 ms）的工作量，Vulkan 主要省的是 CPU 端驅動開銷。這次搬遷的目的是看得懂、控制得到 GPU 做的每一步。完整計畫與步驟見專案的「Vulkan 遷移計畫」文件。

## 決策

- **兩個 renderer 並存**：OpenGL 一直是預設，直到 Vulkan 的畫面追上；`--renderer opengl|vulkan` 選擇（`AppControl::Renderer`）。P3/P4 的功能隨時都能用 OpenGL 展示。
- **每一塊分兩拍搬**：先在 OpenGL 裡把那一塊改成自己算矩陣、頂點放 buffer、燈光寫在 shader（畫面不變），再讓 Vulkan 吃同一份頂點與矩陣。
- **Vulkan 1.3**：核心就有 dynamic rendering 與 synchronization2，不需要 `VkRenderPass`／`VkFramebuffer`，barrier 也簡單些。筆電的 RTX、GTX 1650 與 Radeon 860M 都支援。
- **第三方檔案**：
  - `include/vulkan-headers-1.4.341/`：[Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) tag `vulkan-sdk-1.4.341.0`，只取 C 標頭（`vk_platform.h`、`vulkan.h`、`vulkan_core.h`、`vulkan_win32.h`）與 `vk_video/`，不含 C++ 的 `.hpp`（約 20 MB，用不到）。Apache-2.0 或 MIT。
  - `include/volk-1.4.341/`：[volk](https://github.com/zeux/volk) 同一個 tag 的 `volk.h`、`volk.c`（MIT）。執行時才開啟 `vulkan-1.dll`／`libvulkan.so.1` 並查出每個函式，角色就像 OpenGL 的 glad；不連結 Vulkan loader，沒有 Vulkan 的電腦照樣能用 OpenGL 啟動。
  - 與 glad、GLFW 一樣分開建置，不套第一方的警告設定；`VK_NO_PROTOTYPES` 讓 `vulkan.h` 只宣告型別，函式都來自 volk。
- **選顯卡**：OpenGL 由驅動決定用哪張卡（`main.cpp` 匯出的 `NvOptimusEnablement` 只是請驅動用獨顯）；Vulkan 列出每張卡，由程式選。`VulkanProbe::chooseGpu()`：能畫圖、Vulkan 1.3 以上，獨顯優先於內顯、再優先於 CPU 繪製；同類比記憶體，再同就取先列出的。純函式，由 `VulkanProbeCheck` 測試。
- **步驟 0**（本 ADR 一起加入）：`--renderer vulkan` 只建立 instance、列出顯卡與會選哪張、validation layer 是否安裝，然後結束，不開視窗。
- **步驟 1：相機矩陣自己算**（仍是 OpenGL）：`MatrixMath.h` 的 `perspective`、`lookAt`、`ortho`、`translation`、`rotationX` 取代 `gluPerspective`、`gluLookAt`、`glOrtho`、`glRotatef`、`glTranslatef`；每種相機（`ArcBallCam::matrices()`、`FlyCam::matrices()`、`TrainView::cameraMatrices()` 的 Top、Train、Chase）產生一組 `CameraMatrices`，OpenGL 只用 `glMultMatrixf`／`glLoadMatrixf` 載入。Vulkan 沒有矩陣堆疊，矩陣必須是程式自己的資料；`vulkanFromOpenGL()` 先備好 Vulkan 的裁切空間（y 向下、深度 0..1）。讀回 GL 矩陣的地方（`Frustum::current()`、光影、編輯）先不動，數值和以前一樣；2D 介面的 `glOrtho` 留到搬介面的步驟 4。
- **步驟 2：第一個 Vulkan 畫面與 Renderer 切換**：`VulkanRenderer` 依序建立 instance（裝了 validation layer 就開，訊息經 debug messenger 印到 stderr 並計數）、surface（`glfwCreateWindowSurface`）、裝置與一個同時能畫和呈現的 queue（選卡沿用 `chooseGpu()`，但只算能呈現到這個視窗、有 `VK_KHR_swapchain` 的卡）、swapchain（`B8G8R8A8_UNORM`／`R8G8B8A8_UNORM`，不用 `_SRGB`，顏色與 OpenGL 視窗相同；FIFO 等同 vsync；張數為最少張數加一），每幀用 dynamic rendering 清成一個顏色，synchronization2 的 barrier 轉 layout（UNDEFINED → COLOR_ATTACHMENT_OPTIMAL → PRESENT_SRC）。一次只有一幀在跑：一個 fence、一個「取得影像」semaphore、每張 swapchain 影像一個「畫完」semaphore（呈現可能還握著上一張）。視窗大小改變、`VK_ERROR_OUT_OF_DATE_KHR` 或 `VK_SUBOPTIMAL_KHR` 時等裝置閒下來再重建 swapchain，最小化時不畫。`VulkanPreview` 用這個 renderer 開一個沒有 OpenGL context 的視窗（`GLFW_NO_API`），把 `AdvancedLighting::skyColor()` 的天空色隨時間清上去（48 秒過一天），標題顯示時刻、fps 與顯卡。
  - **切換像方塊遊戲的畫面設定**：Options > Lighting 的 `Renderer: OpenGL / Vulkan (Preview)`，選了立刻存進 `data/options.txt`（`renderer:vulkan`，`SavedOptions`；不認得的行原樣保留），下次啟動生效，選 Vulkan 時問要不要馬上重開（`main.cpp` 再啟動一份自己）。重開而不是當場換：OpenGL 的物件與 context 都在 `TrainWindow`／`TrainView` 裡，同一個行程裡關掉再開一份 OpenGL 視窗沒有測過（計時器等靜態狀態可能殘留），換新行程最單純。
  - **優先順序**：命令列 `--renderer` 先於存檔；`--doctor`、`--screenshot`、`--benchmark` 沒給 `--renderer` 時一律 OpenGL。`--renderer vulkan --doctor` 列出顯卡、開預覽畫 60 幀（中途縮小視窗一次）並回報 vulkan、vulkan window、vulkan resize、vulkan validation 四項；`--screenshot`／`--benchmark` 配 Vulkan 先拒絕。
  - **退回 OpenGL**：預覽按 Esc，或 Vulkan 啟動失敗（找不到 loader、沒有能用的卡、任何建立失敗），同一次執行就改開 OpenGL，存檔也改回 OpenGL；失敗時標題畫面先顯示原因。關掉預覽視窗則結束程式，設定保留。
- **Shader 編譯器延後**：`glslc`（GLSL 轉 SPIR-V）等第一個 Vulkan shader 出現（步驟 4）才加進 `tools.json`，現在加進來沒有東西可以編。

## 驗證

- Linux CI 安裝 `libvulkan1` 與 `mesa-vulkan-drivers`（lavapipe，用 CPU 跑的 Vulkan 1.4），`VulkanProbeCheck --require-loader` 真的建立 instance 並選到卡。
- 步驟 2：Linux CI 另裝 `vulkan-validationlayers` 與 X11 標頭，`tests/linux` 以 X11 建置 GLFW，`VulkanPreviewCheck --require-validation`（CI 以 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON` 打開）在 Xvfb 上用 lavapipe 真的開預覽視窗畫 40 幀、中途縮小一次，要求 swapchain 重建、與視窗實際大小相同、validation 0 個錯誤。Arch 筆電（GTX 1650、Radeon Renoir 的 RADV）在真的螢幕上也跑過。`SavedOptionsCheck` 測 `data/options.txt` 的讀寫。
- Windows CI 的 runner 不一定有 Vulkan loader；沒有時 `VulkanProbeCheck` 只檢查選卡邏輯。實機（RTX + Radeon 860M 筆電）以 `RollerCoasters --renderer vulkan` 手動確認。

## 取捨

- 兩套 renderer 並存期間，改畫面的功能可能要改兩處；搬完一塊就以 OpenGL 版為參考截圖比對，追平後再決定是否移除 OpenGL。
- 只取 C 標頭，日後若想用 Vulkan-Hpp 要另外加入。
